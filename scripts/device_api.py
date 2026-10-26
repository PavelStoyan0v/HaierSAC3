"""Standalone standard-library client. Password is prompted, never a CLI argument."""
import argparse
import getpass
import json
from pathlib import Path
import sys
import urllib.error
import urllib.request

class Client:
    def __init__(self,host):
        self.base=host.rstrip('/') if host.startswith('http://') else 'http://'+host.rstrip('/')
        self.token=None
    def request(self,path,body=None,raw=False):
        headers={}
        if self.token: headers['Authorization']='Bearer '+self.token
        if body is not None:
            headers['Content-Type']='application/octet-stream' if raw else 'application/json'
            if not raw: body=json.dumps(body,separators=(',',':')).encode()
        request=urllib.request.Request(self.base+path,data=body,headers=headers)
        try:
            with urllib.request.urlopen(request,timeout=180 if raw else 15) as response:
                return json.load(response)
        except urllib.error.HTTPError as e:
            raise RuntimeError(f'HTTP {e.code}: {e.read().decode(errors="replace")}') from e
    def login(self,password):
        self.token=self.request('/api/login',{'password':password})['token']

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host',required=True,help='Device LAN IP or hostname, optionally with http://')
    parser.add_argument('--password-file',type=Path,help='Private UTF-8 file; otherwise prompt securely')
    commands=parser.add_subparsers(dest='command',required=True)
    commands.add_parser('status'); trace=commands.add_parser('trace'); trace.add_argument('--out',type=Path)
    mode=commands.add_parser('mode'); mode.add_argument('value',choices=['off','heat','cool'])
    preset=commands.add_parser('preset'); preset.add_argument('value',choices=['eco','quiet','turbo'])
    for name in ['heat_setpoint','cool_setpoint']:
        p=commands.add_parser(name); p.add_argument('value',type=float)
    writes=commands.add_parser('writes'); writes.add_argument('value',choices=['enable','disable'])
    wifi=commands.add_parser('wifi'); wifi.add_argument('ssid')
    firmware=commands.add_parser('firmware'); firmware.add_argument('file',type=Path)
    args=parser.parse_args(); client=Client(args.host)
    info=client.request('/api/info')
    password=(args.password_file.read_text(encoding='utf-8').rstrip('\r\n') if args.password_file else
              getpass.getpass('Device password: ') if info.get('password_required',True) else '')
    client.login(password)
    try:
        if args.command in ['status','trace']: result=client.request('/api/'+args.command)
        elif args.command=='writes': result=client.request('/api/settings/writes',{'enabled':args.value=='enable'})
        elif args.command=='wifi': result=client.request('/api/settings/wifi',{'ssid':args.ssid,'wifi_password':getpass.getpass('Wi-Fi password: ')})
        elif args.command=='firmware': result=client.request('/api/firmware',args.file.read_bytes(),True)
        else: result=client.request('/api/command',{'control':args.command,'value':args.value})
        text=json.dumps(result,indent=2)+'\n'
        if args.command=='trace' and args.out: args.out.write_text(text,encoding='utf-8')
        else: print(text,end='')
    finally:
        # OTA reboots shortly after acceptance. Logout never retries a command.
        try: client.request('/api/logout',{})
        except (RuntimeError,OSError): pass

if __name__=='__main__':
    try: main()
    except (RuntimeError,OSError,ValueError) as e: print(str(e),file=sys.stderr); sys.exit(1)
