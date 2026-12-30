"""Native-prepared board construction from explicit run inputs."""

from emulator.boards.profile import ProfileInputs, ResolvedProfile, resolve


def load_configuration(configuration_id: str, *, inputs: ProfileInputs) -> ResolvedProfile:
    """Resolve one required run-configuration ID and its host-selected files."""
    return resolve(configuration_id, inputs=inputs)


def make_board(profile: ResolvedProfile):
    """Open the prepared native board without Python graph assembly."""
    from tools.emulator.prepare.board import make_board as construct

    return construct(profile=profile)
