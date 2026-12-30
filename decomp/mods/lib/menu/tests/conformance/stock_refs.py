"""Stock X70 1.10 references; routes use the caller's checked native key API.

The optional proof driver loads one strict RustBoard checkpoint. It observes
stock construction returns and completed full LCD copies, and changes only
external ADC/GPIO inputs. No mod, menu/state writes or synthetic UI events.
"""
from __future__ import annotations

import argparse
from collections import deque
import json
from pathlib import Path
import struct
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
SHOOTING = 0xa9cc2c
TABS = 0xa9018c
SETUP = 0xa93fe0
C_REC = 0x15e4f48
ACTIVE = 0xc91c68
CONSTRUCTION_RETURN = 0x19d77d0
KEY_PENDING = 0x93fd0c
RESET = 0xa8e554
GRID_RESOURCE = 0x19caa30
CATALOG_RESOURCE = 0x19f4fa4
RESOURCE_ITEM = 0x19cb708
RESOURCE_WHEN_NOT_BLOCKED = 0x19f7f1c
PIXEL_RESOURCE = 0x19caa44
ALIGNED_PIXEL_RESOURCE = 0x19cb504
RECORD_EVENT_REQUEST = 0x106b530
ERR_NO_CARD = 0x901
NO_CARD_RESOURCE = 0xbc6  # WRN_NOCARD_F; ERR_NO_CARD is an event/error enum.


class StockReferenceError(RuntimeError):
    pass


def word(board, address, size=4):
    data = board.read_memory(address, size, 0)
    if len(data) != size:
        raise StockReferenceError('Truncated stock state read')
    return int.from_bytes(data, 'little')


def state(board):
    from emulator.viewer.x70_110.inputs import current_menu
    menu = current_menu(board)
    return dict(pointer=menu['pointer'], cursor=menu['cursor'],
                active=word(board, ACTIVE), rec=word(board, C_REC, 2),
                depth=word(board, 0xc91c60), menu_id=menu['menu_id'],
                setting_id=menu['setting_id'])


def sd_presence(board):
    """Passive physical CARD_DET and firmware-media readback, never a flag write."""
    controls = [d for d in board.devices if type(d).__name__ == 'BootControls']
    if len(controls) != 1:
        raise StockReferenceError('SD presence requires one stock GPIO owner')
    level = controls[0].gpio_input_pin(12,7)
    options = getattr(board,'_factory_options',{})
    return dict(gpio_port=12,gpio_pin=7,absent_level=1,level=level,present=level==0,
                native_controller=getattr(board,'native_storage_nodes',{}).get('sd-host'),
                factory={k:options.get(k) for k in ('sd_card_profile','sd_card_present')},
                media_status=word(board,0xcca2ec),media_status_address='0xcca2ec')


def animation_snapshot(board):
    """X70 callback state at 184C0C8; frame/duration are unsigned halfwords."""
    base=0x184c0c8
    return dict(address=hex(base),enabled=word(board,base),flags=word(board,base+4),
                duration=word(board,base+0xa,2),mode=word(board,base+0x10),
                repeat=word(board,base+0x14),frame=word(board,base+0x18,2),
                animation_complete=hex(word(board,base+0x24)),callback=hex(word(board,base+0x28)),
                position_x=word(board,base+0x36,2),position_y=word(board,base+0x46,2))


def descriptor_path(board, root, target, *, max_nodes=512):
    """Bounded candidate graph lookup; visibility still needs native input."""
    from emulator.viewer.x70_110.inputs import descriptor
    pending = deque([(root, ())]); seen = set()
    while pending:
        pointer, path = pending.popleft()
        if pointer in seen:
            continue
        if len(seen) >= max_nodes:
            raise StockReferenceError('Stock descriptor graph exceeds bound')
        seen.add(pointer)
        node = descriptor(board, pointer)
        if pointer == target:
            return path
        for child in node['raw_items']:
            if child['child_pointer']:
                pending.append((child['child_pointer'], path + (child['child_pointer'],)))
    raise StockReferenceError(f'Stock descriptor {target:#x} is not below {root:#x}')


