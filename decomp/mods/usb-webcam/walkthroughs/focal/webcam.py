"""USB WEBCAM on the cable: what a computer sees and gets from the camera, with the row ON and OFF.

The guides run the image the build made (the hooks are the ones the SD card image applies) and talk to it as a
computer does, through the emulated USB host (`_usb.py`). Three guides, one cold start each:

- `stream`: the row OFF is stock's tether device; the row ON is a USB video device whose descriptors are
  lib/uvc's own output for stock's descriptors, which streams the camera's live view at the three sizes, stops,
  restarts, changes size, starts after the host left it alone for a while (all a suspended port is to this
  firmware), survives the cable pulled in mid-frame and a refused second start, and gives the camera its
  controls back every time; a video endpoint the host halts answers STALL, reports its own halt and streams
  again after the halt is cleared; the row OFF again is stock's tether device, byte for byte.
- `debug_link`: the row against stock's USB debugging configuration value (the debug device): ON clears and
  remembers it, OFF puts it back, and each change shows at the next cable plug. Nothing is written to flash.
- `other_connections`: with the row ON the debug device (USB debugging switched on after the row), and with
  the row OFF again after a video connection the card reader, are what an unmodified camera presents, and the
  function is never asked; with the row OFF the tether device, a PTP session and the standard requests whose
  handlers the image replaces are byte for byte an unmodified camera's. The unmodified camera is the stock
  firmware started on the same board in the same guide.

The emulated camera's saved PC CONNECTION MODE is USB CARD READER. With the row ON nothing stands in for the
setting: the row alone makes every cable plug the tether connection the webcam takes (`connection.py` walks
that rule itself). Stock's own tether device, which the row-OFF comparisons need, is reached through a declared
fixture: the setting read as USB TETHER SHOOTING AUTO on the emulator's side, with no stock setting changed.

What the emulator stands in for besides: the sensor has no scene (frames are one flat colour, a few kilobytes,
one memory chunk), and the host is high speed. Frame rate, picture quality, frames in several chunks,
SuperSpeed and real host drivers are not checked here."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav
from . import _usb as usb

ROW = 'USB WEBCAM'
REFUSED_START = 0x80000008      # stock's answer to a live view start while the camera has control


def choose_row(camera, guide, choice):
    """SET UP > CONNECTION SETTING > USB WEBCAM > `choice` with the keypad, from the shooting screen and back to it."""
    index = ('OFF', 'ON').index(choice)
    nav.open_page(camera)
    titles = nav.tab_titles(camera)
    assert titles.count('SET UP') == 1, titles
    nav.rail_to(camera, titles.index('SET UP'))
    nav.enter_group(camera, 'CONNECTION SETTING')
    with guide.step(f'Choose {ROW} > {choice}'):
        nav.open_picker(camera, ROW)
        nav.move_choice(camera, index)
        assert nav.choice_label(camera) == choice, nav.choice_label(camera)
    nav.apply_choice(camera, index)
    nav.wait_row_shows(camera, ROW, choice)
    assert usb.mod_state(camera)['row'] == index
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def stock_tether(seen):
    """A stock tether connection: Fujifilm's own IDs and a still image (PTP) interface."""
    assert seen['function_mode'] == usb.MODE_TETHER, seen
    assert seen['vendor_product'].startswith('04cb:') and seen['vendor_product'] != '04cb:ff80', seen
    interface = usb.descriptors(bytes.fromhex(seen['configuration']))[1]
    assert interface[1] == 4 and tuple(interface[5:8]) == (6, 1, 1), interface.hex()


def video_endpoint(configuration):
    """Max packet size of the video endpoint, the last descriptor of the video function's configuration."""
    endpoint = [d for d in usb.descriptors(configuration) if d[1] == 5][-1]
    assert endpoint[2] == usb.VIDEO_IN and endpoint[3] == 2, endpoint.hex()
    return struct.unpack_from('<H', endpoint, 4)[0]


