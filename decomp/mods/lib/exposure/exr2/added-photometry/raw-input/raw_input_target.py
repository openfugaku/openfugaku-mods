#!/usr/bin/env python3
"""Checked scalar input ABI and native photometry storage for RAW policy.

The generated compile assertions bind the source fields consumed by raw_input.c.
Packed two-bit storage cannot persist RAW HIGHLIGHT4; this contract neither
widens native storage nor by itself establishes preference persistence.
"""
from hashlib import sha256
import json
from pathlib import Path
import sys

HERE=Path(__file__).resolve().parent
from decomp.mods.lib.resources.stock_choice_inputs import ROOT,StockInputs,StockInputError,registry,run_generator
from tools import function_bounds
from tools.bringup.locators.firmware_image import FirmwareImage

CONTRACTS={'x70-110': {'input_state': 13266160,
             'setters': {'record_mode': {'symbol': 'ui_input_set_record_mode',
                                         'address': 9417172,
                                         'offset': 0,
                                         'bytes': 112,
                                         'sha256': 'cf18ef0fb76ff51c745255c9fc0493356607e9287d71f3e79508f36c68122f6c'},
                         'photometry': {'symbol': 'ui_input_set_photometry',
                                        'address': 9418520,
                                        'offset': 44,
                                        'bytes': 112,
                                        'sha256': '7c3d583e7983ef2250cac94a0761ebb33eac0254ecc8cc81283cf37a6907893a'},
                         'ccd_raw': {'symbol': 'ui_input_set_ccd_raw',
                                     'address': 9420536,
                                     'offset': 108,
                                     'bytes': 112,
                                     'sha256': '584c7399c1a676a0327c2bed62ce19b254254d66197d527f5126b0fa0ab1ca29'},
                         'iso': {'symbol': 'ui_input_set_iso',
                                 'address': 9421880,
                                 'offset': 136,
                                 'bytes': 112,
                                 'sha256': 'cf8c5580b1225145e5cd5e49df3151069e924c5b87c81fd4d45f5ac3b3eb3587'},
                         'drange': {'symbol': 'ui_input_set_drange',
                                    'address': 9430276,
                                    'offset': 144,
                                    'bytes': 112,
                                    'sha256': '0aa6cde114c72627e87e2b513f1948ad4a2858b2a1f6fe0ac0a8eee0f68df282'}},
             'codec': {'read': {'dispatch': 9060572,
                                'prefix_bytes': 28,
                                'prefix_sha256': 'ad811b4ea7c0f1a50150126a200502eaf9bcda6c0b58ed28cf2014ce770dac18',
                                'address': 9075884,
                                'bytes': 32,
                                'sha256': '1bd23f54cf4b568ef2b7d441d7b5d88f750323922f509f15e9d676ce1385dbd6'},
                       'write': {'dispatch': 9087924,
                                 'prefix_bytes': 52,
                                 'prefix_sha256': '31015d00abc740338e2459897e57dcae30c83766c5623b328bc0d30084d18997',
                                 'address': 9112224,
                                 'bytes': 56,
                                 'sha256': '47606ffa21b202f0923f0aec25b768d4906fbb732c28452a55bb0ad2f8e4725a'}},
             'bits': 8},
 'xe2-411': {'input_state': 13365508,
             'setters': {'record_mode': {'symbol': 'ui_input_set_record_mode',
                                         'address': 9413860,
                                         'offset': 0,
                                         'bytes': 112,
                                         'sha256': '5aa7789e2746919e3e37cc4c4cb0abb92cbb97453f4ce93e9006efdd014d066b'},
                         'photometry': {'symbol': 'ui_input_set_photometry',
                                        'address': 9415208,
                                        'offset': 44,
                                        'bytes': 112,
                                        'sha256': '4283b7c995e08b5b10f611c745a485847d4773eb041498334fffb152dbfdfcef'},
                         'ccd_raw': {'symbol': 'ui_input_set_ccd_raw',
                                     'address': 9417224,
                                     'offset': 108,
                                     'bytes': 112,
                                     'sha256': 'f14390c574a5290e1158542126f35cbf176d0ebaed8639a5091795368ac15bb0'},
                         'iso': {'symbol': 'ui_input_set_iso',
                                 'address': 9418568,
                                 'offset': 136,
                                 'bytes': 112,
                                 'sha256': '5112d1a50fbf32000065c51468bd480a7b1f0e7be2812450d6d97f465a33c455'},
                         'drange': {'symbol': 'ui_input_set_drange',
                                    'address': 9426968,
                                    'offset': 144,
                                    'bytes': 112,
                                    'sha256': 'a3910e39c1c3086380570b6262a6f611cfef23b1755a08bb3f9ae9ac1d70e7d0'}},
             'codec': {'read': {'dispatch': 9060732,
                                'prefix_bytes': 28,
                                'prefix_sha256': '05c43dc0c294043569fe017ff5344d42c9da24a744a451beb45937d056a27a28',
                                'address': 9070828,
                                'bytes': 40,
                                'sha256': '654b1a65846d9db2dec68e70e0f6e2b70c026335edf8c06c4ff3d05bf91dee3e'},
                       'write': {'dispatch': 9085808,
                                 'prefix_bytes': 52,
                                 'prefix_sha256': '0e087ac85ed12b8c6592ecd2c0c3a9b7f231e309300c91a1214a27b23272d385',
                                 'address': 9103316,
                                 'bytes': 88,
                                 'sha256': '3c192c5e22c8edfba648e09de5fa5ee54f5d32d0ba7c9877ed5815a51f74c1c8'}},
             'bits': 2},
 'xe2s-111': {'input_state': 13401604,
              'setters': {'record_mode': {'symbol': 'ui_input_set_record_mode',
                                          'address': 9414076,
                                          'offset': 0,
                                          'bytes': 112,
                                          'sha256': 'ef689ea49310bc2a324646f4432650d32e3ff0717b2286abdf9388d9b15d8997'},
                          'photometry': {'symbol': 'ui_input_set_photometry',
                                         'address': 9415424,
                                         'offset': 44,
                                         'bytes': 112,
                                         'sha256': '208294852834a10fb113539ff6303e567baf4e75e2ea87a4891d07527f7ea2ce'},
                          'ccd_raw': {'symbol': 'ui_input_set_ccd_raw',
                                      'address': 9417440,
                                      'offset': 108,
                                      'bytes': 112,
                                      'sha256': 'f213613e785ab0b62cc147fbf9c1fa8078093df6aaf1a201b6747206c0ce02f0'},
                          'iso': {'symbol': 'ui_input_set_iso',
                                  'address': 9418784,
                                  'offset': 136,
                                  'bytes': 112,
                                  'sha256': 'e2a2a637d2d49a5ac4967bcc81a4e78e1cafde88d59c56797043466c9fc3cb7e'},
                          'drange': {'symbol': 'ui_input_set_drange',
                                     'address': 9427180,
                                     'offset': 144,
                                     'bytes': 112,
                                     'sha256': '0b4f7c05e1b574fe3bc258e1af492db4a664249ce222d0817cd7c5f869040c4e'}},
              'codec': {'read': {'dispatch': 9060396,
                                 'prefix_bytes': 28,
                                 'prefix_sha256': '69aaf8e3f739de686d1ea128facca9e5b3a7b82a4789f4825053ed0a8fa0d0b3',
                                 'address': 9070544,
                                 'bytes': 40,
                                 'sha256': 'f54f99836b12842b4a3373711a5a6dae3bb2819d03c5ec4080f69a75c1a986d9'},
                        'write': {'dispatch': 9085564,
                                  'prefix_bytes': 52,
                                  'prefix_sha256': '30fa82e4e32475d48f09c955b26dc10d2a2ae64e0a5968a7f93d22b6669b414c',
                                  'address': 9103200,
                                  'bytes': 88,
                                  'sha256': 'a12afc0fad9c34203119efa7ee930e56a9fa9ead6463e49a38dfced3aec8d4d2'}},
              'bits': 2}}