def reset_descriptor(board):
    """RESET_CATEGORY's linked descriptor; 92 is a root slot, not node id."""
    from emulator.viewer.x70_110.inputs import descriptor
    setup = descriptor(board, SETUP)
    matches = [c for c in setup['raw_items'] if c['value'] == 160]
    if len(matches) != 1 or not matches[0]['child_pointer']:
        raise StockReferenceError('Unique linked RESET_CATEGORY row unavailable')
    child = matches[0]; node = descriptor(board, child['child_pointer'])
    resource = word(board, setup['handlers_pointer']+32*child['index'])
    if resource != 2320 or node['setting_id'] != 0x58 or node['menu_id'] != 73:
        raise StockReferenceError('Stock RESET identity/resource differs')
    if word(board, 0xb56384+92*4) != node['pointer']:
        raise StockReferenceError('Stock RESET root alias differs')
    if [word(board, node['handlers_pointer']+32*i+4) for i in range(2)] != [2321,2322]:
        raise StockReferenceError('Stock RESET categories differ')
    return dict(node, setup_row=child['index'], resource=resource)


def shooting(walk):
    """Return to the shooting root using actual navigation, never a write."""
    from emulator.viewer.x70_110.inputs import current_menu
    for _ in range(12):
        s = state(walk.board)
        if s['active'] and s['pointer'] == SHOOTING:
            return
        # Stock updates hidden saved-menu state while canceling a remembered
        # popup/card. The same visible REC pointer can legitimately recur
        # before the next MENU opens the shooting root; it is not a cycle.
        if not s['active']:
            walk.key('menu')
        elif s['pointer'] == TABS:
            walk.row(0, kind='tabs')
            walk.key('right', expected=SHOOTING)
        elif current_menu(walk.board)['parent_pointer'] == TABS:
            walk.key('left', expected=TABS, kind='tabs')
        else:
            walk.key('back')
    raise StockReferenceError('Stock shooting-root route exceeds bound')


def setup(walk):
    """Enter the first SETUP tab; raw playback tabs are hidden in REC."""
    from emulator.viewer.x70_110.inputs import descriptor
    if state(walk.board)['active'] and state(walk.board)['pointer'] == SETUP:
        return
    shooting(walk)
    walk.key('left', expected=TABS, kind='tabs')
    tabs = descriptor(walk.board, TABS)['raw_items']
    matches = [c for c in tabs if c['value'] == 0xd0 and c['child_pointer'] == SETUP]
    if len(matches) != 1:
        raise StockReferenceError('Stock first SETUP tab unavailable')
    walk.row(matches[0]['index'], kind='tabs')
    walk.key('right', expected=SETUP)


def reset(walk):
    """Open shooting RESET confirmation, then cancel; never accept reset."""
    setup(walk)
    node = reset_descriptor(walk.board)
    walk.select(node['pointer'])
    walk.key('right', expected=node['pointer'], kind='card', label='reset-options')
    walk.row(0)
    walk.key('right', kind='dialog', label='confirm')
    walk.key('back', kind='card', label='confirm-canceled')
    return node


def confirm_after_three_back(walk):
    """Recheck the original C1 → BACK ×3 → MENU confirmation route."""
    s = state(walk.board)
    if s['pointer'] != 0xa97524 or not s['active']:
        raise StockReferenceError('Confirm control requires the original stock C1 card')
    walk.key('back', label='confirm-back-1')
    walk.key('back', label='confirm-back-2')
    walk.key('back', kind='live', label='confirm-back-3')
    if state(walk.board)['active'] or state(walk.board)['rec'] not in (4,5):
        raise StockReferenceError('Third stock BACK did not complete REC teardown')
    shooting(walk)
    return reset(walk)


