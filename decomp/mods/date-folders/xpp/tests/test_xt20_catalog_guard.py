"""Static evidence for the X-T20 DATE FOLDERS DCFCC queue guard."""
import hashlib
import re

from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods


def test_xt20_catalog_guard_stock_contract():
    entry = registry.load('xt20-211')
    with registry.source_path(entry).open('rb') as stream:
        assert hashlib.file_digest(stream, 'sha256').hexdigest() == entry['source']['sha256']
    image = xpp_mods.base_image('xt20-211')[0].data

    def check(address, count, expected):
        assert hashlib.sha256(image[address:address + 4 * count]).hexdigest() == expected, hex(address)

    header = (registry.ROOT / 'decomp/mods/targets/xt20-211.h').read_text()
    definitions = dict(re.findall(
        r'^#define XPP_DATE_FOLDERS_(\w+) (0x[\da-f]+)u?$', header, re.MULTILINE,
    ))
    assert {name: int(address, 16) for name, address in definitions.items()} == {
        'CATALOG_QUEUE_HEAD': 0x9acaf8,
        'CATALOG_QUEUE_TAIL': 0x9acafc,
        'FRAME_MODE': 0x11d5dcd,
    }

    # The queue reader takes semaphore 0x72 and snapshots both words at +0/+4.
    check(0x9513fc, 3, 'ade5d0d672eb2ca508b69c697bda72a0c282374a199afa7519154b6c68dde51d')
    check(0x95140c, 4, '823606a8ed9fae7f2f55c44a8cd9e650f0a5838af2d42cd025e7d3404b3e8905')
    check(0x951420, 4, '8a39ea8a6ddfa15c50d2d879757572efa536582ad3a7e2aecf78e4a31a03c743')
    check(0x951460, 5, '591e5b45ea731ce1f2d9dd35c577f9bd4ef4e701f5ec05afe989b579194be68a')
    check(0x95152c, 4, 'c24ff220ec45d22faf4647a560b712a330ab5e60216a6486e46eda87ab776788')
    check(0xcdeba0, 3, 'c633dae1ad09cb0c05498fadab44532917f7efd311eb58060aa585cb4647ff9f')

    # Build the ordinary path, then check the queue and test FRAME NO. == 1.
    check(0x954d84, 8, '5631e75d4cafa75401128fcc0bbe5fe823055cac9737b20ed01dbd5001f43743')
    # With pending work, fetch the cached pair and render only its digits.
    check(0x9517e8, 3, '973434bc5e01190716a4e6ab74fe34aa09286e199efcf03a1c42396e67769399')
    check(0x9517fc, 3, '6cfb50aa2fdb50f114521f05ca6e36ea5046dcd86cb5cdd92b90f3eb91153ee0')
    check(0x954dac, 13, 'eb1e9b5ca62fda9c4b24bb429d68bdbab7d6741cff294893bb6ea2ef7c20e1e4')
    # The preceding builder separately copies the five-byte suffix to path + 0xb.
    check(0x9574e8, 8, 'dd99705416300d13ed233a3e48c130afa23d5cae0a36e66c257945522d958b59')
