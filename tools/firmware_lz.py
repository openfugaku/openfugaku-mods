"""Method-4 stream API backed by the public FujiMod firmware crate."""


def decode_tokens_native(source, unpacked):
    """Explicit isolated token decoder retained for native emulator harness tests."""
    from fujimod._native.emulator import method4_decode
    output, literals, matches = method4_decode(bytes(source), unpacked)
    return output, dict(literals=literals, matches=matches)


def decompress(source, *, token_decoder=None):
    from fujimod import firmware
    output, header = firmware.decompress(bytes(source))
    if token_decoder is not None:
        # Explicit harness substitution, checked against the complete stream API.
        alternative, counts = token_decoder(memoryview(source)[20:header['packed_size']],
                                             header['unpacked_size'])
        if alternative != output:
            raise ValueError('Token decoder disagrees with stream decoder')
        return alternative, dict(header, token_counts=counts)
    return output, header
