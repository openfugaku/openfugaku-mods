"""Pin the stock aligned serial-flash read and its fixed read opcode/table."""
import hashlib
import struct
from tools.sd_boot import xpp_mods
from tools import firmware_registry as registry


def test_initialized_cs0_dma_path_uses_checked_read_bytes():
    entry = registry.load('xt20-211')
    with registry.source_path(entry).open('rb') as stream:
        assert hashlib.file_digest(stream, 'sha256').hexdigest() == entry['source']['sha256']
    image = xpp_mods.base_image('xt20-211')[0].data
    for low, high, sha in (
        (0xc51644,0xc51678,'7bed84cdf68e0bf645cacad59e225a20ff11f78c720332de636df0145932d5f9'),
        (0xc51274,0xc51300,'e68c1d3c43d148ed44b8defb14f53575a21538e63c7b1ae359aba45803dc61b0'),
        (0xc51318,0xc51644,'ddcd4b6c1c77953c0edd05e605549dd2a41afa7dee3372a858be1e4533d060f5'),
        (0xc50ab8,0xc50be4,'0c127699a34096aa10c11fa3105bf323402537864a3ee17db026c765f292ee5c'),
        (0xc4fd98,0xc4ff48,'77ca32d3949f4bb6437410ccb5a29dfa2532ba28a36f8d4e9120a77515a5837e'),
        (0xc4fd60,0xc4fd98,'b69578b78c521cd41b5c93c96c5c03c67863312d33ab38da1bab46d384370198'),
        (0xc55abc,0xc55bdc,'224b7d608615e159c4132971b71668db2e86154aa562c9dca7b981066711d8cc'),
        (0xc55be0,0xc55e5c,'1908e22d5b5519da7dce6f954818aaacabe0ecad7c4732a84777837815a6c611'),
        (0xc5610c,0xc563a0,'7296b90ad340947a59f585f10bee0ea76da1b07d918e925a6099d0d2e7abf75e'),
        (0xc56730,0xc56840,'7b8070b7ee637fd4a214c18e0c6959e65469c9af352bca8e5f4bf136177ce6c8'),
        (0xc56b24,0xc56b98,'f1db3d1afd3b098d9263f31e1eeaec4699e2d765a617a2ef3d6a2422d34598ae'),
        (0xc698b8,0xc6a0c0,'7da5325a4b4a62edf39d8016d99e914c07f3b6b779849044e2c1578eb5e05b6e'),
        (0xc51bec,0xc51c14,'9b8487e851d6cd70e71ce3831f9635d551d4ddce8cd1343504656525119f5061'),
        (0xc52064,0xc52080,'007ddeef43a50320b141d4b5148d7836946db15dfce4df1714e0af6510dc280f'),
        (0xce5460,0xce548c,'5af47e7ebcdde5fd278afa7126dc2dbbff3135aa844f6f57cf94b67db6d8ec63'),
        (0xce5258,0xce52f0,'de5833274a352519e454bdfafae476f657c983c4fa0effed57c32a86b879704f'),
        (0xce53e8,0xce5404,'5a08c6890fbc1dae5827ecd7537a93c5456e4c3203d6e828fcc34e9bdfa913a7'),
        (0x58f84,0x5910c,'0a32664a5f1b4f63347a6654c23a91a391f468a9e6f44e81281fa3b370fac981'),
    ):
        assert hashlib.sha256(image[low:high]).hexdigest() == sha
    assert struct.unpack_from('<3I',image,0xed3fec) == (0xee,0xf9c5f,0x2b)
