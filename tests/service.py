"""Run a command in a private network where a DNS service leads to the test server.

The service _mysql._tcp.ziran.test has two hosts. The first one does not answer, so a client
has to go on to the second one, which passes its connections to the socket in MYSQL_TEST.
"""
import errno
import fcntl
from ipaddress import ip_address
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
import threading
import time

SERVICE = '_mysql._tcp.ziran.test'
CLOSED, OPEN = 3310, 3311
HOST, SERVICES = 1, 33
SET_FLAGS, SET_ADDRESS = 0x8914, 0x8916


def name_servers():
    """The addresses that the resolver of this computer asks."""
    try:
        lines = Path('/etc/resolv.conf').read_text().splitlines()
    except OSError:
        lines = []
    given = [line.split()[1] for line in lines if line.startswith('nameserver') and len(line.split()) > 1]
    return [ip_address(name) for name in given if '%' not in name] or [ip_address('127.0.0.1')]


def bind(listener, address):
    """Listen at a new address, which the system can take a moment to check."""
    for _ in range(500):
        try:
            return listener.bind((str(address), 53))
        except OSError as problem:
            if problem.errno != errno.EADDRNOTAVAIL:
                raise
        time.sleep(0.02)
    raise SystemExit(f'The private network does not get the address {address}')


def private_network():
    """Leave the network of the computer, and answer at the addresses of its DNS servers."""
    user, group = os.getuid(), os.getgid()
    os.unshare(os.CLONE_NEWUSER | os.CLONE_NEWNET)
    for name, text in (('setgroups', 'deny'), ('uid_map', f'{user} {user} 1'), ('gid_map', f'{group} {group} 1')):
        Path('/proc/self/' + name).write_text(text)
    listeners = []
    with (socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as v4,
          socket.socket(socket.AF_INET6, socket.SOCK_DGRAM) as v6):
        fcntl.ioctl(v4, SET_FLAGS, struct.pack('16sH14x', b'lo', 1))
        for number, address in enumerate(name_servers()):
            if address.version == 6 and not address.is_loopback:
                fcntl.ioctl(v6, SET_ADDRESS, struct.pack('16sIi', address.packed, 128, socket.if_nametoindex('lo')))
            elif not address.is_loopback:
                place = struct.pack('HH4s8x', socket.AF_INET, 0, address.packed)
                fcntl.ioctl(v4, SET_ADDRESS, struct.pack('16s16s', f'lo:{number}'.encode(), place))
            listener = socket.socket(socket.AF_INET6 if address.version == 6 else socket.AF_INET, socket.SOCK_DGRAM)
            bind(listener, address)
            listeners.append(listener)
    return listeners


def encoded(name):
    return b''.join(bytes([len(part)]) + part.encode() for part in name.split('.')) + b'\0'


def answer(question):
    """The reply to one DNS question."""
    end, labels = 12, []
    while question[end]:
        labels.append(question[end + 1:end + 1 + question[end]].decode().lower())
        end += 1 + question[end]
    kind = struct.unpack('!H', question[end + 1:end + 3])[0]
    records = []
    if kind == SERVICES and '.'.join(labels) == SERVICE:
        records = [struct.pack('!HHH', priority, 1, port) + encoded('db.ziran.test')
                   for priority, port in ((20, OPEN), (10, CLOSED))]
    elif kind == HOST and labels == ['db', 'ziran', 'test']:
        records = [socket.inet_aton('127.0.0.1')]
    missing = labels[-2:] != ['ziran', 'test'] or not (records or labels[0] == 'db')
    reply = question[:2] + struct.pack('!HHHHH', 0x8580 | (3 if missing else 0), 1, len(records), 0, 0)
    reply += question[12:end + 5]
    for data in records:
        reply += b'\xc0\x0c' + struct.pack('!HHIH', kind, 1, 60, len(data)) + data
    return reply


def serve_names(names):
    while True:
        question, sender = names.recvfrom(4096)
        names.sendto(answer(question), sender)


def copy(source, dest):
    try:
        while data := source.recv(65536):
            dest.sendall(data)
        dest.shutdown(socket.SHUT_WR)
    except OSError:
        pass  # One side is gone, which the program notices by itself.


def serve_database(listener):
    while True:
        client = listener.accept()[0]
        database = socket.socket(socket.AF_UNIX)
        database.connect(os.environ['MYSQL_TEST'])
        for pair in ((client, database), (database, client)):
            threading.Thread(target=copy, args=pair, daemon=True).start()


if __name__ == '__main__':
    for names in private_network():
        threading.Thread(target=serve_names, args=(names,), daemon=True).start()
    server = socket.create_server(('127.0.0.1', OPEN))
    threading.Thread(target=serve_database, args=(server,), daemon=True).start()
    sys.exit(subprocess.run(sys.argv[1:]).returncode)
