#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Установка ICU только для инструментов соответствующего комплекта Qt.
set -euo pipefail
sudo apt-get update
sudo apt-get install -y --no-install-recommends ninja-build build-essential \
  libgl1-mesa-dev libegl1 libfontconfig1 libfreetype6 libdbus-1-3 \
  libxkbcommon-x11-0 libxcb-cursor0 libxcb-icccm4 libxcb-image0 \
  libxcb-keysyms1 libxcb-render-util0 libxcb-shape0 libxcb-randr0 \
  libxcb-xfixes0 libxcb-sync1 libxcb-xinerama0 libxcb-xkb1 \
  libx11-xcb1 libxi6 libsm6 libice6 libicu-dev
case "$1" in
  6.5.*) version=56.2; sha=187faf495133f4cffa22d626896e7288f43d342e6af5eb8b214a1bf37bad51a6 ;;
  6.12.*) version=73.2; sha=818a80712ed3caacd9b652305e01afc7fa167e6f2e94996da44b90c2ab604ce1 ;;
  *) printf 'Неизвестный комплект Qt: %s\n' "$1" >&2; exit 1 ;;
esac
work=$(mktemp -d "${RUNNER_TEMP:?}/icu.XXXXXX")
url="https://github.com/unicode-org/icu/releases/download/release-${version//./-}/icu4c-${version//./_}-src.tgz"
curl --proto '=https' --proto-redir '=https' -fsSL --retry 3 "$url" -o "$work/icu.tgz"
python3 -I ci/gates.py digest "$work/icu.tgz" "$sha"
tar -xzf "$work/icu.tgz" -C "$work"
mkdir "$work/build"
(
  cd "$work/build"
  "$work/icu/source/configure" --prefix="$work/prefix" --disable-tests --disable-samples
  make -j"$(nproc)"
  make install
)
printf 'LD_LIBRARY_PATH=%s\n' "$work/prefix/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" >> "$GITHUB_ENV"
printf 'ICU_PREFIX=%s\n' "$work/prefix" >> "$GITHUB_ENV"