def frames(camera, host, max_packet, frame, count, log):
    """Read `count` frames of a running stream. Each is one payload whose bytes are the camera's own frame
    memory, a complete JPEG that decodes at the committed size; the frame ID bit toggles from frame to frame;
    the host has control of the camera while they flow."""
    fid = None
    for number in range(count):
        data = usb.payload(host, max_packet)
        memory, chunks = usb.loaded_frame(camera)
        fid, jpeg = usb.frame_of(data, max_packet, None if fid is None else fid ^ 1)
        assert data[2:] == memory, (len(data), len(memory))
        size = usb.picture_size(jpeg)
        assert size == usb.FRAME_SIZES[frame], (size, frame)
        assert usb.priority(camera) == usb.PRIORITY_HOST
        log.append(dict(frame_index=frame, size=list(size), jpeg_bytes=len(jpeg), payload_bytes=len(data),
                        chunks=[[hex(address), length] for address, length in chunks], fid=fid))
        if number == 0:
            (camera.output / f'frame-{len(log):02d}-{size[0]}x{size[1]}.jpg').write_bytes(jpeg)
    return fid


def stopped(camera, host):
    """After a stop: live view is off, the camera has its controls back and the video endpoint answers NAK."""
    usb.wait(camera, lambda: usb.mod_state(camera)['live'] == 'IDLE', 'live view to stop')
    usb.wait(camera, lambda: usb.priority(camera) == usb.PRIORITY_CAMERA, 'control to return to the camera')
    state = usb.mod_state(camera)
    assert not state['loaded'] and not state['busy'] and not state['live_want'], state
    assert usb.packet(host, 100_000_000) is None, 'the video endpoint still sends after a stop'


def halted(camera, host):
    """The host halted the video endpoint: the stream is stopped as after any stop, the endpoint answers STALL
    and GET_STATUS reports the halt. The halt is the video endpoint's own: stock's bulk OUT endpoint, which has
    the same endpoint number, is not halted."""
    usb.wait(camera, lambda: usb.mod_state(camera)['live'] == 'IDLE', 'live view to stop')
    usb.wait(camera, lambda: usb.priority(camera) == usb.PRIORITY_CAMERA, 'control to return to the camera')
    state = usb.mod_state(camera)
    assert not state['streaming'] and not state['loaded'] and not state['busy'] and not state['live_want'], state
    assert usb.token(host, 100_000_000) == 'Stall', 'the halted video endpoint does not answer STALL'
    assert usb.status(host, 2, usb.VIDEO_IN) == '0100' and usb.status(host, 2, 0x01) == '0000'


def left_alone(camera, seconds):
    """The computer leaves the idle video device alone, as while it has the port suspended: the connection stays
    the function's, nothing streams and the controls stay the camera's."""
    before = usb.mod_state(camera)
    assert before['claimed'] and not before['streaming'] and before['live'] == 'IDLE', before
    usb.silent(camera, seconds)
    assert usb.mod_state(camera) == before, (usb.mod_state(camera), before)
    assert camera.board.usb_running() and usb.priority(camera) == usb.PRIORITY_CAMERA


def first_packet(camera, host, max_packet):
    """The first packet of the next frame, leaving the frame in mid-transfer. It is sent from the mod's staging
    buffer, which the CPU and the USB controller's DMA must see as the same memory."""
    data = usb.packet(host, usb.FIRST_PACKET_INSTRUCTIONS)
    assert data is not None and len(data) == max_packet and data[0] == 2 and data[1] & 0xfe == 0x82, data
    stage = usb.mod_symbol(camera, 'webcam.c', 'stage')
    assert camera.board.read_memory(stage, max_packet) == data == camera.board.read_memory(stage, max_packet, 0)
    return data


@walkthrough('Use the camera as a USB webcam: a computer sees a video device and gets live view frames',
             role='test')
