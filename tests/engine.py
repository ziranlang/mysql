"""Run each program natively and from a saved ZX image, both against one private server.
Both must print the same text."""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from server import CLIENT, MODULE, server

SDK = MODULE.parents[1]
PROGRAMS = ['connection', 'queries', 'prepared', 'plugins', 'files', 'arguments', 'service']


def compare(name, settings):
    packages = [str(CLIENT / 'lib/pkgconfig'), *filter(None, [os.environ.get('PKG_CONFIG_PATH')])]
    env = dict(os.environ, ZIRAN_ROOT=str(SDK), PKG_CONFIG_PATH=os.pathsep.join(packages), **settings)
    with tempfile.TemporaryDirectory(prefix='mysql-c-') as tmp:
        work = Path(tmp).resolve()
        source, native, image = MODULE / 'tests' / (name + '.c'), work / 'native', work / 'program.zx'
        subprocess.run(['cc', '-std=gnu99', '-Wall', '-Wextra', '-Werror', source, '-I', CLIENT / 'include',
                        '-idirafter', MODULE, '-L', CLIENT / 'lib', f'-Wl,-rpath,{CLIENT / "lib"}',
                        '-lmysqlclient', '-o', native],
                       check=True, timeout=60)
        subprocess.run([SDK / 'build/ziran-compile', 'build', source, '--target', 'zx', '-o', image], cwd=SDK,
                       env=env, check=True, stdout=subprocess.DEVNULL, timeout=60)
        texts = []
        wrapper = [sys.executable, '-B', MODULE / 'tests/service.py'] if name == 'service' else []
        for command in ([native], [SDK / 'build/ziran-compile', 'run', image]):
            # Without a terminal, a program that asks for a password reads it from its input.
            texts.append(subprocess.run([*wrapper, *command], cwd=SDK, env=env, check=True, capture_output=True,
                                        timeout=60, input=b'typed secret\n', start_new_session=True).stdout)
        if texts[0] != texts[1]:
            raise SystemExit(f'{name}.c printed different text natively and on ZX')
        return f'PASS {name}.c prints the same {len(texts[0].splitlines())} lines natively and on ZX'


if __name__ == '__main__':
    with server() as settings, ThreadPoolExecutor(3) as pool:
        for line in pool.map(lambda name: compare(name, settings), PROGRAMS):
            print(line)
