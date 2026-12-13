#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Нулевой отчёт до CTest сохраняет в знаменателе не запущенные модули.
set -euo pipefail
sudo apt-get install -y libcapture-tiny-perl libdatetime-perl libjson-perl libperlio-gzip-perl
revision=5186f7394417292537d17b9a9a30f8c06bedc16c # v2.3.1
work=$(mktemp -d "${RUNNER_TEMP:?}/lcov.XXXXXX")
git init --quiet "$work/src"
git -C "$work/src" fetch -q --depth=1 https://github.com/linux-test-project/lcov.git "$revision"
test "$(git -C "$work/src" rev-parse FETCH_HEAD)" = "$revision"
git -C "$work/src" checkout --quiet --detach "$revision"
make -C "$work/src" install SHELL=/bin/bash PREFIX="$work/install"
export PATH="$work/install/bin:$PATH"
mkdir -p reports
build=build/linux-coverage
cmake --preset linux-coverage -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build --preset linux-coverage --parallel
# Не подавляем ошибки gcov. Несовпадение эвристических границ лямбд в GCC
# не меняет счётчики строк; доступность модулей проверяется по базе компиляции.
options=(--branch-coverage --ignore-errors inconsistent,mismatch --include "$PWD/src/*")
lcov --capture --initial --directory "$build" "${options[@]}" -o "$work/base.info"
ctest --preset linux-coverage --no-tests=error --timeout 120
lcov --capture --directory "$build" "${options[@]}" -o "$work/run.info"
lcov -a "$work/base.info" -a "$work/run.info" "${options[@]}" -o reports/coverage.info
lcov --list reports/coverage.info --branch-coverage
python3 -I ci/gates.py coverage reports/coverage.info "$build/compile_commands.json"