def stream(camera, guide):
    root = camera.catalog.root
    report = usb.Evidence(camera)
    points = usb.Points(camera)
    points.count(usb.HOOKS + usb.FUNCTION)
    mode = usb.connection_mode(camera, guide, points, camera.symbols['setp_get'])
    sites = usb.hook_sites(camera)
    assert len(sites) == len(usb.HOOKS) and all(now == built for _, now, built in sites.values()), sites
    report['hook_sites'] = {name: [hex(value) for value in row] for name, row in sites.items()}
    # The staging buffer and the row are zero at every start, in no stock region: the card's image holds zeros
    # there, or its loader clears the region.
    for name, length in (('stage', 1024), ('usb_webcam_row', 4)):
        address = usb.mod_symbol(camera, 'webcam.c', name)
        region, offset = next((region, address - int(region['address'], 16))
                              for region in camera.inventory.manifest['regions']
                              if 0 <= address - int(region['address'], 16) <= region['size'] - length)
        if 'file' in region:
            image = (camera.inventory.build / region['file']).read_bytes()
            assert image[offset:offset + length] == bytes(length), name
        else:
            assert region.get('initialization') == 'runtime-zero', (name, region)

    # Row OFF, as after every power-on: stock's tether device.
    assert usb.mod_state(camera)['row'] == 0 and usb.priority(camera) == usb.PRIORITY_CAMERA
    host = usb.plug(camera)
    stock = usb.identity(camera, host)
    stock_tether(stock)
    stock_ptp = usb.ptp_session(host, bytes.fromhex(stock['configuration']))
    assert not usb.mod_state(camera)['claimed']
    report['row_off'] = dict(identity=stock, ptp=stock_ptp, calls=points.taken())
    usb.unplug(camera)

    choose_row(camera, guide, 'ON')
    assert camera.configuration_byte(usb.USB_DEBUGGING) == 0
    # From here to the row OFF the setting reads as the camera stores it (USB CARD READER): the tether connection
    # of every plug below is the row's doing alone.
    mode.value = None

    # Row ON: a USB video device, described by lib/uvc's own output for stock's descriptors.
    with guide.step('Plug the USB cable into a computer: the camera is a USB video device'):
        host = usb.plug(camera)
        seen = usb.identity(camera, host)
    uvc = usb.Uvc(root)
    vendor, product = usb.usb_ids(root)
    from tools import firmware_registry
    model = firmware_registry.load(camera.catalog.firmware_id)['model']
    device, configuration = bytes.fromhex(seen['device']), bytes.fromhex(seen['configuration'])
    stock_device = bytes.fromhex(stock['device'])
    assert device == uvc.device(stock_device, vendor, product), seen['device']
    assert configuration == uvc.configuration(bytes.fromhex(stock['configuration']), device[15]), seen['configuration']
    assert seen['vendor_product'] == '%04x:%04x' % (vendor, product) == '1209:0001'
    assert tuple(device[4:7]) == (0xef, 2, 1) and seen['function_mode'] == usb.MODE_TETHER
    strings = [uvc.string('Fujimod ', model, ' Webcam').hex() if index == device[15] else text
               for index, text in enumerate(stock['strings'])]
    assert device[15] and seen['strings'] == strings, (seen['strings'], strings)
    assert bytes.fromhex(seen['strings'][device[15]])[2:].decode('utf-16-le') == f'Fujimod {model} Webcam'
    # A host that lists a video function by its own name reads the product string: the interface association's
    # iFunction and the VideoControl interface's iInterface are iProduct. No other descriptor names a string.
    association, control = usb.descriptors(configuration)[1:3]
    assert tuple(association[:2]) == (8, 0x0b) and tuple(control[:3]) == (9, 4, 0), configuration.hex()
    assert association[7] == control[8] == device[15] == stock_device[15], configuration.hex()
    assert configuration[6] == 0 and all(d[8] == 0 for d in usb.descriptors(configuration)[3:] if d[1] == 4)
    # One configuration at the speed in use: no qualifier, no other-speed configuration. BOS stays stock's.
    assert seen['qualifier'] == seen['other_speed'] == 'refused' and seen['bos'] == stock['bos'], seen
    sizes = [struct.unpack_from('<HH', d, 5) for d in usb.descriptors(configuration)
             if d[1] == 0x24 and d[2] == 7]
    assert sizes == [usb.FRAME_SIZES[index] for index in (1, 2, 3)], sizes
    max_packet = video_endpoint(configuration)
    assert usb.mod_state(camera)['claimed']
    report['row_on'] = dict(identity=seen, max_packet=max_packet, calls=points.taken())

    # Class requests: PROBE and COMMIT, the control's length and info, an unknown control, GET_INTERFACE.
    assert host.control(0xa1, 0x85, 0x100, 1, 2) == b'\x22\x00' and host.control(0xa1, 0x86, 0x100, 1, 1) == b'\x03'
    block = usb.probe(host, 2)
    long = host.control(0xa1, 0x81, 0x100, 1, 34)
    assert len(long) == 34 and long[:26] == block, long.hex()
    frame_bytes, payload_bytes = struct.unpack_from('<II', long, 18)
    assert payload_bytes == frame_bytes + 2 and frame_bytes >= 64 * 1024, (frame_bytes, payload_bytes)
    assert usb.control_in(host, 0xa1, 0x81, 0x300, 1, 26) is None, 'an unknown video control was answered'
    assert host.control(0xa1, 0x81, 0x200, 0, 1) == b'\x06'      # the request error code: invalid control
    assert host.control(0x81, 0x0a, 0, 1, 1) == b'\x00'          # GET_INTERFACE of the streaming interface
    # GET_STATUS: no status bits for either interface, and the video endpoint is not halted.
    assert usb.status(host, 1, 0) == usb.status(host, 1, 1) == usb.status(host, 2, usb.VIDEO_IN) == '0000'
    assert usb.status(host, 1, 2) == 'refused', 'GET_STATUS was answered for an interface the function has not'
    state = usb.mod_state(camera)
    assert not state['streaming'] and state['live'] == 'IDLE' and usb.priority(camera) == usb.PRIORITY_CAMERA
    assert usb.packet(host, 100_000_000) is None, 'the video endpoint sends before a COMMIT'
    # Nobody uses the video device yet: the computer leaves it alone (a suspended port), for longer than stock
    # takes to report the bus idle, then starts video.
    left_alone(camera, 50)

    log = report['frames'] = []
    # 1024x768, then a stop in the middle of a frame (what Linux and Windows send to end a bulk stream).
    usb.commit(host, 1)
    with guide.step('Start video on the computer: the camera streams its live view'):
        frames(camera, host, max_packet, 1, 3, log)
    first_packet(camera, host, max_packet)
    usb.stop(host)
    stopped(camera, host)
    # The same after a stop, for the 2 s after which Linux suspends the port: the next COMMIT streams.
    left_alone(camera, 3)
    # 640x480, stopped in the middle of a frame by SET_INTERFACE on the streaming interface.
    usb.commit(host, 2)
    frames(camera, host, max_packet, 2, 3, log)
    first_packet(camera, host, max_packet)
    host.control(0x01, 0x0b, 0, 1)
    stopped(camera, host)
    # 320x240, then a new COMMIT in the middle of a frame: the stream restarts at the new size.
    usb.commit(host, 3)
    frames(camera, host, max_packet, 3, 3, log)
    first_packet(camera, host, max_packet)
    usb.commit(host, 1)
    frames(camera, host, max_packet, 1, 2, log)
    # The computer halts the video endpoint in the middle of a frame (SET_FEATURE(ENDPOINT_HALT), which a USB
    # compliance test sends): the stream stops, the endpoint answers STALL and says it is halted, and a COMMIT
    # or a second halt changes none of that. CLEAR_FEATURE ends the halt; the next COMMIT streams, which also
    # shows the cut transfer left the controller (it refuses a second transfer on a busy endpoint).
    first_packet(camera, host, max_packet)
    usb.halt(host)
    halted(camera, host)
    usb.commit(host, 2)
    usb.run_for(camera, usb.PACKET_INSTRUCTIONS)
    halted(camera, host)
    usb.halt(host)
    halted(camera, host)
    usb.stop(host)
    assert usb.status(host, 2, usb.VIDEO_IN) == '0000'
    stopped(camera, host)
    usb.commit(host, 2)
    frames(camera, host, max_packet, 2, 2, log)
    report['calls_streaming'] = points.taken()
    # Every hook of the image was entered by now and returned to stock: the answers above came through them.
    unused = [f'{source}:{name}' for source, name in usb.HOOKS if not points.totals[f'{source}:{name}']]
    assert not unused, unused

    # The cable pulled in the middle of a frame: stock ends the connection and takes control back; the next
    # plug is the video device again and frames flow.
    first_packet(camera, host, max_packet)
    usb.unplug(camera)
    assert usb.priority(camera) == usb.PRIORITY_CAMERA, 'the host kept control after the cable was pulled'
    host = usb.plug(camera)
    again = usb.identity(camera, host)
    assert again == seen, (again, seen)
    state = usb.mod_state(camera)
    assert state['claimed'] and not state['streaming'] and state['live'] == 'IDLE', state
    usb.commit(host, 3)
    frames(camera, host, max_packet, 3, 2, log)
    usb.stop(host)
    stopped(camera, host)
    report['calls_replug'] = points.taken()

    # A start stock refuses twice: the mod takes control for the host after the first refusal, and gives it
    # back when the second start is refused too. Here the camera is put back in camera priority behind the
    # mod's back, so stock itself refuses the second start.
    refusals = []
    done = camera.symbols['FM_LiveFrames_providerDone']
    control_mode = camera.stock_address('ui_pc_control_mode')

    def refuse(cpu, core, pc):
        from fujimod.emulator import registers
        state = usb.mod_state(camera)['live']
        refusals.append((state, cpu.reg_read(registers.R0)))
        if state == 'TAKING':
            camera.board.write_memory(control_mode, bytes([usb.PRIORITY_CAMERA]))

    with guide.fixture('Stock camera priority restored in RAM when the host control request is answered, so stock '
                       'refuses the second live view start'):
        points.add({done: refuse})
    usb.commit(host, 2)
    usb.wait(camera, lambda: [state for state, _ in refusals].count('STARTING') == 2, 'the second start answer')
    points.remove([done])
    starts = [result for state, result in refusals if state == 'STARTING']
    assert starts == [REFUSED_START, REFUSED_START], [hex(result) for result in starts]
    stopped(camera, host)
    report['refused_second_start'] = [[state, hex(result)] for state, result in refusals]
    # The host asks again and gets its stream.
    usb.commit(host, 2)
    frames(camera, host, max_packet, 2, 2, log)
    usb.stop(host)
    stopped(camera, host)
    # The cable is pulled with the video endpoint halted: the halt ends with the connection (the stock tether
    # connection below moves data on the same endpoint).
    usb.halt(host)
    halted(camera, host)
    usb.unplug(camera)

    choose_row(camera, guide, 'OFF')
    mode.value = usb.ConnectionMode.TETHER_AUTO

    # Row OFF again: stock's tether device and PTP answers, byte for byte what they were before the row was ON.
    with guide.step('With USB WEBCAM off, plug the cable in again: the camera is the tether device it was'):
        host = usb.plug(camera)
        after = usb.identity(camera, host)
    assert after == stock, (after, stock)
    assert usb.ptp_session(host, bytes.fromhex(after['configuration'])) == stock_ptp
    assert not usb.mod_state(camera)['claimed'] and usb.priority(camera) == usb.PRIORITY_CAMERA
    report['row_off_again'] = dict(identity=after, calls=points.taken())
    report['calls'] = dict(points.totals)
    usb.unplug(camera)


