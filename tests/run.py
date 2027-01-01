"""Run each program natively and from a saved ZX image, against private servers.

    python3 -B tests/run.py [program...]

The native programs check their addresses and undefined behaviour. Both ways must print the
same text. tests/download.py gets the servers.
"""
from concurrent.futures import ThreadPoolExecutor
from contextlib import nullcontext
import difflib
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

import mariadb
import server as mysql

MODULE = Path(__file__).resolve().parents[1]
SDK = MODULE.parents[1]
LIBRARIES = ['-lssl', '-lcrypto', '-lz', '-lzstd', '-lm']
CHECKS = ['-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined']
PROGRAMS = {
    'offline': ['client', 'options', 'trace', 'statements', 'results', 'step'],
    'MySQL': ['connection', 'queries', 'prepared', 'plugins', 'files', 'convert', 'transport', 'mishaps', 'choices',
              'config', 'escape', 'service', 'rows', 'texts'],
    'MariaDB': ['queries', 'prepared', 'plugins', 'files', 'convert', 'transport', 'mishaps', 'choices',
                'config', 'escape', 'mariadb', 'signin', 'service', 'rows', 'texts'],
}
SERVERS = {'offline': lambda: nullcontext({}), 'MySQL': mysql.server, 'MariaDB': mariadb.server}


def native(source, target, options=()):
    """Build a program with the client for this computer."""
    subprocess.run(['cc', '-std=gnu99', '-g', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-DZM_NATIVE',
                    *options, '-I', MODULE, source, MODULE / 'host.c', '-o', target, *LIBRARIES],
                   check=True, timeout=180)


def build(work, name):
    source = MODULE / 'tests' / (name + '.c')
    native(source, work / name, CHECKS)
    subprocess.run([SDK / 'build/ziran-compile', 'build', source, '--target', 'zx', '-o', work / (name + '.zx')],
                   cwd=SDK, env=dict(os.environ, ZIRAN_ROOT=str(SDK)), check=True, stdout=subprocess.DEVNULL,
                   timeout=180)


def output(name, command, env):
    if name == 'service':
        command = [sys.executable, '-B', MODULE / 'tests/service.py', *command]
    # Without a terminal, a program that asks for a password reads it from its input.
    done = subprocess.run(command, cwd=SDK, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=240,
                          input=b'typed secret\n', start_new_session=True)
    if done.returncode:
        raise SystemExit(f'{name}.c failed with {done.returncode}\n'
                         + (done.stdout[-2000:] + done.stderr[-4000:]).decode(errors='replace'))
    return done.stdout.decode(errors='replace').splitlines()


def compare(work, name, place, settings):
    env = dict(os.environ, ZIRAN_ROOT=str(SDK), ASAN_OPTIONS='detect_leaks=1', **settings)
    texts = [output(name, command, env) for command in
             ([work / name], [SDK / 'build/ziran-compile', 'run', work / (name + '.zx')])]
    if texts[0] != texts[1]:
        raise SystemExit('\n'.join([f'{name}.c printed different text natively and on ZX',
                                    *difflib.unified_diff(*texts, 'native', 'zx', lineterm='', n=1)][:60]))
    return f'PASS {name}.c, {place}: the same {len(texts[0])} lines natively and on ZX'


def run(work, place, names, built):
    # One program at a time: they list tables, read the binary log and end sessions of the whole server.
    with SERVERS[place]() as settings:
        for name in names:
            built[name].result()
            print(compare(work, name, place, settings), flush=True)


def main():
    wanted = {place: [name for name in names if not sys.argv[1:] or name in sys.argv[1:]]
              for place, names in PROGRAMS.items()}
    with TemporaryDirectory(prefix='mysql-c-') as tmp, ThreadPoolExecutor(4) as builders, \
            ThreadPoolExecutor(3) as places:
        work = Path(tmp).resolve()
        built = {name: builders.submit(build, work, name) for name in dict.fromkeys(sum(wanted.values(), []))}
        for done in [places.submit(run, work, place, names, built) for place, names in wanted.items() if names]:
            done.result()


if __name__ == '__main__':
    main()
