"""Validate and package only generic C3 firmware. Never export device credentials."""
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import zipfile

BUDGET=1677721
SLOT_SIZE=0x1f0000

def read_version(root):
    text=(root/'CMakeLists.txt').read_text(encoding='utf-8')
    m=re.search(r'set\(\s*PROJECT_VER\s+"([^"]+)"\s*\)',text)
    if not m: raise ValueError('Could not read PROJECT_VER from CMakeLists.txt')
    return m.group(1)

def validate_image(data):
    if not 288<=len(data)<=BUDGET:
        raise ValueError('Application exceeds the 1.6 MiB release budget, or is truncated')
    if data[0]!=0xe9 or struct.unpack_from('<H',data,12)[0]!=5 or data[23]!=1:
        raise ValueError('Expected an ESP32-C3 image with an appended SHA256')
    if struct.unpack_from('<I',data,32)[0]!=0xabcd5432 or data[80:90]!=b'HaierSAC3\0':
        raise ValueError('Wrong application identity')
    if hashlib.sha256(data[:-32]).digest()!=data[-32:]:
        raise ValueError('Application SHA256 mismatch')

def export(root):
    version=read_version(root)
    build=root/'build'; image=build/'HaierSAC3.bin'; data=image.read_bytes(); validate_image(data)
    embedded_ver=data[48:80].split(b'\0',1)[0].decode('ascii',errors='replace')
    if embedded_ver!=version:
        raise ValueError(f'Image version {embedded_ver!r} does not match CMakeLists.txt PROJECT_VER {version!r}')
    app_name=f'HaierSAC3-{version}.bin'
    usb_name=f'HaierSAC3-usb-{version}.bin'
    manifest_name=f'manifest-{version}.json'
    sums_name=f'SHA256SUMS-{version}.txt'
    target=root/'dist'/f'haier-c3-supermini-{version}'
    if target.exists(): shutil.rmtree(target)
    target.mkdir(parents=True,exist_ok=True)
    flash=json.loads((build/'flasher_args.json').read_text())
    files={}
    for offset,name in flash['flash_files'].items():
        source=build/name
        dest_name=app_name if source.name=='HaierSAC3.bin' else source.name
        shutil.copyfile(source,target/dest_name); files[offset]=dest_name
    shutil.copyfile(root/'toolchain.lock.json',target/'toolchain.lock.json')
    shutil.copyfile(root/'dependencies.lock',target/'dependencies.lock')
    for source,name in [('NOTICE.md','NOTICE.md'),
                        ('components/microlink/LICENSE','LICENSE-microlink.txt'),
                        ('components/microlink/LICENSE.esphome','LICENSE-esphome-tailscale.txt'),
                        ('components/microlink/components/wireguard_lwip/LICENSE','LICENSE-wireguard-lwip.txt'),
                        ('components/microlink/HAIER_INTEGRATION.md','MICROLINK-INTEGRATION.md')]:
        shutil.copyfile(root/source,target/name)
    for name in ['README.md','CHANGELOG.md','docs/USER_MANUAL.md','docs/QUICKSTART.md','docs/HARDWARE.md','docs/VALIDATION.md','docs/API.md','docs/openapi.json','docs/TAILSCALE.md','docs/manual/aqualink-setup-qr.png','scripts/device_api.py']:
        shutil.copyfile(root/name,target/Path(name).name)
    if (build/'size-report.txt').exists(): shutil.copyfile(build/'size-report.txt',target/'size-report.txt')
    command=[sys.executable,'-m','esptool','--chip','esp32c3','merge_bin','-o',str(target/usb_name)]
    for offset,name in files.items(): command += [offset,str(target/name)]
    subprocess.run(command,check=True)
    settings=flash['flash_settings']
    args=['--chip','esp32c3','--port','COM13','write_flash','--flash_size','4MB','--flash_mode',settings['flash_mode'],'--flash_freq',settings['flash_freq']]
    for offset,name in files.items(): args += [offset,name]
    (target/'flash_args.txt').write_text(' '.join(args)+'\n')
    manifest={'project':'HaierSAC3','product':'Haier AquaLink','version':version,'chip':'esp32c3','board':'ESP32-C3 SuperMini',
        'hostname':'aqualink','setup_ssid':'aqualink','setup_auth':'WPA2',
        'uart_rx_gpio':4,'uart_tx_gpio':5,'relay_gpio':3,
        'tailscale':'experimental-native-microlink','microlink_source_revision':'0a34e85f1a0483e8bf4cb9951dbf1ac531f9fcf0',
        'app_file':app_name,'usb_file':usb_name,
        'flash_bytes':0x400000,'app_bytes':len(data),
        'release_budget_bytes':BUDGET,'slot_bytes':SLOT_SIZE,'slot_headroom_bytes':SLOT_SIZE-len(data),'flash_files':files,
        'source_commit':subprocess.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip() if (root/'.git'/'HEAD').exists() and subprocess.run(['git','rev-parse','--verify','HEAD'],cwd=root,capture_output=True).returncode==0 else 'uncommitted'}
    (target/manifest_name).write_text(json.dumps(manifest,indent=2)+'\n')
    entries=sorted(p for p in target.iterdir() if p.is_file() and p.name!=sums_name)
    (target/sums_name).write_text(''.join(hashlib.sha256(p.read_bytes()).hexdigest()+'  '+p.name+'\n' for p in entries))
    archive=root/'dist'/f'haier-c3-supermini-{version}.zip'
    with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED) as z:
        for p in sorted(target.iterdir()): z.write(p,p.name)
    print(json.dumps(manifest,indent=2)); print(archive)

if __name__=='__main__': export(Path(__file__).resolve().parents[1])