def debug_device(seen):
    """Stock's debug device: 04cb:ff80, function mode 3."""
    assert seen['vendor_product'] == '04cb:ff80' and seen['function_mode'] == usb.MODE_DEBUG, seen


@walkthrough('USB WEBCAM and USB debugging: the row clears the debug link while it is on and puts it back',
             role='test')
def debug_link(camera, guide):
    report = usb.Evidence(camera)
    flash = camera.board.nor_medium()
    points = usb.Points(camera)
    points.count(usb.HOOKS + usb.FUNCTION)
    # The camera as the debug gate card leaves it: USB debugging on in RAM. The row is OFF, as after every start.
    # The saved connection mode is the emulated camera's own (USB CARD READER) all through the guide.
    assert usb.mod_state(camera) == dict(row=0, debug_value=0, debug_cleared=0, claimed=False, streaming=0,
                                         loaded=0, busy=0, live='IDLE', live_want=0)
    usb.set_debugging(camera, guide, 1)

    # Row OFF: the debug device, whatever the connection mode says.
    host = usb.plug(camera)
    before = usb.identity(camera, host)
    debug_device(before)
    assert not usb.mod_state(camera)['claimed']
    report['row_off'] = dict(identity=before, calls=points.taken())
    usb.unplug(camera)

    # Row ON: the value is cleared in the running camera and remembered. The row is the one switch: the cable is
    # the webcam with no tether mode set anywhere.
    choose_row(camera, guide, 'ON')
    state = usb.mod_state(camera)
    assert camera.configuration_byte(usb.USB_DEBUGGING) == 0 and state['debug_value'] == 1 and state['debug_cleared'] == 1
    with guide.step('Plug the USB cable in: the camera is a USB video device, not the debug device'):
        host = usb.plug(camera)
        webcam = usb.identity(camera, host)
    configuration = bytes.fromhex(webcam['configuration'])
    assert webcam['vendor_product'] == '1209:0001' and webcam['function_mode'] == usb.MODE_TETHER, webcam
    assert tuple(bytes.fromhex(webcam['device'])[4:7]) == (0xef, 2, 1) and usb.mod_state(camera)['claimed']
    max_packet = video_endpoint(configuration)
    log = report['frames'] = []
    usb.commit(host, 2)
    frames(camera, host, max_packet, 2, 2, log)
    usb.stop(host)
    stopped(camera, host)
    report['row_on'] = dict(identity=webcam, calls=points.taken())
    usb.unplug(camera)
    # The video connection left the remembered value alone.
    state = usb.mod_state(camera)
    assert camera.configuration_byte(usb.USB_DEBUGGING) == 0 and state['debug_value'] == 1 and state['debug_cleared'] == 1

    # Row OFF: the value is back, and the next plug is the debug device exactly as before.
    choose_row(camera, guide, 'OFF')
    state = usb.mod_state(camera)
    assert camera.configuration_byte(usb.USB_DEBUGGING) == 1 and state['debug_cleared'] == 0, state
    with guide.step('With USB WEBCAM off, plug the cable in again: the camera is the debug device it was'):
        host = usb.plug(camera)
        after = usb.identity(camera, host)
    assert after == before, (after, before)
    assert not usb.mod_state(camera)['claimed']
    report['row_off_again'] = dict(identity=after, calls=points.taken())
    usb.unplug(camera)

    # Nothing persistent: the serial flash holds what it held when the guide started. The row and what it
    # remembers are zeroed memory of the image, so the next start has the row OFF and the flash's own value.
    assert camera.board.nor_medium() == flash, 'the serial flash changed'
    import hashlib
    report['flash'] = dict(bytes=len(flash), sha256=hashlib.sha256(flash).hexdigest(), changed=False)
    report['calls'] = dict(points.totals)


