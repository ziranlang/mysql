"""A private MariaDB 11.8 server in a temporary folder, for the tests of this module.

It listens on a socket in that folder and on one local port, writes a binary log, makes its
own TLS certificate and has one account for each way to sign in. Run this file with a command
to have it work with the server.
"""
from contextlib import contextmanager
import ctypes
import getpass
import os
from pathlib import Path
import signal
import socket
import subprocess
import sys
from tempfile import TemporaryDirectory
import time

from server import fingerprint, free_port, local_files, option_files, silent, slowly

MODULE = Path(__file__).resolve().parents[1]
SERVER = MODULE / 'build/mariadb'
SETUP = '''CREATE OR REPLACE DATABASE test;
CREATE TABLE test.shared (n INT);
CREATE TABLE test.listed (id INT NOT NULL DEFAULT 7, text VARCHAR(9) CHARACTER SET latin1 DEFAULT 'abc');
CREATE USER tester@localhost IDENTIFIED BY '';
CREATE USER locked@'%' IDENTIFIED BY 'correct horse';
CREATE USER signer@'%' IDENTIFIED VIA ed25519 USING PASSWORD('correct horse');
CREATE USER parser@'%' IDENTIFIED VIA parsec USING PASSWORD('correct horse');
CREATE USER cached@'%' IDENTIFIED VIA caching_sha2_password USING PASSWORD('correct horse');
CREATE USER asked@'%' IDENTIFIED VIA three_attempts USING 'correct horse';
CREATE USER plain@'%' IDENTIFIED VIA cleartext_plugin_server USING 'correct horse';
CREATE USER '{account}'@localhost IDENTIFIED VIA unix_socket;
CREATE DEFINER = tester@localhost PROCEDURE test.pair(IN a INT, INOUT b INT) SELECT a UNION SELECT a * b;
GRANT ALL ON *.* TO tester@localhost WITH GRANT OPTION;
GRANT ALL ON *.* TO parser@'%';
GRANT ALL ON test.* TO locked@'%', signer@'%', cached@'%', asked@'%', plain@'%', '{account}'@localhost;
'''
PLUGINS = 'auth_ed25519;dialog_examples.so;auth_test_plugin.so;qa_auth_interface.so'


def end_with(parent):
    def prepare():
        ctypes.CDLL(None).prctl(1, signal.SIGKILL)
        if os.getppid() != parent:
            os._exit(1)
    return prepare


@contextmanager
def server(*options):
    """Start the server and yield the environment that the test programs read."""
    if not (SERVER / 'bin/mariadbd').is_file():
        raise SystemExit('Get the test servers with python3 -B modules/mysql/tests/download.py')
    own = dict(os.environ, LC_ALL='C', TZ='UTC')
    process = None
    with TemporaryDirectory(prefix='ma-') as tmp, silent() as quiet:
        folder = Path(tmp)
        data, log = folder / 'data', folder / 'server.err'
        try:
            made = subprocess.run(
                ['sh', SERVER / 'scripts/mariadb-install-db', '--no-defaults', f'--basedir={SERVER}',
                 f'--datadir={data}', '--auth-root-authentication-method=normal', '--skip-test-db',
                 '--skip-name-resolve'],
                env=own, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=60)
            if made.returncode:
                raise RuntimeError('MariaDB did not make its tables: ' + made.stderr[-2000:])
            (folder / 'setup.sql').write_text(SETUP.format(account=getpass.getuser()))
            local_files(folder)
            port = free_port()
            settings = dict(basedir=SERVER, datadir=data, plugin_dir=SERVER / 'lib/plugin', log_error=log,
                            socket=folder / 's', pid_file=folder / 'pid', secure_file_priv=folder,
                            bind_address='127.0.0.1', port=port, proxy_protocol_networks='127.0.0.1', log_bin='log',
                            server_id=1, local_infile='ON', init_file=folder / 'setup.sql', max_allowed_packet='64M',
                            innodb_buffer_pool_size='32M', innodb_flush_log_at_trx_commit=0,
                            default_time_zone='+00:00', lc_messages_dir=SERVER / 'share', plugin_load_add=PLUGINS,
                            plugin_maturity='unknown')
            command = [SERVER / 'bin/mariadbd', '--no-defaults',
                       *(f'--{key}={value}' for key, value in settings.items()), *options]
            process = subprocess.Popen(command, env=own, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                       stderr=subprocess.DEVNULL, preexec_fn=end_with(os.getpid()))
            for _ in range(1500):
                with socket.socket(socket.AF_UNIX) as probe:
                    try:
                        probe.connect(str(folder / 's'))
                        break
                    except OSError:
                        pass
                if process.poll() is not None:
                    break
                time.sleep(0.02)
            if process.poll() is not None or not (folder / 's').exists():
                raise RuntimeError('MariaDB did not start: ' + log.read_text(errors='replace')[-3000:])
            known = fingerprint(port)
            option_files(folder, folder / 's')
            (folder / 'fingerprints.txt').write_text(f'{0:064x}\n{known}\n')
            with slowly(port) as slow:
                yield dict(MYSQL_TEST=str(folder / 's'), MYSQL_TEST_PORT=str(port), MYSQL_TEST_FINGERPRINT=known,
                           MYSQL_TEST_FILES=str(folder), MYSQL_TEST_LOG=str(log), MYSQL_TEST_SILENT=quiet,
                           MYSQL_TEST_SLOW=slow, MYSQL_TEST_ACCOUNT=getpass.getuser(), HOME=str(folder))
        finally:
            if process:
                process.kill()
                process.wait()


if __name__ == '__main__':
    with server() as environment:
        raise SystemExit(subprocess.run(sys.argv[1:], env=dict(os.environ, **environment)).returncode)