def publication_ready(after, publication, returned, *, animation=0):
    """A full background copy during a popup slide is not its final scene."""
    from emulator.viewer.x70_110.render import _drained
    if not publication or not _drained(after) or after['commands_dirty'] or animation:
        return False
    consumed = (after['sender_token'] != 0 and after['sender_token'] == after['consumer_token']
                == after['packet_token'] and after['copied_command']==after['sender_command'])
    if not consumed:
        return False
    if after['tasks']['uilib']['status'] == 0x12:
        return True
    if returned is None:
        return False
    fields = ('menu_pointer','cursor','subcursor','current_page','ui_mode',
              'sender_token','consumer_token','packet_token','sender_command','copied_command')
    return (all(returned[f] == after[f] for f in fields)
            and publication.get('completed_job', 0) > returned['graphics']['started'])


def confirmation_pixels(png):
    """Require stock RESET prompt and OK glyphs, independent of plate palette."""
    from io import BytesIO
    from collections import Counter
    from PIL import Image
    with Image.open(BytesIO(png)) as image:
        rgb=image.convert('RGB')
        for box,minimum in (((150,84,640,166),100),((350,246,420,282),20)):
            crop=rgb.crop(box);raw=crop.tobytes();crop.close()
            colors=Counter(zip(raw[0::3],raw[1::3],raw[2::3])).most_common(2)
            # Both regions exclude borders/footer. Stock's uniform plate is
            # dominant, with a distinct interior glyph colour. Teenage ink
            # is RGB26, not black; eva01's plate is purple, not white.
            if len(colors)!=2 or colors[0][1]<=len(raw)//6 or colors[1][1]<=minimum:
                rgb.close();return False
        rgb.close()
    return True


def no_card_requested(requests, *, after_instructions):
    """An idle NO CARD HUD draw does not prove a new shutter-error request."""
    return any(r['event'] == ERR_NO_CARD and r['instructions'] > after_instructions
               for r in requests)