def statuses(host):
    """GET_STATUS of the device, of interfaces 0 and 1 and of the endpoint addresses a tether connection and a
    video connection use, as the camera answers them."""
    asked = (('device', 0, 0), ('interface 0', 1, 0), ('interface 1', 1, 1), ('endpoint 0x81', 2, usb.VIDEO_IN),
             ('endpoint 0x01', 2, 0x01), ('endpoint 0x82', 2, 0x82))
    return {name: usb.status(host, recipient, index) for name, recipient, index in asked}


def connections(camera, guide, points, mode, calls, row_on=None, row_off=None):
    """Plug the cable in as a tether connection, twice with USB debugging on and as the card reader, and return
    what the computer saw each time. The same steps run on the camera with the mods and on the unmodified one.
    Where there is a USB WEBCAM row, `row_on` switches it on after the tether connection, so the debug device is
    served with the row ON, and `row_off` switches it off before the card reader: with the row ON no plug is the
    card reader."""
    seen = {}
    mode.value = usb.ConnectionMode.TETHER_AUTO
    host = usb.plug(camera)
    seen['tether'] = usb.identity(camera, host)
    stock_tether(seen['tether'])
    configuration = bytes.fromhex(seen['tether']['configuration'])
    seen['tether_ptp'] = usb.ptp_session(host, configuration)
    # The standard requests whose table entries the image replaces, answered by stock's own handlers.
    seen['tether_get_interface'] = host.control(0x81, 0x0a, 0, 0, 1).hex()
    host.control(0x01, 0x0b, 0, 0)
    host.control(0x02, 0x01, 0, usb.VIDEO_IN)
    seen['tether_ptp_after_requests'] = usb.ptp_session(host, configuration)
    # GET_STATUS and SET_FEATURE(ENDPOINT_HALT) too. Stock finds an endpoint by its number alone: asked for bulk
    # IN 0x81 it halts, reports and clears bulk OUT 0x01. That is stock's to keep on its own connections.
    seen['tether_status'] = statuses(host)
    usb.halt(host)
    seen['tether_status_halted'] = statuses(host)
    assert seen['tether_status_halted']['endpoint 0x81'] == seen['tether_status_halted']['endpoint 0x01'] == '0100'
    host.control(0x02, 0x01, 0, usb.VIDEO_IN)
    seen['tether_status_cleared'] = statuses(host)
    assert seen['tether_status_cleared'] == seen['tether_status'], seen
    calls['tether'] = points.taken()
    usb.unplug(camera)
    mode.value = None
    if row_on is not None:
        row_on()
    # USB debugging switched on in RAM, as the debug gate card does it: stock's debug device takes the port in
    # every connection mode, and with the row ON.
    usb.set_debugging(camera, guide, 1)
    for name, value in (('debug', None), ('debug_in_tether_mode', usb.ConnectionMode.TETHER_AUTO)):
        mode.value = value
        host = usb.plug(camera)
        seen[name] = usb.identity(camera, host)
        debug_device(seen[name])
        seen[name + '_status'] = statuses(host)
        calls[name] = points.taken()
        usb.unplug(camera)
    usb.set_debugging(camera, guide, 0)
    mode.value = None
    if row_off is not None:
        row_off()
    host = usb.plug(camera)
    seen['card_reader'] = usb.identity(camera, host)
    assert seen['card_reader']['function_mode'] == usb.MODE_CARD_READER, seen['card_reader']
    seen['card_reader_status'] = statuses(host)
    calls['card_reader'] = points.taken()
    usb.unplug(camera)
    return seen


