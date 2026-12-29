#!/usr/bin/env bash
set -euo pipefail
base="${XDG_DATA_HOME:-$HOME/.local/share}/pengvin-dualcaption-release"
[[ $base == /* && -f $base/app/.pengvin-release && ! -L $base/app ]] || exit 1
warn() { if command -v kdialog >/dev/null && [[ -n ${DISPLAY:-}${WAYLAND_DISPLAY:-} ]]; then kdialog --error "$1"; else echo "$1" >&2; fi; }
exec 9>"$base/.install.lock"
flock -n 9 || { warn "安装器正在运行。"; exit 1; }
if [[ -e $base/app/run.lock ]] && kill -0 "$(head -1 "$base/app/run.lock")" 2>/dev/null; then
  warn "请先从系统托盘退出双字幕。"; exit 1
fi
if [[ ${1:-} != --yes ]]; then
  question="卸载 PengVIn 双字幕和离线模型？保留个人设置和字幕表。"
  if command -v kdialog >/dev/null && [[ -n ${DISPLAY:-}${WAYLAND_DISPLAY:-} ]]; then
    kdialog --yesno "$question" || exit 0
  else
    read -r -p "$question [y/N] " answer; [[ $answer == y ]] || exit 0
  fi
fi
for dir in "$base/../applications" "$(xdg-user-dir DESKTOP 2>/dev/null || true)"; do
  file="$dir/pengvin-dualcaption-release.desktop"
  if [[ $dir == /* && -f $file && ! -L $file ]] && grep -qx 'X-PengVIn-Managed=true' "$file"; then rm -- "$file"; fi
done
for item in appearance.ini index.tsv extra.tsv; do
  if [[ -f $base/app/$item && ! -L $base/app/$item ]]; then cp -p "$base/app/$item" "$base/$item"; fi
done
rm -rf -- "$base/app"
echo "已卸载双字幕。个人数据保留在 $base"
