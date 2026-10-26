import importlib.util
import json
from pathlib import Path
import unittest
from unittest.mock import patch
from urllib.error import HTTPError
import io

spec=importlib.util.spec_from_file_location('device_api',Path(__file__).resolve().parents[1]/'scripts/device_api.py')
api=importlib.util.module_from_spec(spec); spec.loader.exec_module(api)

class ClientTests(unittest.TestCase):
    def test_login_and_bearer(self):
        with patch.object(api.urllib.request,'urlopen',side_effect=[io.BytesIO(b'{"token":"test"}'),io.BytesIO(b'{"observed":{}}')]) as opened:
            client=api.Client('192.168.1.50'); client.login('private-password'); client.request('/api/status')
            login=opened.call_args_list[0].args[0]; status=opened.call_args_list[1].args[0]
            self.assertEqual(json.loads(login.data),{'password':'private-password'})
            self.assertEqual(status.get_header('Authorization'),'Bearer test')
            self.assertEqual(status.get_method(),'GET'); self.assertNotIn('private-password',status.full_url)
    def test_no_command_retry(self):
        with patch.object(api.urllib.request,'urlopen',side_effect=HTTPError('http://device',409,'busy',{},io.BytesIO(b'{"error":"busy"}'))) as opened:
            client=api.Client('device'); client.token='test'
            with self.assertRaises(RuntimeError): client.request('/api/command',{'control':'mode','value':'heat'})
            self.assertEqual(opened.call_count,1)
    def test_upload_is_raw(self):
        with patch.object(api.urllib.request,'urlopen',return_value=io.BytesIO(b'{"accepted":true}')) as opened:
            api.Client('device').request('/api/firmware',b'\xe9\x00binary',True)
            request=opened.call_args.args[0]
            self.assertEqual(request.data,b'\xe9\x00binary'); self.assertEqual(request.get_header('Content-type'),'application/octet-stream')

if __name__=='__main__': unittest.main()
