#!/usr/bin/env python3
"""Calls WWIV's SSH server with several SSH clients, and shows which can log on.

    ssh_clients_test.py --bbs PATH --wwivconfig PATH --source DIR [options]
    ssh_clients_test.py --host HOST --port PORT [options]

The first form sets up a throwaway BBS, like ssh_logon_test.py (not on
Windows). The second calls a BBS that is already running. It waits
between calls, since wwivd blocks an address that makes 3 calls in 30 seconds.

Each client logs on with a password and has to get the BBS's logon prompt:
  openssh            ssh with its default settings
  openssh-old        ssh with only the old algorithms that old BBS clients have.
                     Fails with DeuceSSH, where WWIV offers none of them.
  plink              PuTTY's command line client
  paramiko-key-first the Python library, sending a public key without asking
                     what the BBS takes, as SyncTERM 1.9 does. Fails with
                     cryptlib (issue 1829), and with DeuceSSH since Paramiko
                     asks for the login service again before the password, which
                     SyncTERM doesn't.
  deucessh           SyncTERM 2.0's SSH library: the example client from
                     https://github.com/RealDeuce/DeuceSSH (not on Windows)

Clients that aren't installed are skipped.

Options:
    --bbs PATH          the bbs executable
    --wwivconfig PATH   the wwivconfig executable
    --source DIR        top of the WWIV source tree (for install/)
    --host HOST         call this BBS instead
    --port PORT         and this port (default 22)
    --user NAME         user name to log on with (default WWIVTEST)
    --password PASS     password (default testpass)
    --expect TEXT       text that shows the logon worked (default "NN: " and
                        the user name)
    --deucessh PATH     DeuceSSH's example client
    --only NAMES        only these clients, separated by commas
    --timeout SECS      seconds to wait for each client (default 40)

Exits 0 if every client that was found logged on, 1 if any failed, and 77
(ctest's SKIP_RETURN_CODE) if none was found.
"""
import argparse
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

sys.dont_write_bytecode = True  # Don't leave __pycache__ in the source tree.
from ssh_logon_test import ANSI_RE, PASSWORD, USER, make_bbs  # noqa: E402

NO_CHECKS = ["-F", os.devnull, "-o", "StrictHostKeyChecking=no",
             "-o", f"UserKnownHostsFile={os.devnull}"]


class ProcessClient:
    """A client program whose standard input and output are the BBS session."""

    def __init__(self, command, env=None, **kwargs):
        self.errors = tempfile.TemporaryFile()
        self.output = b""
        self.process = subprocess.Popen(
            command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.errors,
            env=dict(os.environ, **(env or {})), start_new_session=True, **kwargs)
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self):
        while chunk := self.process.stdout.read1(4096):
            self.output += chunk

    def ended(self):
        return not self.reader.is_alive()

    def close(self):
        self.process.kill()
        self.process.wait()

    def error_text(self):
        self.errors.seek(0)
        return self.errors.read().decode(errors="replace")


class ParamikoClient:
    def __init__(self, args, port):
        self.output = b""
        self.error = ""
        self.transport = None
        self.thread = threading.Thread(target=self._run, args=(args, port), daemon=True)
        self.thread.start()

    def _run(self, args, port):
        import paramiko
        try:
            self.transport = paramiko.Transport(socket.create_connection((args.host, port)))
            self.transport.start_client()
            try:
                self.transport.auth_publickey(args.user, paramiko.RSAKey.generate(2048))
            except paramiko.AuthenticationException:
                pass  # The BBS only takes passwords.
            self.transport.auth_password(args.user, args.password, fallback=False)
            channel = self.transport.open_session()
            channel.get_pty()
            channel.invoke_shell()
            while chunk := channel.recv(4096):
                self.output += chunk
        except (paramiko.SSHException, EOFError, OSError) as e:
            self.error = f"{type(e).__name__}: {e}"

    def ended(self):
        return not self.thread.is_alive()

    def close(self):
        if self.transport:
            self.transport.close()

    def error_text(self):
        return self.error


def openssh(args, port, workdir, *options):
    askpass = os.path.join(workdir, "askpass.bat" if os.name == "nt" else "askpass.sh")
    with open(askpass, "w") as f:
        f.write("@echo %WWIV_SSH_PASSWORD%\n" if os.name == "nt"
                else '#!/bin/sh\necho "$WWIV_SSH_PASSWORD"\n')
    os.chmod(askpass, 0o700)
    env = {"SSH_ASKPASS": askpass, "SSH_ASKPASS_REQUIRE": "force",
           "DISPLAY": os.environ.get("DISPLAY", "none"), "WWIV_SSH_PASSWORD": args.password}
    return ProcessClient(["ssh", "-tt", "-v", "-p", str(port), *NO_CHECKS, *options,
                          "-l", args.user, args.host], env)


def openssh_default(args, port, workdir):
    return openssh(args, port, workdir, "-o", "PubkeyAuthentication=no")


def openssh_old(args, port, workdir):
    return openssh(args, port, workdir, "-o", "PubkeyAuthentication=no",
                   "-o", "KexAlgorithms=diffie-hellman-group14-sha1",
                   "-o", "HostKeyAlgorithms=ssh-rsa",
                   "-c", "aes128-cbc", "-m", "hmac-sha1")


