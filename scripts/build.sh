#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
python scripts/check_sdk.py
idf.py build
idf.py size | tee build/size-report.txt
python scripts/export_firmware.py
