"""The library can only be built to accept the pre-shared key. No compiler; the sessions
themselves are tested by hand."""
from pathlib import Path
import re

COMPONENT = Path(__file__).resolve().parents[1]


def test_only_the_shared_key_with_a_fresh_exchange_opens_a_session():
    options = set(re.findall(r'^#define (MBEDTLS_\w+)', (COMPONENT / 'private/fm_psk_tls_config.h').read_text(), re.M))
    assert {name for name in options if 'KEY_EXCHANGE' in name} == {
        'MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_PSK_EPHEMERAL_ENABLED'}
    assert {name for name in options if '_PROTO_' in name} == {'MBEDTLS_SSL_PROTO_TLS1_3'}
    assert not options & {'MBEDTLS_X509_CRT_PARSE_C', 'MBEDTLS_SSL_EARLY_DATA', 'MBEDTLS_SSL_SESSION_TICKETS',
                          'MBEDTLS_SSL_CLI_C', 'MBEDTLS_DEBUG_C'}
