"""Checked film workflow observations; no camera state or firmware is changed."""
from dataclasses import dataclass
from functools import lru_cache
from hashlib import sha256
import json
from pathlib import Path

from decomp.mods.lib.films.stock_inputs import selected_stock
from tools.bringup.locators.firmware_image import FirmwareImage
from tools.bringup.locators.instruction_contract import matched_routine

CONTRACTS=Path(__file__).with_name('film_observation_contracts.json')


@dataclass(frozen=True)
class FilmObservation:
    firmware: str
    options: int
    options_bytes: int
    fields: tuple[int, ...]
    cfg_pointer: int
    cfg_bytes: int
    chroma_entry: int
    chroma_lookup: int


def verify(stock,view,contract):
    firmware=stock.firmware_id
    if contract['schema']!=1 or firmware not in contract['bodies']:
        raise ValueError('No checked film observation inputs for '+firmware)
    body=contract['bodies'][firmware]
    source=contract['bodies']['x70-110']
    if stock.entry['source']['sha256']!=body['firmware_sha256']:
        raise ValueError('Film observation firmware identity changed')
    routines=body['routines']
    importers={'dcfu_import_scan_configuration','dcfu_import_scan_record'}
    for name,row in routines.items():
        if sha256(view.read(row['address'],row['size'])).hexdigest()!=row['sha256']:
            raise ValueError('Film observation routine bytes changed: '+name)
        if name=='initialize_cfgdata_ram':continue
        mapped=stock.rows[name]
        if (stock.symbol(name)!=row['address'] or mapped.get('other_unit','main')!='main'
                or json.loads(mapped['other_ranges'])!=[[row['address'],row['address']+row['size']]]
                or mapped['tier'] not in ({'call-site','identical','same-code'} if name in importers else {'identical','same-code'})):
            raise ValueError('Film observation requires a complete checked routine: '+name)
        if name not in importers:
            reference=source['routines'][name]
            address,_=matched_routine(view,[(row['address'],view.read(row['address'],row['size']))],
                reference['address'],reference['size'])
            if address!=row['address'] or row['size']!=reference['size']:
                raise ValueError('Film observation native role changed: '+name)

    for name in importers:
        row=routines[name]
        calls=list(view.call_arguments(row['address'],row['size']))
        for setter in ('scan_set_option_108','scan_set_option_114'):
            arguments=[args.get('r0') for at,target,args in calls if target==stock.symbol(setter)]
            if arguments!=[body['options']]:
                raise ValueError('Film option importer pointer changed: '+name)
        tail=[args.get('r1') for at,target,args in calls
            if target==stock.symbol('operation_callbacks_apply_record')]
        if tail!=[body['options']+contract['options_bytes']]:
            raise ValueError('Film option header extent changed: '+name)

    for name in ('read_cfgdata_byte','write_cfgdata_byte_ram'):
        row=routines[name]
        references=[address for ins,address in view.load_references(row['address'],row['size'])]
        if references!=[body['cfg_pointer']]:
            raise ValueError('Film calibration RAM pointer changed: '+name)
    row=routines['initialize_cfgdata_ram']
    fills=[args for at,target,args in view.call_arguments(row['address'],row['size'])
        if args.get('r1')==0 and args.get('r2')==body['cfg_bytes']]
    if len(fills)!=1:
        raise ValueError('Film calibration RAM extent changed')

    cal=routines['scan_compute_signed_coefficients']['address']
    loads=view.instructions(cal+0x1bc,12)
    fields=[]
    for ins,destination in zip(loads,('r0','r1','r2')):
        if (ins.mnemonic!='ldr' or len(ins.operands)!=2 or ins.op_str.split(',')[0]!=destination
                or ins.operands[1].type!=3 or ins.reg_name(ins.operands[1].mem.base)!='r4'
                or ins.operands[1].mem.index):
            raise ValueError('Film live-view context field role changed')
        fields.append(ins.operands[1].mem.disp)
    automatic=view.instructions(routines['configuration_set_fieldec']['address']+8,4)[0]
    if (automatic.mnemonic!='str' or automatic.op_str.split(',')[0]!='r1'
            or automatic.operands[1].type!=3 or automatic.reg_name(automatic.operands[1].mem.base)!='r0'):
        raise ValueError('Film automatic-color field role changed')
    marker=view.instructions(routines['scan_set_option_114']['address']+8,4)[0]
    if marker.mnemonic!='add' or marker.op_str.split(',')[:2]!=['r0',' r0'] or marker.operands[2].type!=2:
        raise ValueError('Film marker field role changed')
    derived=dict(color=fields[0],kind=fields[1],automatic=automatic.operands[1].mem.disp,
        film=fields[2],marker=marker.operands[2].imm)
    if derived!=contract['fields']:
        raise ValueError('Film context field declaration differs from native instructions')
    lookup=view.instructions(cal+0xc8,4)[0]
    if lookup.mnemonic!='bl' or lookup.operands[0].imm!=routines['scan_compute_four_key_values']['address']:
        raise ValueError('Film live-view lookup call changed')
    return FilmObservation(firmware,body['options'],contract['options_bytes'],
        tuple(derived[k] for k in ('color','kind','automatic','film','marker')),
        body['cfg_pointer'],body['cfg_bytes'],cal,routines['scan_compute_four_key_values']['address'])


@lru_cache(maxsize=2)
def layout(firmware):
    contract=json.loads(CONTRACTS.read_text())
    if firmware not in contract['bodies']:
        raise ValueError('No checked film observation inputs for '+firmware)
    return verify(selected_stock(firmware),FirmwareImage(firmware),contract)
