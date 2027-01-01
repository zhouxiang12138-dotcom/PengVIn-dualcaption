#include "phraseindex.h"
#include <cassert>

int main() {
  QTemporaryDir dir;
  assert(dir.isValid());
  auto cache = dir.filePath("index");
  PhraseIndex index;
  for (int i = 0; i < 3000; i++)
    index.keys << QString("今天我们去哪里%1").arg(i);
  index.keys << "好好好好好";
  auto check = [&](QString phrase) {
    QHash<QString, int> expected, actual;
    for (auto &k : index.keys) {
      if (qAbs(k.size() - phrase.size()) > 4)
        continue;
      for (int i = 0; i + 3 <= phrase.size(); i++)
        for (int j = 0; j + 3 <= k.size(); j++)
          if (phrase.mid(i, 3) == k.mid(j, 3))
            ++expected[k];
    }
    index.score(phrase, actual);
    assert(actual == expected && !actual.isEmpty());
  };
  index.build(cache, "a");
  check("好好好好好");
  check("今天我们去那儿222");
  QFile f(cache);
  assert(f.open(QIODevice::ReadWrite));
  auto saved = f.readAll();
  f.seek(50);
  assert(f.write("broken") == 6);
  f.close();
  index.build(cache, "a");
  assert(f.open(QIODevice::ReadOnly));
  assert(f.readAll() == saved);
  f.close();
  index.keys[1] = "请问大家想去哪里1";
  index.build(cache, "b");
  check("请问大家想去哪里1");
  index.build(cache, "b");
  check("请问大家想去哪里1");
}
