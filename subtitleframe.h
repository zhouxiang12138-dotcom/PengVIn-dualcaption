#pragma once
#include <QtGui>

// Only the crop owns pixels. All public rectangles stay in video coordinates.
struct SubtitleFrame {
  QSize size;
  QRect roi;
  QImage image;
  quint64 hash = 0;
  bool black = true;
  qint64 prepareNs = 0;
};

// Runs synchronously while the PipeWire buffer is mapped.
static SubtitleFrame prepareFrame(const QImage &frame,
                                  int visibleRows = INT_MAX) {
  QElapsedTimer timer;
  timer.start();
  SubtitleFrame out;
  out.size = frame.size();
  const int W = frame.width(), H = frame.height();
  if (W < 100 || H < 240)
    return out;
  for (int y = 0; y < H; y += 17)
    for (int x = 0; x < W; x += 19) {
      const int v = y < visibleRows ? qGray(frame.pixel(x, y)) : 0;
      out.black &= v < 10;
      out.hash = out.hash * 131 + v;
    }

  const int w = qMin(W * 76 / 100, H * 138 / 100);
  out.roi = QRect((W - w) / 2, H * 72 / 100, w, H * 24 / 100);
  out.image = frame.copy(out.roi).convertToFormat(QImage::Format_RGB32);
  if (!out.image.isNull() && visibleRows <= out.roi.bottom()) {
    const int top = qMax(0, visibleRows - out.roi.y());
    QPainter p(&out.image);
    p.fillRect(0, top, w, out.image.height() - top, Qt::black);
  }
  out.prepareNs = timer.nsecsElapsed();
  return out;
}
