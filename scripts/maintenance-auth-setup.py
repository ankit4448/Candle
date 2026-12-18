#!/usr/bin/env python3
"""Provision or replace the Smart PCB CNC engineer password without echoing it."""
import argparse
import getpass
import hashlib
import json
import os
import secrets
import tempfile

AUTH_DIR = "/etc/smart-pcb-cnc"
AUTH_FILE = AUTH_DIR + "/maintenance-auth.json"
PBKDF2_ITERATIONS = 600000
MIN_PASSWORD_BYTES = 12
MAX_PASSWORD_BYTES = 256


def main():
    parser = argparse.ArgumentParser(description="Provision the Smart PCB CNC Maintenance Mode password.")
    parser.add_argument("--replace", action="store_true",
                        help="Replace an existing credential (requires root).")
    args = parser.parse_args()

    if os.geteuid() != 0:
        raise SystemExit("Run this command with sudo.")

    os.makedirs(AUTH_DIR, mode=0o700, exist_ok=True)
    os.chown(AUTH_DIR, 0, 0)
    os.chmod(AUTH_DIR, 0o700)

    if os.path.exists(AUTH_FILE) and not args.replace:
        raise SystemExit("An engineer password is already provisioned. Use --replace to set a new one.")

    password = getpass.getpass("Enter initial engineer password (input hidden): ")
    confirmation = getpass.getpass("Confirm engineer password (input hidden): ")
    if not secrets.compare_digest(password, confirmation):
        raise SystemExit("Passwords do not match; no changes were made.")

    password_bytes = password.encode("utf-8")
    if len(password_bytes) < MIN_PASSWORD_BYTES or len(password_bytes) > MAX_PASSWORD_BYTES:
        raise SystemExit("Password must be between 12 and 256 UTF-8 bytes.")

    salt = os.urandom(32)
    derived = hashlib.pbkdf2_hmac(
        "sha256", password_bytes, salt, PBKDF2_ITERATIONS, dklen=32
    )
    payload = {
        "version": 1,
        "algorithm": "pbkdf2_sha256",
        "iterations": PBKDF2_ITERATIONS,
        "salt": salt.hex(),
        "hash": derived.hex(),
    }

    fd, temp_path = tempfile.mkstemp(prefix=".maintenance-auth-", dir=AUTH_DIR)
    try:
        os.fchmod(fd, 0o600)
        os.fchown(fd, 0, 0)
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            json.dump(payload, handle, indent=2)
            handle.write("\n")
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(temp_path, AUTH_FILE)
        os.chmod(AUTH_FILE, 0o600)
        os.chown(AUTH_FILE, 0, 0)
    finally:
        try:
            os.unlink(temp_path)
        except FileNotFoundError:
            pass

    password = ""
    confirmation = ""
    password_bytes = b"\x00" * len(password_bytes)
    print("Maintenance Mode engineer password provisioned.")
    print("Only the salted PBKDF2-HMAC-SHA256 hash was stored; the password was not written to logs.")


if __name__ == "__main__":
    main()
