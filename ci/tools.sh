#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# На GitHub-hosted Linux x64 извлекаем только исполняемый файл из проверенного архива.
set -euo pipefail
: "${RUNNER_TEMP:?}" "${GITHUB_PATH:?}"
bin=$(mktemp -d "$RUNNER_TEMP/bin.XXXXXX")
printf '%s\n' "$bin" >> "$GITHUB_PATH"
for tool in "$@"; do
  case "$tool" in
    actionlint)
      asset=rhysd/actionlint/releases/download/v1.7.12/actionlint_1.7.12_linux_amd64.tar.gz
      sha=8aca8db96f1b94770f1b0d72b6dddcb1ebb8123cb3712530b08cc387b349a3d8 ;;
    zizmor)
      asset=zizmorcore/zizmor/releases/download/v1.33.1/zizmor-x86_64-unknown-linux-gnu.tar.gz
      sha=3e6a301c7a820a2501915f5a9de8c0486da82bdec7965f068477538a98743d43 ;;
    gitleaks)
      asset=gitleaks/gitleaks/releases/download/v8.30.1/gitleaks_8.30.1_linux_x64.tar.gz
      sha=551f6fc83ea457d62a0d98237cbad105af8d557003051f41f3e7ca7b3f2470eb ;;
    syft)
      asset=anchore/syft/releases/download/v1.57.2/syft_1.57.2_linux_amd64.tar.gz
      sha=ad92bd3ec1b94a3df01d4d0aec199afa9c42b72e86da436ff5f837914d32706b ;;
    grype)
      asset=anchore/grype/releases/download/v0.122.1/grype_0.122.1_linux_amd64.tar.gz
      sha=f1ba7e2917ee1395618de20a98da0aa7c0fb1788927797651047c50502a37538 ;;
    *) printf 'Неизвестный инструмент: %s\n' "$tool" >&2; exit 1 ;;
  esac
  archive=$(mktemp "$RUNNER_TEMP/$tool.XXXXXX")
  curl --proto '=https' --proto-redir '=https' --retry 3 -fsSL "https://github.com/$asset" -o "$archive"
  python3 -I ci/gates.py digest "$archive" "$sha"
  member=$(tar -tzf "$archive" | grep -Ex "([^/]+/)*${tool}")
  tar -xOzf "$archive" -- "$member" > "$bin/$tool"
  test -s "$bin/$tool"
  chmod 755 "$bin/$tool"
done
