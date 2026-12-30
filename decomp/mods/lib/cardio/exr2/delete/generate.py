"""Locate the cancellation byte cleared by the selected stock delete wrapper."""
from hashlib import sha256
import json
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator
from tools.bringup.locators.corpus import Corpus


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    corpus = Corpus(firmware_id)
    name = 'storage_request_delete_path'
    entry = firmware.symbol(name)
    row = firmware.committed_symbol(name)
    if row is None:
        raise StockInputError(firmware_id + ': stock delete wrapper unavailable: ' + name)
    ranges = json.loads(row['other_ranges'])
    slot = firmware.symbol('storage_context_slot')
    candidates = []
    for lo, hi in ranges:
        flow = list(corpus.dataflow(lo, hi - lo))
        for index, (store, before, _) in enumerate(flow):
            if store.mnemonic != 'strb' or len(store.operands) != 2:
                continue
            memory = store.operands[1].mem
            value = before.get(store.reg_name(store.operands[0].reg))
            if not value or value[0] != 0 or memory.index or not 0 <= memory.disp < 0x1000:
                continue
            for load, loaded, _ in reversed(flow[max(0, index - 5):index]):
                if load.mnemonic == 'bl': break
                if load.mnemonic != 'ldr' or load.operands[0].reg != memory.base:
                    continue
                source = load.operands[1]
                if source.type != 3 or source.mem.index:
                    break
                base = loaded.get(load.reg_name(source.mem.base))
                if base and base[0] + source.mem.disp == slot:
                    candidates.append(dict(offset=memory.disp, load=load.address, store=store.address))
                break
    if len(candidates) != 1:
        raise StockInputError('Stock deletion needs one checked context cancellation-byte clear')
    proof = dict(entry=entry, ranges=ranges, cancellation=candidates[0],
        sha256=sha256(b''.join(firmware.read(a, b-a) for a, b in ranges)).hexdigest())
    out.mkdir(parents=True, exist_ok=True)
    (out / 'cardio_delete_target.h').write_text(
        '/* Generated from the selected stock delete request wrapper. */\n'
        f'#define FUJIMOD_CARDIO_DELETE_CANCEL_OFFSET {candidates[0]["offset"]:#x}u\n')
    (out / 'cardio_delete_proof.json').write_text(json.dumps(proof, indent=2) + '\n')
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
