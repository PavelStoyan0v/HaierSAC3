import gzip
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
def module(name):
    spec=importlib.util.spec_from_file_location(name,ROOT/'scripts'/(name+'.py'))
    result=importlib.util.module_from_spec(spec); spec.loader.exec_module(result); return result
release=module('export_firmware'); web=module('embed_web')

def image(chip=5,project=b'HaierSAC3\0',size=512):
    data=bytearray(size-32); data[0]=0xe9; data[23]=1
    struct.pack_into('<H',data,12,chip); struct.pack_into('<I',data,32,0xabcd5432)
    data[80:80+len(project)]=project
    return bytes(data)+hashlib.sha256(data).digest()

class ReleaseTests(unittest.TestCase):
    def test_valid_image(self): release.validate_image(image())
    def test_wrong_chip(self):
        with self.assertRaises(ValueError): release.validate_image(image(chip=13))
    def test_wrong_project(self):
        with self.assertRaises(ValueError): release.validate_image(image(project=b'HaierSAMatter\0'))
    def test_corruption(self):
        data=bytearray(image()); data[300]^=1
        with self.assertRaises(ValueError): release.validate_image(data)
    def test_oversize(self):
        with self.assertRaises(ValueError): release.validate_image(image(size=release.BUDGET+1))
    def test_missing_digest(self):
        with self.assertRaises(ValueError): release.validate_image(image()[:-32])
    def test_partition_boundaries(self):
        rows=[line.split(',') for line in (ROOT/'partitions.csv').read_text().splitlines() if line and not line.startswith('#')]
        end=0x9000; slots=[]
        for name,kind,subtype,start,size,*rest in rows:
            start,size=int(start,0),int(size,0)
            self.assertGreaterEqual(start,end); end=start+size
            if kind=='app':
                self.assertEqual(start%0x10000,0); self.assertEqual(size,release.SLOT_SIZE); slots.append((start,size))
        self.assertEqual(slots,[(0x20000,0x1f0000),(0x210000,0x1f0000)])
        self.assertEqual(end,0x400000); self.assertLess(release.BUDGET,release.SLOT_SIZE)
    def test_gzip_deterministic_and_complete(self):
        with tempfile.TemporaryDirectory() as directory:
            target=Path(directory)/'web.hpp'; web.embed(ROOT/'web/index.html',target)
            first=target.read_bytes(); web.embed(ROOT/'web/index.html',target); self.assertEqual(first,target.read_bytes())
            numbers=target.read_text().split('{',1)[1].split('}',1)[0]
            data=bytes(map(int,numbers.strip().split(',')))
            self.assertEqual(gzip.decompress(data),(ROOT/'web/index.html').read_bytes())
            self.assertLess(len(data),16000)
    def test_openapi_refs(self):
        spec=json.loads((ROOT/'docs/openapi.json').read_text())
        def visit(value):
            if isinstance(value,dict):
                if '$ref' in value:
                    target=spec
                    for part in value['$ref'].removeprefix('#/').split('/'): target=target[part]
                for child in value.values(): visit(child)
            elif isinstance(value,list):
                for child in value: visit(child)
        visit(spec); self.assertIn('/api/firmware',spec['paths'])

if __name__=='__main__': unittest.main()
