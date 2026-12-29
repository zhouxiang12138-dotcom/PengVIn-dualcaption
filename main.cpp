#include <LayerShellQt/Window>
#include <QtConcurrent>

#include "capture.h"
#include "capture.moc"
#include <QtWidgets>
#include <tesseract/baseapi.h>
struct Result {
  QString zh, en, error;
  QRect roi;
  QList<QRect> boxes;
  int ocr = -1, similarity = 0, ms = 0;
  quint64 hash = 0;
  bool black = false;
};
struct Reader {
  Result out;

  tesseract::TessBaseAPI api;
  QHash<QString, QString> dict;
  QMultiHash<QString, QString> grams;
  bool init() {
    QString path = QCoreApplication::applicationDirPath();
    if (api.Init(path.toUtf8(), "chi_sim"))
      return false;
    api.SetPageSegMode(tesseract::PSM_SINGLE_LINE);
    QFile f(path + "/index.tsv");
    if (!f.open(QIODevice::ReadOnly))
      return false;
    while (!f.atEnd()) {
      auto row = QString::fromUtf8(f.readLine()).trimmed().split('\t');
      if (row.size() != 2)
        continue;
      auto k = row[0];
      dict.insert(k, row[1]);
      for (int i = 0; i + 3 <= k.size(); i++)
        grams.insert(k.mid(i, 3), k);
    }
    return !dict.empty();
  }
  QString match(QString s) {
    if (s.size() < 3)
      return {};
    for (int i = 0; i <= qMin(8, int(s.size() - 3)); i++) {
      auto v = dict.value(s.mid(i));
      if (!v.isEmpty() && (!i || s.size() - i >= 5)) {
        out.similarity = 100;
        return v;
      }
    }
    if (s.size() < 6 || s.size() > 120)
      return {};
    QHash<QString, int> score;
    for (int i = 0; i + 3 <= s.size(); i++) {
      auto range = grams.equal_range(s.mid(i, 3));
      for (auto it = range.first; it != range.second; ++it)
        if (abs(it.value().size() - s.size()) <= 2)
          score[it.value()]++;
    }
    int best = 100, second = 100;
    QString hit;
    for (auto it = score.begin(); it != score.end(); ++it) {
      if (it.value() < s.size() / 4)
        continue;
      QString k = it.key();
      QList<int> d(k.size() + 1);
      std::iota(d.begin(), d.end(), 0);
      for (auto ch : s) {
        int prev = d[0]++;
        for (int j = 1; j < d.size(); j++) {
          int old = d[j];
          d[j] = std::min({d[j] + 1, d[j - 1] + 1, prev + (ch != k[j - 1])});
          prev = old;
        }
      }
      int n = d.last();
      if (n < best) {
        second = best;
        best = n;
        hit = k;
      } else
        second = qMin(second, n);
    }
    if (best < second && best <= qMin(3, int(s.size() / 6))) {
      out.similarity = 100 - 100 * best / s.size();
      return dict.value(hit);
    }
    return {};
  }
  Result process(QImage frame) {
    QElapsedTimer t;
    t.start();
    out = Result{};
    if (frame.isNull() || frame.height() < 240 || frame.width() < 100) {
      out.error = "视频帧转换失败或尺寸过小";
      return out;
    }
    int high = 0;
    for (int y = 0; y < frame.height(); y += 17)
      for (int x = 0; x < frame.width(); x += 19) {
        int v = qGray(frame.pixel(x, y));
        high = qMax(high, v);
        out.hash = out.hash * 131 + v;
      }
    out.black = high < 10;
    out.en = scan(frame);
    out.ms = t.elapsed();
    return out;
  }
  QString scan(QImage frame) {
    auto en = readLines(frame, false);
    if (!en.isEmpty() || out.boxes.isEmpty())
      return en;
    auto first = out;
    out.boxes.clear();
    out.zh.clear();
    out.ocr = -1;
    en = readLines(frame, true);
    if (en.isEmpty())
      out = first;
    return en;
  }
  QString readLines(QImage frame, bool strict) {
    int H = frame.height(), W = frame.width(),
        w = qMin(W * 76 / 100, H * 138 / 100);
    if (H < 240 || w < 100)
      return {};
    auto img = frame.copy((W - w) / 2, H * 72 / 100, w, H * 24 / 100)
                   .convertToFormat(QImage::Format_RGB32);
    QImage mask(img.size(), QImage::Format_Grayscale8);
    mask.fill(255);
    out.roi = QRect((W - w) / 2, H * 72 / 100, w, img.height());
    QList<QRect> rows;
    QVector<int> projection(img.height());
    int radius = qMax(2, H / 360);
    for (int y = 0; y < img.height(); ++y) {
      auto p = (const QRgb *)img.constScanLine(y);
      auto dst = mask.scanLine(y);
      for (int x = 0; x < w; ++x) {
        int r = qRed(p[x]), g = qGreen(p[x]), b = qBlue(p[x]);
        if (g < (strict ? 226 : 175) ||
            !((qMin(r, b) >= 169 &&
               std::max({r, g, b}) - std::min({r, g, b}) <= 40) ||
              (r > 219 && b < 155) || (b > 219 && r < 155)))
          continue;
        for (int dy : {0, -radius, radius}) {
          auto near = (const QRgb *)img.constScanLine(
              qBound(0, y + dy, img.height() - 1));
          if (qGray(near[qMax(0, x - radius)]) < qMin(165, g - 48) ||
              qGray(near[x]) < qMin(165, g - 48) ||
              qGray(near[qMin(w - 1, x + radius)]) < qMin(165, g - 48)) {
            dst[x] = 0;
            projection[y]++;
            break;
          }
        }
      }
    }
    // A fixed count merges every row when scenery spans the crop vertically.
    // Remove large connected outlines (buildings, road markings, HUD borders)
    // before finding lines. Mark visited pixels in place, then restore ink.
    int stride = mask.bytesPerLine(), height = mask.height();
    auto bits = mask.bits();
    QVector<int> stack;
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < w; ++x) {
        int start = y * stride + x;
        if (bits[start])
          continue;
        stack.clear();
        stack << start;
        bits[start] = 1;
        int left = x, right = x, bottom = y;
        for (int i = 0; i < stack.size(); ++i) {
          int pos = stack[i], u = pos % stride, v = pos / stride;
          left = qMin(left, u);
          right = qMax(right, u);
          bottom = qMax(bottom, v);
          for (int k : {pos - 1, pos + 1, pos - stride, pos + stride}) {
            if (k < 0 || k >= stride * height || qAbs(k % stride - u) > 1 ||
                k % stride >= w || bits[k])
              continue;
            bits[k] = 1;
            stack << k;
          }
        }
        if (right - left > H / 27 || bottom - y > H / 25 ||
            stack.size() < 2 && H > 800)
          for (int k : stack) {
            bits[k] = 255;
            projection[k / stride]--;
          }
      }
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < w; ++x)
        if (bits[y * stride + x] == 1)
          bits[y * stride + x] = 0;
    auto counts = projection;
    std::sort(counts.begin(), counts.end());
    int floor = counts[counts.size() / 2],
        cut = floor + qMax(H / 175, 3) + int(std::sqrt(floor));
    int gap = qBound(2, H / 440, 5);
    for (int y = 0; y < projection.size();) {
      if (projection[y] < cut) {
        ++y;
        continue;
      }
      int top = y, bottom = y;
      while (++y < projection.size() && y - bottom <= gap)
        if (projection[y] >= cut)
          bottom = y;
      int ht = bottom - top + 1;
      if (ht < H / 100 || ht > H / 18)
        continue;
      QVector<int> col(w);
      for (int j = top; j <= bottom; ++j) {
        auto p = mask.constScanLine(j);
        for (int x = 0; x < w; ++x)
          col[x] += !p[x];
      }
      int mincol = qMax(2, ht / 14), best = 0;
      QRect box;
      for (int x = 0; x < w;) {
        if (col[x] < mincol) {
          ++x;
          continue;
        }
        int l = x, r = x, sum = col[x];
        while (++x < w && x - r <= qMax(H / 36, ht * 3 / 2))
          if (col[x] >= mincol) {
            r = x;
            sum += col[x];
          }
        int width = r - l + 1;
        if (width < H / 25 || qAbs(l + r - w) > qMax(w / 6, width / 2) ||
            sum < width * ht / 18 || sum > width * ht * 3 / 4)
          continue;
        if (sum > best) {
          best = sum;
          box = QRect(l, top, width, ht);
        }
      }
      if (best)
        rows << box;
    }
    QStringList parts;
    for (auto box : rows.last(qMin(3, int(rows.size())))) {
      out.boxes << box.translated(out.roi.topLeft());
      auto line = mask.copy(box).scaledToHeight(42, Qt::SmoothTransformation);
      QImage pad(line.width() + 32, 58, QImage::Format_Grayscale8);
      pad.fill(255);
      {
        QPainter p(&pad);
        p.drawImage(16, 8, line);
      }
      api.SetImage(pad.bits(), pad.width(), pad.height(), 1,
                   pad.bytesPerLine());
      std::unique_ptr<char[]> raw(api.GetUTF8Text());
      if (!raw) {
        out.error = "Tesseract 返回空指针";
        continue;
      }
      QString s = QString::fromUtf8(raw.get()).simplified();
      out.ocr = api.MeanTextConf();
      s.remove(QRegularExpression("^.{1,10}[:：]"));
      s.remove(QRegularExpression("[^一-龥]"));
      if (!s.isEmpty())
        parts << s;
    }
    out.zh = parts.join(" / ");
    auto all = match(parts.join(""));
    if (!all.isEmpty())
      return all;
    QStringList lines;
    for (auto part : parts) {
      auto en = match(part);
      if (!en.isEmpty())
        lines << en;
    }
    return lines.join("\n");
  }
};
int main(int argc, char **argv) {
  qputenv("OMP_THREAD_LIMIT", "1");
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  QString path = app.applicationDirPath();
  QLockFile lock(path + "/run.lock");
  bool test = app.arguments().contains("--test"),
       demo = app.arguments().contains("--demo");
  if (!test && !demo && !app.arguments().contains("--bench") &&
      !lock.tryLock()) {
    QMessageBox::information(nullptr, "PengVIn",
                             "双字幕已在运行，可从系统托盘退出。");
    return 0;
  }
  Reader r;
  if (!r.init()) {
    QMessageBox::critical(nullptr, "PengVIn",
                          "无法加载 chi_sim.traineddata 或 index.tsv，目录 " +
                              path);
    return 2;
  }
  if (app.arguments().contains("--bench")) {
    QFile file(path + "/index.tsv");
    if (!file.open(QIODevice::ReadOnly))
      return 3;
    for (int h : {720, 1080, 1440}) {
      int total = 0, right = 0, wrong = 0;
      file.seek(0);
      while (!file.atEnd() && total < 20) {
        auto pair = QString::fromUtf8(file.readLine()).trimmed().split('\t');
        if (pair[0].size() < 7 || pair[0].size() > 22)
          continue;
        QImage im(h * 16 / 9, h, QImage::Format_RGB32);
        im.fill(QColor("#394951"));
        QPainter p(&im);
        QFont f("Noto Sans CJK SC");
        f.setPixelSize(h / 34);
        f.setBold(true);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(im.rect().adjusted(0, 0, 0, -h / 10),
                   Qt::AlignBottom | Qt::AlignHCenter, pair[0]);
        p.end();
        auto v = r.scan(im);
        total++;
        right += v == pair[1];
        wrong += !v.isEmpty() && v != pair[1];
      }
      fprintf(stderr, "%d: %d/%d wrong %d\n", h, right, total, wrong);
    }
    return 0;
  }
  if (test) {
    int n = 0;
    for (int h : {720, 1080, 1440}) {
      QImage im(h * 16 / 9, h, QImage::Format_RGB32);
      im.fill(QColor("#263034"));
      QPainter p(&im);
      QFont f("Noto Sans CJK SC");
      f.setPixelSize(h / 32);
      f.setBold(true);
      p.setFont(f);
      p.setPen(Qt::white);
      p.drawText(im.rect().adjusted(0, 0, 0, -h / 10),
                 Qt::AlignBottom | Qt::AlignHCenter, "我们现在就出发吧。");
      p.end();
      r.dict["我们现在就出发吧"] = "Let's head out now.";
      auto v = r.scan(im);
      qInfo() << h << v;
      if (v == "Let's head out now.")
        n++;
    }
    return n == 3 ? 0 : 1;
  }
  QLabel overlay(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                              Qt::WindowTransparentForInput |
                              Qt::WindowDoesNotAcceptFocus | Qt::Tool);
  overlay.setAttribute(Qt::WA_TranslucentBackground);
  overlay.setAttribute(Qt::WA_ShowWithoutActivating);
  overlay.setTextFormat(Qt::PlainText);
  overlay.setWordWrap(true);
  overlay.setAlignment(Qt::AlignCenter);
  auto screen = app.primaryScreen();
  int h = screen->size().height();
  overlay.setFixedWidth(qMin(screen->size().width() * 8 / 10, h * 13 / 10));
  overlay.setStyleSheet(
      QString("QLabel{background:rgba(8,10,14,202);color:#fff9ee;font:600 %1px "
              "'Noto Sans';padding:6px 16px;border-radius:8px;}")
          .arg(qMax(16, h / 42)));
  overlay.winId();
  if (app.platformName() == "wayland") {
    using L = LayerShellQt::Window;
    auto layer = L::get(overlay.windowHandle());
    layer->setScreen(screen);
    layer->setLayer(L::LayerOverlay);
    layer->setAnchors(L::AnchorBottom);
    layer->setMargins({0, 0, 0, h * 29 / 100});
    layer->setExclusiveZone(-1);
    layer->setKeyboardInteractivity(L::KeyboardInteractivityNone);
  }
  auto show = [&](QString s) {
    overlay.setText(s);
    overlay.adjustSize();
    overlay.resize(overlay.width(), overlay.heightForWidth(overlay.width()));
    overlay.move((screen->size().width() - overlay.width()) / 2,
                 h * 71 / 100 - overlay.height());
    overlay.show();
  };
  if (demo) {
    show("English captions will appear here.");
    QTimer::singleShot(1800, &app, &QApplication::quit);
    return app.exec();
  }
  QSystemTrayIcon tray(
      QIcon::fromTheme("preferences-desktop-locale",
                       app.style()->standardIcon(QStyle::SP_MediaPlay)));
  QMenu menu;
  auto debug = menu.addAction("实时调试");
  debug->setCheckable(true);
  menu.addAction("退出双字幕", &app, &QApplication::quit);
  tray.setContextMenu(&menu);
  tray.setToolTip("PengVIn 中英双字幕");
  tray.show();
  QLabel panel(nullptr, overlay.windowFlags());
  panel.setAttribute(Qt::WA_TranslucentBackground);
  panel.setAttribute(Qt::WA_ShowWithoutActivating);
  panel.setTextFormat(Qt::PlainText);
  panel.setStyleSheet("background:rgba(10,20,32,224);color:#95ffdf;font:16px "
                      "monospace;padding:10px;");
  panel.setFixedSize(qMin(780, screen->size().width()), 184);
  panel.winId();
  if (app.platformName() == "wayland") {
    using L = LayerShellQt::Window;
    auto layer = L::get(panel.windowHandle());
    layer->setScreen(screen);
    layer->setLayer(L::LayerOverlay);
    layer->setAnchors({L::AnchorTop, L::AnchorLeft});
    layer->setExclusiveZone(-1);
    layer->setKeyboardInteractivity(L::KeyboardInteractivityNone);
  }
  Capture cap;
  bool windowSource = false;
  QObject::connect(&cap, &Capture::sourceKind, &app,
                   [&](uint kind) { windowSource = kind == 2; });
  QObject::connect(&cap, &Capture::selected, &app, [&](QScreen *target) {
    if (screen == target)
      return;
    screen = target;
    h = screen->size().height();
    overlay.setFixedWidth(qMin(screen->size().width() * 8 / 10, h * 13 / 10));
    for (auto w : {&overlay, &panel}) {
      w->setScreen(screen);
      if (app.platformName() == "wayland")
        LayerShellQt::Window::get(w->windowHandle())->setScreen(screen);
    }
    if (app.platformName() == "wayland")
      LayerShellQt::Window::get(overlay.windowHandle())
          ->setMargins({0, 0, 0, h * 29 / 100});
  });
  QElapsedTimer clock;
  clock.start();
  qint64 last = -1000, arrival = -1, changed = 0, stamp = 0;
  QFutureWatcher<Result> watcher;
  QTimer hide, monitor;
  hide.setSingleShot(true);
  Result result;
  QSize size(0, 0);
  int margin = h * 29 / 100;
  int frames = 0, previous = 0, processed = 0, hits = 0, invalid = 0;
  bool busy = false;
  QString error;
  double fps = 0;
  QObject::connect(&hide, &QTimer::timeout, &overlay, &QWidget::hide);
  QObject::connect(&watcher, &QFutureWatcher<Result>::finished, &app, [&] {
    busy = false;
    auto next = watcher.result();
    processed++;
    if (next.hash != result.hash)
      changed = clock.elapsed();
    if (debug->isChecked() && next.en != result.en)
      fprintf(stderr, "t=%lld event=%s similarity=%d lines=%lld y=%d\n",
              (long long)clock.elapsed(),
              next.en.isEmpty()     ? "miss"
              : result.en.isEmpty() ? "show"
                                    : "change",
              next.similarity, (long long)next.boxes.size(),
              next.boxes.isEmpty() ? -1 : next.boxes.first().top());
    result = next;
    if (!next.en.isEmpty()) {
      hits++;
      if (windowSource && !next.boxes.isEmpty() && size.height() > 0 &&
          app.platformName() == "wayland") {
        // A window stream excludes our overlay. Place it just above the first
        // subtitle line.
        int y = next.boxes.first().top();
        int bottom = qBound(h * 9 / 100, h - y * h / size.height() + h / 65,
                            h * 29 / 100);
        if (qAbs(margin - bottom) > h / 100) {
          margin = bottom;
          LayerShellQt::Window::get(overlay.windowHandle())
              ->setMargins({0, 0, 0, margin});
        }
      }
      if (!overlay.isVisible() || overlay.text() != next.en)
        show(next.en);
      hide.start(750);
    }
  });
  QObject::connect(&cap, &Capture::videoFrame, &app, [&](const QImage &frame) {
    if (frame.isNull()) {
      invalid++;
      return;
    }
    frames++;
    arrival = clock.elapsed();
    size = frame.size();
    if (busy || arrival - last < 150)
      return;
    busy = true;
    last = arrival;
    auto img = frame.copy();
    watcher.setFuture(QtConcurrent::run([&r, img] { return r.process(img); }));
  });
  QObject::connect(&cap, &Capture::errorOccurred, &app, [&](QString message) {
    error = message;
    fprintf(stderr, "capture error %s\n", qPrintable(message));
    overlay.hide();
    debug->setChecked(true);
    tray.showMessage("字幕捕获失败", message);
  });
  QObject::connect(debug, &QAction::toggled, &panel, &QWidget::setVisible);
  debug->setChecked(app.arguments().contains("--debug"));
  QObject::connect(&monitor, &QTimer::timeout, &app, [&] {
    auto now = clock.elapsed();
    bool tick = now - stamp >= 950;
    if (tick) {
      fps = 1000. * (frames - previous) / (now - stamp);
      previous = frames;
      stamp = now;
    }
    if (!debug->isChecked())
      return;
    QString status = arrival < 0            ? "等待视频帧"
                     : now - arrival > 1800 ? "没有新帧"
                     : result.black         ? "疑似黑屏"
                     : now - changed > 3000 ? "采样画面静止"
                                            : "收帧中";
    QString why = !error.isEmpty()          ? error
                  : !result.error.isEmpty() ? result.error
                  : arrival < 0             ? "等待选屏或首帧"
                  : result.boxes.isEmpty()  ? "未检测到居中文字行"
                  : result.zh.isEmpty()     ? "未提取到汉字"
                  : result.en.isEmpty()     ? "词库未命中或候选不唯一"
                                            : "正常";
    if (invalid > 0 && arrival < 0)
      why = "无法映射 PipeWire 视频缓冲区";
    if (arrival >= 0)
      status.prepend(windowSource ? "窗口 " : "屏幕 ");
    auto roi = result.roi;
    QString info =
        QString(
            "%1  %2×%3  %4 FPS  #%5  %6 缩放 %7  无效帧 %8\n识别区域 x=%9 "
            "y=%10  %11×%12  行数 %13  耗时 %14 ms\n中文  %15\n英文  %16\nOCR "
            "%17   文本相似度 %18   悬浮窗 %19   命中 %20/%21\n%22")
            .arg(status)
            .arg(size.width())
            .arg(size.height())
            .arg(fps, 0, 'f', 1)
            .arg(frames)
            .arg(screen->name())
            .arg(screen->devicePixelRatio())
            .arg(invalid)
            .arg(roi.x())
            .arg(roi.y())
            .arg(roi.width())
            .arg(roi.height())
            .arg(result.boxes.size())
            .arg(result.ms)
            .arg(result.zh.left(40), panel.fontMetrics().elidedText(
                                         result.en.simplified(), Qt::ElideRight,
                                         panel.width() - 90))
            .arg(result.ocr < 0 ? "—" : QString::number(result.ocr),
                 result.similarity ? QString::number(result.similarity) + "%"
                                   : "—",
                 overlay.windowHandle()->isExposed() ? "已映射" : "隐藏")
            .arg(hits)
            .arg(processed)
            .arg(why);
    panel.setText(info);
    if (tick)
      fprintf(stderr,
              "t=%lld frames=%d fps=%.1f %dx%d %s processed=%d hits=%d "
              "boxes=%lld zhLen=%lld ocr=%d match=%d ms=%d mapped=%d %s\n",
              (long long)now, frames, fps, size.width(), size.height(),
              qPrintable(status), processed, hits,
              (long long)result.boxes.size(), (long long)result.zh.size(),
              result.ocr, result.similarity, result.ms,
              overlay.windowHandle()->isExposed(), qPrintable(why));
  });
  monitor.start(250);
  QTimer::singleShot(0, &cap, &Capture::start);
  int rc = app.exec();

  watcher.waitForFinished();
  return rc;
}
