"""Verify the X-T1 5.52 overlay scene dispatch and its 16-byte rows.

This is an X-T1-specific contract. Its four-word rows are not the X70
28-byte event rows handled by :mod:`menu_scenes` and :mod:`event_data`.
"""
from . import menu_layout


FIRMWARE = 'xt1-552'
FIRMWARE_SHA256 = '4cf56ba6abb4298a844422c016289228bb0acce0a2ae2c6755c05fffb38e92db'
SCENE_ROLE = 'UILIB_SUB_SCR_FN_CUSTOMIZE_SETMENU'
SCENE = 314

UNIT = 'overlay46'
RENDERER = 0x01972a14
RENDERER_SIZE = 852
RENDERER_SHA256 = 'f073ee688a12b364e5a9d381db4e247d21e6c76abc87cf692f909daae8850e66'
DISPATCH_START = 0x01972cd4
DISPATCH_SIZE = 0x48
TABLE_BASE = 0x01a644c8
TABLE_STRIDE = 16
CALLBACK = 0x0198c564
CALLBACK_SIZE = 84
CALLBACK_SHA256 = '2bfbe5bd0818e4952e8c1efc3339c31626bbac6a897dd075cd8058221dbb63f8'
ROW_SHA256 = 'ee15548e652f4958a4f432d6a427208850bed5f0ef4604678ab650723d0a4998'

CALLER = 0x01972d68
CALL_SITE = 0x01973174
CALL_SETUP = 0x0197316c

DISPATCH_INSTRUCTIONS = (
    ('bl', '#0x19ecd38'),
    ('mov', 'r5, r0'),
    ('sub', 'r2, r0, #1'),
    ('movw', 'r3, #0x44c8'),
    ('movt', 'r3, #0x1a6'),
    ('ldr', 'r6, [r3, r2, lsl #4]'),
    ('add', 'r2, r3, r2, lsl #4'),
    ('ldr', 'r3, [r2, #4]'),
    ('ldr', 'r4, [r2, #8]'),
    ('cmp', 'r3, #0'),
    ('beq', '#0x1972d04'),
    ('blx', 'r3'),
    ('cmp', 'r6, #0'),
    ('beq', '#0x1972d10'),
    ('blx', 'r6'),
    ('cmp', 'r4, #0'),
    ('beq', '#0x1972d1c'),
    ('blx', 'r4'),
)

# The caller keeps a second table with X70's 28-byte rows: it resolves scenes
# 0x184 and 0x185 by their shared mapped ID and predicate, inline.
COMMAND_START = 0x01973094
COMMAND_BASE = 0x01a66668
COMMAND_STRIDE = 28
COMMAND_DRAW_OFFSET = 8
COMMAND_OFFSET = 24
COMMAND_COUNT = 0x1a4
ALTERNATE_SCENES = (0x184, 0x185)
COMMAND_INSTRUCTIONS = (
    ('sub', 'r3, r6, #0x184'),
    ('uxth', 'r3, r3'),
    ('cmp', 'r3, #1'),
    ('bhi', '#0x197316c'),
    ('sub', 'r3, r6, #1'),
    ('uxth', 'r3, r3'),
    ('cmp', 'r3, #0x1a4'),
    ('bhs', '#0x197313c'),
    ('mov', 'r0, #0'),
    ('mov', 'r1, r0'),
    ('bl', '#0x1971e18'),
    ('movw', 'r4, #0x6668'),
    ('movt', 'r4, #0x1a6'),
    ('sub', 'r3, r6, #1'),
    ('rsb', 'r3, r3, r3, lsl #3'),
    ('add', 'r3, r4, r3, lsl #2'),
    ('ldr', 'r8, [r3, #0x18]'),
)


