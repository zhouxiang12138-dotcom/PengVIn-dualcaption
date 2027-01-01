// Build alongside the app, with the same moc output and libraries.
#define main captionAppMain
#include "../main.cpp"
#undef main
#include <cassert>

static QImage scene(QStringList lines, int h = 1080) {
  QImage img(h * 16 / 9, h, QImage::Format_RGB32);
  img.fill(QColor("#263034"));
  QPainter p(&img);
  QFont font("Noto Sans CJK SC");
  font.setBold(true);
  font.setPixelSize(h / 32);
  p.setFont(font);
  p.setPen(Qt::white);
  int bottom = h / 10;
  for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
    p.drawText(img.rect().adjusted(0, 0, 0, -bottom),
               Qt::AlignBottom | Qt::AlignHCenter, *it);
    bottom += h / 20;
  }
  return img;
}
int main(int argc, char **argv) {
  qputenv("OMP_THREAD_LIMIT", "1");
  QApplication app(argc, argv);
  Reader r;
  assert(r.init());
  assert(r.engine().ask("P").size() == 2);
  r.dict.clear();
  r.grams = PhraseIndex{};
  r.grams.offsets.fill(0, PhraseIndex::buckets + 1);
  r.extra.clear();
  r.dict["我们现在就出发吧"] = "Let's head out now.";
  r.dict["我们现在就回家吧"] = "Let's go home now.";
  r.dict["快走"] = "Go!";
  r.dict["走"] = "Go!";
  r.dict["我们明天去公园"] = "Let's go to the park tomorrow.";
  auto check = [&](QStringList lines, int h = 1080) {
    auto result = r.process(prepareFrame(scene(lines, h)));
    qInfo() << h << lines << result.zh << result.en << result.ocr << result.ms
            << result.cached << result.error;
    return result;
  };
  for (int h : {720, 1080, 1440}) {
    auto a = check({"我们现在就出发吧。"}, h);
    assert(a.en == "Let's head out now.");
    auto b = check({"我们现在就出发吧。"}, h);
    assert(b.cached && b.en == a.en);
    auto c = check({"我们现在就回家吧。"}, h);
    assert(!c.cached && c.en == "Let's go home now.");
    assert(check({}, h).en.isEmpty());
    assert(check({"走！"}, h).en == "Go!");
    assert(check({"快走！"}, h).en == "Go!");
    assert(check({"我们现在就出发吧。", "我们明天去公园。"}, h).en ==
           a.en + "\nLet's go to the park tomorrow.");
    assert(check({"我们现在", "就出发吧。"}, h).en == a.en);
    assert(!check({"我们晚上八点在门口见。"}, h).en.isEmpty());
    assert(check({"我们去找A12号车。"}, h).en.contains("A12"));
  }
  r.dict.remove("走");
  r.dict.remove("快走");
  for (auto phrase : {"走！", "快走！"}) {
    auto line = check({phrase});
    if (line.en.isEmpty())
      line = check({phrase});
    assert(!line.en.isEmpty());
  }
  r.allowMT = false;
  assert(check({"快走！"}).en.isEmpty());
  r.allowMT = true;
  auto still = scene({"我们现在就出发吧。"});
  auto first = r.process(prepareFrame(still));
  {
    QPainter p(&still);
    p.fillRect(400, 800, 60, 20, Qt::gray);
  }
  auto moving = r.process(prepareFrame(still));
  assert(moving.cached && moving.en == first.en);
  QThread::msleep(560);
  assert(!r.process(prepareFrame(still)).cached);
  auto pid = r.engine().proc.processId();
  assert(pid > 0);
  assert(QProcess::execute("/usr/bin/kill", {"-STOP", QString::number(pid)}) ==
         0);
  assert(r.engine().ask("P").isEmpty());
  assert(r.engine().ask("P").isEmpty());
  QThread::msleep(300);
  assert(r.engine().ask("P").size() == 2);
  assert(r.engine().proc.processId() != pid);
  assert(check({"我们现在就出发吧。"}).en == "Let's head out now.");
}
