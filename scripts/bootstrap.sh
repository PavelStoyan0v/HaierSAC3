#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
sdk="$PWD/.sdk/esp-idf"
revision=$(python3 -c 'import json; print(json.load(open("toolchain.lock.json"))["esp_idf"]["revision"])')
if [[ ! -d "$sdk/.git" ]]; then
    git clone --depth 1 --branch v5.4.1 https://github.com/espressif/esp-idf.git "$sdk"
fi
export IDF_PATH="$sdk" IDF_TOOLS_PATH="$PWD/.tools/idf"
python3 scripts/check_sdk.py
git -C "$sdk" submodule update --init --recursive --depth 1 --jobs 8
bash "$sdk/install.sh" esp32c3
printf 'Next: export IDF_TOOLS_PATH="%s/.tools/idf"; source .sdk/esp-idf/export.sh; bash scripts/build.sh\n' "$PWD"