def locate(corpus):
    """Return byte-backed evidence for the Fn customization scene dispatch.

    The input must be a :class:`Corpus` for the registered X-T1 5.52 image.
    The dispatcher indexes from the value returned by 0x019ecd38; this static
    locator does not establish that routine's context-specific return value or
    runtime reachability. It makes no cross-firmware compatibility claim.
    """
    entry = corpus.entry
    if entry['id'] != FIRMWARE or entry['source']['sha256'] != FIRMWARE_SHA256:
        raise ValueError('X-T1 5.52 scene dispatch requires its registered firmware image')

    enum_values = menu_layout.enum_names(corpus, SCENE_ROLE)
    scene = enum_values.get(SCENE_ROLE)
    if scene != SCENE:
        raise ValueError('Fn customization scene does not have its checked X-T1 ordinal')
    enum_record = next((row for row in reversed(corpus.diagnostics)
                        if row.get('locator') == 'menu_layout.enum_names'
                        and row.get('anchor') == SCENE_ROLE), None)
    if enum_record is None:
        raise ValueError('Fn customization scene enum lacks its locator witness')

    view = corpus.in_unit(UNIT)
    if view.function_ranges(RENDERER) != ((RENDERER, RENDERER + RENDERER_SIZE),):
        raise ValueError('X-T1 scene renderer does not have its checked stock body range')
    renderer = menu_layout.witness(view, RENDERER, RENDERER_SIZE)
    if renderer['sha256'] != RENDERER_SHA256:
        raise ValueError('X-T1 scene renderer bytes differ from stock')

    code = view.instructions(DISPATCH_START, DISPATCH_SIZE)
    if [(ins.mnemonic, ins.op_str) for ins in code] != list(DISPATCH_INSTRUCTIONS):
        raise ValueError('X-T1 scene dispatch control flow differs from stock')
    bases = [item for item in menu_layout.materialized(code)
             if item['register'] == 'r3' and item['condition'] == '']
    if len(bases) != 1 or bases[0]['value'] != TABLE_BASE:
        raise ValueError('X-T1 scene dispatch does not construct its checked table base')

    call_sites = list(view.direct_call_sites(RENDERER))
    if call_sites != [CALL_SITE]:
        raise ValueError('X-T1 scene renderer lacks its unique checked caller')
    caller_entry, _ = view.function_at(CALL_SITE)
    if caller_entry != CALLER:
        raise ValueError('X-T1 scene renderer call site belongs to a different caller')
    caller_code = view.instructions(CALL_SETUP, 12)
    if [(ins.mnemonic, ins.op_str) for ins in caller_code] != [
            ('mov', 'r0, r6'), ('mov', 'r1, sl'), ('bl', '#0x1972a14')]:
        raise ValueError('X-T1 scene renderer caller setup differs from stock')

    row = TABLE_BASE + (scene - 1) * TABLE_STRIDE
    row_words = view.words(row, TABLE_STRIDE // 4)
    if row_words != (CALLBACK, 0, 0, 0):
        raise ValueError('X-T1 scene 314 row differs from its checked stock callbacks')
    row_witness = menu_layout.witness(view, row, TABLE_STRIDE)
    if row_witness['sha256'] != ROW_SHA256:
        raise ValueError('X-T1 scene 314 row bytes differ from stock')
    if view.function_ranges(CALLBACK) != ((CALLBACK, CALLBACK + CALLBACK_SIZE),):
        raise ValueError('X-T1 scene 314 callback does not have its checked body range')
    callback = menu_layout.witness(view, CALLBACK, CALLBACK_SIZE)
    if callback['sha256'] != CALLBACK_SHA256:
        raise ValueError('X-T1 scene 314 callback bytes differ from stock')

    return {
        'firmware': FIRMWARE,
        'firmware_sha256': FIRMWARE_SHA256,
        'unit': UNIT,
        'role': SCENE_ROLE,
        'scene': scene,
        'enum': {key: enum_record[key] for key in ('entry', 'exit', 'function')},
        'renderer': renderer,
        'dispatcher': menu_layout.witness(view, DISPATCH_START, DISPATCH_SIZE),
        'dispatch': {
            'table_base': TABLE_BASE,
            'stride': TABLE_STRIDE,
            'enum_row_index': scene - 1,
            'normalization': {
                'routine': 0x019ecd38,
                'call_site': DISPATCH_START,
                'table_index_expression': 'normalized scene id - 1',
                'scope': 'The enum-derived row is proved; the routine return is context-specific and not proved here',
            },
            'callback_slots_in_call_order': [4, 0, 8],
            'conditional_call_sites': [0x01972d00, 0x01972d0c, 0x01972d18],
        },
        'caller': {
            'entry': CALLER,
            'setup': menu_layout.witness(view, CALL_SETUP, 12),
            'call_site': CALL_SITE,
        },
        'row': row_witness | {'words': list(row_words), 'callback': CALLBACK},
        'callback': callback,
    }


def commands(corpus):
    """Return the checked 28-byte table that gives each scene's UI command.

    Its draw words equal the 16-byte rows' for every scene the ordinary
    renderer draws, so both tables number the same scenes. The firmware has no
    separate getter for the command word.
    """
    proof = locate(corpus)
    view = corpus.in_unit(UNIT)
    code = view.instructions(COMMAND_START, 4 * len(COMMAND_INSTRUCTIONS))
    if [(ins.mnemonic, ins.op_str) for ins in code] != list(COMMAND_INSTRUCTIONS):
        raise ValueError('X-T1 scene command table access differs from stock')
    table = view.words(COMMAND_BASE, COMMAND_COUNT * COMMAND_STRIDE // 4)
    rows = view.words(TABLE_BASE, COMMAND_COUNT * TABLE_STRIDE // 4)
    for index in range(COMMAND_COUNT):
        row = table[index * 7:index * 7 + 7]
        if index + 1 not in ALTERNATE_SCENES and row[COMMAND_DRAW_OFFSET // 4] != rows[index * 4]:
            raise ValueError('X-T1 scene tables disagree on a draw callback')
        if row[COMMAND_OFFSET // 4] > 0xffff:
            raise ValueError('X-T1 scene command exceeds its namespace')
    return dict(address=COMMAND_BASE, count=COMMAND_COUNT, stride=COMMAND_STRIDE, command_offset=COMMAND_OFFSET,
                access=menu_layout.witness(view, COMMAND_START, 4 * len(COMMAND_INSTRUCTIONS)),
                table=menu_layout.witness(view, COMMAND_BASE, COMMAND_COUNT * COMMAND_STRIDE),
                renderer=proof['renderer'])
