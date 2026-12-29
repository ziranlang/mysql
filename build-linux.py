"""Place Ziran's Linux MySQL client dependency under this module's build directory.

The library is Oracle's build of MySQL 8.4.4. With --server the script also adds the
server that the tests start. PACKAGES can hold downloaded files.
"""
import argparse
from hashlib import sha256
from io import BytesIO
import os
from pathlib import Path
import platform
import shlex
import shutil
import sys
import tarfile
from tempfile import TemporaryDirectory
from urllib.request import urlopen

ROOT = Path(__file__).resolve().parent
PREFIX = ROOT / 'build/linux'
SERVER = ROOT / 'build/server'
VERSION = '8.4.4'
NAME = f'mysql-{VERSION}-linux-glibc2.17-x86_64-minimal'
ARCHIVE = (f'https://cdn.mysql.com/archives/mysql-8.4/{NAME}.tar.xz',
           'd51628b4affd0dee2a2d4481896fbb4ea05b65532241fe222672ffb8af38eb7c')
# Libraries that the server needs. Newer systems have them under other names.
LIBRARIES = {
    'libaio1': ('01b61d6d98e59aac00f79a41f772286dd3a7c7e3',
                'd1476e4beab3d85f8a7d31de94c27472711ed3ef399ce70708e24b259426125b'),
    'libnuma1': ('bc10a217f361f79895ffc080aae70d8ba2056a17',
                 '639e1ab6bd66ead40db8a22c332d7199679fa22db261cac34444eb8eb4c17dda'),
}
PLUGINS = ('auth_socket.so', 'component_query_attributes.so', 'authentication_oci_client.so',
           'authentication_ldap_sasl_client.so', 'authentication_webauthn_client.so')
PKG_CONFIG = f'''prefix=${{pcfiledir}}/../..
Name: mysqlclient
Description: MySQL client library for Ziran on Linux
Version: {VERSION}
Cflags: -I${{prefix}}/include
Libs: -L${{prefix}}/lib -Wl,-rpath,${{prefix}}/lib -lmysqlclient
'''


def fetch(address, digest, name, given, work):
    package = (given or work) / name
    if not given:
        with urlopen(address, timeout=60) as response, package.open('wb') as out:
            for chunk in iter(lambda: response.read(1024 * 1024), b''):
                if out.tell() + len(chunk) > 128 * 1024 * 1024:
                    raise SystemExit(f'{name} is too large')
                out.write(chunk)
    if sha256(package.read_bytes()).hexdigest() != digest:
        raise SystemExit(f'Unexpected digest of {name}')
    return package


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


def wanted(member, server):
    """Keep the client, and what the server needs without tools, tests and debug files."""
    name = member.name.partition('/')[2]
    if name in ('LICENSE', 'lib/libmysqlclient.so.24', 'lib/libmysqlclient.so.24.0.4', 'lib/libmysqlclient.so'):
        return True
    if name.startswith(('include/', 'lib/private/libssl', 'lib/private/libcrypto')):
        return True
    return server and (name == 'bin/mysqld' or name.startswith(('lib/private/', 'share/charsets/', 'share/english/')) or
                       name in {'lib/plugin/' + plugin for plugin in PLUGINS} or name.startswith('share/messages'))


def build(server=False, given=None):
    if sys.platform != 'linux' or platform.machine() != 'x86_64':
        raise SystemExit('These packages are for Linux on x86-64')
    with TemporaryDirectory(prefix='mysql-linux-') as tmp:
        work = Path(tmp)
        with tarfile.open(fetch(*ARCHIVE, NAME + '.tar.xz', given, work)) as files:
            files.extractall(work, [member for member in files if wanted(member, server)], filter='data')
        root = work / NAME
        out = work / 'linux'
        (out / 'lib/private').mkdir(parents=True)
        shutil.copytree(root / 'include', out / 'include')
        shutil.copy2(root / 'LICENSE', out / 'LICENSE')
        for path in [*(root / 'lib').glob('libmysqlclient.so*'), *(root / 'lib/private').glob('libssl.so*'),
                     *(root / 'lib/private').glob('libcrypto.so*')]:
            shutil.copy2(path, out / path.relative_to(root), follow_symlinks=False)
        (out / 'lib/pkgconfig').mkdir()
        (out / 'lib/pkgconfig/mysqlclient.pc').write_text(PKG_CONFIG)
        publish(out, PREFIX)
        if server:
            for name, (address, digest) in LIBRARIES.items():
                package = fetch('https://snapshot.debian.org/file/' + address, digest, name + '.deb', given, work)
                with contents(package) as files:
                    files.extractall(work / name, filter='data')
                for path in (work / name).rglob('lib*.so.*'):
                    shutil.copy2(path, root / 'lib/private' / path.name, follow_symlinks=False)
            publish(root, SERVER)
    print('PKG_CONFIG_PATH=' + shlex.quote(str(PREFIX / 'lib/pkgconfig')))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--server', action='store_true', help='also get the server that the tests start')
    parser.add_argument('packages', nargs='?', type=Path, help='folder with the downloaded packages')
    args = parser.parse_args()
    build(args.server, args.packages)
