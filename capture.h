#pragma once
#include <QtDBus>
#include <QtWidgets>
#include <gst/app/gstappsink.h>
#include <gst/video/video.h>
class Capture : public QObject {
  Q_OBJECT
  const QString service = "org.freedesktop.portal.Desktop",
                root = "/org/freedesktop/portal/desktop",
                iface = "org.freedesktop.portal.ScreenCast";
  QDBusConnection bus = QDBusConnection::sessionBus();
  QString session, request;
  QDBusUnixFileDescriptor remote;
  GstElement *pipeline = nullptr;
  GstAppSink *sink = nullptr;
  GstBus *messages = nullptr;
  QTimer poll;
  int stage = 0;
  void ask(QString name, QVariantList args, QVariantMap opts) {
    QString token =
        "pv" + QString::number(QRandomGenerator::global()->generate());
    opts["handle_token"] = token;
    QString sender = bus.baseService().mid(1).replace('.', '_');
    request = root + "/request/" + sender + "/" + token;
    if (!bus.connect(service, request, "org.freedesktop.portal.Request",
                     "Response", this, SLOT(response(uint, QVariantMap))))
      return fail(bus.lastError().message());
    auto m = QDBusMessage::createMethodCall(service, root, iface, name);
    m.setArguments(args);
    m << opts;
    QDBusReply<QDBusObjectPath> r = bus.call(m);
    if (!r.isValid())
      return fail(r.error().message());
    if (r.value().path() != request)
      return fail("Portal 请求路径不一致");
  }
  void endSession() {
    if (session.isEmpty())
      return;
    bus.disconnect(service, session, "org.freedesktop.portal.Session", "Closed",
                   this, SLOT(closed()));
    bus.send(QDBusMessage::createMethodCall(
        service, session, "org.freedesktop.portal.Session", "Close"));
    session.clear();
  }
  void reselect() {
    endSession();
    stage = 0;
    if (QMessageBox::warning(nullptr, "PengVIn 选屏",
                             "当前共享的是虚拟屏幕，无法看到游戏。请点击显示当"
                             "前桌面的缩略图，或切换到窗口选游戏。",
                             QMessageBox::Retry | QMessageBox::Cancel) ==
        QMessageBox::Retry)
      QTimer::singleShot(350, this, &Capture::start);
    else
      QCoreApplication::quit();
  }
  void fail(QString why) {
    endSession();
    poll.stop();
    emit errorOccurred(why);
  }
private slots:
  void closed() {
    if (!session.isEmpty())
      QCoreApplication::quit();
  }
  void response(uint code, QVariantMap data) {
    bus.disconnect(service, request, "org.freedesktop.portal.Request",
                   "Response", this, SLOT(response(uint, QVariantMap)));
    if (code == 1)
      return QCoreApplication::quit();
    if (code)
      return fail(
          QString("KDE Portal 步骤 %1 失败，错误 %2").arg(stage).arg(code));
    if (stage == 0) {
      session = data["session_handle"].toString();
      if (session.isEmpty())
        return fail("Portal 未返回会话");
      bus.connect(service, session, "org.freedesktop.portal.Session", "Closed",
                  this, SLOT(closed()));
      stage = 1;
      // Request an individual window for compositors offering virtual displays.
      uint types = QCoreApplication::arguments().contains("--screen") ? 1u : 2u;
      return ask("SelectSources",
                 {QVariant::fromValue(QDBusObjectPath(session))},
                 {{"types", types}, {"multiple", false}, {"cursor_mode", 1u}});
    }
    if (stage == 1) {
      stage = 2;
      return ask("Start",
                 {QVariant::fromValue(QDBusObjectPath(session)), QString()},
                 {});
    }
    const auto streams = data["streams"].value<QDBusArgument>();
    uint node = 0;
    QVariantMap props;
    streams.beginArray();
    while (!streams.atEnd()) {
      streams.beginStructure();
      streams >> node >> props;
      streams.endStructure();
    }
    streams.endArray();
    uint kind = props.value("source_type", 1u).toUInt();
    fprintf(stderr, "Portal node=%u type=%u\n", node, kind);
    if (!node || !(kind == 1 || kind == 2))
      return reselect();
    emit sourceKind(kind);
    if (kind == 1 && props.contains("position")) {
      QPoint pos = qdbus_cast<QPoint>(props["position"]);
      auto display = QGuiApplication::screenAt(pos);
      if (!display || display->name().startsWith("Virtual-"))
        return reselect();
      emit selected(display);
    }
    auto m = QDBusMessage::createMethodCall(service, root, iface,
                                            "OpenPipeWireRemote");
    m << QDBusObjectPath(session) << QVariantMap{};
    QDBusReply<QDBusUnixFileDescriptor> reply = bus.call(m);
    if (!reply.isValid())
      return fail(reply.error().message());
    remote = reply.value();
    GError *e = nullptr;
    QString cmd = QString("pipewiresrc fd=%1 path=%2 ! "
                          "video/x-raw,max-framerate=(fraction)20/"
                          "1,format=(string){BGRA,BGRx,RGBA,RGBx} ! "
                          "appsink name=frames sync=false max-buffers=1 "
                          "drop=true enable-last-sample=false")
                      .arg(remote.fileDescriptor())
                      .arg(node);
    pipeline = gst_parse_launch(cmd.toUtf8(), &e);
    if (e) {
      QString why = QString::fromUtf8(e->message);
      g_error_free(e);
      return fail(why);
    }
    sink = GST_APP_SINK(gst_bin_get_by_name(GST_BIN(pipeline), "frames"));
    messages = gst_element_get_bus(pipeline);
    if (gst_element_set_state(pipeline, GST_STATE_PLAYING) ==
        GST_STATE_CHANGE_FAILURE)
      return fail("无法启动 PipeWire 视频流");
    poll.start(8);
  }
  void receive() {
    while (auto m = gst_bus_pop(messages)) {
      if (GST_MESSAGE_TYPE(m) == GST_MESSAGE_ERROR) {
        GError *e = nullptr;
        gst_message_parse_error(m, &e, nullptr);
        QString why = QString::fromUtf8(e->message);
        g_error_free(e);
        gst_message_unref(m);
        return fail(why);
      }
      if (GST_MESSAGE_TYPE(m) == GST_MESSAGE_EOS) {
        gst_message_unref(m);
        return closed();
      }
      gst_message_unref(m);
    }
    auto sample = gst_app_sink_try_pull_sample(sink, 0);
    if (!sample)
      return;
    GstVideoInfo vi;
    GstVideoFrame frame;
    if (gst_video_info_from_caps(&vi, gst_sample_get_caps(sample)) &&
        gst_video_frame_map(&frame, &vi, gst_sample_get_buffer(sample),
                            GST_MAP_READ)) {
      auto format = GST_VIDEO_INFO_FORMAT(&vi);
      bool rgb =
          format == GST_VIDEO_FORMAT_RGBA || format == GST_VIDEO_FORMAT_RGBx;
      QImage view((const uchar *)GST_VIDEO_FRAME_PLANE_DATA(&frame, 0),
                  vi.width, vi.height, GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0),
                  rgb ? QImage::Format_RGBX8888 : QImage::Format_RGB32);
      // The direct receiver samples the mapped frame and owns only the OCR crop.
      emit videoFrame(view);
      gst_video_frame_unmap(&frame);
    } else
      emit videoFrame(QImage());
    gst_sample_unref(sample);
  }

public:
  Capture() { connect(&poll, &QTimer::timeout, this, &Capture::receive); }
  void start() {
    gst_init(nullptr, nullptr);
    ask("CreateSession", {},
        {{"session_handle_token",
          "pengvin" +
              QString::number(QRandomGenerator::global()->generate())}});
  }
  ~Capture() {
    poll.stop();
    if (pipeline)
      gst_element_set_state(pipeline, GST_STATE_NULL);
    if (messages)
      gst_object_unref(messages);
    if (sink)
      gst_object_unref(sink);
    if (pipeline)
      gst_object_unref(pipeline);
    if (!session.isEmpty())
      bus.send(QDBusMessage::createMethodCall(
          service, session, "org.freedesktop.portal.Session", "Close"));
  }
signals:
  void videoFrame(const QImage &frame);
  void errorOccurred(QString message);
  void selected(QScreen *screen);
  void sourceKind(uint kind);
};
