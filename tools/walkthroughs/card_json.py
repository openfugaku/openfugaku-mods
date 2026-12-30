"""Card JSON as guides read it.

lib/settings and recipes save a file in place: the document, newline padding
up to the file's earlier size, then a checksum line `#fujimod XXXXXXXX`
(lib/settings/walkthroughs/safe_save.py checks the seal itself). Guides that
only read the document parse it without that line."""
import json
import re

CHECKSUM_LINE = re.compile(rb'#fujimod [0-9A-F]{8}\n\Z')


def card_json(data):
    """The JSON document of a card file's bytes or text, sealed or not."""
    if isinstance(data, str):
        data = data.encode()
    return json.loads(CHECKSUM_LINE.sub(b'', data))
