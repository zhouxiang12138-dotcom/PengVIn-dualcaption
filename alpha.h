#pragma once
#include <QtGui>
// Estimate the effective black overlay in the same RGB space as the captured
// game window. Sample just inside and outside horizontal boundaries, away
// from glyphs. Unlit or inconsistent frames carry no evidence.
static int captionAlpha(const QImage &im, const QRect &box, QSize original = {},
                        QPoint origin = {}) {
  if (!original.isValid())
    original = im.size();
  const QRect local = box.translated(-origin);
  const int H = original.height(), W = original.width(),
            unit = qMax(1, qRound(H / 1080.));
  if (box.width() < H / 12 || box.height() < H / 90 || box.height() > H / 23 ||
      qAbs(box.center().x() - W / 2) > H / 10 || box.top() < H * 79 / 100)
    return -1;
  const int l = qMax(0, local.left() + box.width() / 12),
            r = qMin(im.width() - 1, local.right() - box.width() / 12);
  if (r <= l)
    return -1;
  const int step = qMax(1, (r - l) / 120);
  auto edge = [&](int y, int sign) {
    int peak = 0, good = 0;
    for (int off = 4 * unit; off <= H / 48; off++) {
      int b = y + sign * off;
      if (b < 3 * unit || b >= im.height() - 3 * unit)
        continue;
      QList<int> drops;
      int lit = 0;
      for (int x = l; x <= r; x += step) {
        auto v = [&](int d) { return qGray(im.pixel(x, b + sign * d * unit)); };
        int a = v(1), aa = v(2), i = v(-1), ii = v(-2);
        if (a < 32 || qAbs(a - aa) > 22 || qAbs(i - ii) > 22)
          continue;
        lit++;
        drops << qBound(-255, 255 * (a + aa - i - ii) / (a + aa), 255);
      }
      if (lit * 3 < (r - l) / step)
        continue;
      good++;
      auto mid = drops.begin() + drops.size() / 2;
      std::nth_element(drops.begin(), mid, drops.end());
      const int median = *mid;
      int support = 0;
      for (int d : drops)
        if (qAbs(d - median) < 27)
          support++;
      if (support * 5 >= lit * 3)
        peak = qMax(peak, median);
    }
    return good >= 3 ? peak : -1;
  };
  int top = edge(local.top(), -1), bottom = edge(local.bottom(), 1);
  if (top < 0 || bottom < 0)
    return -1;
  if (top < 25 && bottom < 25)
    return 0;
  if (qAbs(top - bottom) > 40)
    return -1;
  return (top + bottom) / 2;
}
