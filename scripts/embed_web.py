"""Embed deterministic gzip assets; no network or filesystem needed on the ESP."""
import gzip
from pathlib import Path
import sys

def embed(source, target):
    data = gzip.compress(Path(source).read_bytes(), compresslevel=9, mtime=0)
    Path(target).write_text('#pragma once\nstatic const unsigned char web_asset[] = {\n' +
        ','.join(str(b) for b in data) + '\n};\n', encoding='utf-8')

if __name__ == '__main__':
    embed(*sys.argv[1:])
