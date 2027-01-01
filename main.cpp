#include <LayerShellQt/Window>
#include <QtConcurrent>

#include "alpha.h"
#include "capture.h"
#include "capture.moc"
#include "phraseindex.h"
#include "subtitleframe.h"
#include <QtWidgets>
#include <tesseract/baseapi.h>
struct Result {
  int alpha = -1;
  QString zh, en, error;
  QRect roi;
  QList<QRect> boxes;
  int ocr = -1, similarity = 0, ms = 0;
  quint64 hash = 0;
  bool black = false, cached = false, translated = false;
};
struct Engine {
  QProcess proc;
  QElapsedTimer retry;
  int failures = 0;
  QJsonArray failed() {
    if (proc.state() != QProcess::NotRunning) {
      proc.kill();
      proc.waitForFinished(500);
    }
    retry.restart();
    failures = qMin(5, failures + 1);
    return {};
  }
  QString path = QCoreApplication::applicationDirPath() + "/offline";
  void close() {
    proc.closeWriteChannel();
    if (proc.state() != QProcess::NotRunning && !proc.waitForFinished(800)) {
      proc.kill();
      proc.waitForFinished(500);
    }
  }
  ~Engine() { close(); }
  QJsonArray ask(QByteArray data) {
    if (failures && retry.elapsed() < (250 << (failures - 1)))
      return {};
    int limit = 800;
    if (proc.state() == QProcess::NotRunning) {
      if (proc.isOpen())
        proc.readAllStandardOutput();
      limit = 6000;
      proc.setWorkingDirectory(path);
      proc.start(path + "/python/bin/python3", {"-ISB", path + "/worker.py"});
      if (!proc.waitForStarted(1500))
        return failed();
    }
    QElapsedTimer t;
    t.start();
    if (proc.write(data + "\n") != data.size() + 1)
      return failed();
    while (!proc.canReadLine()) {
      int remaining = limit - int(t.elapsed());
      if (remaining <= 0 || !proc.waitForReadyRead(remaining))
        return failed();
    }
    auto reply = QJsonDocument::fromJson(proc.readLine()).array();
    if (reply.size() < 2 || !reply[0].isString() || !reply[1].isDouble() ||
        reply[1].toInt() < 0)
      return failed();
    failures = 0;
    return reply;
  }
  QJsonArray read(const QImage &src) {
    auto strip = src.scaledToHeight(48, Qt::SmoothTransformation)
                     .convertToFormat(QImage::Format_RGB888);
    if (strip.width() > 3200)
      return {};
    QByteArray pixels;
    pixels.reserve(strip.width() * 48 * 3);
    for (int y = 0; y < 48; y++)
      pixels.append((const char *)strip.constScanLine(y), strip.width() * 3);
    return ask("R" + pixels.toBase64());
  }
};

struct Reader {
  static Engine &engine() {
    static thread_local Engine e;
    return e;
  }
  bool allowMT = true;
  Result guess;
  QString lastGuess;
  QHash<QString, QString> extra;

  Result out;

