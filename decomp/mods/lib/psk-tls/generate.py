#!/usr/bin/env python3
"""Write one translation unit per Mbed TLS source the server needs.

Mbed TLS sources compile to nothing when their feature is off, so the list
names only the modules private/fm_psk_tls_config.h turns on.
"""
import argparse
from pathlib import Path

SOURCE_DIRECTORY = Path(__file__).resolve().parents[4] / "repos/mbedtls/library"
MODULES = """
    asn1parse asn1write bignum bignum_core bignum_mod bignum_mod_raw chacha20 chachapoly cipher
    cipher_wrap constant_time ecdh ecp ecp_curves ecp_curves_new entropy hkdf hmac_drbg md
    memory_buffer_alloc oid platform platform_util poly1305 psa_crypto psa_crypto_aead
    psa_crypto_cipher psa_crypto_client psa_crypto_driver_wrappers_no_static psa_crypto_ecp
    psa_crypto_ffdh psa_crypto_hash psa_crypto_mac psa_crypto_random psa_crypto_rsa psa_crypto_slot_management
    psa_crypto_storage
    psa_util sha256 ssl_ciphersuites ssl_client ssl_debug_helpers_generated ssl_msg ssl_tls
    ssl_tls13_generic ssl_tls13_keys ssl_tls13_server
""".split()


def sources():
    return [SOURCE_DIRECTORY / f"{name}.c" for name in MODULES]


def wrapper_name(source):
    return f"mbedtls__{source.name}"


def plan(target, selection):
    from decomp.tools.mod_ninja_assets import GeneratorPlan

    return GeneratorPlan(tuple(wrapper_name(source) for source in sources()), inputs=tuple(sources()),
                         member_directories=(SOURCE_DIRECTORY,))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    for source in sources():
        (args.out / wrapper_name(source)).write_text(f'#include "{source.name}"\n')


if __name__ == "__main__":
    main()
