#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
version=${1:?Usage: build-release.sh 1.0.0 output-directory}
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
out=${2:?output directory required}
mkdir -p "$out"
file="$out/PengVIn-dualcaption-${version}-linux-x86_64.sh"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# Explicit allowlist: no local subtitle tables, runtime files, logs or preferences.
tar --format=gnu --sort=name --owner=0 --group=0 --mtime=@0 -cf - \
  main.cpp phraseindex.h subtitleframe.h alpha.h capture.h build.sh example.txt README.md LICENSE.DualCaption \
  build_index.py build_extra.py offline/{setup.py,worker.py,requirements.txt} \
  packaging/{linux-x86_64.lock,uninstall.sh,shortcuts.py} | gzip -n > "$tmp/files.gz"
hash=$(sha256sum "$tmp/files.gz" | cut -d' ' -f1)
sed -e "s/@VERSION@/$version/g" -e "s/@SHA256@/$hash/g" packaging/install.sh.in > "$file"
printf '\n__PENGVIN_PAYLOAD__\n' >> "$file"
base64 "$tmp/files.gz" >> "$file"
chmod 755 "$file"
(cd "$out"; sha256sum "$(basename "$file")" > SHA256SUMS)
