"""Private, read-only saved-film observations for the two checked bodies.

The saved request has one native owner. Check both its builder and release
roles here; do not publish a general data binding from these two local uses.
"""
from dataclasses import dataclass
from functools import lru_cache
from hashlib import sha256
import json
from pathlib import Path

from decomp.mods.lib.films.stock_inputs import selected_stock
from tools.bringup.film_observation_inputs import layout as calibration_layout
from tools.bringup.locators.firmware_image import FirmwareImage

CONTRACTS=Path(__file__).with_name('still_film_contracts.json')
CALCULATIONS=('scan_compute_base_coefficients','scan_compute_configuration_matrix',
    'scan_compute_paired_coefficients','scan_compute_blended_curve',
    'scan_serialize_configuration48','scan_compute_export_value')


@dataclass(frozen=True)
class StillObservation:
    options: int
    snapshot_bytes: int
    entries: dict[str,int]


def verify(stock,view,contract):
    firmware=stock.firmware_id
    if contract['schema']!=1 or firmware not in contract['bodies']:
        raise ValueError('No checked still-film observation inputs for '+firmware)
    body=contract['bodies'][firmware]
    if stock.entry['source']['sha256']!=body['firmware_sha256']:
        raise ValueError('Still-film firmware identity changed')
    routines=body['routines']
    for name,row in routines.items():
        if (list(map(list,view.function_ranges(row['address'])))!=row['ranges']
                or row['ranges'][-1][1]-row['address']!=row['size']
                or sha256(view.read(row['address'],row['size'])).hexdigest()!=row['sha256']):
            raise ValueError('Still-film whole routine bytes or ranges changed: '+name)
        if name in CALCULATIONS:
            mapped=stock.rows[name]
            if (stock.symbol(name)!=row['address'] or mapped.get('other_unit','main')!='main'
                    or json.loads(mapped['other_ranges'])!=row['ranges']
                    or mapped['tier'] not in ('identical','same-code','call-site')):
                raise ValueError('Still-film calculation lacks a checked native pair: '+name)

    caller=routines['record_current_process_planes']
    calls=[(at,target,args) for lo,hi in caller['ranges']
        for at,target,args in view.call_arguments(lo,hi-lo)]
    for name,argument in (('build_saved_request','r3'),('record_stage_submit_saved_request','r0')):
        values=[args.get(argument) for at,target,args in calls if target==routines[name]['address']]
        if values!=[body['options']]:
            raise ValueError('Still-film saved-request owner role changed: '+name)
    builder=routines['build_saved_request']['address']
    for offset,expected in ((0x18,('mov','r7, r3')),(0x84,('mov','r0, r7'))):
        instruction,=view.instructions(builder+offset,4)
        if (instruction.mnemonic,instruction.op_str)!=expected:
            raise ValueError('Still-film builder lost its saved-request argument')
    instruction,=view.instructions(builder+0x8c,4)
    if instruction.mnemonic!='bl' or instruction.operands[0].imm!=routines['scan_convert_template']['address']:
        raise ValueError('Still-film template conversion call changed')
    release=routines['record_stage_submit_saved_request']['address']
    instruction,=view.instructions(release+8,4)
    if (instruction.mnemonic,instruction.op_str)!=('ldr','r0, [r0, #0xd8]'):
        raise ValueError('Still-film saved-request release role changed')
    calibration=calibration_layout(firmware)
    instruction,=view.instructions(routines['scan_compute_base_coefficients']['address']+0xb8,4)
    if instruction.mnemonic!='bl' or instruction.operands[0].imm!=calibration.chroma_lookup:
        raise ValueError('Still-film chroma lookup call changed')
    if contract['snapshot_bytes']!=0x400:
        raise ValueError('Still-film observation window changed')
    return StillObservation(body['options'],contract['snapshot_bytes'],
        {name:routines[name]['address'] for name in CALCULATIONS})


@lru_cache(maxsize=2)
def layout(firmware):
    contract=json.loads(CONTRACTS.read_text())
    if firmware not in contract['bodies']:
        raise ValueError('No checked still-film observation inputs for '+firmware)
    return verify(selected_stock(firmware),FirmwareImage(firmware),contract)
