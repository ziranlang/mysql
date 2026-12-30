"""Compare what this client and MySQL's own client library print, against one private server.

    python3 -B tests/reference.py

The library comes with the test server and is used here only: neither the client nor a
program that uses it contains a part of it. EXPECTED names the deliberate differences.
"""
from concurrent.futures import ThreadPoolExecutor
import difflib
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory
from threading import Lock

from run import native, output
from server import SERVER, server

MODULE = Path(__file__).resolve().parents[1]
LIBRARY = [f'-I{SERVER / "include"}', f'-L{SERVER / "lib"}', f'-Wl,-rpath,{SERVER / "lib"}', '-lmysqlclient']
SAME = ['client', 'options', 'trace', 'statements', 'queries', 'plugins', 'files', 'config']
# One program at a time on the server, as in run.py.
TURN = Lock()
EXPECTED = MODULE / 'tests/reference.txt'
REFUSED = 'connect: 1045 28000 "Access denied for user \'locked\'@\'localhost\' (using password: YES)"'


def reference(source, target, *options):
    subprocess.run(['cc', '-std=gnu99', '-w', '-DREFERENCE', source, *options, *LIBRARY, '-o', target], check=True,
                   timeout=120)


def compare(work, name, settings):
    source = MODULE / 'tests' / (name + '.c')
    native(source, work / name)
    reference(source, work / (name + '.library'))
    env = dict(os.environ, **settings)
    with TURN:
        texts = [output(name, [work / program], env) for program in (name + '.library', name)]
    # For an invalid date the library leaves what its memory held before.
    texts[0] = [re.sub(r'^( +\d+) .* type -2 cut$', r'\1 leftover bytes', line) for line in texts[0]]
    # Depending on the moment, it writes to a socket that the server closed, and does not read why.
    texts[0] = [REFUSED if line.startswith('connect: 2013 ') and 'error: 32' in line else line for line in texts[0]]
    return [line for line in list(difflib.unified_diff(*texts, lineterm='', n=0))[2:] if line[0] in '+-']


def charsets(work):
    """The two clients have the same names, so each one gets its own unit."""
    source, unit, target = MODULE / 'tests/charset.c', work / 'charset.o', work / 'charset'
    subprocess.run(['cc', '-std=gnu99', '-w', '-DREFERENCE', f'-I{SERVER / "include"}', '-c', source, '-o', unit],
                   check=True)
    native(source, target, [unit, *LIBRARY[1:]])
    print(*output('charset', [target], os.environ), sep='\n')


def main():
    differences = {}
    for line in EXPECTED.read_text().splitlines():
        if line.startswith('== '):
            lines = differences[line[3:]] = []
        elif line and not line.startswith('#'):
            lines.append(line)
    with TemporaryDirectory(prefix='mysql-r-') as tmp, server() as settings, ThreadPoolExecutor(3) as pool:
        work = Path(tmp).resolve()
        names = [*SAME, *differences]
        for name, found in zip(names, pool.map(lambda name: compare(work, name, settings), names)):
            if found != differences.get(name, []):
                raise SystemExit(f'{name}.c prints other differences than expected:\n== {name}\n' + '\n'.join(found))
            print(f'PASS {name}.c, {len(found)} expected differences')
        charsets(work)


if __name__ == '__main__':
    main()
