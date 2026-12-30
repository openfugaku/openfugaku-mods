"""Constructor data for core blocks attached directly to the shared runtime."""
import json
from tools.emulator.prepare.exr2 import NativeNode

EXTERNAL_DISPLAY_CLOCK_PROFILE = 'declared-external-phase-clock-unmeasured'
MOVRSZ_PROFILE = 'declared-packed-yycbcr-pyramid-unmeasured'


def kernel_timers():
    return NativeNode('timers', dict(kind='exr2-system-timers', options=dict(main_targets=[0, 1]),
        controllers=['irq0', 'irq1']), ((0xfff91000, 0xfff91040),), ('irq0', 'irq1'))


def lz(*, movrsz_profile=None, movrsz_ticks=400000):
    if movrsz_profile not in (None, MOVRSZ_PROFILE):
        raise ValueError('Unknown MOVRSZ completion profile')
    return NativeNode('lz', dict(kind='lz', options=dict(
        resize='await_result' if movrsz_profile is None else 'declared_packed_pyramid',
        resize_ticks=movrsz_ticks), base=0xfff43000, controllers=['irq0', 'irq1']),
        ((0xfff43000, 0xfff43100),), ('irq0', 'irq1'))


def memory_dma(*, routes='imaging_routes'):
    return NativeNode('memory_dma', dict(kind='memory-dma', options={},
        base=0xfff02000, routes=routes),
        ((0xfff02000, 0xfff02040), (0xfff02300, 0xfff02304)), ('irq0', 'irq1'))


# EXR II at 12 MHz. Warm GLES lists and type-3 RGBA exports on X70 1.10.
# Opaque fill retains its earlier
# 13.2 ns estimate because the sweep did not isolate that cost.
EGL_COPY_BYTES_PER_TICK = 61
GLES_LATENCY = dict(gles_base_ticks=340, gles_draw_ticks=23,
                    gles_filled_pixel_microticks=158_400, gles_blended_pixel_microticks=121_153)
# These two terms are supplied through the GPU's timing options.
GLES_TIMING = dict(gles_vertex_microticks=8_476_995, gles_textured_pixel_microticks=5_300)


def graphics(ram_bytes, *, copy_profile=None, clear_profile=None, max_fill_bytes=None,
             max_copy_bytes=None,max_clear_bytes=None,max_command_capture_bytes=None,bytes_per_tick=16,
             copy_bytes_per_tick=EGL_COPY_BYTES_PER_TICK, timing=None):
    """`timing` is the run timing profile's `vector-gpu` costs (tools/timing_profile/README.md)."""
    bound=min(0x04000000,ram_bytes)
    return NativeNode('graphics',dict(kind='vector-gpu',options=dict(
        ram_bytes=ram_bytes,max_fill_bytes=bound if max_fill_bytes is None else max_fill_bytes,
        max_copy_bytes=bound if max_copy_bytes is None else max_copy_bytes,
        max_clear_bytes=bound if max_clear_bytes is None else max_clear_bytes,bytes_per_tick=bytes_per_tick,
        copy_bytes_per_tick=copy_bytes_per_tick,**GLES_LATENCY,
        max_command_capture_bytes=(0x80000 if clear_profile==UI_PROFILE else 0x10000) if max_command_capture_bytes is None else max_command_capture_bytes,
        copy_profile=copy_profile,clear_profile=clear_profile,
        timing={**GLES_TIMING, **(timing or {})}),controllers=['irq0','irq1']),
        ((0xfff78000,0xfff7d000),),('irq0','irq1'))


COPY_PROFILE = 'vg-32bpp-untile-unrotated'
CLEAR_PROFILE = 'stock-vg-clear-only'
UI_PROFILE = 'declared-vg-ui-primitives-unmeasured'
GRAPHICS_PROFILES = ('mode1-abgr8888-straight',)
BACKDROP_PROFILES = ('declared-black-canvas-unmeasured', 'declared-white-canvas-unmeasured')


def serial_audio_dma(ram_bytes):
    return NativeNode('audio_dma', dict(kind='serial-dma',options=dict(
        ram_bytes=ram_bytes,max_transfer_bytes=min(ram_bytes,0x1000000))),
        ((0xfff02040,0xfff02080),))


def serial_audio_receiver(ram_bytes):
    return NativeNode('serial_audio_receiver', dict(kind='serial-audio-receiver',
        options=dict(ram_bytes=min(ram_bytes, 0x20000000), max_transfer_bytes=0x100000,
                     ticks_per_second=12_000_000, sample_rate=48000, sample=0),
        routes='imaging_routes'),
        ((0xfff02040,0xfff02080),(0xfffa0000,0xfffa1000),(0xfffa1000,0xfffa2000)),('irq0','irq1'))


def serial_audio_duplex(ram_bytes):
    ram_bytes = min(ram_bytes, 0x20000000)
    return NativeNode('serial_audio_duplex', dict(kind='serial-audio-duplex', options=dict(
        receive=dict(ram_bytes=ram_bytes, max_transfer_bytes=min(ram_bytes, 0x100000),
                     ticks_per_second=12_000_000, sample_rate=48000, sample=0),
        transmit=dict(ram_bytes=ram_bytes, max_transfer_bytes=min(ram_bytes, 0x100000),
                      ticks_per_byte=64, minimum_ticks=1000),
        sinks=[True, True]), routes='imaging_routes'),
        ((0xfff02040,0xfff02080),(0xfffa0000,0xfffa1000),(0xfffa1000,0xfffa2000)),('irq0','irq1'))