def host_key_fingerprint(args, port, workdir):
    """Connects once just to see the BBS's host key. The caller has to have a
    BBS waiting for this call too."""
    # Not ssh-keyscan: DeuceSSH refuses it, since its version has a hyphen.
    path = os.path.join(workdir, "hostkey")
    subprocess.run(["ssh", "-F", os.devnull, "-p", str(port), "-l", args.user,
                    "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=accept-new",
                    "-o", f"UserKnownHostsFile={path}", "-o", "HostKeyAlgorithms=rsa-sha2-256",
                    args.host], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL, timeout=args.timeout)
    text = subprocess.run(["ssh-keygen", "-l", "-f", path], stdout=subprocess.PIPE).stdout
    return next((w for w in text.decode().split() if w.startswith("SHA256:")), None)


def plink(args, port, workdir):
    return ProcessClient(["plink", "-ssh", "-t", "-v", "-batch", "-noagent",
                          "-hostkey", args.fingerprint, "-P", str(port),
                          "-l", args.user, "-pw", args.password, args.host])


def paramiko_key_first(args, port, workdir):
    return ParamikoClient(args, port)


def deucessh(args, port, workdir):
    read_fd, write_fd = os.pipe()
    os.write(write_fd, args.password.encode() + b"\n")
    os.close(write_fd)
    try:
        return ProcessClient([args.deucessh, args.fingerprint, args.user, str(read_fd),
                              args.host, str(port)], pass_fds=(read_fd,))
    finally:
        os.close(read_fd)


def has_paramiko():
    try:
        import paramiko  # noqa: F401
        return True
    except ImportError:
        return False


class LocalBBS:
    """Answers one call at a time with "bbs -XS", as wwivd does."""

    def __init__(self, args, workdir):
        self.bbs = os.path.abspath(args.bbs)
        self.dir = make_bbs(workdir, os.path.abspath(args.wwivconfig), args.source)
        self.log = open(os.path.join(workdir, "bbs.log"), "w")
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        threading.Thread(target=self._answer, daemon=True).start()

    def _answer(self):
        while True:
            conn, _ = self.listener.accept()
            fd = conn.fileno()
            process = subprocess.Popen([self.bbs, "-XS", f"-H{fd}", "-N2"], cwd=self.dir,
                                       pass_fds=(fd,), stdout=self.log,
                                       stderr=subprocess.STDOUT)
            conn.close()
            process.wait()


def call(start, args, port, workdir):
    """Returns None if the client logged on, or what went wrong."""
    client = start(args, port, workdir)
    try:
        want = args.expect.encode()
        deadline = time.monotonic() + args.timeout
        while time.monotonic() < deadline:
            ended = client.ended()
            if want in ANSI_RE.sub(b"", client.output):
                return None
            if ended:
                break
            time.sleep(0.05)
        errors = "\n".join(client.error_text().splitlines()[-8:])
        text = ANSI_RE.sub(b"", client.output)[-200:].decode("cp437")
        return f"no {args.expect!r}; the BBS sent {text!r}\n{errors}"
    finally:
        client.close()


def main():
    ap = argparse.ArgumentParser(add_help=False)
    ap.add_argument("-h", "--help", action="store_true")
    ap.add_argument("--bbs")
    ap.add_argument("--wwivconfig")
    ap.add_argument("--source")
    ap.add_argument("--host")
    ap.add_argument("--port", type=int, default=22)
    ap.add_argument("--user", default=USER)
    ap.add_argument("--password", default=PASSWORD)
    ap.add_argument("--expect")
    ap.add_argument("--deucessh")
    ap.add_argument("--only")
    ap.add_argument("--timeout", type=float, default=40)
    args = ap.parse_args()
    if args.help or not (args.host or (args.bbs and args.wwivconfig and args.source)):
        print(__doc__.strip())
        sys.exit(0 if args.help else 2)
    args.expect = args.expect or f"NN: {args.user.upper()}"

    has_ssh = bool(shutil.which("ssh") and shutil.which("ssh-keygen"))
    clients = [  # Name, how to start it, and whether it's here.
        ("openssh", openssh_default, has_ssh),
        ("openssh-old", openssh_old, has_ssh),
        ("plink", plink, bool(shutil.which("plink")) and has_ssh),
        ("paramiko-key-first", paramiko_key_first, has_paramiko()),
        ("deucessh", deucessh, bool(args.deucessh) and has_ssh and os.name != "nt"),
    ]
    if args.only:
        only = args.only.split(",")
        if unknown := set(only) - {c[0] for c in clients}:
            ap.error(f"unknown client: {', '.join(sorted(unknown))}")
        clients = [c for c in clients if c[0] in only]

    failed = found = 0
    with tempfile.TemporaryDirectory(prefix="wwiv-ssh-clients-",
                                     ignore_cleanup_errors=True) as workdir:
        port = args.port
        if not args.host:
            args.host = "127.0.0.1"
            port = LocalBBS(args, workdir).port
        args.fingerprint = None
        calls = 0

        def wait_for_turn():
            """Keeps to wwivd's defaults: 1 call at a time, and 2 in 30 seconds."""
            nonlocal calls
            if calls and not args.bbs:
                time.sleep(16)
            calls += 1

        for name, start, here in clients:
            if not here:
                print(f"SKIP  {name}", flush=True)
                continue
            found += 1
            if start in (plink, deucessh) and not args.fingerprint:
                wait_for_turn()
                args.fingerprint = host_key_fingerprint(args, port, workdir)
                if not args.fingerprint:
                    print(f"FAIL  {name}: could not read the BBS's host key", flush=True)
                    failed += 1
                    continue
            wait_for_turn()
            error = call(start, args, port, workdir)
            print(f"{'FAIL' if error else 'OK  '}  {name}{': ' + error if error else ''}",
                  flush=True)
            failed += bool(error)
    if not found:
        sys.exit(77)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