  tesseract::TessBaseAPI api;
  QHash<QString, QString> dict;
  PhraseIndex grams;
  bool init() {
    QString path = QCoreApplication::applicationDirPath();
    if (api.Init(path.toUtf8(), "chi_sim"))
      return false;
    api.SetPageSegMode(tesseract::PSM_SINGLE_LINE);
    QFile f(path + "/index.tsv");
    if (!f.open(QIODevice::ReadOnly))
      return false;
    auto data = f.readAll();
    auto fingerprint =
        QCryptographicHash::hash(data, QCryptographicHash::Sha256);
    dict.reserve(data.count('\n'));
    QBuffer rows(&data);
    rows.open(QIODevice::ReadOnly);
    while (!rows.atEnd()) {
      auto row = QString::fromUtf8(rows.readLine()).trimmed().split('\t');
      if (row.size() != 2)
        continue;
      auto k = row[0];
      dict.insert(k, row[1]);
      grams.keys << k;
    }
    grams.build(path + "/.grams-v1", fingerprint);
    data.clear();
    QFile supplementary(path + "/extra.tsv");
    if (supplementary.open(QIODevice::ReadOnly)) {
      while (!supplementary.atEnd()) {
        auto row =
            QString::fromUtf8(supplementary.readLine()).trimmed().split('\t');
        if (row.size() == 2 && !dict.contains(row[0]))
          extra.insert(row[0], row[1]);
      }
    }
    return !dict.empty();
  }
  QString match(QString s) {
    if (s.isEmpty() || s.size() > 120)
      return {};
    const auto exact = dict.value(s);
    if (!exact.isEmpty()) {
      out.similarity = 100;
      return exact;
    }
    if (s.size() < 5)
      return {};
    QHash<QString, int> score;
    grams.score(s, score);
    int best = 100, second = 100;
    QString hit;
    for (auto it = score.begin(); it != score.end(); ++it) {
      if (it.value() < qMax(1, int(s.size() / 5)))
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
    if (best < second && best <= qMin(4, int(s.size() / 5))) {
      out.similarity = 100 - 100 * best / s.size();
      return dict.value(hit);
    }
    // Only tolerate a short unrecognized speaker tag after full-line lookup.
    for (int i = 1; i <= 3 && s.size() - i >= 6; ++i) {
      auto suffix = dict.value(s.mid(i));
      if (!suffix.isEmpty()) {
        out.similarity = 100 * (s.size() - i) / s.size();
        return suffix;
      }
    }
    // Recover a short unreadable name before an otherwise close full line.
    if (s.size() >= 11) {
      QString candidate;
      int top = 100, runner = 100;
      for (auto it = score.begin(); it != score.end(); ++it) {
        auto k = it.key();
        int offset = s.size() - k.size();
        if (offset < 1 || offset > 4 || k.size() < 9 ||
            it.value() < k.size() / 3)
          continue;
        int errors = 0;
        for (int i = 0; i < k.size(); ++i)
          errors += k[i] != s[offset + i];
        if (errors < top) {
          runner = top;
          top = errors;
          candidate = k;
        } else
          runner = qMin(runner, errors);
      }
      if (top < runner && top <= qMin(3, int(candidate.size() / 7))) {
        out.similarity = 100 - 100 * top / candidate.size();
        return dict.value(candidate);
      }
    }
    return {};
  }
  Result previousMatch;
  QSize previousSize;
  QElapsedTimer matchedAt;
  QByteArray signature;
  bool previousMT = false;
  QList<QRect> detected, priorRows;
  QByteArray rowInk, priorInk;
  bool reusable(const SubtitleFrame &frame) const {
    return !frame.black && previousMT == allowMT &&
           previousSize == frame.size && matchedAt.isValid() &&
           matchedAt.elapsed() < 550;
  }
  // Quantize possible glyphs throughout the crop, including new lines outside
  // the old bounding boxes. Never persist captured pixels.
  static QByteArray strokes(const QImage &image) {
    int stride = (image.width() + 3) / 4;
    QByteArray bits(stride * image.height(), 0);
    for (int y = 0; y < image.height(); ++y) {
      auto src = reinterpret_cast<const QRgb *>(image.constScanLine(y));
      auto dst = reinterpret_cast<uchar *>(bits.data() + stride * y);
      for (int x = 0; x < image.width(); ++x) {
        auto c = src[x];
        int g = qGreen(c);
        if (g < 82)
          continue;
        int r = qRed(c), b = qBlue(c);
        if ((qMin(r, b) >= 74 &&
             std::max({r, g, b}) - std::min({r, g, b}) <= 40) ||
            (r > 219 && b < 155) || (b > 219 && r < 155))
          dst[x / 4] |= (1 + (g >= 175) + (g >= 226)) << (2 * (x % 4));
      }
    }
    return bits;
  }
  Result process(const SubtitleFrame &frame) {
    QElapsedTimer t;
    t.start();
    out = Result{};
    if (frame.image.isNull()) {
      out.error = "视频帧转换失败或尺寸过小";
      return out;
    }
    auto current = strokes(frame.image);
    if (std::all_of(current.cbegin(), current.cend(),
                    [](char v) { return v == 0; })) {
      out.roi = frame.roi;
      matchedAt.invalidate();
      previousMatch = {};
      lastGuess.clear();
    } else if (reusable(frame) && current == signature) {
      out = previousMatch;
      out.cached = true;
    } else {
      out.roi = frame.roi;
      detected.clear();
      rowInk.clear();
      out.en = scan(frame);
      // Pending translations and failed engine calls must be retried.
      if (out.cached) {
        signature = std::move(current);
      } else if (!out.en.isEmpty() && !engine().failures) {
        priorRows = detected;
        priorInk = rowInk;
        previousMatch = out;
        previousSize = frame.size;
        previousMT = allowMT;
        signature = std::move(current);
        matchedAt.start();
      } else {
        matchedAt.invalidate();
        previousMatch = {};
      }
    }
    out.black = frame.black;
    out.hash = frame.hash;
    if (!out.en.isEmpty() && !out.boxes.isEmpty())
      out.alpha = captionAlpha(frame.image, out.boxes.last(), frame.size,
                               frame.roi.topLeft());
    out.ms = (frame.prepareNs + t.nsecsElapsed()) / 1000000;
    return out;
  }
  QString scan(const SubtitleFrame &frame) {
    Result initial = out, first, weak;
    QString pending;
    guess = Result{};
    auto prev = lastGuess;
    lastGuess.clear();
    for (int mode : {-1, 0, -2, 4, -3, 2, 1, 3}) {
      out = initial;
      auto en = readLines(frame, mode);
      if (out.cached) {
        lastGuess = prev;
        return en;
      }
      if (!en.isEmpty()) {
        if (out.similarity >= 90 ||
            (out.zh.size() >= 9 && out.similarity >= 80))
          return en;
        if (pending.isEmpty() || out.similarity > weak.similarity) {
          pending = en;
          weak = out;
        }
      }
      if (mode == -1 && allowMT && !guess.zh.isEmpty() && prev == guess.zh &&
          previousMatch.zh == guess.zh && previousMatch.translated) {
        out = guess;
        out.translated = true;
        out.error = "离线翻译";
        lastGuess = guess.zh;
        return previousMatch.en;
      }
      if (mode == -1 && allowMT && pending.isEmpty() && !guess.zh.isEmpty() &&
          (guess.ocr >= 96 || prev == guess.zh)) {
        first = guess;
        break;
      }
      if (mode == -1 || (first.zh.isEmpty() && !out.zh.isEmpty()))
        first = out;
      if (mode == 1 && first.boxes.isEmpty() && out.boxes.isEmpty())
        break;
    }
    if (!pending.isEmpty() &&
        !(weak.zh.size() <= 5 && weak.similarity < 90 && weak.ocr < 85)) {
      out = weak;
      return pending;
    }
    out = first;
    if (allowMT && !guess.zh.isEmpty()) {
      lastGuess = guess.zh;
      out = guess;
      if (prev == guess.zh || guess.ocr >= 96) {
        auto reply = engine().ask("T" + guess.zh.toUtf8());
        if (reply.size() >= 2 && reply[1].toInt() > 0) {
          auto v = reply[0].toString().simplified();
          if (v.contains(QRegularExpression("[a-zA-Z]")) && v.size() < 350) {
            out.translated = true;
            out.error = "离线翻译";
            out.similarity = 0;
            return v;
          }
        } else
          out.error = "离线翻译引擎不可用";
      } else
        out.error = "等待下一帧确认中文";
    }
    return {};
  }
  QString readLines(const SubtitleFrame &frame, int mode) {
    const bool neural = mode < 0;
    const bool binary = mode == -3;
    if (neural)
      mode = mode == -1 ? 0 : 4;
    bool strict = mode == 1;
    const auto &img = frame.image;
    const int H = frame.size.height(), W = frame.size.width(), w = img.width();
    if (w < 100)
      return {};
    QImage mask(img.size(), QImage::Format_Grayscale8);
    mask.fill(255);
    QList<QRect> rows;
    QVector<int> projection(img.height());
    int radius = qMax(2, H / (mode == 4 ? 480 : 360));
    for (int y = 0; y < img.height(); ++y) {
      auto p = (const QRgb *)img.constScanLine(y);
      auto dst = mask.scanLine(y);
      for (int x = 0; x < w; ++x) {
        int r = qRed(p[x]), g = qGreen(p[x]), b = qBlue(p[x]);
        if (g < (mode == 4   ? 82
                 : mode >= 2 ? 135
                 : strict    ? 226
                             : 175) ||
            !((qMin(r, b) >= (mode == 4   ? 74
                              : mode >= 2 ? 125
                                          : 169) &&
               std::max({r, g, b}) - std::min({r, g, b}) <= 40) ||
              (r > 219 && b < 155) || (b > 219 && r < 155)))
          continue;
        for (int dy : {0, -radius, radius}) {
          auto near = (const QRgb *)img.constScanLine(
              qBound(0, y + dy, img.height() - 1));
          if (qGray(near[qMax(0, x - radius)]) < (mode == 4 ? qMin(70, g - 40)
                                                  : mode >= 2
                                                      ? qMin(98, g - 60)
                                                      : qMin(165, g - 48)) ||
              qGray(near[x]) < (mode == 4   ? qMin(70, g - 40)
                                : mode >= 2 ? qMin(98, g - 60)
                                            : qMin(165, g - 48)) ||
              qGray(near[qMin(w - 1, x + radius)]) <
                  (mode == 4   ? qMin(70, g - 40)
                   : mode >= 2 ? qMin(98, g - 60)
                               : qMin(165, g - 48))) {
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
        const bool single = width >= H / 64 && qAbs(l + r - w) < H / 18 &&
                            ht >= H / 50 && top + out.roi.y() > H * 82 / 100;
        if ((!single && width < H / 25) ||
            qAbs(l + r - w) > qMax(w / 6, width / 2) || sum < width * ht / 18 ||
            sum > width * ht * 3 / 4)
          continue;
        if (sum > best) {
          best = sum;
          box = QRect(l, top, width, ht);
        }
      }
      if (best)
        rows << box;
    }
    // If glare merged multiple rows, inspect the measured bottom subtitle band.
    if (neural && !binary && rows.isEmpty()) {
      int y = H * 887 / 1000 - out.roi.top(), ht = H * 30 / 1000;
      int l = w, r = 0, hits = 0;
      for (int x = w / 2; x >= 0; --x) {
        bool found = false;
        for (int u : {x, w - 1 - x}) {
          int count = 0;
          for (int v = y; v < y + ht; v++)
            count += !mask.constScanLine(v)[u];
          if (count >= qMax(3, ht / 8)) {
            found = true;
            l = qMin(l, u);
            r = qMax(r, u);
            hits++;
          }
        }
        if (w / 2 - x > qMax(w / 2 - l, r - w / 2) + ht)
          break;
      }
      if (hits > ht && r - l >= ht && qAbs(l + r - w) < ht * 2)
        rows << QRect(l, y, r - l + 1, ht);
    }
    // The surroundings may move even though the caption is identical.
    // Reuse only if the first pass sees exactly the same rows and glyphs.
    if (neural && !binary && mode == 0 && !rows.isEmpty()) {
      detected = rows;
      for (auto box : rows)
        for (int y = box.top(); y <= box.bottom(); ++y)
          rowInk.append(reinterpret_cast<const char *>(mask.constScanLine(y) +
                                                       box.left()),
                        box.width());
      if (reusable(frame) && rows == priorRows && rowInk == priorInk &&
          previousMatch.boxes.size() == rows.size()) {
        bool aligned = true;
        for (int i = 0; i < rows.size(); ++i)
          aligned &=
              previousMatch.boxes[i] == rows[i].translated(frame.roi.topLeft());
        if (aligned) {
          out = previousMatch;
          out.cached = true;
          return previousMatch.en;
        }
      }
    }
    QStringList parts;
    QList<QRect> textBoxes;
    QList<int> confidence;
    for (auto box : rows.last(qMin(3, int(rows.size())))) {
      out.boxes << box.translated(out.roi.topLeft());
      QImage input;
      if (!neural)
        input = mask.copy(box);
      if (!neural && mode >= 2) {
        for (int y = 0; y < box.height(); y++) {
          auto dst = input.scanLine(y);
          auto src = (const QRgb *)img.constScanLine(y + box.y()) + box.x();
          for (int x = 0; x < box.width(); x++)
            if (!dst[x])
              dst[x] = qBound(0,
                              mode == 4 ? 255 - qGray(src[x])
                                        : 255 - (qGray(src[x]) - 65) * 3 / 2,
                              220);
        }
      }
      QString s;
      if (neural) {
        if (box.height() < H / 92 || box.height() > H / 23)
          continue;
        auto expanded = box.adjusted(-6, -3, 6, 3).intersected(img.rect());
        auto reply =
            engine().read(binary ? mask.copy(expanded) : img.copy(expanded));
        if (reply.size() < 2) {
          out.error = "增强识别不可用";
          continue;
        }
        out.ocr = reply[1].toInt();
        if (out.ocr < 52)
          continue;
        s = reply[0].toString().simplified();
      } else {
        auto line = input.scaledToHeight(mode == 2   ? 54
                                         : mode == 3 ? 33
                                                     : 42,
                                         Qt::SmoothTransformation);
        QImage pad(line.width() + 32, line.height() + 16,
                   QImage::Format_Grayscale8);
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
        s = QString::fromUtf8(raw.get()).simplified();
        out.ocr = api.MeanTextConf();
      }
      s.remove(QRegularExpression("^.{1,10}[:：]"));
      s.remove(QRegularExpression("[^一-龥0-9A-Za-z]"));
      if (!s.contains(QRegularExpression("[一-龥]")))
        continue;
      if (!s.isEmpty()) {
        parts << s;
        textBoxes << box.translated(out.roi.topLeft());
        confidence << out.ocr;
      }
    }
    out.zh = parts.join(" / ");
    // Prefer adjacent wrapped lines, ignoring unrelated HUD text.
    auto adjacent = [&](int j) {
      auto a = textBoxes[j - 1], b = textBoxes[j];
      return b.top() - a.bottom() <=
             qMax(H / 22, 2 * qMax(a.height(), b.height()));
    };
    QString winner;
    int peak = -1, sim = 0, conf = 0;
    QList<QRect> chosen;
    for (int i = 0; i < parts.size(); ++i) {
      QString phrase;
      int quality = 0;
      for (int j = i; j < parts.size(); ++j) {
        if (j > i && !adjacent(j))
          break;
        phrase += parts[j];
        quality += confidence[j];
        int mean = quality / (j - i + 1);
        if (phrase.size() <= 3 &&
            (i != j || mean < 55 ||
             qAbs(textBoxes[i].center().x() - W / 2) > H / 14 ||
             textBoxes[i].top() < H * 80 / 100 || textBoxes[i].width() > H / 5))
          continue;
        auto consider = [&](QString key) {
          out.similarity = 0;
          if (key.size() <= 2 && (!neural || mean < 90))
            return;
          if ((neural ? mean >= 82 : mean >= 90) && !key.isEmpty() &&
              extra.contains(key)) {
            if (peak < 100 + mean / 5 + qMin(30, int(key.size() * 3))) {
              peak = 100 + mean / 5 + qMin(30, int(key.size() * 3));
              winner = extra.value(key);
              conf = mean;
              sim = 100;
              chosen = textBoxes.mid(i, j - i + 1);
            }
            return;
          }
          auto en = key.contains(QRegularExpression("[0-9A-Za-z]"))
                        ? dict.value(key)
                        : match(key);
          if (!en.isEmpty() && !out.similarity)
            out.similarity = 100;
          if (en.isEmpty())
            return;
          int rank = out.similarity + qMin(30, int(key.size()) * 3) + mean / 5;
          if (rank > peak) {
            winner = en;
            peak = rank;
            sim = out.similarity;
            conf = mean;
            chosen = textBoxes.mid(i, j - i + 1);
          }
        };
        consider(phrase);
        auto stripped = phrase;
        stripped.remove(QRegularExpression(
            "^(杰森|露西娅|露西亚|本地人|警察|路人|电台主持人)"));
        if (stripped != phrase && stripped.size() >= 4)
          consider(stripped);
      }
    }
    if (parts.size() == 2 && chosen.size() == 1 && adjacent(1)) {
      auto first = dict.value(parts[0]), second = dict.value(parts[1]);
      if (!first.isEmpty() && !second.isEmpty() && parts[0].size() >= 3 &&
          parts[1].size() >= 3) {
        winner = first + "\n" + second;
        chosen = textBoxes;
        sim = 100;
        conf = (confidence[0] + confidence[1]) / 2;
      }
    }
    if (neural && parts.size() == 2 && adjacent(1) && chosen.size() == 1 &&
        qMin(confidence[0], confidence[1]) >= 90 &&
        qAbs(textBoxes[0].center().x() - W / 2) < H / 12 &&
        qAbs(textBoxes[1].center().x() - W / 2) < H / 12 && allowMT)
      winner.clear();
    if (neural && winner.isEmpty() && !parts.isEmpty() && parts.size() <= 2) {
      QString zh = parts.join("");
      int avg = std::accumulate(confidence.begin(), confidence.end(), 0) /
                confidence.size();
      auto box = textBoxes.last();
      bool shortLine = zh.size() <= 2;
      if (!zh.isEmpty() && zh.size() <= 75 && avg >= (shortLine ? 90 : 85) &&
          avg > guess.ocr &&
          (!shortLine || (parts.size() == 1 && box.width() < H / 6 &&
                          qAbs(box.center().x() - W / 2) < H / 25)) &&
          box.top() > H * 82 / 100 && box.top() < H * 93 / 100 &&
          qAbs(box.center().x() - W / 2) < H / 12 &&
          (parts.size() == 1 || adjacent(1))) {
        guess = out;
        guess.ocr = avg;
        guess.zh = zh;
        guess.boxes = textBoxes;
        guess.similarity = 0;
      }
    }
    out.similarity = sim;
    if (!winner.isEmpty()) {
      out.ocr = conf;
      out.boxes = chosen;
    }
    return winner;
  }
};

class CaptionLabel : public QLabel {
public:
  using QLabel::QLabel;
  int normalSize = 24;
  int alpha = 128;

  void fit(const QString &s, int width, int height, int available) {
    setText(s);
    QFont f("Noto Sans");
    f.setWeight(QFont::DemiBold);
    int limit = width * 80 / 100;
    // The bottom of the Chinese baseline is about 91.3% of a 16:9 frame.
    int budget = qMax(height / 23, available);
    int pad = qMax(3, height / 240);
    QRect bounds;
    for (int px = qMax(13, height * normalSize / 1080); px >= 10; --px) {
      f.setPixelSize(px);
      QFontMetrics fm(f);
      bounds = fm.boundingRect(QRect(0, 0, limit - 40, 10000),
                               Qt::AlignHCenter | Qt::TextWordWrap, s);
      if (bounds.height() + 2 * pad <= budget && bounds.width() <= limit - 40)
        break;
    }
    setFont(f);
    setFixedSize(qMin(limit, bounds.width() + 40),
                 qMin(height - 12, bounds.height() + 2 * pad));
  }

protected:
  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), Qt::transparent);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, alpha));
    p.drawRoundedRect(QRectF(rect()), 7, 7);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setFont(font());
    const auto r = rect().adjusted(12, 0, -12, 0);
    int flags = Qt::AlignCenter | Qt::TextWordWrap;
    p.setPen(QColor(0, 0, 0, 195));
    for (auto d : {QPoint(-1, 0), QPoint(1, 0), QPoint(0, -1), QPoint(0, 1),
                   QPoint(0, 2)})
      p.drawText(r.translated(d), flags, text());
    p.setPen(QColor(250, 250, 247, 255));
    p.drawText(r, flags, text());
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
  if (!demo && !r.init()) {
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
        auto v = r.process(prepareFrame(im)).en;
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
      auto v = r.process(prepareFrame(im)).en;
      qInfo() << h << v;
      if (v == "Let's head out now.")
        n++;
    }
    return n == 3 ? 0 : 1;
  }
  CaptionLabel overlay(nullptr, Qt::FramelessWindowHint |
                                    Qt::WindowStaysOnTopHint |
                                    Qt::WindowTransparentForInput |
                                    Qt::WindowDoesNotAcceptFocus | Qt::Tool);
  overlay.setAttribute(Qt::WA_TranslucentBackground);
  overlay.setAttribute(Qt::WA_ShowWithoutActivating);
  overlay.setTextFormat(Qt::PlainText);
  overlay.setWordWrap(true);
  overlay.setAlignment(Qt::AlignCenter);
  auto screen = app.primaryScreen();
  int h = screen->size().height();
  QSettings prefs(path + "/appearance.ini", QSettings::IniFormat);
  overlay.normalSize = qBound(16, prefs.value("size", 24).toInt(), 24);
  overlay.alpha = qBound(0, prefs.value("gameAlpha", 128).toInt(), 255);
  QList<int> samples;
  overlay.winId();
  if (app.platformName() == "wayland") {
    using L = LayerShellQt::Window;
    auto layer = L::get(overlay.windowHandle());
    layer->setScreen(screen);
    layer->setLayer(L::LayerOverlay);
    layer->setAnchors(L::AnchorBottom);
    layer->setMargins({0, 0, 0, qMax(4, h / 180)});
    layer->setExclusiveZone(-1);
    layer->setKeyboardInteractivity(L::KeyboardInteractivityNone);
  }
  int margin = -1;
  auto show = [&](const QString &s, int bottomPermille = 913) {
    int safe = qMax(4, h / 180);
    int topWanted = h * (bottomPermille + 7) / 1000;
    overlay.fit(s, screen->size().width(), h, h - topWanted - safe);
    int top = qMax(0, qMin(h - safe - overlay.height(), topWanted));
    int m = h - top - overlay.height();
    if (m != margin) {
      if (app.platformName() == "wayland")
        LayerShellQt::Window::get(overlay.windowHandle())
            ->setMargins({0, 0, 0, m});
      else
        overlay.move(screen->geometry().left() +
                         (screen->size().width() - overlay.width()) / 2,
                     screen->geometry().top() + top);
      margin = m;
    }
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
  QThreadPool ocrPool;
  ocrPool.setMaxThreadCount(1);
  ocrPool.setExpiryTimeout(-1);
  auto preload =
      QtConcurrent::run(&ocrPool, [&] { return r.engine().ask("P"); });
  QMenu menu;
  auto sizes = menu.addMenu("英文字号");
  auto group = new QActionGroup(sizes);
  for (int px : {16, 18, 20, 22, 24}) {
    auto item = sizes->addAction(QString("%1 px").arg(px));
    group->addAction(item);
    item->setCheckable(true);
    item->setChecked(overlay.normalSize == px);
    QObject::connect(item, &QAction::triggered, &app, [&, px] {
      overlay.normalSize = px;
      prefs.setValue("size", px);
      prefs.sync();
      if (overlay.isVisible())
        show(overlay.text());
    });
  }
  auto local = menu.addAction("词库未命中时使用离线翻译");
  local->setCheckable(true);
  local->setChecked(true);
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
    margin = -1;
    for (auto w : {static_cast<QLabel *>(&overlay), &panel}) {
      w->setScreen(screen);
      if (app.platformName() == "wayland")
        LayerShellQt::Window::get(w->windowHandle())->setScreen(screen);
    }
    if (app.platformName() == "wayland")
      LayerShellQt::Window::get(overlay.windowHandle())
          ->setMargins({0, 0, 0, qMax(4, h / 180)});
  });
  QElapsedTimer clock;
  clock.start();
  qint64 last = -1000, arrival = -1, changed = 0, stamp = 0;
  QFutureWatcher<Result> watcher;
  QTimer hide, monitor;
  hide.setSingleShot(true);
  Result result;
  QSize size(0, 0);

  int frames = 0, previous = 0, processed = 0, hits = 0, invalid = 0;
  bool busy = false;
  QSize submittedSize;
  int misses = 0, reused = 0;
  QString error;
  double fps = 0;
  QObject::connect(&hide, &QTimer::timeout, &overlay, &QWidget::hide);
  QObject::connect(&watcher, &QFutureWatcher<Result>::finished, &app, [&] {
    busy = false;
    auto next = watcher.result();
    if (submittedSize != size || !error.isEmpty() ||
        clock.elapsed() - last > 500 ||
        (!local->isChecked() && next.translated))
      return;
    processed++;
    reused += next.cached;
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
    if (next.alpha >= 0 && windowSource) {
      samples << next.alpha;
      if (samples.size() > 19)
        samples.removeFirst();
      auto sorted = samples;
      std::sort(sorted.begin(), sorted.end());
      int target = sorted[sorted.size() / 2];
      if (samples.size() >= 5 && qAbs(target - overlay.alpha) >= 6) {
        overlay.alpha = target;
        overlay.update();
        prefs.setValue("gameAlpha", target);
        prefs.sync();
      }
      if (samples.size() <= 5 || samples.size() == 10 || processed % 50 == 0)
        fprintf(stderr,
                "Subtitle opacity: sample=%d median=%d applied=%d n=%lld\n",
                next.alpha, target, overlay.alpha, (long long)samples.size());
    }
    result = next;
    if (!next.en.isEmpty()) {
      hits++;
      int bottom = 913;
      if (!next.boxes.isEmpty() && size.height() > 0) {
        int measured = (next.boxes.last().bottom() + 1) * 1000 / size.height();
        // Keep a stable baseline for one or two lines and small OCR jitter.
        if (measured > 915)
          bottom = qMin(949, measured);
      }
      if (!overlay.isVisible() || overlay.text() != next.en)
        show(next.en, bottom);
      misses = 0;
      hide.start(650);
    } else if (next.black || ++misses >= 2) {
      hide.stop();
      overlay.hide();
    }
  });
  // PengVIn starts the actual game as a separate "pengvin title" process.
  // Do not open the window picker while only the launcher is available.
  QTimer gate;
  bool selecting = false;
  auto chooseNow = new QAction("立即选择窗口", &menu);
  menu.insertAction(debug, chooseNow);
  auto begin = [&] {
    if (selecting)
      return;
    gate.stop();
    selecting = true;
    chooseNow->setEnabled(false);
    tray.setToolTip("PengVIn 中英双字幕");
    QTimer::singleShot(0, &cap, &Capture::start);
  };
  QObject::connect(chooseNow, &QAction::triggered, &app, begin);
  bool bypass = app.arguments().contains("--window") ||
                app.arguments().contains("--screen");
  int titlePid = 0;
  qint64 firstSeen = 0;
  auto checkGame = [&] {
    int pid = 0;
    QDir proc("/proc");
    for (const auto &name :
         proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Unsorted)) {
      if (!name.toInt())
        continue;
      QFile comm("/proc/" + name + "/comm");
      if (!comm.open(QIODevice::ReadOnly) ||
          comm.readLine().trimmed() != "pengvin")
        continue;
      QFile cmd("/proc/" + name + "/cmdline");
      if (!cmd.open(QIODevice::ReadOnly))
        continue;
      auto args = cmd.read(4096).split('\0');
      if (args.contains("title")) {
        pid = name.toInt();
        break;
      }
    }
    if (pid != titlePid) {
      titlePid = pid;
      firstSeen = clock.elapsed();
    }
    if (!pid)
      return;
    const auto elapsed = clock.elapsed() - firstSeen;
    if (elapsed < 1500)
      return;
    QFile log(
        QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) +
        "/PengVIn/runs/last.log");
    // Avoid selecting the decorated window just before the fullscreen resize.
    if (elapsed < 12000) {
      QByteArray history;
      if (log.open(QIODevice::ReadOnly))
        history = log.read(4 * 1024 * 1024);
      if (!history.contains("title window shown") ||
          !history.contains("fullscreen=Some(true)"))
        return;
    }
    begin();
  };
  QObject::connect(&gate, &QTimer::timeout, &app, checkGame);
  if (bypass)
    begin();
  else {
    tray.setToolTip("等待 PengVIn 游戏画面 · 右键可立即选择窗口");
    tray.showMessage("双字幕正在等待游戏",
                     "请先进入全屏。选窗时请选择游戏画面，勿选启动器。右"
                     "键托盘可立即选窗。");
    gate.start(750);
    checkGame();
  }
  bool warned = false;
  auto pickAgain = [&] {
    if (!lock.isLocked())
      return;
    lock.unlock();
    auto args = QStringList{"--window"};
    if (debug->isChecked())
      args << "--debug";
    if (QProcess::startDetached(app.applicationFilePath(), args))
      app.quit();
    else {
      lock.tryLock();
      tray.showMessage("无法重新选择", "请退出双字幕后重新启动。");
    }
  };
  auto again = new QAction("重新选择游戏窗口", &menu);
  menu.insertAction(debug, again);
  again->setEnabled(false);
  QObject::connect(again, &QAction::triggered, &app, pickAgain);
  bool recovering = false;
  int resizeToken = 0;
  QObject::connect(&cap, &Capture::videoFrame, &app, [&](const QImage &frame) {
    if (frame.isNull()) {
      invalid++;
      return;
    }
    if (frames == 0) {
      again->setEnabled(true);
      fprintf(stderr, "First frame %dx%d\n", frame.width(), frame.height());
    }
    if (windowSource && !warned && frame.size() == QSize(1360, 860)) {
      warned = true;
      QTimer::singleShot(0, &app, [&] {
        auto result = QMessageBox::warning(
            nullptr, "PengVIn 双字幕",
            "当前共享的是 1360×860 窗口，与 PengVIn "
            "启动器尺寸一致。请重选有实际游戏画面的窗口。如果游戏本身使用这个尺"
            "寸，点忽略。",
            QMessageBox::Retry | QMessageBox::Ignore, QMessageBox::Retry);
        if (result == QMessageBox::Retry)
          pickAgain();
      });
    }
    if (windowSource && frames > 0 && size != frame.size()) {
      int token = ++resizeToken;
      int count = frames;
      QTimer::singleShot(5500, &app, [&, token, count] {
        if (token != resizeToken || recovering || !error.isEmpty() ||
            frames - count >= 16)
          return;
        recovering = true;
        fprintf(stderr,
                "Window resized, only %d frames in 5.5 s; reselecting\n",
                frames - count);
        tray.showMessage("游戏窗口尺寸改变",
                         "视频流已停滞，请重新选择全屏游戏画面。");
        QTimer::singleShot(600, &app, pickAgain);
      });
    }
    frames++;
    arrival = clock.elapsed();
    size = frame.size();
    if (busy || arrival - last < (result.en.isEmpty() ? 95 : 75))
      return;
    busy = true;
    submittedSize = size;
    last = arrival;
    int visibleRows = frame.height();
    if (!windowSource && overlay.isVisible())
      visibleRows = (h - margin - overlay.height()) * frame.height() / h;
    auto sample = prepareFrame(frame, visibleRows);
    bool fallback = local->isChecked();
    watcher.setFuture(QtConcurrent::run(&ocrPool, [&r, sample, fallback] {
      r.allowMT = fallback;
      return r.process(sample);
    }));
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
    if (result.cached)
      why = "字形未变，复用译文";
    if (invalid > 0 && arrival < 0)
      why = "无法映射 PipeWire 视频缓冲区";
    if (arrival >= 0)
      status.prepend(windowSource ? "窗口 " : "屏幕 ");
    if (!selecting) {
      status = "等待游戏窗口";
      why = "进入游戏后自动选窗 · 右键托盘可立即选择";
    }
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
    panel.setText(info + QString(" · 缓存 %1").arg(reused));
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

  int rc = app.exec();

  watcher.waitForFinished();
  preload.waitForFinished();
  auto shutdown = QtConcurrent::run(&ocrPool, [] { Reader::engine().close(); });
  shutdown.waitForFinished();
  return rc;
}