@walkthrough('The debug device with USB WEBCAM on, and tether and the card reader with it off, are stock\'s',
             role='test')
def other_connections(camera, guide):
    report = usb.Evidence(camera)
    getter = camera.symbols['setp_get']
    points = usb.Points(camera)
    points.count(usb.HOOKS + usb.FUNCTION)
    mode = usb.connection_mode(camera, guide, points, getter, None)
    assert usb.mod_state(camera)['row'] == 0

    calls = {}

    def row_on():
        # One video connection first, by the row alone (the setting reads as the camera stores it): its claim is
        # still the provider's record when the other devices are served.
        assert not usb.mod_state(camera)['claimed']
        choose_row(camera, guide, 'ON')
        host = usb.plug(camera)
        assert usb.identity(camera, host)['vendor_product'] == '1209:0001' and usb.mod_state(camera)['claimed']
        usb.unplug(camera)
        calls['video'] = points.taken()

    def row_off():
        state = usb.mod_state(camera)
        assert state['row'] == 1 and not state['streaming'] and state['live'] == 'IDLE' and not state['debug_cleared'], state
        choose_row(camera, guide, 'OFF')

    # The camera with the mods: tether with the row OFF (as after every start), then the row ON (one video
    # connection, to be sure it is) for the debug device, and the row OFF again for the card reader.
    seen = connections(camera, guide, points, mode, calls, row_on, row_off)
    state = usb.mod_state(camera)
    assert state['row'] == 0 and not state['streaming'] and state['live'] == 'IDLE' and not state['debug_cleared'], state
    # The function was never asked for a connection that is not tether, with the row ON (the debug device) or
    # after it (the card reader), and none of its routines ran. The class driver lookup ran and handed stock its
    # own driver.
    function = [f'{source}:{name}' for source, name in usb.FUNCTION]
    for name in ('card_reader', 'debug', 'debug_in_tether_mode'):
        assert not any(calls[name][key] for key in function), (name, calls[name])
    assert calls['video']['webcam.c:claim'] == 1 and calls['video']['function.c:protocol_open'] == 1, calls
    report['with_the_mods'] = dict(seen=seen, calls=calls)

    # The unmodified camera: the stock firmware alone, started on the same board, plugged in the same ways.
    from emulator.viewer.camera import Camera
    from tools.walkthroughs.stock.inventory import StockInventory
    with guide.fixture('An unmodified camera for comparison: the stock firmware started without the Fujimod card'):
        unmodified = Camera.open(StockInventory(camera.catalog.firmware_id), camera.output / 'unmodified')
    stock_points = usb.Points(unmodified)
    stock_mode = usb.connection_mode(unmodified, guide, stock_points, getter, None)
    stock = connections(unmodified, guide, stock_points, stock_mode, {})
    report['unmodified'] = dict(seen=stock)
    for name in stock:
        assert seen[name] == stock[name], (name, seen[name], stock[name])
    assert seen == stock
    with guide.step('Every connection that is not the webcam showed the computer what the unmodified camera shows'):
        pass
    report.save()
