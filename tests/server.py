"""Private MySQL 8.4.4 servers in a temporary folder, for the tests of this module.

The first server listens on a socket in that folder and on one local port, writes a
binary log and has four accounts: tester without a password, locked and hashed with
one, and the account of this computer, which the server knows from its socket. The
second one starts again whenever a program shuts it down.
"""
from contextlib import contextmanager
import ctypes
import getpass
from hashlib import sha256
import os
from pathlib import Path
import shutil
import signal
import socket
import ssl
import struct
import subprocess
from tempfile import TemporaryDirectory
import threading
import time

MODULE = Path(__file__).resolve().parents[1]
SERVER = MODULE / 'build/mysql'
PLUGINS = SERVER / 'lib/plugin'
SETUP = '''CREATE DATABASE test;
CREATE TABLE test.shared (n INT);
CREATE TABLE test.listed (id INT NOT NULL DEFAULT 7, text VARCHAR(9) CHARACTER SET latin1 DEFAULT 'abc');
CREATE USER tester@localhost IDENTIFIED BY '';
CREATE USER locked@localhost IDENTIFIED BY 'correct horse';
CREATE USER locked@'127.0.0.1' IDENTIFIED BY 'correct horse';
CREATE USER hashed@'127.0.0.1' IDENTIFIED WITH sha256_password BY 'correct horse';
CREATE USER certified@'127.0.0.1' IDENTIFIED BY 'correct horse' REQUIRE X509;
CREATE USER '{account}'@localhost IDENTIFIED WITH auth_socket;
CREATE DEFINER = tester@localhost PROCEDURE test.pair(IN a INT, INOUT b INT) SELECT a UNION SELECT a * b;
GRANT ALL ON *.* TO tester@localhost WITH GRANT OPTION;
GRANT ALL ON test.* TO locked@localhost, locked@'127.0.0.1', hashed@'127.0.0.1', certified@'127.0.0.1',
  '{account}'@localhost;
INSTALL COMPONENT 'file://component_query_attributes';
RESET BINARY LOGS AND GTIDS;
'''
OPTIONS = '''[ziran]
port = 4321
user = "from the file"
quick
[other]
port = 1
'''
CONNECTION_OPTIONS = '''# Settings for every program
[client]
port=1
socket = "{socket}"
user=nobody

[ziran]
user = 'tester'   # who it is
database=nowhere
init-command="SET @first = 'a\\tb # c'"
default-character-set = latin1
connect_timeout=7
max_allowed_packet=2097152
loose-nothing=5
!include {folder}/more.cnf
[another]
user=wrong
[ziran]
compress
local-infile=0
'''
MORE_OPTIONS = '''# Included
[ziran]
init_command = SET @second = "two words"
database = test
[other]
user=locked
password="it's \\\\ \\"
'''


CERTIFICATES = '''[ca]
default_ca = own
[own]
database = {folder}/revoked.txt
default_md = sha256
default_crl_days = 30
'''


def certificates(folder, keys):
    """Make lists of revoked certificates, and a key with a passphrase, from the keys of the server."""
    def openssl(*command):
        done = subprocess.run(['openssl', *command], capture_output=True, text=True, timeout=60)
        if done.returncode:
            raise RuntimeError(done.stderr[-2000:])
        return done.stdout.strip()

    settings, index = folder / 'ca.cnf', folder / 'revoked.txt'
    settings.write_text(CERTIFICATES.format(folder=folder))
    openssl('pkey', '-aes256', '-passout', 'pass:open sesame', '-in', keys / 'client-key.pem', '-out',
            folder / 'secret-key.pem')
    serial = openssl('x509', '-serial', '-noout', '-in', keys / 'server-cert.pem').partition('=')[2]
    revoke = ['ca', '-gencrl', '-config', settings, '-cert', keys / 'ca.pem', '-keyfile', keys / 'ca-key.pem', '-out']
    index.write_text('')
    openssl(*revoke, folder / 'none.pem')
    index.write_text(f'R\t350101000000Z\t260101000000Z\t{serial}\tunknown\t/CN=server\n')
    openssl(*revoke, folder / 'revoked.pem')


def local_files(folder):
    """Write a folder whose files a program may send, with a link that leaves it."""
    (folder / 'rows.txt').write_text('1\tone\n2\ttwo\n3\tthree\n')
    (folder / 'local').mkdir()
    (folder / 'local/rows.txt').write_text('4\tfour\n')
    (folder / 'local/link.txt').symlink_to(folder / 'rows.txt')


def option_files(folder, connection):
    """Write the files that config.c reads."""
    (folder / 'client.cnf').write_text(CONNECTION_OPTIONS.format(socket=connection, folder=folder))
    (folder / 'more.cnf').write_text(MORE_OPTIONS)
    (folder / 'broken.cnf').write_text('[client\nuser\n=\n[]\n' + '[ziran]\n' + 'x' * 5000 + '=1\nport=')


def free_port():
    with socket.socket() as probe:
        probe.bind(('127.0.0.1', 0))
        return probe.getsockname()[1]


@contextmanager
def silent():
    """A port that takes connections and never says a word."""
    with socket.create_server(('127.0.0.1', 0)) as listener:
        yield str(listener.getsockname()[1])


def pump(source, target, delay):
    """Pass on what SOURCE says, each part after DELAY seconds."""
    try:
        while data := source.recv(65536):
            time.sleep(delay)
            target.sendall(data)
        target.shutdown(socket.SHUT_WR)
    except OSError:
        pass


