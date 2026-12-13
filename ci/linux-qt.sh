#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Предсобранным комплектам Linux нужны старые ICU ABI. Для тестов собираем
# две закреплённые версии Qt без ICU и с поддержкой offscreen.
set -euo pipefail
case "$1" in
  6.5.11)
    base=7665dfdb34a61b137dd369ac8eb090e51542ee4a
    tools=b076da8d0416940dc3a2a5bf38cea0e3ad1c08bc ;;
  6.12.0)
    base=025bdad181de241e81bf853c8a2d7bf3d19261a9
    tools=613a6fbf0a7998010ab2fda260b64066d66a021d ;;
  *) printf 'Неизвестный комплект Qt: %s\n' "$1" >&2; exit 1 ;;
esac
work=$(mktemp -d "${RUNNER_TEMP:?}/sdk.XXXXXX")
prefix="$work/qt"
fetch_module() {
  local name=$1 sha=$2
  git init -q "$work/$name"
  git -C "$work/$name" fetch -q --depth=1 "https://github.com/qt/$name.git" "$sha"
  test "$(git -C "$work/$name" rev-parse FETCH_HEAD)" = "$sha"
  git -C "$work/$name" checkout -q --detach "$sha"
}
fetch_module qtbase "$base"
fetch_module qttools "$tools"
options=(-G Ninja -DCMAKE_BUILD_TYPE=Release '-DCMAKE_CXX_FLAGS_RELEASE=-O1 -DNDEBUG'
         -DCMAKE_INSTALL_PREFIX="$prefix" -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF
         -DQT_BUILD_BENCHMARKS=OFF -DQT_BUILD_DOCS=OFF)
cmake -S "$work/qtbase" -B "$work/base-build" "${options[@]}" \
  -DFEATURE_icu=OFF -DFEATURE_opengl=OFF -DFEATURE_xcb=OFF -DFEATURE_dbus=OFF \
  -DFEATURE_printsupport=OFF -DFEATURE_gtk3=OFF -DFEATURE_glib=OFF \
  -DFEATURE_system_sqlite=ON -DFEATURE_sql_sqlite=ON
cmake --build "$work/base-build" --parallel "$(nproc)" --target install
# Qt Tools 6.5 ищет ClangConfig.cmake даже при выключенной поддержке Clang.
# Для lrelease и lupdate не нужен неполный комплект библиотек LLVM на раннере.
cmake -S "$work/qttools" -B "$work/tools-build" "${options[@]}" \
  -DCMAKE_DISABLE_FIND_PACKAGE_WrapLibClang=ON \
  -DCMAKE_PREFIX_PATH="$prefix" -DFEATURE_linguist=ON -DFEATURE_clang=OFF \
  -DFEATURE_designer=OFF -DFEATURE_assistant=OFF -DFEATURE_pixeltool=OFF \
  -DFEATURE_qtdiag=OFF -DFEATURE_qtplugininfo=OFF -DFEATURE_qev=OFF
cmake --build "$work/tools-build" --parallel "$(nproc)" --target install
test "$("$prefix/bin/qmake" -query QT_VERSION)" = "$1"
"$prefix/bin/lrelease" -version
if readelf -d "$prefix/lib/libQt6Core.so.6" | grep 'NEEDED.*libicu'; then
  echo 'В сборке осталась зависимость от ICU' >&2
  exit 1
fi
mkdir -p "$prefix/licenses/qtbase" "$prefix/licenses/qttools"
cp -r "$work/qtbase/LICENSES/." "$prefix/licenses/qtbase/"
cp -r "$work/qttools/LICENSES/." "$prefix/licenses/qttools/"
printf 'https://github.com/qt/qtbase/tree/%s\nhttps://github.com/qt/qttools/tree/%s\n' "$base" "$tools" > "$prefix/licenses/sources.txt"
tar -C "$work" -cf "$RUNNER_TEMP/qt.tar" qt
