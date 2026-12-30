"""Native USB choices and enumeration on the simulated controller only."""
from fujimod.walkthroughs import option, ref, walkthrough
from emulator.boards.usb_bus import NativeUSBEndpoint, USBHostBus
from emulator.usb_endpoint import USBEndpointContract
from tools.walkthroughs.fixtures import usb_transport
from tools.walkthroughs.menu_labels import new_style, open_row, select_row
from types import SimpleNamespace
from ._xe2_persistence import persistence_trace
from ._xe2_detach import detach_trace


ITEM = 'usb_debug_item'
USB_DEBUG_ROUTE = ('SET-UP', 'DEVTOOLS', 'USB DEBUGGING')


def _cfg(camera):
    # The mod reserves this byte outside the stock bank-remapped ranges.
    return camera.configuration_byte(0xf7)


def _choose(camera, guide, index):
    item = ref(menu=ITEM)
    focalized = new_style(camera)
    with guide.step(t'Choose {item.path()}'):
        if focalized:
            select_row(camera, *USB_DEBUG_ROUTE)
        else:
            camera.select_menu_item(item)
    if focalized:
        open_row(camera, *USB_DEBUG_ROUTE)
    else:
        camera.open_menu_item(item)
    with guide.step('Choose ON' if index else 'Choose OFF'):
        camera.until('down' if index else 'up', lambda menu: menu['selected_item']['value'] == index, 3)
    camera.press('menu')


def _wait(camera, predicate, description):
    start = camera.board.virtual_ticks
    while not predicate():
        if camera.board.virtual_ticks - start >= 24_000_000:
            raise AssertionError(description)
        camera.advance(250_000)


def _power(camera):
    """The cable state the virtual host checks: the board's power inputs when
    it models them, otherwise the cable this guide drives. Both start
    disconnected: the USB transport boot unplugs the cable before REC."""
    power = next((device for device in camera.board.devices if type(device).__name__ == 'PowerInputs'), None)
    return power or camera.__dict__.setdefault('_usb_cable', SimpleNamespace(usb_connected=False))


def _cable(camera, connected):
    """Drive the external USB cable level, as the web app's cable input does."""
    _power(camera).usb_connected = connected
    camera.board.native.input_level('usb_cable', connected)
    camera.board.record('Walkthrough external USB cable ' + ('connected' if connected else 'disconnected'),
                        source='usb_cable input level', physical_usb=False)


def _disconnect(camera, guide):
    if not _power(camera).usb_connected:
        return
    with guide.step('Disconnect the simulated USB cable'):
        with camera._input():
            camera.input_index = guide.input('usb', True, camera._seconds())
            with detach_trace(camera, guide) as snapshot:
                snapshot('before_edge')
                _cable(camera, False)
                snapshot('after_edge')
                try:
                    _wait(camera, lambda: camera.session.sample(False)['ui']['mode'] == camera.catalog.modes['record']
                          and camera.word(camera.catalog.data['observation']['system_mode']) == 1,
                          'Stock UI did not return to REC after cable removal')
                except Exception as error:
                    snapshot('wait_failure', error=error)
                    raise
                snapshot('returned_to_rec')
            guide.input('usb', False, camera._seconds())


