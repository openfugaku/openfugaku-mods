"""runtime_layout reads struct x70_settings_runtime's offsets from the header."""
import pytest

from decomp.mods.lib.settings import runtime_layout


def test_offsets_follow_the_header_struct():
    assert runtime_layout.OFFSET['files'] == 0
    assert runtime_layout.COUNT_OFFSET == 4 * runtime_layout.MAX_FILES
    fields = list(runtime_layout.OFFSET)
    assert fields[:9] == ['files', 'count', 'handle', 'period_ms', 'running', 'last_status', 'ticks',
                          'salvaged', 'full']
    assert runtime_layout.SALVAGED_OFFSET == runtime_layout.COUNT_OFFSET + 4 * 6
    offsets = [runtime_layout.OFFSET[name] for name in fields]
    assert offsets == sorted(offsets) and runtime_layout.SIZE == offsets[-1] + 4


def test_a_struct_change_moves_the_offsets():
    text = runtime_layout.HEADER.read_text().replace(
        '#define X70_SETTINGS_MAX_FILES 64', '#define X70_SETTINGS_MAX_FILES 8')
    max_files, offsets, _ = runtime_layout._layout(text)
    assert max_files == 8 and offsets['count'] == 32 and offsets['salvaged'] == 32 + 24


def test_a_field_of_unknown_size_is_refused():
    text = runtime_layout.HEADER.read_text().replace('    int booted;', '    long long booted;')
    with pytest.raises(ValueError, match='unknown ARM32 size'):
        runtime_layout._layout(text)
