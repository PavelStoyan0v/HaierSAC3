"""Run the actual portable firmware core with a native C++17 compiler."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import shutil

root = Path(__file__).resolve().parents[1]
out = root / "build-host"
out.mkdir(exist_ok=True)
compiler = shlex.split(os.environ.get("CXX", "cl" if os.name == "nt" and shutil.which("cl") else "c++"))
flags = shlex.split(os.environ.get("CXXFLAGS", ""))
binary = out / ("core_test.exe" if os.name == "nt" else "core_test")
msvc = Path(compiler[0]).name.lower() in ('cl', 'cl.exe')
for name, sources in [('core_test', [root/'components/haier/core.cpp', root/'tests/core_test.cpp']),
                      ('auth_test', [root/'tests/auth_test.cpp']),
                      ('image_test', [root/'tests/image_test.cpp']),
                      ('setup_address_test', [root/'tests/setup_address_test.cpp']),
                      ('wifi_attempt_test', [root/'tests/wifi_attempt_test.cpp']),
                      ('tailnet_ingress_test', [root/'tests/tailnet_ingress_test.cpp']),
                      ('tailnet_selection_test', [root/'tests/tailnet_selection_test.cpp'])]:
    binary = out / (name + ('.exe' if os.name == 'nt' else ''))
    options = (['/nologo','/std:c++17','/EHsc','/W3','/UNDEBUG', '/Fe:' + str(binary)] if msvc else
               ['-std=c++17','-Wall','-Wextra','-Werror','-O1','-UNDEBUG','-fno-exceptions','-fno-rtti','-o',str(binary)])
    includes = [('/I' if msvc else '-I')+str(root/p) for p in ['components/haier/include','main']]
    subprocess.run(compiler + flags + options + includes + list(map(str,sources)), cwd=out, check=True)
    subprocess.run([str(binary)], check=True)