def _enumerate(camera, guide, index):
    """Use actual host packets if the checked board selects endpoint transport.

    The ordinary REC profile currently selects the strict no-cable controller.
    Its native connected access can refuse, or enumeration can time out. Neither
    outcome is converted into a successful option verification.
    """
    endpoint = NativeUSBEndpoint(camera.board, USBEndpointContract())
    controller = SimpleNamespace(power=_power(camera), _endpoint=endpoint)
    assert not _power(camera).usb_connected, 'Disconnect the simulated cable before changing USB behavior'
    with camera._input():
        camera.input_index = guide.input('usb', True, camera._seconds())
        _cable(camera, True)
        _wait(camera, lambda: endpoint.refresh() is not None and endpoint.connected,
              'The native USB controller did not expose a configured endpoint transport after cable connection')
        def observe():
            from tools.walkthroughs.display import observe_memory_frames
            observe_memory_frames(camera)
            camera.check(dict(failure=camera.board.failure,
                              execution_error=camera.session.execution_error))
        host = USBHostBus(camera.board, controller, ticks_per_ms=12_000,
                          # A camera without a declared CPU-speed ratio runs one instruction a
                          # tick (emulator/testbed/STREAM.md).
                          instructions_per_ms=12_000 * camera.options.get('instructions_per_tick', 1),
                          quantum=250_000, progress_check=observe)
        # The host yields at packet and IRQ boundaries. Observe execution
        # there, then let the illustrated step capture the display at completion.
        for _ in host.claim_interface(0):
            pass
        descriptor = bytes.fromhex(host.enumeration['device_hex'])
        assert descriptor[:2] == bytes((18, 1))
        vendor, product = host.enumeration['vid'], host.enumeration['pid']
        assert vendor == 0x04cb
        assert (product == 0xff80) if index else (product != 0xff80)
        guide.report.setdefault('usb_device_descriptors', []).append(dict(
            descriptor_hex=descriptor.hex(), vendor=vendor, product=product,
            enumeration=host.enumeration, operations=host.operations,
            source='Actual guest EP0 responses to the shared virtual host enumeration', physical_usb=False))
        host.release_interface(0)
        guide.input('usb', False, camera._seconds())


def _option(camera, guide, index):
    with persistence_trace(camera, guide, 'apply'):
        return _option_traced(camera, guide, index)


def _option_traced(camera, guide, index):
    _disconnect(camera, guide)
    assert camera.inventory.items[camera.symbols[ITEM]]['choice_capacity'] == 2
    _choose(camera, guide, 1 - index)
    _choose(camera, guide, index)

    def verify(camera, guide):
        camera.return_to_shooting()
        with guide.step('Reconnect the simulated USB cable'):
            assert _cfg(camera) == index
            _enumerate(camera, guide, index)
        with guide.step('USB debugging enabled' if index else 'Normal USB behavior'):
            assert _cfg(camera) == index
            assert guide.report['usb_device_descriptors'][-1]['product'] == 0xff80 if index else guide.report['usb_device_descriptors'][-1]['product'] != 0xff80

    camera.verify_option(ITEM, index, verify)


@usb_transport
@walkthrough('Enable USB debugging', role='hero', feature='usb_debugging',
             hero=(ref(menu=ITEM), option(ref(menu=ITEM), 'ON')))
def enabled(camera, guide):
    _option(camera, guide, 1)


@usb_transport
@walkthrough('Disable USB debugging', role='hero', feature='usb_debugging',
             hero=option(ref(menu=ITEM), 'OFF'))
def disabled(camera, guide):
    _option(camera, guide, 0)


@walkthrough('Cancel a USB debugging change')
def cancel(camera, guide):
    original = _cfg(camera)
    item = ref(menu=ITEM)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step('Choose OFF' if original else 'Choose ON'):
        camera.until('up' if original else 'down',
                     lambda menu: menu['selected_item']['value'] == int(not original), 3)
    camera.press('back')
    camera.return_to_shooting()
    with guide.step('View shooting after canceling'):
        assert _cfg(camera) == original


def _persistent(camera, guide, index):
    _disconnect(camera, guide)
    with guide.fixture('Turn POWER off and cold boot with retained configuration storage'):
        with persistence_trace(camera, guide, 'power_cycle'):
            camera.power_cycle()
    with guide.step('USB debugging remains enabled after power-off' if index
                    else 'Normal USB behavior remains selected after power-off'):
        assert _cfg(camera) == index
        _enumerate(camera, guide, index)
    guide.report['usb_debug_persistence'] = dict(value=index, physical_usb=False,
        source='Cold boot with retained NAND followed by actual simulated USB enumeration')


@usb_transport
@walkthrough('Keep USB debugging enabled after power-off', start_from=enabled,
             role='test', feature='usb_debugging')
def enabled_persistent(camera, guide):
    _persistent(camera, guide, 1)


@usb_transport
@walkthrough('Keep normal USB behavior after power-off', start_from=disabled,
             role='test', feature='usb_debugging')
def disabled_persistent(camera, guide):
    _persistent(camera, guide, 0)
