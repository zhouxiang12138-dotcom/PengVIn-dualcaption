#pragma once
#include <QtCore>
#include <numeric>

// Bucket collisions are checked against the original three characters.
// Store only row IDs and offsets, never a second copy of the dialogue.
struct PhraseIndex {
  static constexpr int buckets = 1 << 19;
  QStringList keys;
  QVector<quint32> offsets, ids;
  static int bucket(QStringView s) {
    quint32 v =
        (s[0].unicode() * 65599u + s[1].unicode()) * 65599u + s[2].unicode();
    return (v * 2654435761u) >> 13;
  }
  void build(const QString &file, QByteArray fingerprint) {
    offsets.fill(0, buckets + 1);
    qsizetype count = 0;
    for (const auto &k : std::as_const(keys))
      count += qMax<qsizetype>(0, k.size() - 2);
    if (!count)
      return;
    ids.resize(count);
    auto bytes = [](auto &v) {
      return QByteArrayView(reinterpret_cast<const char *>(v.constData()),
                            v.size() * 4);
    };
    auto digest = [&] {
      QCryptographicHash hash(QCryptographicHash::Sha256);
      hash.addData(fingerprint);
      hash.addData(bytes(offsets));
      hash.addData(bytes(ids));
      return hash.result();
    };
    QFile cache(file);
    if (count >= 10000 && cache.open(QIODevice::ReadOnly) &&
        cache.size() == 32 + 4 * (offsets.size() + count)) {
      auto checksum = cache.read(32);
      if (cache.read(reinterpret_cast<char *>(offsets.data()),
                     offsets.size() * 4) == offsets.size() * 4 &&
          cache.read(reinterpret_cast<char *>(ids.data()), count * 4) ==
              count * 4 &&
          checksum == digest() && offsets.first() == 0 &&
          offsets.last() == count &&
          std::is_sorted(offsets.cbegin(), offsets.cend()) &&
          *std::max_element(ids.cbegin(), ids.cend()) < keys.size())
        return;
    }
    cache.close();
    offsets.fill(0);
    auto visit = [&](auto fn) {
      for (int i = 0; i < keys.size(); ++i) {
        QStringView k(keys.at(i));
        for (int j = 0; j + 3 <= k.size(); ++j)
          fn(bucket(k.mid(j, 3)), i);
      }
    };
    visit([&](int b, int) { ++offsets[b + 1]; });
    std::partial_sum(offsets.begin(), offsets.end(), offsets.begin());
    auto cursor = offsets;
    visit([&](int b, int i) { ids[cursor[b]++] = i; });
    if (count < 10000)
      return;
    QSaveFile save(file);
    if (save.open(QIODevice::WriteOnly)) {
      save.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
      save.write(digest());
      for (auto *v : {&offsets, &ids})
        save.write(bytes(*v).data(), bytes(*v).size());
      save.commit();
    }
  }
  void score(QStringView s, QHash<QString, int> &scores) const {
    for (int i = 0; i + 3 <= s.size(); ++i) {
      auto gram = s.mid(i, 3);
      int b = bucket(gram);
      for (auto j = offsets[b]; j < offsets[b + 1];) {
        auto id = ids[j++];
        while (j < offsets[b + 1] && ids[j] == id)
          ++j;
        const auto &k = keys.at(id);
        if (qAbs(k.size() - s.size()) > 4)
          continue;
        // One row can have repeated or colliding trigrams in this bucket.
        int matches = QStringView(k).count(gram);
        if (matches)
          scores[k] += matches;
      }
    }
  }
};
