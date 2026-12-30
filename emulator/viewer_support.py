"""Explicit selection of the viewer ABI bound to a firmware profile."""
from dataclasses import dataclass


@dataclass(frozen=True)
class FirmwareViewer:
    firmware_id: str
    launch_profile: str
    setup_on_launch: bool
    can_replace_firmware: bool
    inputs: object
    state: object
    scanout: object
    session: type
    render: object
    prepare_firmware: object | None = None
    interactive_session: type | None = None
    external_inputs: object | None = None
    # Bodies without a make_board REC profile: cold boot through their strict recipe.
    strict_boot: object | None = None

    def compact_board_state(self, board):
        return self.scanout.compact_board_state(board)


def for_firmware(firmware_id: str) -> FirmwareViewer:
    """Return exact viewer code for a registry firmware ID; unknown IDs fail."""
    if firmware_id == 'x70-110':
        from .viewer.x70_110 import inputs, state, scanout, session, render
        from .viewer.x70_110.testbed_session import X70TestbedSession
        from .viewer.x70_110 import external_inputs
        return FirmwareViewer(firmware_id, 'fujimod/configurations/emulator/x70-110-rec/overlays/rec-ui.json',
                              True, False, inputs, state, scanout,
                              session.X70MenuSession, render, interactive_session=X70TestbedSession,
                              external_inputs=external_inputs)
    if firmware_id == 'xm1-150':
        from .viewer.xm1_150 import inputs, state, scanout, session, render
        from .viewer.xm1_150.browser_session import Xm1BrowserSession
        from .viewer.xm1_150 import external_inputs
        from tools.firmware_registry import prepare_xm1_viewer
        return FirmwareViewer(firmware_id, 'fujimod/configurations/emulator/xm1-150-rec/overlays/xm1-rec-ui.json', False, True,
                              inputs, state, scanout, session.Xm1MenuSession, render,
                              prepare_xm1_viewer, interactive_session=Xm1BrowserSession,
                              external_inputs=external_inputs)
    if firmware_id == 'x30-103':
        from .viewer.x30_103 import inputs, state, session
        return FirmwareViewer(firmware_id, 'fujimod/configurations/emulator/x30-103/run.json',
                              False, False, inputs, state, session, session.X30MenuSession, None,
                              strict_boot=state.boot)
    if firmware_id == 'xa3-222':
        from .viewer.xa3_222 import inputs, state, scanout, session, render
        from .viewer.xa3_222.browser_session import Xa3BrowserSession
        from .viewer.xa3_222 import external_inputs
        return FirmwareViewer(firmware_id, 'fujimod/configurations/emulator/xa3-222/run.json',
                              False, False, inputs, state, scanout, session.Xa3MenuSession, render,
                              interactive_session=Xa3BrowserSession, external_inputs=external_inputs)
    raise ValueError(f'No viewer ABI registered for firmware {firmware_id!r}')


def for_profile(profile) -> FirmwareViewer:
    """Select by the validated firmware profile's explicit viewer ABI."""
    from tools.emulator.prepare.firmware_profile import ResolvedProfile as BrowserProfile
    from .boards.profile import ResolvedProfile
    if isinstance(profile, BrowserProfile):
        return for_firmware(profile.firmware.get('viewer_abi', profile.firmware_id))
    if not isinstance(profile, ResolvedProfile):
        raise TypeError('Viewer selection requires a resolved configuration or browser graph')
    reference = profile.resolved['reference']
    firmware = reference['firmware']
    firmware_id = firmware['id']
    if firmware_id != profile.firmware_id:
        raise ValueError('Resolved firmware identity differs from the selected profile')
    return for_firmware(firmware_id)