@contextmanager
def slowly(port):
    """A port that leads to the server on PORT, where questions and answers take a little longer."""
    def accept():
        while True:
            try:
                client = listener.accept()[0]
            except OSError:
                return
            behind = socket.create_connection(('127.0.0.1', port), 60)
            behind.settimeout(None)
            for source, target, delay in ((client, behind, 0.002), (behind, client, 0.02)):
                threading.Thread(target=pump, args=(source, target, delay), daemon=True).start()

    with socket.create_server(('127.0.0.1', 0)) as listener:
        threading.Thread(target=accept, daemon=True).start()
        try:
            yield str(listener.getsockname()[1])
        finally:
            listener.shutdown(socket.SHUT_RDWR)


def fingerprint(port):
    """The SHA-256 fingerprint of the certificate that the server on this port shows."""
    context = ssl._create_unverified_context()
    with socket.create_connection(('127.0.0.1', port), 60) as plain:
        plain.recv(4096)
        # The request for TLS: protocol 4.1, TLS and secure connection, UTF-8.
        plain.sendall(struct.pack('<I', 32 | 1 << 24) + struct.pack('<IIB23x', 0x8a00, 1 << 24, 45))
        with context.wrap_socket(plain) as secure:
            return sha256(secure.getpeercert(True)).hexdigest()


@contextmanager
def server():
    """Start the servers and yield the environment that the test programs read."""
    if not (SERVER / 'bin/mysqld').is_file():
        raise SystemExit('Get the test servers with python3 -B modules/mysql/tests/download.py')
    parent = os.getpid()
    ending = threading.Event()
    processes = {}
    own = dict(os.environ, LC_ALL='C', TZ='UTC')

    def end_with_parent():
        ctypes.CDLL(None).prctl(1, signal.SIGKILL)
        if os.getppid() != parent:
            os._exit(1)

    def start(name, **settings):
        """Run a server on its own data folder until the end."""
        base = dict(basedir=SERVER, datadir=folder / name, plugin_dir=PLUGINS, log_error=folder / (name + '.log'),
                    socket=folder / name / 's', pid_file=folder / name / 'pid', secure_file_priv=folder,
                    innodb_redo_log_capacity='8M', innodb_buffer_pool_size='32M', innodb_flush_method='nosync',
                    innodb_flush_log_at_trx_commit=0, sync_binlog=0, performance_schema='OFF', mysqlx=0,
                    lc_messages_dir=SERVER / 'share', default_time_zone='+00:00', **settings)
        command = [SERVER / 'bin/mysqld', '--no-defaults', *(f'--{key}={value}' for key, value in base.items())]
        return subprocess.Popen(command, env=own, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL, preexec_fn=end_with_parent)

    def problems(name):
        log = folder / (name + '.log')
        lines = log.read_text(errors='replace').splitlines() if log.exists() else []
        return '\n'.join([line for line in lines if '[ERROR]' in line][-9:] or lines[-9:])

    def ready(name):
        for _ in range(1500):
            with socket.socket(socket.AF_UNIX) as probe:
                try:
                    probe.connect(str(folder / name / 's'))
                    return
                except OSError:
                    pass
            if processes[name].poll() is not None:
                break
            time.sleep(0.02)
        raise RuntimeError('mysqld did not start: ' + problems(name))

    def keep_spare():
        while not ending.is_set():
            if processes['spare'].poll() is not None and not ending.wait(0.01):
                processes['spare'] = start('spare', skip_networking='ON', skip_log_bin='ON')
            ending.wait(0.02)

    # The path of a socket is short, so do not resolve links in the temporary folder.
    with TemporaryDirectory(prefix='my-') as tmp, silent() as quiet:
        folder = Path(tmp)
        keeper = threading.Thread(target=keep_spare, daemon=True)
        try:
            (folder / 'setup.sql').write_text(SETUP.format(account=getpass.getuser()))
            (folder / 'options.cnf').write_text(OPTIONS)
            local_files(folder)
            processes['setup'] = start('main', initialize_insecure='ON', skip_log_bin='ON')
            if processes['setup'].wait(90):
                raise RuntimeError('mysqld did not initialize: ' + problems('main'))
            shutil.copytree(folder / 'main', folder / 'spare', ignore=shutil.ignore_patterns('auto.cnf'))
            port = free_port()
            processes['main'] = start('main', bind_address='127.0.0.1', port=port, log_bin='log', server_id=1,
                                      gtid_mode='ON', enforce_gtid_consistency='ON', local_infile='ON',
                                      max_allowed_packet='64M', plugin_load_add='auth_socket.so',
                                      init_file=folder / 'setup.sql')
            processes['spare'] = start('spare', skip_networking='ON', skip_log_bin='ON')
            keeper.start()
            ready('main')
            ready('spare')
            known = fingerprint(port)
            option_files(folder, folder / 'main/s')
            certificates(folder, folder / 'main')
            (folder / 'fingerprints.txt').write_text(f'{0:064x}\n{known}\n')
            yield dict(MYSQL_TEST=str(folder / 'main/s'), MYSQL_TEST_SPARE=str(folder / 'spare/s'),
                       MYSQL_TEST_PORT=str(port), MYSQL_TEST_FINGERPRINT=known, MYSQL_TEST_KEYS=str(folder / 'main'),
                       MYSQL_TEST_FILES=str(folder), MYSQL_TEST_ACCOUNT=getpass.getuser(),
                       MYSQL_TEST_SILENT=quiet, HOME=str(folder))
        finally:
            ending.set()
            if keeper.is_alive():
                keeper.join()
            for process in processes.values():
                process.kill()
                process.wait()
