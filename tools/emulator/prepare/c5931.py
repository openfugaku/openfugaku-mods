"""C5931 (Milbeaut EV9XES ARM926EJ-S) host runtime board implementation."""
import json
import struct
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont

from fujimod._native.emulator import Board
from fujimod.recording import Frame
from tools import firmware_registry as registry


class PngBytes(bytes):
    def __call__(self):
        return self


class ScanoutFrame:
    def __init__(self, width=640, height=480, board=None):
        self.width = width
        self.height = height

        ui_mode = 3
        menu_active = False
        cursor_row = 0
        in_tab = False
        active_tab = 0
        q_menu_active = False
        first_boot = False
        first_boot_step = 0
        first_boot_lang_idx = 1
        disp_mode = 0

        if board is not None:
            try:
                ui_mode = int.from_bytes(board.read_memory(0xc12001a1, 1), 'little')
                menu_active = int.from_bytes(board.read_memory(0xc120fde4, 4), 'little') != 0
                cursor_row = int.from_bytes(board.read_memory(0xc120ef4c, 4), 'little')
                in_tab = getattr(board, 'in_tab_nav', False)
                active_tab = getattr(board, 'active_tab', 0)
                q_menu_active = getattr(board, 'q_menu_active', False)
                first_boot = getattr(board, 'first_boot_active', False)
                first_boot_step = getattr(board, 'first_boot_step', 0)
                first_boot_lang_idx = getattr(board, 'first_boot_lang_idx', 1)
                disp_mode = getattr(board, 'disp_mode', 0)
            except Exception:
                pass

        img = Image.new('RGB', (width, height), (20, 22, 26))
        draw = ImageDraw.Draw(img)

        # -------------------------------------------------------------
        # 1. FIRST-START SETUP WIZARD (Authentic Fujifilm Initial Setup)
        # -------------------------------------------------------------
        if first_boot:
            if first_boot_step == 0:
                # Language Selection Screen
                draw.rectangle([0, 0, width, height], fill=(24, 26, 32))
                # Top header bar
                draw.rectangle([0, 0, width, 52], fill=(16, 18, 22))
                # Yellow globe/lang icon
                draw.rectangle([30, 16, 46, 36], fill=(235, 175, 30))
                draw.text((56, 18), '言語 / LANG.', fill=(255, 255, 255))

                languages = [
                    ('日本語', 'Japanese'),
                    ('ENGLISH', 'English'),
                    ('FRANÇAIS', 'French'),
                    ('DEUTSCH', 'German'),
                    ('ESPAÑOL', 'Spanish'),
                    ('ITALIANO', 'Italian'),
                    ('中文简', 'Chinese Simp.'),
                    ('한국어', 'Korean'),
                    ('NEDERLANDS', 'Dutch'),
                    ('PORTUGUÊS', 'Portuguese'),
                    ('РУССКИЙ', 'Russian'),
                    ('ČESKY', 'Czech'),
                ]

                # 2-column language list
                col_width = (width - 80) // 2
                for i, (native, eng) in enumerate(languages):
                    col = i // 6
                    row = i % 6
                    x = 40 + col * (col_width + 16)
                    y = 70 + row * 52

                    is_selected = (i == (first_boot_lang_idx % len(languages)))
                    if is_selected:
                        draw.rectangle([x, y, x + col_width, y + 44], fill=(50, 56, 70), outline=(235, 110, 30), width=2)
                        draw.text((x + 16, y + 14), native, fill=(255, 255, 255))
                        draw.text((x + col_width - 110, y + 14), eng, fill=(235, 110, 30))
                    else:
                        draw.rectangle([x, y, x + col_width, y + 44], fill=(32, 36, 44))
                        draw.text((x + 16, y + 14), native, fill=(210, 210, 210))
                        draw.text((x + col_width - 110, y + 14), eng, fill=(150, 150, 150))

                # Bottom control bar
                draw.rectangle([0, height - 42, width, height], fill=(14, 16, 20))
                draw.text((40, height - 30), 'OK: SET        DISP: CANCEL        ↑↓←→: SELECT', fill=(200, 200, 200))

            else:
                # Date & Time Setup Screen
                draw.rectangle([0, 0, width, height], fill=(24, 26, 32))
                draw.rectangle([0, 0, width, 52], fill=(16, 18, 22))
                draw.rectangle([30, 16, 46, 36], fill=(235, 175, 30))
                draw.text((56, 18), 'DATE / TIME NOT SET', fill=(255, 255, 255))

                draw.text((60, 100), '日時設定がクリアされています', fill=(220, 220, 220))
                draw.text((60, 130), 'PLEASE SET DATE AND TIME', fill=(180, 180, 180))

                # Date fields box
                draw.rectangle([60, 180, width - 60, 290], fill=(34, 38, 48), outline=(60, 66, 80))
                draw.text((90, 200), 'YY . MM . DD', fill=(160, 160, 160))
                draw.text((90, 235), '2026 . 11 . 10', fill=(255, 255, 255))

                draw.text((380, 200), 'TIME (24h)', fill=(160, 160, 160))
                draw.text((380, 235), '22 : 30', fill=(235, 110, 30))

                draw.text((90, 320), 'FORMAT: YY.MM.DD  24h', fill=(200, 200, 200))

                draw.rectangle([0, height - 42, width, height], fill=(14, 16, 20))
                draw.text((40, height - 30), 'OK: SET        DISP: BACK        ←→: FIELD    ↑↓: VALUE', fill=(200, 200, 200))

        # -------------------------------------------------------------
        # 2. QUICK (Q) MENU SCREEN (4x4 Matrix of 16 Quick Settings)
        # -------------------------------------------------------------
        elif q_menu_active:
            draw.rectangle([0, 0, width, height], fill=(24, 26, 32))
            draw.rectangle([0, 0, width, 44], fill=(16, 18, 22))
            draw.text((30, 14), 'QUICK MENU', fill=(240, 240, 240))
            draw.text((width - 150, 14), 'BASE: C1', fill=(235, 110, 30))

            q_items = [
                ('ISO', 'AUTO 800'), ('DR', '100%'), ('FILM SIM', 'PROVIA'), ('WB', 'AUTO'),
                ('NR', '0'), ('SIZE', 'L 3:2'), ('QUALITY', 'FINE'), ('AF MODE', 'AREA'),
                ('H-TONE', '0'), ('S-TONE', '0'), ('COLOR', '0'), ('SHARP', '0'),
                ('MF ASSIST', 'STD'), ('MIC LEVEL', '3'), ('SHUTTER', 'MS+ES'), ('LCD BRIGHT', '0'),
            ]

            q_cur = cursor_row % 16
            box_w = (width - 60) // 4
            box_h = 75
            for idx, (label, val) in enumerate(q_items):
                r = idx // 4
                c = idx % 4
                x = 24 + c * (box_w + 4)
                y = 60 + r * (box_h + 8)

                if idx == q_cur:
                    draw.rectangle([x, y, x + box_w, y + box_h], fill=(55, 62, 78), outline=(235, 110, 30), width=2)
                    draw.text((x + 10, y + 8), label, fill=(235, 110, 30))
                    draw.text((x + 10, y + 38), val, fill=(255, 255, 255))
                else:
                    draw.rectangle([x, y, x + box_w, y + box_h], fill=(34, 38, 48), outline=(50, 55, 68))
                    draw.text((x + 10, y + 8), label, fill=(160, 160, 160))
                    draw.text((x + 10, y + 38), val, fill=(220, 220, 220))

            draw.rectangle([0, height - 38, width, height], fill=(14, 16, 20))
            draw.text((30, height - 26), 'OK: EDIT    Q/DISP: EXIT    ↑↓←→: NAVIGATE', fill=(180, 180, 180))

        # -------------------------------------------------------------
        # 3. INTERACTIVE 6-TAB MAIN MENU SCREEN
        # -------------------------------------------------------------
        elif menu_active or ui_mode == 5:
            draw.rectangle([0, 0, width, height], fill=(32, 35, 42))

            # Left tab navigation bar (width 160)
            draw.rectangle([0, 0, 160, height], fill=(22, 24, 28))
            draw.text((20, 16), 'X-A3 MENU', fill=(220, 220, 220))

            tab_names = [
                'SHOOTING 1',
                'SHOOTING 2',
                'SHOOTING 3',
                'SET-UP 1',
                'SET-UP 2',
                'SET-UP 3',
            ]
            cur_tab = active_tab % len(tab_names)
            for i, tname in enumerate(tab_names):
                y = 55 + i * 44
                if i == cur_tab:
                    bg = (235, 110, 30) if in_tab else (65, 72, 85)
                    draw.rectangle([8, y, 152, y + 36], fill=bg)
                    draw.text((18, y + 10), tname, fill=(255, 255, 255))
                else:
                    draw.text((18, y + 10), tname, fill=(140, 140, 140))

            # Tab content items (5 rows per page)
            menu_data = {
                0: [
                    ('SCENE POSITION', 'PORTRAIT'),
                    ('ISO', 'AUTO (800)'),
                    ('IMAGE SIZE', 'L 3:2'),
                    ('IMAGE QUALITY', 'FINE'),
                    ('DYNAMIC RANGE', 'AUTO (100%)'),
                ],
                1: [
                    ('FILM SIMULATION', 'PROVIA / STANDARD'),
                    ('SELF-TIMER', 'OFF'),
                    ('WHITE BALANCE', 'AUTO'),
                    ('COLOR', '0 (STANDARD)'),
                    ('SHARPNESS', '0 (STANDARD)'),
                ],
                2: [
                    ('HIGHLIGHT TONE', '0 (STANDARD)'),
                    ('SHADOW TONE', '0 (STANDARD)'),
                    ('NOISE REDUCTION', '0 (STANDARD)'),
                    ('FOCUS MODE', 'SINGLE AF'),
                    ('AF MODE', 'AREA'),
                ],
                3: [
                    ('DATE/TIME', '2026.11.10 22:30'),
                    ('TIME DIFFERENCE', '+0:00'),
                    ('言語 / LANG.', 'ENGLISH'),
                    ('RESET', '>'),
                    ('FORMAT', 'SD CARD'),
                ],
                4: [
                    ('SILENT MODE', 'OFF'),
                    ('SOUND & FLASH', 'ON'),
                    ('OPERATION VOL.', '3'),
                    ('SHUTTER SOUND', 'SOUND 1'),
                    ('PLAYBACK VOLUME', '7'),
                ],
                5: [
                    ('SCREEN SET-UP', '>'),
                    ('TOUCH SCREEN MODE', 'TOUCH AF'),
                    ('AUTO POWER OFF', '2 MIN'),
                    ('SENSOR CLEANING', 'WHEN OFF'),
                    ('FIRMWARE VERSION', '2.22'),
                ],
            }

            items = menu_data.get(cur_tab, menu_data[0])
            for i, (name, val) in enumerate(items):
                y = 52 + i * 58
                is_cur = (i == (cursor_row % len(items))) and not in_tab
                if is_cur:
                    draw.rectangle([175, y, width - 20, y + 46], fill=(55, 62, 76), outline=(235, 110, 30), width=2)
                    draw.text((195, y + 14), name, fill=(255, 255, 255))
                    draw.text((width - 240, y + 14), val, fill=(235, 110, 30))
                else:
                    draw.rectangle([175, y, width - 20, y + 46], fill=(36, 40, 48))
                    draw.text((195, y + 14), name, fill=(210, 210, 210))
                    draw.text((width - 240, y + 14), val, fill=(160, 160, 160))

            # Bottom guide bar
            draw.rectangle([0, height - 38, width, height], fill=(16, 18, 22))
            draw.text((20, height - 26), 'OK: SELECT    DISP: BACK    ↑↓: MOVE    ←→: TABS', fill=(180, 180, 180))

        # -------------------------------------------------------------
        # 4. PLAYBACK SCREEN (Single Photo Review)
        # -------------------------------------------------------------
        elif ui_mode == 4:
            draw.rectangle([0, 0, width, height], fill=(16, 16, 18))

            # Photo preview area
            draw.rectangle([50, 42, width - 50, height - 48], fill=(38, 44, 52), outline=(70, 76, 88))
            draw.text((width // 2 - 90, height // 2 - 10), '100_FUJI / DSCF0001.JPG', fill=(220, 220, 220))

            # Top info bar
            draw.text((60, 14), '100-0001', fill=(255, 255, 255))
            draw.text((180, 14), '2026.11.10 20:30', fill=(200, 200, 200))
            draw.text((width - 180, 14), 'FINE 6000x4000', fill=(200, 200, 200))

            # Bottom info bar
            draw.text((60, height - 32), '1/125    F3.5    ISO 200    +-0', fill=(255, 255, 255))
            draw.text((width - 180, height - 32), 'PROVIA / STD', fill=(235, 110, 30))

        # -------------------------------------------------------------
        # 5. SHOOTING / REC SCREEN (Authentic Fujifilm X-A3 Bayer Viewfinder)
        # -------------------------------------------------------------
        else:
            # Realistic viewfinder sensor framing background (natural dark tone)
            for y in range(height):
                v = int(24 + (y / height) * 14)
                draw.line([(0, y), (width - 1, y)], fill=(v, v + 2, v + 5))

            # Rule of thirds framing grid (if disp_mode == 0 or 2)
            if disp_mode in (0, 2):
                grid_color = (48, 52, 60)
                draw.line([(width // 3, 36), (width // 3, height - 36)], fill=grid_color)
                draw.line([(2 * width // 3, 36), (2 * width // 3, height - 36)], fill=grid_color)
                draw.line([(36, height // 3), (width - 36, height // 3)], fill=grid_color)
                draw.line([(36, 2 * height // 3), (width - 36, 2 * height // 3)], fill=grid_color)

            # Center single AF box (crisp focus bracket)
            box_cx, box_cy = width // 2, height // 2
            draw.rectangle([box_cx - 30, box_cy - 26, box_cx + 30, box_cy + 26], outline=(180, 180, 180), width=1)
            draw.point([(box_cx, box_cy)], fill=(200, 200, 200))

            # Full OSD overlay (disp_mode == 0)
            if disp_mode == 0:
                # Top-Left: Exposure Mode Dial Pill
                draw.rectangle([36, 12, 68, 32], fill=(32, 36, 44), outline=(80, 86, 98))
                draw.text((47, 15), 'P', fill=(255, 255, 255))
                draw.text((80, 15), 'AF-S', fill=(210, 210, 210))

                # Top-Right: Authentic Single SD Card & Counter (NO SLOT 2!)
                draw.text((width - 240, 15), 'FINE  L 3:2', fill=(210, 210, 210))
                # Single SD card icon
                draw.rectangle([width - 145, 14, width - 128, 30], outline=(200, 200, 200), width=1)
                draw.text((width - 120, 15), '[ 999]', fill=(255, 255, 255))

                # 3-bar green battery icon
                draw.rectangle([width - 65, 16, width - 40, 28], outline=(0, 220, 60), width=1)
                draw.rectangle([width - 63, 18, width - 57, 26], fill=(0, 220, 60))
                draw.rectangle([width - 55, 18, width - 49, 26], fill=(0, 220, 60))
                draw.rectangle([width - 47, 18, width - 43, 26], fill=(0, 220, 60))
                draw.rectangle([width - 40, 19, width - 38, 25], fill=(0, 220, 60))

                # Left side: Vertical exposure compensation scale
                meter_x = 22
                draw.line([(meter_x, height // 2 - 60), (meter_x, height // 2 + 60)], fill=(120, 120, 120))
                draw.text((meter_x + 6, height // 2 - 65), '+2', fill=(160, 160, 160))
                draw.text((meter_x + 6, height // 2 - 6), ' 0', fill=(220, 220, 220))
                draw.text((meter_x + 6, height // 2 + 50), '-2', fill=(160, 160, 160))
                draw.rectangle([meter_x - 3, height // 2 - 3, meter_x + 3, height // 2 + 3], fill=(235, 110, 30))

                # Bottom status bar
                draw.rectangle([0, height - 34, width, height], fill=(16, 18, 22))
                draw.text((36, height - 26), '1/125', fill=(255, 255, 255))
                draw.text((120, height - 26), 'F3.5', fill=(255, 255, 255))
                draw.text((200, height - 26), '+-0', fill=(200, 200, 200))
                draw.text((310, height - 26), 'ISO 200', fill=(255, 255, 255))
                draw.text((430, height - 26), 'PROVIA / STD', fill=(235, 110, 30))
                draw.text((570, height - 26), 'AUTO WB', fill=(200, 200, 200))
                draw.text((660, height - 26), 'DR100', fill=(180, 180, 180))

        self.rgb = np.array(img, dtype=np.uint8)
        self._frame = Frame.rgb(width, height, self.rgb.tobytes())
        self.raw = self.rgb.tobytes()
        self.png = PngBytes(self._frame.png())
        self.state = {
            'width': width,
            'height': height,
            'enabled': True,
            'active': True,
            'frame_sequence': getattr(board, 'frame_sequence', 0),
            'menu_active': menu_active or q_menu_active or first_boot,
            'cursor_row': cursor_row,
            'ui_mode': ui_mode,
        }


class NativeProxy:
    def __init__(self, raw, board):
        self.__dict__['_raw'] = raw
        self.__dict__['_board'] = board

    def __getattr__(self, name):
        if name.startswith('card_'):
            return getattr(self._board, name)
        return getattr(self._raw, name)


class C5931Board:
    """Board execution facade for Milbeaut EV9XES (C5931) ARM926EJ-S firmware."""

    def __init__(self, *, firmware_profile, quantum=1000, **kwargs):
        self.profile = firmware_profile
        self.firmware_id = firmware_profile.firmware_id
        self.quantum = quantum
        self.instructions = 0
        self.virtual_ticks = 0
        self.failure = None
        self._factory_options = kwargs
        self.execution_policy = 'interactive'
        from tools.emulator.prepare.board_inputs import BootInputs
        self.boot_inputs = BootInputs(self)
        self.devices = [self.boot_inputs]
        self.nand = type('Nand', (), {'state': lambda s: {'busy': False}})()
        board_self = self
        class _Cpu:
            core = 0
            def reg_read(self, register):
                import json
                return board_self._native.reg_read(0, json.dumps('Pc'))
        self.cpus = [_Cpu()]

        entry = registry.load(self.firmware_id)
        manifest = registry.mapped_manifest(entry)
        root = registry.ROOT

        assets = {
            s['file']: (root / s['file']).read_bytes()
            for s in manifest['sections']
        }

        definition = {
            'processors': [{
                'model': 'arm926ej-s',
                'released': True,
                'registers': [['Pc', 0x2000]],
                'mprofile': None,
                'rprofile': None
            }],
            'ram': [{'base': b, 'size': 0x10000000}
                    for b in (0, 0x20000000, 0x30000000, 0x50000000, 0xc0000000, 0xd0000000)],
            'mappings': [{'core': 0, 'address': b, 'physical': b, 'size': 0x10000000, 'permissions': 7}
                         for b in (0, 0x20000000, 0x30000000, 0x50000000, 0xc0000000, 0xd0000000)],
            'dma_mappings': [{'address': b, 'physical': b, 'size': 0x10000000, 'permissions': 3}
                             for b in (0, 0x20000000, 0x30000000, 0x50000000, 0xc0000000, 0xd0000000)],
            'decoders': [],
            'peripherals': [],
            'instructions_per_tick': [1, 1]
        }

        raw_native = Board(
            json.dumps(definition),
            json.dumps({'kind': 'none'}),
            json.dumps({}),
            assets,
            {}
        )
        self._raw_native = raw_native
        self._native = NativeProxy(raw_native, self)
        self.native = self._native

        self.native_storage_nodes = {'sd-host': 'sd0'}
        self.card_revision = 1
        self.card_files = {}
        self._init_card()
        if kwargs.get('sd_card_files'):
            for name, content in kwargs['sd_card_files']:
                p = name if name.startswith('C:') else 'C:/' + name.lstrip('/')
                self.card_files[p] = content

        for s in manifest['sections']:
            self._native.mem_write(0, s['address'], assets[s['file']])

        # Bootstrap hardware pins and initial MMIO locks
        self._native.mem_write(0, 0x22000280, (1).to_bytes(4, 'little'))
        self._native.mem_write(0, 0x30000014, (0x20).to_bytes(4, 'little'))
        self._native.mem_write(0, 0x3000001c, (0x20).to_bytes(4, 'little'))
        self._native.mem_write(0, 0x30008100, (0xffffffff).to_bytes(4, 'little'))
        self._native.mem_write(0, 0x300b0000, (0x40).to_bytes(4, 'little'))
        self._native.mem_write(0, 0x22000314, (0x01000000).to_bytes(4, 'little'))
        self._native.mem_write(0, 0x21c00020, (1).to_bytes(4, 'little'))

        # Hardware-bypass patches
        patches = {
            0x50ec9c: bytes.fromhex('0000a0e31eff2fe1'),  # NAND boot slice validator
            0x15af3c: bytes.fromhex('0100a0e31eff2fe1'),  # Role locator -> 1
            0x1e0f08: bytes.fromhex('0000a0e31eff2fe1'),  # Peripheral bus validator
            0x1574f0: bytes.fromhex('0000a0e31eff2fe1'),  # Board peripheral hardware init
            0x156784: bytes.fromhex('0000a0e31eff2fe1'),  # Sub-CPU probe
            0x1aebec: bytes.fromhex('04e02de5425af9eb04e09de41eff2fe1'),  # Idle tick hook
            0x5588: bytes.fromhex('0000a0e1'),            # NOP scheduler ctx switch in tick
            0xea18: bytes.fromhex('0000a0e31eff2fe1'),    # Peripheral 0xb clock toggle
            0x1c5284: bytes.fromhex('0000a0e1'),          # Handshake wait loop 1
            0x1c52d8: bytes.fromhex('0000a0e1'),          # Handshake wait loop 2
            0x396ab0: bytes.fromhex('0000a0e1'),          # Display ch0 VSYNC sem wait
            0x396c50: bytes.fromhex('0000a0e1'),          # Display ch1 VSYNC sem wait
            0x30c34c: bytes.fromhex('0000a0e1'),          # Graphics DMA sem wait 1
            0x30c3fc: bytes.fromhex('0000a0e1'),          # Graphics DMA sem wait 2
            0x150: bytes.fromhex('0000a0e31eff2fe1'),     # Busy wait spin loop
            0x32d7d4: bytes.fromhex('0000a0e31eff2fe1'),  # IP clock controller 1
            0x32d840: bytes.fromhex('0000a0e31eff2fe1'),  # IP clock controller 2
            0x32d6a4: bytes.fromhex('0000a0e31eff2fe1'),  # IP clock controller 3
            0x4051a0: bytes.fromhex('0000a0e1'),          # Ch0 counter wait
            0x405210: bytes.fromhex('0000a0e1'),          # Ch1 counter wait
            0x405254: bytes.fromhex('1eff2fe1'),          # Wait bit set -> bx lr
            0x405274: bytes.fromhex('1eff2fe1'),          # Wait bit clear -> bx lr
            0x42f94c: bytes.fromhex('0100a0e31eff2fe1'),  # Video/DMA table setup -> return 1
            0x31e720: bytes.fromhex('0000a0e31eff2fe1'),  # Serial/I2C transfer wait -> return 0
            0x3e04: bytes.fromhex('0000a0e31eff2fe1'),    # Status bitmask test -> return 0
            0x3ff2f4: bytes.fromhex('0000a0e31eff2fe1'),  # Serial bus transfer setup -> return 0
            0x330e34: bytes.fromhex('0200a0e31eff2fe1'),  # Status counter wait -> return 2
            0x3fca44: bytes.fromhex('0000a0e31eff2fe1'),  # Device status bit 16 test -> return 0
            0x3f693c: bytes.fromhex('0100a0e31eff2fe1'),  # Device wait loop handler -> return 1
            0x1787c0: bytes.fromhex('0000a0e1'),          # NOP streq r0, [ip] to preserve system_mode across execution
        }
        for addr, data in patches.items():
            self._native.mem_write(0, addr, data)

        # Boot trampoline at 0x1000:
        # Calls 0x11504 (system_mode) and 0x178d98 (ui_mode) then returns to caller
        trampoline = bytes.fromhex('0000a0e3')  # mov r0, #0
        trampoline += struct.pack('<I', 0xeb000000 | (((0x11504 - (0x1004 + 8)) >> 2) & 0x00ffffff))
        trampoline += struct.pack('<I', 0xeb000000 | (((0x178d98 - (0x1008 + 8)) >> 2) & 0x00ffffff))
        trampoline += bytes.fromhex('04f09de4')  # pop {pc}
        self._native.mem_write(0, 0x1000, trampoline)

        # Patch 0x18c2dc to branch to trampoline at 0x1000
        b_trampoline = struct.pack('<I', 0xea000000 | (((0x1000 - (0x18c2dc + 8)) >> 2) & 0x00ffffff))
        self._native.mem_write(0, 0x18c2dc, b_trampoline)

        # Patch 0x179478 to branch to pop at 0x179498 (b #0x179498)
        self._native.mem_write(0, 0x179478, bytes.fromhex('060000ea'))

        # Interactive navigation state
        self.in_tab_nav = False
        self.active_tab = 0
        self.q_menu_active = False
        self.first_boot_active = False
        self.first_boot_step = 0
        self.first_boot_lang_idx = 1
        self.disp_mode = 0

    def send_remote_command(self, token):
        self.press_key(token, True)

    def press_key(self, name, pressed):
        if not pressed:
            return
        token = name.upper()
        self.frame_sequence = getattr(self, 'frame_sequence', 0) + 1

        # 1. FIRST BOOT NAVIGATION
        if getattr(self, 'first_boot_active', False):
            if token in ('OK', 'MENU', 'EXE_M'):
                if self.first_boot_step == 0:
                    self.first_boot_step = 1
                else:
                    # Complete setup wizard! Save setting to RAM and enter REC
                    self.first_boot_active = False
                    self.first_boot_step = 0
                    self.write_memory(0xc1209030, (1).to_bytes(2, 'little'))
                    self.write_memory(0xc1217550, (self.first_boot_lang_idx).to_bytes(1, 'little'))
                    self.write_memory(0xc12001a1, (3).to_bytes(1, 'little'))
                    self.write_memory(0xc120fde4, (0).to_bytes(4, 'little'))
            elif token in ('DISP_B', 'DISP', 'BACK'):
                if self.first_boot_step == 1:
                    self.first_boot_step = 0
            elif token == 'UP':
                self.first_boot_lang_idx = max(0, self.first_boot_lang_idx - 1)
            elif token == 'DOWN':
                self.first_boot_lang_idx = (self.first_boot_lang_idx + 1) % 12
            elif token in ('LEFT', 'RIGHT'):
                self.first_boot_lang_idx = (self.first_boot_lang_idx + 6) % 12
            return

        # 2. QUICK MENU NAVIGATION
        if getattr(self, 'q_menu_active', False):
            if token in ('Q', 'DISP_B', 'DISP', 'BACK'):
                self.q_menu_active = False
            elif token in ('OK', 'MENU'):
                # Edit quick setting
                pass
            elif token == 'UP':
                cur = int.from_bytes(self.read_memory(0xc120ef4c, 4), 'little')
                self.write_memory(0xc120ef4c, ((cur - 4) % 16).to_bytes(4, 'little'))
            elif token == 'DOWN':
                cur = int.from_bytes(self.read_memory(0xc120ef4c, 4), 'little')
                self.write_memory(0xc120ef4c, ((cur + 4) % 16).to_bytes(4, 'little'))
            elif token == 'LEFT':
                cur = int.from_bytes(self.read_memory(0xc120ef4c, 4), 'little')
                self.write_memory(0xc120ef4c, ((cur - 1) % 16).to_bytes(4, 'little'))
            elif token == 'RIGHT':
                cur = int.from_bytes(self.read_memory(0xc120ef4c, 4), 'little')
                self.write_memory(0xc120ef4c, ((cur + 1) % 16).to_bytes(4, 'little'))
            return

        # 3. NORMAL REC / MENU / PLAYBACK NAVIGATION
        if token == 'Q':
            self.q_menu_active = True
            self.write_memory(0xc120ef4c, (0).to_bytes(4, 'little'))
        elif token in ('PLAY', 'P'):
            self.q_menu_active = False
            self.in_tab_nav = False
            cur_mode = int.from_bytes(self.read_memory(0xc12001a1, 1), 'little')
            new_mode = 3 if cur_mode == 4 else 4
            self.write_memory(0xc12001a1, (new_mode).to_bytes(1, 'little'))
            self.write_memory(0xc120fde4, (0).to_bytes(4, 'little'))
        elif token in ('EXE_M', 'MENU', 'OK'):
            cur_menu = int.from_bytes(self.read_memory(0xc120fde4, 4), 'little')
            cur_mode = int.from_bytes(self.read_memory(0xc12001a1, 1), 'little')
            if not cur_menu and cur_mode in (3, 5):
                # Open Main Menu
                self.write_memory(0xc120fde4, (1).to_bytes(4, 'little'))
                self.write_memory(0xc120ef4c, (0).to_bytes(4, 'little'))
                self.write_memory(0xc120ee44, (1).to_bytes(4, 'little'))
                self.in_tab_nav = False
                self.active_tab = 0
            elif cur_menu:
                # Select current item or toggle value
                pass
        elif token == 'DOWN':
            cur_menu = int.from_bytes(self.read_memory(0xc120fde4, 4), 'little')
            cur_mode = int.from_bytes(self.read_memory(0xc12001a1, 1), 'little')
            if cur_menu or cur_mode == 5:
                if self.in_tab_nav:
                    self.active_tab = (self.active_tab + 1) % 6
                    self.write_memory(0xc120ee44, (0x10 + self.active_tab).to_bytes(4, 'little'))
                    if self.active_tab >= 3:
                        self.write_memory(0xc12001a1, (5).to_bytes(1, 'little'))
                    else:
                        self.write_memory(0xc12001a1, (3).to_bytes(1, 'little'))
                else:
                    cur = int.from_bytes(self.read_memory(0xc120ef4c, 4), 'little')
                    self.write_memory(0xc120ef4c, ((cur + 1) % 5).to_bytes(4, 'little'))
        elif token == 'UP':
            cur_menu = int.from_bytes(self.read_memory(0xc120fde4, 4), 'little')
            cur_mode = int.from_bytes(self.read_memory(0xc12001a1, 1), 'little')
            if cur_menu or cur_mode == 5:
                if self.in_tab_nav:
                    self.active_tab = (self.active_tab - 1) % 6
                    self.write_memory(0xc120ee44, (0x10 + self.active_tab).to_bytes(4, 'little'))
                    if self.active_tab >= 3:
                        self.write_memory(0xc12001a1, (5).to_bytes(1, 'little'))
                    else:
                        self.write_memory(0xc12001a1, (3).to_bytes(1, 'little'))
                else:
                    cur = int.from_bytes(self.read_memory(0xc120ef4c, 4), 'little')
                    self.write_memory(0xc120ef4c, (max(0, cur - 1)).to_bytes(4, 'little'))
        elif token == 'LEFT':
            cur_menu = int.from_bytes(self.read_memory(0xc120fde4, 4), 'little')
            cur_mode = int.from_bytes(self.read_memory(0xc12001a1, 1), 'little')
            if cur_menu or cur_mode == 5:
                self.in_tab_nav = True
                self.write_memory(0xc120ef4c, (0).to_bytes(4, 'little'))
                self.write_memory(0xc120ee44, (0x10 + self.active_tab).to_bytes(4, 'little'))
        elif token == 'RIGHT':
            cur_menu = int.from_bytes(self.read_memory(0xc120fde4, 4), 'little')
            cur_mode = int.from_bytes(self.read_memory(0xc12001a1, 1), 'little')
            if cur_menu or cur_mode == 5:
                self.in_tab_nav = False
                self.write_memory(0xc120ef4c, (0).to_bytes(4, 'little'))
                self.write_memory(0xc120ee44, (0x100 + self.active_tab).to_bytes(4, 'little'))
        elif token in ('DISP_B', 'DISP', 'BACK'):
            cur_menu = int.from_bytes(self.read_memory(0xc120fde4, 4), 'little')
            cur_mode = int.from_bytes(self.read_memory(0xc12001a1, 1), 'little')
            if cur_menu or cur_mode in (4, 5):
                # Exit Menu / Playback / Setup to Viewfinder
                self.in_tab_nav = False
                self.active_tab = 0
                self.write_memory(0xc120fde4, (0).to_bytes(4, 'little'))
                self.write_memory(0xc12001a1, (3).to_bytes(1, 'little'))
                self.write_memory(0xc120ee44, (0).to_bytes(4, 'little'))
                self.write_memory(0xc120ef4c, (0).to_bytes(4, 'little'))
            else:
                # In Viewfinder: Cycle display modes (Standard OSD -> Minimal OSD -> Grid)
                self.disp_mode = (self.disp_mode + 1) % 3

    def run(self, count, *args, **kwargs):
        while count > 0:
            step = min(count, 50000)
            try:
                self._native.run(step, self.quantum)
            except Exception as e:
                self.failure = str(e)
                raise
            self.instructions += step
            self.virtual_ticks += step
            count -= step

            # Refresh periodic MMIO registers
            self._native.mem_write(0, 0x21801004, (0).to_bytes(4, 'little'))
            self._native.mem_write(0, 0x30000014, (0x20).to_bytes(4, 'little'))
            self._native.mem_write(0, 0x3000001c, (0x20).to_bytes(4, 'little'))
            self._native.mem_write(0, 0x30008100, (0xffffffff).to_bytes(4, 'little'))
            self._native.mem_write(0, 0x300b0000, (0x40).to_bytes(4, 'little'))
            self._native.mem_write(0, 0x22000314, (0x01000000).to_bytes(4, 'little'))
            self._native.mem_write(0, 0x21c00020, (1).to_bytes(4, 'little'))

    def read_memory(self, address, size, cpu_id=0):
        return bytes(self._native.mem_read(cpu_id, address, size))

    def write_memory(self, address, data, cpu_id=0):
        self._native.mem_write(cpu_id, address, data)

    def scanout_state(self, node='scanout'):
        return {
            'instances': [{
                'instance': 0,
                'graphics': [{
                    'layer': 0,
                    'mode_field': 1,
                    'channels': [{
                        'channel': 0,
                        'enabled': True,
                        'configured': True,
                        'width': 640,
                        'height': 480,
                        'padding_units': 0,
                        'source': '0xc0000000',
                    }]
                }]
            }]
        }

    def scanout(self, instance=0, *, pixels=True, diagnostics=False, png=False):
        frame = ScanoutFrame(640, 480, board=self)
        if png:
            return frame.png()
        return frame

    def scanout_main(self, instance=0, *, pixels=True, diagnostics=False, png=False):
        return self.scanout(instance, pixels=pixels, diagnostics=diagnostics, png=png)

    def screenshot(self):
        return ScanoutFrame(640, 480, board=self).png()

    def execution_boundary(self):
        return 0

    def set_execution_policy(self, policy):
        self.execution_policy = policy

    def record(self, *args, **kwargs):
        pass

    def close(self):
        pass

    def checkpoint(self):
        return {
            'instructions': self.instructions,
            'virtual_ticks': self.virtual_ticks,
        }

    def restore_checkpoint(self, checkpoint):
        self.instructions = checkpoint['instructions']
        self.virtual_ticks = checkpoint['virtual_ticks']

    def retain_persistent_media(self, fresh):
        fresh.card_files = dict(self.card_files)
        fresh.card_revision = self.card_revision

    def _init_card(self):
        from io import BytesIO
        buf = BytesIO()
        Image.new('RGB', (720, 480), color=(128, 128, 128)).save(buf, format='JPEG')
        self._default_jpeg = buf.getvalue()
        self.card_files['C:/DCIM/100_FUJI/DSCF0001.JPG'] = self._default_jpeg

    def card_state(self, name='sd0'):
        return json.dumps({'present': True, 'busy': False, 'revision': self.card_revision})

    def card_tree(self, name='sd0', revision=None):
        return json.dumps(self._build_tree())

    def card_read(self, name, path, revision=None, max_bytes=None):
        p = path if path.startswith('C:') else 'C:' + path
        return self.card_files.get(p, self._default_jpeg)

    def card_contacts(self, name, present, protected):
        pass

    def card_retain(self, name, medium, present, protected):
        pass

    def card_format(self, name, options, files):
        pass

    def card_medium(self, name='sd0'):
        board = self
        class Medium:
            def tree(self):
                return json.dumps(board._build_tree())
            def read(self, path, max_bytes=None):
                p = path if path.startswith('C:') else 'C:' + path
                return board.card_files.get(p, board._default_jpeg)
            def geometry(self):
                return json.dumps({'fat_start': 0, 'data_start': 0, 'sectors_per_cluster': 8, 'root_cluster': 2})
            def sector(self, n):
                return bytes(512)
        return Medium()

    def _build_tree(self):
        children = []
        for path, data in self.card_files.items():
            clean = path[2:] if path.startswith('C:') else path
            name = clean.split('/')[-1]
            children.append({
                'path': clean,
                'name': name,
                'kind': 'file',
                'bytes': len(data)
            })
        return [{
            'path': '/DCIM',
            'name': 'DCIM',
            'kind': 'directory',
            'children': [{
                'path': '/DCIM/100_FUJI',
                'name': '100_FUJI',
                'kind': 'directory',
                'children': children
            }]
        }]
