#!/usr/bin/env python3
"""Local-only, root-owned password verification service for Smart PCB CNC."""
import grp
import hashlib
import hmac
import json
import os
import secrets
import socket
import socketserver
import stat
import struct
import tempfile
import threading
import time

AUTH_DIR = "/etc/smart-pcb-cnc"
AUTH_FILE = AUTH_DIR + "/maintenance-auth.json"
STATE_DIR = "/var/lib/smart-pcb-cnc"
STATE_FILE = STATE_DIR + "/maintenance-auth-rate-limit.json"
SOCKET_DIR = "/run/smart-pcb-cnc-maintenance"
SOCKET_PATH = SOCKET_DIR + "/auth.sock"
SOCKET_GROUP = "smartpcb-maintenance"

MAX_REQUEST_BYTES = 4096
MAX_PASSWORD_BYTES = 256
PBKDF2_ITERATIONS = 600000
FAILURE_WINDOW_SECONDS = 900
MAX_FAILURES = 5
LOCKOUT_SECONDS = 900

rate_lock = threading.Lock()


def _secure_root_file(path):
    st = os.stat(path, follow_symlinks=False)
    return stat.S_ISREG(st.st_mode) and st.st_uid == 0 and (st.st_mode & 0o077) == 0


def _load_credential():
    try:
        directory_stat = os.stat(AUTH_DIR, follow_symlinks=False)
        if not stat.S_ISDIR(directory_stat.st_mode) or directory_stat.st_uid != 0 or (directory_stat.st_mode & 0o077):
            return None
        if not _secure_root_file(AUTH_FILE):
            return None
        with open(AUTH_FILE, "r", encoding="utf-8") as handle:
            data = json.load(handle)
        if data.get("version") != 1 or data.get("algorithm") != "pbkdf2_sha256":
            return None
        if data.get("iterations") != PBKDF2_ITERATIONS:
            return None
        salt = bytes.fromhex(data.get("salt", ""))
        expected = bytes.fromhex(data.get("hash", ""))
        if len(salt) != 32 or len(expected) != 32:
            return None
        return salt, expected
    except (OSError, ValueError, TypeError, json.JSONDecodeError):
        return None


def _load_state():
    try:
        if not _secure_root_file(STATE_FILE):
            return {}
        with open(STATE_FILE, "r", encoding="utf-8") as handle:
            data = json.load(handle)
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError, json.JSONDecodeError):
        return {}


def _save_state(state):
    os.makedirs(STATE_DIR, mode=0o700, exist_ok=True)
    fd, temp_path = tempfile.mkstemp(prefix=".maintenance-rate-", dir=STATE_DIR)
    try:
        os.fchmod(fd, 0o600)
        os.fchown(fd, 0, 0)
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            json.dump(state, handle, separators=(",", ":"))
            handle.write("\n")
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(temp_path, STATE_FILE)
        os.chmod(STATE_FILE, 0o600)
        os.chown(STATE_FILE, 0, 0)
    finally:
        try:
            os.unlink(temp_path)
        except FileNotFoundError:
            pass


def _peer_uid(sock):
    credentials = sock.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, struct.calcsize("3i"))
    _pid, uid, _gid = struct.unpack("3i", credentials)
    return uid


def _response(status, **extra):
    payload = {"status": status}
    payload.update(extra)
    return (json.dumps(payload, separators=(",", ":")) + "\n").encode("utf-8")


def _authenticate(uid, password):
    now = int(time.time())
    key = str(uid)
    with rate_lock:
        state = _load_state()
        record = state.get(key, {})
        if not isinstance(record, dict):
            record = {}
        try:
            locked_until = int(record.get("locked_until", 0))
        except (ValueError, TypeError):
            locked_until = 0

        if locked_until > now:
            return _response("locked", retry_seconds=locked_until - now)

        failures = record.get("failures", [])
        if not isinstance(failures, list):
            failures = []
        failures = [int(ts) for ts in failures if isinstance(ts, (int, float)) and now - int(ts) < FAILURE_WINDOW_SECONDS]

        credential = _load_credential()
        if credential is None:
            return _response("not_provisioned")

        salt, expected = credential
        candidate = hashlib.pbkdf2_hmac(
            "sha256", password.encode("utf-8"), salt, PBKDF2_ITERATIONS, dklen=32
        )
        if hmac.compare_digest(candidate, expected):
            state.pop(key, None)
            _save_state(state)
            return _response("authenticated")

        failures.append(now)
        if len(failures) >= MAX_FAILURES:
            state[key] = {"failures": [], "locked_until": now + LOCKOUT_SECONDS}
            _save_state(state)
            return _response("locked", retry_seconds=LOCKOUT_SECONDS)

        state[key] = {"failures": failures, "locked_until": 0}
        _save_state(state)
        return _response("denied", attempts_remaining=MAX_FAILURES - len(failures))


class AuthRequestHandler(socketserver.StreamRequestHandler):
    def handle(self):
        self.request.settimeout(10)
        try:
            raw = self.rfile.readline(MAX_REQUEST_BYTES + 1)
            if not raw or len(raw) > MAX_REQUEST_BYTES or not raw.endswith(b"\n"):
                self.wfile.write(_response("bad_request"))
                return
            request = json.loads(raw.decode("utf-8"))
            if not isinstance(request, dict) or request.get("action") not in ("enter", "return"):
                self.wfile.write(_response("bad_request"))
                return
            password = request.get("password")
            if not isinstance(password, str):
                self.wfile.write(_response("bad_request"))
                return
            encoded = password.encode("utf-8")
            if not encoded or len(encoded) > MAX_PASSWORD_BYTES:
                self.wfile.write(_response("denied", attempts_remaining=MAX_FAILURES))
                return

            uid = _peer_uid(self.request)
            self.wfile.write(_authenticate(uid, password))
        except (OSError, UnicodeError, ValueError, TypeError, json.JSONDecodeError):
            try:
                self.wfile.write(_response("bad_request"))
            except OSError:
                pass


class ThreadedUnixServer(socketserver.ThreadingUnixStreamServer):
    daemon_threads = True
    allow_reuse_address = True


def main():
    if os.geteuid() != 0:
        raise SystemExit("Maintenance authentication service must run as root.")

    os.makedirs(SOCKET_DIR, mode=0o750, exist_ok=True)
    os.chmod(SOCKET_DIR, 0o750)
    gid = grp.getgrnam(SOCKET_GROUP).gr_gid
    os.chown(SOCKET_DIR, 0, gid)

    if os.path.lexists(SOCKET_PATH):
        existing = os.lstat(SOCKET_PATH)
        if not stat.S_ISSOCK(existing.st_mode):
            raise SystemExit("Refusing to replace a non-socket path at the maintenance socket.")
        os.unlink(SOCKET_PATH)

    server = ThreadedUnixServer(SOCKET_PATH, AuthRequestHandler)
    os.chmod(SOCKET_PATH, 0o660)
    os.chown(SOCKET_PATH, 0, gid)
    print("Smart PCB CNC maintenance authentication service ready.", flush=True)
    try:
        server.serve_forever(poll_interval=0.5)
    finally:
        server.server_close()
        try:
            os.unlink(SOCKET_PATH)
        except FileNotFoundError:
            pass


if __name__ == "__main__":
    main()