class NativeProof:
    """Small read-only publication observer, separate from gate policy files."""
    def __init__(self, board, out, *, limit=60_000_000):
        from emulator.viewer.x70_110.session import X70MenuSession
        from decomp.mods.lib.menu.tests.picker_publication import PublicationWitness
        self.board = board; self.out = Path(out); self.out.mkdir(parents=True, exist_ok=True)
        self.limit = limit; self.entries = []; self.returns = []; self.keys = []; self.resources = []
        self.record_requests = []
        self.pressed = None
        self.session = X70MenuSession(board, self.out/'scanout', options=board._factory_options)
        for address, instruction in ((CONSTRUCTION_RETURN, 0xe8bd8818), (KEY_PENDING, 0xe52db004),
                                     (RECORD_EVENT_REQUEST, 0xe92d4818)):
            if word(board, address) != instruction:
                raise StockReferenceError(f'Stock observer instruction differs at {address:#x}')
        self.witness = PublicationWitness(board, (CONSTRUCTION_RETURN, KEY_PENDING, GRID_RESOURCE,
                                                CATALOG_RESOURCE, RESOURCE_ITEM,
                                                RESOURCE_WHEN_NOT_BLOCKED, PIXEL_RESOURCE,
                                                ALIGNED_PIXEL_RESOURCE, RECORD_EVENT_REQUEST), self.observe)
        self.witness.start()

    def observe(self, cpu, core, pc):
        from fujimod.emulator.registers import R0, R2, SP
        from emulator.viewer.x70_110.render import read_render_state
        pc &= ~0x40000000
        if pc in (CONSTRUCTION_RETURN, *self.witness.RETURNS):
            self.returns.append(read_render_state(self.board))
        elif pc == KEY_PENDING:
            event = cpu.reg_read(R0)
            self.keys.append(dict(event=event, instructions=self.board.instructions))
            if event == self.pressed:
                self.session.inputs.release(); self.pressed = None
        elif pc == RECORD_EVENT_REQUEST:
            self.record_requests.append(dict(event=cpu.reg_read(R0), instructions=self.board.instructions))
        elif pc in (GRID_RESOURCE, CATALOG_RESOURCE, RESOURCE_ITEM, RESOURCE_WHEN_NOT_BLOCKED,
                    PIXEL_RESOURCE, ALIGNED_PIXEL_RESOURCE):
            if pc == RESOURCE_ITEM:resource = word(self.board,cpu.reg_read(R0)+4)
            elif pc == ALIGNED_PIXEL_RESOURCE:resource = word(self.board,cpu.reg_read(SP)+8)
            else:resource = cpu.reg_read(R2 if pc in (GRID_RESOURCE,PIXEL_RESOURCE) else R0)
            self.resources.append(dict(resource=resource, instructions=self.board.instructions))

    def advance(self, count):
        self.board.run(count+2*self.board.quantum, pause_after=self.board.instructions+count)
        if self.board.failure:
            raise StockReferenceError(str(self.board.failure))

    def settle(self, before, *, expected=None, row=None, active=None, label=None, required_resources=()):
        from emulator.viewer.x70_110.render import read_render_state, _published, _drained
        from tools.start_setup_viewer import require_running
        fields = ('menu_pointer', 'cursor', 'subcursor', 'current_page', 'ui_mode')
        publication = None
        rejected_frame = None
        while self.board.instructions-before['instructions'] < self.limit:
            after = self.witness.retain_copies(read_render_state(self.board))
            animation = word(self.board, 0x184c0c8)
            # Font construction and the slide can span thousands of samples.
            # Read full LCD/video planes only at a possible completed boundary.
            candidate = _drained(after) and not after['commands_dirty'] and not animation
            if candidate:
                sample = require_running(self.session.sample(pixels=False))
                publication = _published(after, sample, before['virtual_ticks'], before['graphics']['completed'])
            else:
                publication = None
            s = state(self.board)
            returned = next((r for r in reversed(self.returns)
                             if r['instructions'] > before['instructions']
                             and all(r[f] == after[f] for f in fields)), None)
            finished = publication_ready(after, publication, returned, animation=animation)
            context = ((expected is None or s['pointer'] == expected)
                       and (row is None or s['cursor'] == row)
                       and (active is None or s['active'] == active))
            hits = {r['resource'] for r in self.resources if r['instructions'] > before['instructions']}
            context = context and set(required_resources) <= hits
            if label == 'no-card':
                context = context and no_card_requested(self.record_requests,
                                                        after_instructions=before['instructions'])
            if finished and context:
                require_running(self.session.compose_frames())
                png = self.session.png
                frame_key = (after['graphics']['completed'], png)
                if label in ('confirm','reset-confirm') and (frame_key == rejected_frame or not confirmation_pixels(png)):
                    # Requested labels can execute before the selected LCD
                    # contains them. A completed empty plate is not coverage.
                    rejected_frame = frame_key
                    self.advance(min(250_000,self.limit-(self.board.instructions-before['instructions'])))
                    continue
                name = label or f'{len(self.entries):03d}'
                (self.out/(name+'.png')).write_bytes(png)
                entry = dict(label=name, before=before, after=after, state=s, publication=publication,
                             construction_return=returned,
                             animation_state=animation_snapshot(self.board),
                             resources=[r for r in self.resources if r['instructions'] > before['instructions']],
                             record_requests=[r for r in self.record_requests if r['instructions'] > before['instructions']],
                             instructions=self.board.instructions-before['instructions'])
                self.entries.append(entry)
                (self.out/'keys.json').write_text(json.dumps(self.entries, indent=2)+'\n')
                return entry
            # Fine samples once a real full copy exists avoid stepping over
            # the clean boundary between stock's periodic LAST refreshes.
            stride = 16_000 if candidate else 250_000
            self.advance(min(stride, self.limit-(self.board.instructions-before['instructions'])))
        failure = dict(before=before,after=after,state=s,animation=animation,publication=publication,
                       animation_state=animation_snapshot(self.board),
                       construction_return=returned,required_resources=list(required_resources),
                       resources=[r for r in self.resources if r['instructions']>before['instructions']])
        failure['record_requests'] = [r for r in self.record_requests if r['instructions']>before['instructions']]
        (self.out/'failure.json').write_text(json.dumps(failure,indent=2)+'\n')
        require_running(self.session.compose_frames())
        (self.out/'failure.png').write_bytes(self.session.png)
        raise StockReferenceError(f'No completed stock publication: {s}, copy={publication}')

    def key(self, key, *, label=None, kind=None, expected=None, row=None, active=None):
        from emulator.viewer.x70_110.render import read_render_state
        from emulator.viewer.x70_110.inputs import KEY_RECORDS, ALIASES
        before = read_render_state(self.board)
        required = (2321,2322) if label == 'reset-options' else (2331,2332) if label in ('confirm','reset-confirm') else ()
        if active is None and key == 'menu' and not word(self.board, ACTIVE):
            active = 1
        self.pressed = KEY_RECORDS[ALIASES.get(key, key)][0]
        self.session.inputs.press(key)
        try:
            start = self.board.instructions
            while self.pressed is not None and self.board.instructions-start < 1_000_000:
                self.advance(50_000)
            if self.pressed is not None:
                raise StockReferenceError('Stock did not queue the requested ADC key')
            self.advance(1_000_000)
            result = self.settle(before, expected=expected, row=row, active=active, label=label,
                                 required_resources=required)
            result['key'] = key
            print(json.dumps(dict(key=key, state=result['state'], instructions=result['instructions'])), flush=True)
            return result
        finally:
            self.pressed = None; self.session.inputs.release()

    def row(self, index, *, kind=None, label=None):
        from emulator.viewer.x70_110.inputs import current_menu
        for _ in range(70):
            menu = current_menu(self.board)
            if menu['cursor'] == index:
                return
            visible = [i for i,s in enumerate(menu['item_statuses']) if s < 2]
            if menu['pointer'] == TABS and index not in visible:
                # Crossing from shooting tab 4 into SETUP rebuilds visibility
                # and selects raw tab 8. It is hidden before that input.
                self.key('up' if index < menu['cursor'] else 'down', kind=kind)
                continue
            if index not in visible or menu['cursor'] not in visible:
                raise StockReferenceError(f'Stock row {index} is not navigable')
            here, target = visible.index(menu['cursor']), visible.index(index)
            direction = 'up' if (here-target)%len(visible) < (target-here)%len(visible) else 'down'
            self.key(direction, kind=kind)
        raise StockReferenceError(f'Visible stock row {index} unavailable')

    def select(self, target):
        from emulator.viewer.x70_110.inputs import current_menu
        menu = current_menu(self.board)
        candidates = [c['index'] for c in menu['raw_items'] if c['child_pointer'] == target
                      and menu['item_statuses'][c['index']] < 2]
        if not candidates:
            raise StockReferenceError(f'Visible stock child {target:#x} unavailable')
        self.row(candidates[0])

    def capture(self, label):
        (self.out/(label+'.png')).write_bytes(self.session.png)

    def close(self):
        self.witness.stop()