def verify(stock,view=None):
    firmware=stock.firmware_id
    if firmware not in CONTRACTS:raise StockInputError('RAW input ABI lacks a reviewed contract: '+firmware)
    p=CONTRACTS[firmware]
    if view is None:view=FirmwareImage(firmware)
    if view.entry['id']!=firmware or view.arch!='arm32':raise StockInputError('RAW input ABI target differs')
    state=stock.symbol('ui_input_settings')
    if state!=p['input_state']:raise StockInputError('RAW scalar input bank differs')
    codes=[code for code,name in stock.setting_names.items()if name=='UI_SETP_PHOTOMETRYMODE']
    if len(codes)!=1:raise StockInputError('RAW photometry setting lacks a unique target identity')
    setting,=codes;receipts=[]
    def expect(address,mnemonic,operands):
        ins=view.instructions(address,4)
        if len(ins)!=1 or (ins[0].mnemonic,ins[0].op_str)!=(mnemonic,operands):
            raise StockInputError(f'RAW scalar instruction differs at {address:#x}')
        receipts.append(dict(address=address,bytes=bytes(ins[0].bytes).hex(),mnemonic=mnemonic,operands=operands))
    for name,pin in p['setters'].items():
        address,size=pin['address'],pin['bytes']
        if (stock.symbol(pin['symbol'])!=address or view.function_ranges(address)!=((address,address+size),)
                or sha256(view.read(address,size)).hexdigest()!=pin['sha256']):
            raise StockInputError('RAW scalar complete indexed setter differs: '+name)
        for offset in (0xc,0x60):
            expect(address+offset,'movw',f'r3, #{state&65535:#x}')
            expect(address+offset+4,'movt',f'r3, #{state>>16:#x}')
        suffix=''if pin['offset']==0 else f', #{pin["offset"]:#x}'
        expect(address,'push','{r4, r5, fp, lr}')
        expect(address+0x14,'ldr',f'r0, [r3{suffix}]')
        expect(address+0x68,'str',f'r4, [r3{suffix}]')
        expect(address+0x6c,'pop','{r4, r5, fp, pc}')
    for role,offset in (('read',0x1c),('write',0x34)):
        pin=p['codec'][role];address=stock.symbol('ui_profile_setting_'+role)
        if (address!=pin['dispatch'] or sha256(view.read(address,pin['prefix_bytes'])).hexdigest()!=pin['prefix_sha256']
                or view.words(address+offset+(setting-1)*4,1)[0]!=pin['address']
                or sha256(view.read(pin['address'],pin['bytes'])).hexdigest()!=pin['sha256']):
            raise StockInputError('RAW native photometry storage codec differs: '+role)
    # Decode the pinned reader's actual storage geometry; no source geometry fallback.
    code=view.instructions(p['codec']['read']['address'],p['codec']['read']['bytes'])
    banks=[a.operands[1].imm|b.operands[1].imm<<16 for a,b in zip(code,code[1:])
           if a.mnemonic.startswith('movw') and b.mnemonic.startswith('movt')
           and a.reg_name(a.operands[0].reg)==b.reg_name(b.operands[0].reg)=='r3']
    strides=[i.operands[1].imm for i in code if i.mnemonic.startswith('mov') and len(i.operands)==2
             and i.reg_name(i.operands[0].reg)=='r2']
    loads=[i for i in code if i.mnemonic.startswith('ldrb') and i.op_str.startswith('r0, [r3, #')]
    fields=[i for i in code if i.mnemonic=='ubfx']
    if len(banks)!=1 or len(strides)!=1 or len(loads)!=1 or len(fields)!=int(p['bits']==2):
        raise StockInputError('RAW native storage geometry is ambiguous')
    bits=fields[0].operands[3].imm if fields else 8
    shift=fields[0].operands[2].imm if fields else 0
    if bits!=p['bits']:raise StockInputError('RAW photometry storage width differs')
    return dict(firmware=firmware,firmware_sha256=stock.entry['source']['sha256'],
        input_state=state,photometry_setting=setting,fields=p['setters'],instructions=receipts,
        native_photometry=dict(bits=bits,shift=shift,bank=banks[0],stride=strides[0],
            offset=loads[0].operands[1].mem.disp,extra_choice_required=bits<3,proof=p['codec']),
        scope='Scalar/native setter ABI and storage identity only; no preference persistence, availability result, live sampling or RAW calibration acceptance.')


