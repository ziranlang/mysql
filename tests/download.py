"""Get the servers that the tests of this module start.

    python3 -B tests/download.py [folder with the downloaded files]

MariaDB 11.8.10 goes to build/mariadb and MySQL 8.4.4 to build/mysql. Both are official
builds for Linux on x86-64 with a fixed SHA-256 digest. They are tools for tests only: the
client and programs that use it contain nothing of them.
"""
from hashlib import file_digest
from io import BytesIO
import os
from pathlib import Path
import platform
import shutil
import sys
import tarfile
from tempfile import TemporaryDirectory
from urllib.request import urlopen

BUILD = Path(__file__).resolve().parents[1] / 'build'
MARIADB = 'mariadb-11.8.10-linux-systemd-x86_64'
MYSQL = 'mysql-8.4.4-linux-glibc2.17-x86_64-minimal'
FILES = {
    MARIADB + '.tar.gz': (
        f'https://archive.mariadb.org/mariadb-11.8.10/bintar-linux-systemd-x86_64/{MARIADB}.tar.gz',
        '15ca40274597af84fa8f89f8248b37740c5a712c003df80b4c7b32a4486e2027'),
    MYSQL + '.tar.xz': (f'https://cdn.mysql.com/archives/mysql-8.4/{MYSQL}.tar.xz',
                        'd51628b4affd0dee2a2d4481896fbb4ea05b65532241fe222672ffb8af38eb7c'),
    # Libraries that the MySQL server needs. Newer systems have them under other names.
    'libaio1.deb': ('https://snapshot.debian.org/file/01b61d6d98e59aac00f79a41f772286dd3a7c7e3',
                    'd1476e4beab3d85f8a7d31de94c27472711ed3ef399ce70708e24b259426125b'),
    'libnuma1.deb': ('https://snapshot.debian.org/file/bc10a217f361f79895ffc080aae70d8ba2056a17',
                     '639e1ab6bd66ead40db8a22c332d7199679fa22db261cac34444eb8eb4c17dda'),
}
LIMIT = 512 * 1024 * 1024
# What the servers need, without tools, tests and debug files. MySQL keeps its client
# library and headers as well: tests/reference.py compares with it.
WANTED = {
    MARIADB: ('COPYING', 'bin/mariadbd', 'bin/my_print_defaults', 'bin/resolveip', 'scripts/mariadb-install-db',
              'share/english/', 'share/mariadb_', 'share/maria_add_gis_sp', 'share/fill_help_tables.sql',
              'lib/plugin/auth_ed25519.so', 'lib/plugin/auth_test_plugin.so', 'lib/plugin/caching_sha2_password.so',
              'lib/plugin/dialog_examples.so', 'lib/plugin/parsec.so', 'lib/plugin/qa_auth_interface.so'),
    MYSQL: ('LICENSE', 'bin/mysqld', 'include/', 'lib/libmysqlclient.so', 'lib/private/', 'share/charsets/',
            'share/english/', 'share/messages', 'lib/plugin/auth_socket.so',
            'lib/plugin/component_query_attributes.so', 'lib/plugin/semisync_source.so'),
}


def fetch(name, given, work):
    address, digest = FILES[name]
    package = (given or work) / name
    if not given:
        with urlopen(address, timeout=60) as response, package.open('wb') as out:
            for chunk in iter(lambda: response.read(1024 * 1024), b''):
                if out.tell() + len(chunk) > LIMIT:
                    raise SystemExit(f'{name} is too large')
                out.write(chunk)
    with package.open('rb') as file:
        if file_digest(file, 'sha256').hexdigest() != digest:
            raise SystemExit(f'Unexpected digest of {name}')
    return package


def unpack(name, package, work):
    """Unpack the wanted files of a server and return their folder."""
    with tarfile.open(package) as files:
        files.extractall(work, [file for file in files if file.name.partition('/')[2].startswith(WANTED[name])],
                         filter='data')
    return work / name


def contents(package):
    """The files of a Debian package, which is an ar archive."""
    data, at = package.read_bytes(), 8
    while data[:8] == b'!<arch>\n' and at < len(data):
        name, size = data[at:at + 16].decode().strip().rstrip('/'), int(data[at + 48:at + 58])
        if name.startswith('data.tar'):
            return tarfile.open(fileobj=BytesIO(data[at + 60:at + 60 + size]))
        at += 60 + size + size % 2
    raise SystemExit(f'{package} is not a Debian package')


def publish(source, dest):
    """Replace DEST with the finished folder SOURCE."""
    dest.parent.mkdir(parents=True, exist_ok=True)
    partial = dest.with_name(f'{dest.name}.{os.getpid()}')
    old = dest.with_name(f'{dest.name}.{os.getpid()}.old')
    try:
        shutil.copytree(source, partial, symlinks=True)
        if dest.exists():
            dest.rename(old)
        partial.rename(dest)
    finally:
        shutil.rmtree(partial, ignore_errors=True)
        shutil.rmtree(old, ignore_errors=True)
    print(dest)


def main():
    if sys.platform != 'linux' or platform.machine() != 'x86_64':
        raise SystemExit('These servers are for Linux on x86-64')
    given = Path(sys.argv[1]) if len(sys.argv) > 1 else None
    with TemporaryDirectory(prefix='mysql-servers-') as tmp:
        work = Path(tmp)
        publish(unpack(MARIADB, fetch(MARIADB + '.tar.gz', given, work), work), BUILD / 'mariadb')
        server = unpack(MYSQL, fetch(MYSQL + '.tar.xz', given, work), work)
        for name in ('libaio1', 'libnuma1'):
            with contents(fetch(name + '.deb', given, work)) as files:
                files.extractall(work / name, filter='data')
            for path in (work / name).rglob('lib*.so.*'):
                shutil.copy2(path, server / 'lib/private' / path.name, follow_symlinks=False)
        publish(server, BUILD / 'mysql')


if __name__ == '__main__':
    main()
