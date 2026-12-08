#!/usr/bin/env python3
"""Print the two lines to paste into lib/Config/secrets.h for the admin login.

Usage:
    python3 tools/hash_password.py                 # asks for the password twice
    python3 tools/hash_password.py --salt "abc"    # reuse an existing salt

The firmware stores SHA-256(salt + password); the password itself never
leaves this machine and never goes into the repository.
"""

import argparse
import getpass
import hashlib
import secrets


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate ADMIN_PASSWORD_SALT/HASH for secrets.h")
    parser.add_argument("--salt", help="reuse this salt instead of generating one")
    args = parser.parse_args()

    password = getpass.getpass("Admin password: ")
    if not password:
        raise SystemExit("empty password")
    if getpass.getpass("Repeat password: ") != password:
        raise SystemExit("passwords do not match")

    salt = args.salt or secrets.token_hex(8)
    digest = hashlib.sha256((salt + password).encode("utf-8")).hexdigest()

    print()
    print("Paste these two lines into lib/Config/secrets.h:")
    print()
    print(f'const char* ADMIN_PASSWORD_SALT = "{salt}";')
    print(f'const char* ADMIN_PASSWORD_HASH = "{digest}";')
    print()
    print("Then upload the firmware again. Log in at http://smart-home.local/login")


if __name__ == "__main__":
    main()