def generate(out,firmware_id):
    stock=StockInputs(firmware_id);proof=verify(stock)
    out.mkdir(parents=True,exist_ok=True)
    lines=['/* Checked scalar fields; include after ui_input_settings.h. */',
        '#ifndef FM_EXPOSURE_RAW_INPUT_TARGET_H','#define FM_EXPOSURE_RAW_INPUT_TARGET_H',
        f'#define FM_RAW_PHOTOMETRY_SETTING {proof["photometry_setting"]:#x}U',
        f'#define FM_RAW_PHOTOMETRY_PACKED_PREFERENCE {int(proof["native_photometry"]["extra_choice_required"])}']
    for name,pin in proof['fields'].items():
        lines += [f'_Static_assert(__builtin_offsetof(struct shared_ui_input_settings, {name}) == {pin["offset"]:#x}, "RAW scalar {name} offset");',
                  f'_Static_assert(sizeof(((struct shared_ui_input_settings *)0)->{name}) == 4, "RAW scalar {name} native word width");']
    lines.append('#endif')
    (out/'raw_input_target.generated.h').write_text('\n'.join(lines)+'\n')
    (out/'raw-input-target.json').write_text(json.dumps(proof,indent=2)+'\n')
    stock.json(stock.entry['_dir']/'firmware.json')
    mapped=stock.json(registry.unit_path(stock.entry,'mapped','main')/'manifest.json')
    files=[Path(__file__),Path(sys.modules[StockInputs.__module__].__file__),
           Path(sys.modules[FirmwareImage.__module__].__file__),Path(registry.__file__),
           function_bounds.slice_path(stock.entry),
           Path(function_bounds.__file__),
           ROOT/'decomp/mods/targets'/f'{firmware_id}.json',
           *(ROOT/s['file']for s in mapped['sections'])]
    for path in files:stock.inputs[str(path.relative_to(ROOT))]=sha256(path.read_bytes()).hexdigest()
    return stock.inputs


if __name__=='__main__':run_generator(generate)
