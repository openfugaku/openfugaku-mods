"""Whether this machine has what an X-Processor Pro mod build in a test needs: the X-T20's update and its compiler."""
from decomp.tools import mod_sd_card_a7, mod_xpp
from tools import firmware_registry as registry

FIRMWARE = 'xt20-211'


def missing():
    """What is missing, or None."""
    try:
        entry = registry.load(FIRMWARE)
        registry.source_path(entry)
        build_cpu, build_toolchain, _ = mod_sd_card_a7.toolchain_modules()
        cpu = mod_xpp.mod_cpu(build_cpu, entry)
        tools = build_toolchain.resolve(cpu.toolchain, registry.ROOT, None)
        build_toolchain.verify_host_tools(cpu.toolchain, registry.ROOT, tools.root)
    except (OSError, KeyError, ValueError) as error:
        return str(error)
    return None
