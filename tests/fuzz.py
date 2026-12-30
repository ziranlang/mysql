"""Fuzz what the client reads from a server, with checks for addresses and undefined behaviour.

    python3 -B tests/fuzz.py [seconds] [folder]

It records how both test servers answer the programs in fuzz.c and lets libFuzzer change those
answers. An input that fails stays in the folder. This needs Clang.
"""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import sys
from tempfile import mkdtemp

import mariadb
import server as mysql

MODULE = Path(__file__).resolve().parents[1]
LIBRARIES = ['-lz', '-lzstd', '-lm']
CHECKS = ['-std=gnu99', '-g', '-O1', '-DZM_NATIVE', '-fno-sanitize-recover=undefined']
SLOW, ZLIB, ZSTANDARD, RAW = 1, 2, 4, 8
LOGIN, LAST = 0, 7


def build(work):
    source = MODULE / 'tests/fuzz.c'
    host = ['-Dzm_host_call=real_host_call', '-c', MODULE / 'host.c', '-o', work / 'host.o']
    subprocess.run(['clang', *CHECKS, *host], check=True)
    subprocess.run(['clang', *CHECKS, '-fsanitize=address,undefined', '-DRECORD', source, work / 'host.o', '-o',
                    work / 'record', *LIBRARIES, '-lssl', '-lcrypto', '-lresolv'], check=True)
    subprocess.run(['clang', *CHECKS, '-fsanitize=fuzzer,address,undefined', source, '-o', work / 'fuzz', *LIBRARIES],
                   check=True)


def record(work, name, settings, accounts):
    """Save the answers of one server to every program as inputs."""
    wanted = [(LOGIN, 0, account) for account in accounts]
    for program in range(LAST + 1):
        wanted += [(program, flags, 'tester') for flags in (0, SLOW, RAW | ZLIB, RAW | ZSTANDARD)]
    for program, flags, account in wanted:
        target = work / 'seeds' / f'{name}-{program}-{flags}-{account}'
        subprocess.run([work / 'record', str(program), str(flags), account, target], check=True, timeout=30,
                       env=dict(os.environ, **settings))
    return len(wanted)


def fuzz(work, seconds, number):
    corpus = work / f'corpus-{number}'
    corpus.mkdir(exist_ok=True)
    done = subprocess.run([work / 'fuzz', corpus, work / 'seeds', f'-max_total_time={seconds}', f'-seed={number + 1}',
                           '-max_len=200000', '-timeout=10', '-rss_limit_mb=2048', '-len_control=0', '-verbosity=1',
                           f'-artifact_prefix={work}/failed-{number}-'],
                          capture_output=True, text=True, errors='replace')
    return done.returncode, done.stderr


def main():
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 40
    work = Path(sys.argv[2] if len(sys.argv) > 2 else mkdtemp(prefix='mysql-fuzz-')).resolve()
    (work / 'seeds').mkdir(parents=True, exist_ok=True)
    build(work)
    with mysql.server() as settings:
        count = record(work, 'mysql', settings, ['locked'])
    with mariadb.server() as settings:
        count += record(work, 'mariadb', settings, ['locked', 'signer', 'parser', 'cached', 'asked', 'plain'])
    with ThreadPoolExecutor(4) as pool:
        results = list(pool.map(lambda number: fuzz(work, seconds, number), range(4)))
    for code, text in results:
        if code:
            raise SystemExit(text[-6000:] + f'\nThe input is in {work}')
    runs = sum(int(line.split()[1]) for _, text in results for line in text.splitlines() if line.startswith('Done '))
    print(f'PASS {runs} changed answers from {count} recorded conversations')


if __name__ == '__main__':
    main()