def shutter_notice(walk):
    """Require stock's own ERR_NO_CARD request and WRN_NOCARD_F publication."""
    from tools.drive_afs_shot import AfsShotSession
    from emulator.viewer.x70_110.render import read_render_state
    if state(walk.board)['active'] or state(walk.board)['rec'] not in (4,5):
        raise StockReferenceError('Shutter notice proof requires settled stock REC')
    presence=sd_presence(walk.board)
    (walk.out/'sd-presence.json').write_text(json.dumps(presence,indent=2)+'\n')
    if presence['present']:
        raise StockReferenceError('NO CARD needs a cold card-absent factory (GPIO12/7 high)')
    shutter = AfsShotSession(walk.board)
    before = read_render_state(walk.board)
    stages = []
    for stage, hold in (('half',6_000_000),('full',6_000_000),('half',2_000_000),('released',2_000_000)):
        shutter.set_stage(stage); walk.advance(hold)
        stages.append(dict(stage=stage, state=state(walk.board), keys=shutter.key_records(),
                           sd=sd_presence(walk.board)))
    from emulator.capture_state import collect
    capture=collect(walk.board)
    (walk.out/'shutter.json').write_text(json.dumps(dict(wiring='checked body GPIO edges',stages=stages,
        sd_presence=presence,capture=capture),indent=2,default=str)+'\n')
    return walk.settle(before, label='no-card', required_resources=(NO_CARD_RESOURCE,))




if __name__ == '__main__':
    main()
