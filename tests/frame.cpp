#include "subtitleframe.h"
#include <cassert>

int main() {
  assert(prepareFrame({}).image.isNull());
  for (auto size : {QSize(1920, 1080), QSize(2560, 1440), QSize(3840, 2160),
                    QSize(3441, 1441)}) {
    const int W = size.width(), H = size.height(), stride = W * 4 + 64;
    const int w = qMin(W * 76 / 100, H * 138 / 100);
    const QRect roi((W - w) / 2, H * 72 / 100, w, H * 24 / 100);
    for (auto format : {QImage::Format_RGB32, QImage::Format_RGBX8888}) {
      QByteArray pixels(stride * H, 0);
      QImage src(reinterpret_cast<uchar *>(pixels.data()), W, H, stride,
                 format);
      src.fill(Qt::black);
      assert(prepareFrame(src).black);
      src.setPixelColor(19, 17, Qt::white);
      assert(!prepareFrame(src).black);
      src.fill(QColor(45, 112, 230));
      src.setPixelColor(roi.topLeft(), Qt::green);
      for (int top : {H, H * 91 / 100, 0}) {
        QImage view(src.constBits(), W, H, stride, format);
        auto sample = prepareFrame(view, top);
        auto full = view.copy();
        QPainter p(&full);
        p.fillRect(0, top, W, H - top, Qt::black);
        p.end();
        quint64 hash = 0;
        for (int y = 0; y < H; y += 17)
          for (int x = 0; x < W; x += 19)
            hash = hash * 131 + qGray(full.pixel(x, y));
        assert(sample.hash == hash && sample.black == (top == 0));
        assert(sample.roi == roi && sample.size == size);
        src.setPixelColor(roi.topLeft(), Qt::red);
        assert(sample.image ==
               full.copy(roi).convertToFormat(QImage::Format_RGB32));
        src.setPixelColor(roi.topLeft(), Qt::green);
        if (top == H && format == QImage::Format_RGB32)
          fprintf(stderr, "%dx%d %.2f -> %.2f MB/s\n", W, H,
                  full.sizeInBytes() * 8.7e-6,
                  sample.image.sizeInBytes() * 8.7e-6);
      }
    }
  }
}
