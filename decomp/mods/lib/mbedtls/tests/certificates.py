"""OpenSSL for the TLS and SSH fixtures, independent of test collection order."""
import shutil
import subprocess
import unittest


def openssl() -> str:
    # macOS LibreSSL writes roots this Mbed TLS profile refuses, and may
    # create an EC private key with permissions ssh-keygen rejects.
    program = shutil.which("/opt/homebrew/opt/openssl@3/bin/openssl") or shutil.which("openssl")
    if not program:
        raise unittest.SkipTest("openssl is unavailable")
    return program


def openssl_command(*arguments):
    subprocess.run([openssl(), *arguments], check=True, capture_output=True)
