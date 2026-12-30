"""Generate the selected body's event carrier extent and UI hold byte."""
from pathlib import Path
from hashlib import sha256
import json
from decomp.mods.lib.session_ui.native_inputs import ROOT,event_contract
from decomp.mods.lib.resources.stock_choice_inputs import run_generator

def generate(out,firmware):
    record,inputs=event_contract(firmware)
    out.mkdir(parents=True,exist_ok=True)
    (out/'session_ui_native.generated.h').write_text(
        '/* Native producer packet, including its two header words. */\n'
        f'#define SESSION_UI_EVENT_BYTES {record["event_bytes"]}u\n'
        '/* The byte of frame_policy that stock\'s UI loop tests before it dispatches. */\n'
        f'#define SESSION_UI_HOLD_OFFSET {record["ui_hold_offset"]:#x}u\n')
    (out/'session_ui_native_proof.generated.json').write_text(json.dumps(record,indent=2)+'\n')
    inputs[str(Path(__file__).relative_to(ROOT))]=sha256(Path(__file__).read_bytes()).hexdigest()
    return inputs

if __name__=='__main__':run_generator(generate)