def serial_audio_transmitter(ram_bytes):
    # This channel supports the lower 512 MiB DMA window and its alias.
    # A larger board backing does not widen the channel's admitted addresses.
    ram_bytes = min(ram_bytes, 0x20000000)
    return NativeNode('serial_audio_transmitter', dict(kind='serial-audio-transmitter',
        options=dict(ram_bytes=ram_bytes,max_transfer_bytes=min(ram_bytes,0x100000),
                     ticks_per_byte=64,minimum_ticks=1000),
        sinks=[dict(connected=True),dict(connected=True)],routes='imaging_routes'),
        ((0xfff02040,0xfff02080),(0xfffa0000,0xfffa1000),(0xfffa1000,0xfffa2000)),('irq0','irq1'))


def image_combination(*, reset_ticks=16, arithmetic='unmodeled'):
    return NativeNode('image_combination',dict(kind='image-combination',
        options=dict(reset_ticks=reset_ticks, arithmetic=arithmetic,
                     clock=dict(kind='throughput',bytes_per_tick=256)),
        irq=dict(core=0,line=68)),((0xfff48000,0xfff48500),),('irq0','irq1'))


def image_scaler(*, completion_ticks=2):
    return NativeNode('image_scaler',dict(kind='scaler',options=dict(completion_ticks=completion_ticks),
        irq=dict(core=0,line=67)),((0xfff47000,0xfff47084),),('irq0','irq1'))


def still_processor(cfa, *, completion_ticks=2):
    return NativeNode('still_processor', dict(kind='still-processor',
        options=dict(completion_ticks=completion_ticks, cfa=list(cfa)),
        irq=dict(core=0, line=61)), ((0xfff30000, 0xfff46100),), ('irq0','irq1'))


def image_transfer():
    return NativeNode('image_transfer', dict(kind='image-transfer', irq=dict(core=0, line=73)),
        ((0xfff64000, 0xfff64020),), ('irq0', 'irq1'))


def avc_codec(*, backend):
    if backend not in ('videotoolbox', 'software'):
        raise ValueError('Video encoder backend must be videotoolbox or software')
    return NativeNode('avc_codec', dict(kind='avc-codec', options=dict(backend=backend),
        irq=dict(core=0, line=75)),
        ((0xfff60400, 0xfff60500), (0xfff60b00, 0xfff61000)), ('irq0', 'irq1'))


def scanout(ram_bytes, *, packing='yycbcr', matrix='bt601-full', graphics_profile=None,
            backdrop_profile=None, rectangle_profile=None, max_pixels=4096*2160, reset_ticks=2):
    return NativeNode('scanout',dict(kind='scanout',options=dict(
        ram_bytes=ram_bytes,packing=packing,matrix=matrix,graphics_profile=graphics_profile,
        backdrop_profile=backdrop_profile,rectangle_profile=rectangle_profile,
        max_pixels=max_pixels,reset_ticks=reset_ticks)),
        ((0xfff6b000,0xfff6c000),(0xfff6e000,0xfff6f000)))


GRAPHICS_BASE=0xfff78000
GRAPHICS_IRQ=60
FILL_CONTROL=0x0f100201


def graphics_snapshot(board):
    """Observe native diagnostics without serializing pending DMA pixels."""
    from emulator.viewer.execution import _model_value
    nodes=[state['engine'] for state in json.loads(board.native.device_states('vector-gpu'))]
    if len(nodes)!=1:raise ValueError('Expected exactly one native vector GPU')
    state=dict(nodes[0])
    for key in ('regs','path','fill'):state[key]=dict(state[key])
    if state['last_job'] is not None:
        state['last_job']={key:_model_value(value) for key,value in state['last_job']['fields']}
    return state


def usb(ram_bytes, *, endpoint_contract=None):
    endpoints = wiring = None
    if endpoint_contract is not None:
        contract = endpoint_contract
        endpoints = dict(transfer_ticks=contract.transfer_ticks,
            packet_bytes=contract.packet_bytes, dma_limit=contract.dma_limit,
            out_endpoints=contract.out_endpoints, in_endpoints=contract.in_endpoints)
        wiring = dict(irq={'Core': dict(core=0, line=contract.irq)},
            dma_irq={'Core': dict(core=0, line=contract.dma_irq)}, ram_bytes=ram_bytes)
    return NativeNode('usb', dict(kind='usb', options=dict(endpoints=endpoints),
        cable='usb_cable', endpoints=wiring),
        ((0xfff54000,0xfff55000),(0xfff55000,0xfff56000)))


def power_peripherals(ram_bytes, *, gpio, spi0=None, transfer_ticks=4):
    return NativeNode('power_peripherals',dict(kind='power',options=dict(
        transfer_ticks=transfer_ticks,max_program_bytes=min(ram_bytes,0x20000000),spi0=spi0),gpio=gpio),
        ((0xfff84000,0xfff84020),(0xfff46080,0xfff46090),
         (0xfff02080,0xfff020c0),(0xfff98500,0xfff98508)),(gpio,))


def system_timers(*, main_targets=(0, 1)):
    return NativeNode('timers', dict(kind='exr2-system-timers', options=dict(main_targets=list(main_targets)),
        controllers=['irq0', 'irq1']), ((0xfff91000, 0xfff91040),), ('irq0', 'irq1'))
