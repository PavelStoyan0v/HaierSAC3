"""Validate and package only generic C3 firmware. Never export device credentials."""
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import zipfile

BUDGET=1677721
SLOT_SIZE=0x1f0000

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
    build=root/'build'; image=build/'HaierSAC3.bin'; data=image.read_bytes(); validate_image(data)
    target=root/'dist'/'haier-c3-supermini-1.3.1'; target.mkdir(parents=True,exist_ok=True)
    flash=json.loads((build/'flasher_args.json').read_text())
    files={}
    for offset,name in flash['flash_files'].items():
        source=build/name
        shutil.copyfile(source,target/source.name); files[offset]=source.name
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
    command=[sys.executable,'-m','esptool','--chip','esp32c3','merge_bin','-o',str(target/'HaierSAC3-usb.bin')]
    for offset,name in files.items(): command += [offset,str(target/name)]
    subprocess.run(command,check=True)
    settings=flash['flash_settings']
    args=['--chip','esp32c3','--port','COM13','write_flash','--flash_size','4MB','--flash_mode',settings['flash_mode'],'--flash_freq',settings['flash_freq']]
    for offset,name in files.items(): args += [offset,name]
    (target/'flash_args.txt').write_text(' '.join(args)+'\n')
    manifest={'project':'HaierSAC3','product':'Haier AquaLink','version':'1.3.1','chip':'esp32c3','board':'ESP32-C3 SuperMini',
        'hostname':'aqualink','setup_ssid':'aqualink','setup_auth':'WPA2',
        'uart_rx_gpio':4,'uart_tx_gpio':5,'relay_gpio':3,
        'tailscale':'experimental-native-microlink','microlink_source_revision':'0a34e85f1a0483e8bf4cb9951dbf1ac531f9fcf0',
        'flash_bytes':0x400000,'app_bytes':len(data),
        'release_budget_bytes':BUDGET,'slot_bytes':SLOT_SIZE,'slot_headroom_bytes':SLOT_SIZE-len(data),'flash_files':files,
        'source_commit':subprocess.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip() if (root/'.git'/'HEAD').exists() and subprocess.run(['git','rev-parse','--verify','HEAD'],cwd=root,capture_output=True).returncode==0 else 'uncommitted'}
    (target/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    entries=sorted(p for p in target.iterdir() if p.is_file() and p.name!='SHA256SUMS')
    (target/'SHA256SUMS').write_text(''.join(hashlib.sha256(p.read_bytes()).hexdigest()+'  '+p.name+'\n' for p in entries))
    archive=root/'dist'/'haier-c3-supermini-1.3.1.zip'
    with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED) as z:
        for p in sorted(target.iterdir()): z.write(p,p.name)
    print(json.dumps(manifest,indent=2)); print(archive)

if __name__=='__main__': export(Path(__file__).resolve().parents[1])
