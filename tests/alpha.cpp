#include "alpha.h"
#include "subtitleframe.h"
int main() {
  for (int a : {0, 64, 100, 128, 160, 192, 255}) {
    QImage im(1920, 1080, QImage::Format_RGB32);
    QPainter p(&im);
    QLinearGradient g(0, 0, 1920, 0);
    g.setColorAt(0, Qt::darkGray);
    g.setColorAt(1, Qt::white);
    p.fillRect(im.rect(), g);
    p.fillRect(700, 955, 520, 39, QColor(0, 0, 0, a));
    for (int i = 725; i < 1190; i += 22)
      p.fillRect(i, 963, 13, 22, Qt::white);
    p.end();
    int got = captionAlpha(im, QRect(725, 963, 470, 22));
    auto sample = prepareFrame(im);
    if (got != captionAlpha(sample.image, QRect(725, 963, 470, 22), sample.size,
                            sample.roi.topLeft()))
      return 2;
    fprintf(stderr, "alpha %d -> %d\n", a, got);
    if (qAbs(a - got) > 3)
      return 1;
  }
}
