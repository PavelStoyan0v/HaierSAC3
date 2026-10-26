"""Refuse SDK drift, including local edits to tracked SDK files."""
import json
import os
from pathlib import Path
import subprocess

def check():
    root=Path(__file__).resolve().parents[1]
    sdk=Path(os.environ['IDF_PATH'])
    expected=json.loads((root/'toolchain.lock.json').read_text())['esp_idf']['revision']
    actual=subprocess.check_output(['git','-C',str(sdk),'rev-parse','HEAD'],text=True).strip()
    if actual!=expected:
        raise SystemExit(f'ESP-IDF mismatch: expected {expected}, got {actual}')
    if subprocess.check_output(['git','-C',str(sdk),'diff','--name-only'],text=True).strip():
        raise SystemExit('ESP-IDF has local tracked changes; use the pinned SDK')

if __name__=='__main__':
    check()
