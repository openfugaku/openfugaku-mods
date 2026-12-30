"""Keep ARM32 feature startup independent of callback-bearing menu rows."""

import os
from pathlib import Path
import re
import subprocess

FEATURES = Path(__file__).resolve().parents[1]


def test_startup_registry_stores_only_the_encoded_feature_key():
    header = (FEATURES / "include/fm_features.h").read_text()
    arm32_macro = header.split("#else\n#include \"fm_event.h\"", 1)[1]
    macro = arm32_macro.split("#define FM_FEATURE(row_label)", 1)[1].split("#endif", 1)[0]
    assert re.search(r"(?s)const unsigned int .*section\(\"\.fm\.feature_registry\"", macro)
    assert "FM_FEATURE_KEY | (FM_FEATURE_HIDDEN_DEFAULT ? FM_FEATURE_HIDDEN_BY_DEFAULT : 0u)" in macro
    assert "row_label" not in macro.split("X70_MENU_ITEM_OF_FEATURE", 1)[0]

    source = (FEATURES / "arch/arm32/features.c").read_text()
    startup = source.split("static void register_features(void)", 1)[1].split("FM_ON(FM_BootSettings", 1)[0]
    assert "const unsigned int *registration" in startup
    assert "__fm_feature_registry_start" in startup and "__fm_feature_registry_end" in startup
    assert "__x70_menu_items" not in startup and "->parent_item" not in startup
    assert "registration & FM_FEATURE_HIDDEN_BY_DEFAULT" in startup


def test_arm32_feature_labels_remain_on_the_runtime_menu_rows():
    source = (FEATURES / "arch/arm32/features.c").read_text()
    label_lookup = source.split("const char *fm_feature_label_at(unsigned int index)", 1)[1]
    label_lookup = label_lookup.split("int fm_feature_hidden_at", 1)[0]
    assert "__x70_menu_items_start" in label_lookup
    assert "item->dynamic_choices == &fm_feature_choices" in label_lookup
    assert "return item->label;" in label_lookup


def test_sd_card_a7_linker_keeps_the_startup_registry_in_read_only_data():
    from decomp.tools.mod_sd_card_a7 import linker_script

    script = linker_script(0x1000, 0x1000, data_region=(0x8000, 0x1000))
    rodata = script.split('.rodata :', 1)[1].split('ASSERT(__xpp_late_start_start', 1)[0]
    assert re.search(r'\. = ALIGN\(4\); __fm_feature_registry_start = \.;\s*'
                     r'KEEP\(\*\(\.fm\.feature_registry\)\)\s*'
                     r'__fm_feature_registry_end = \.;', rodata)


def test_aarch64_features_starts_settings_at_boot_background():
    source = (FEATURES / "arch/aarch64/registry.c").read_text()
    assert '#include "fm_event.h"' in source
    assert "FM_ON(FM_BootBackground, fm_features_start);" in source


def feature_row(tmp_path, *defines):
    """The menu row FM_FEATURE declares, as the preprocessor leaves it."""
    for name in ('fm_event.h', 'x70_menu.h'):
        (tmp_path / name).write_text('')
    source = tmp_path / 'feature.c'
    source.write_text('#include "fm_features.h"\nFM_FEATURE("MATTE");\n')
    text = subprocess.run([os.environ.get('CC', 'cc'), '-E', '-P', f'-I{tmp_path}', f'-I{FEATURES / "include"}',
                           '-U__aarch64__', '-DFM_FEATURE_KEY=7', '-DFM_FEATURE_HIDDEN_DEFAULT=0', *defines, str(source)],
                          check=True, capture_output=True, text=True).stdout
    return ' '.join(text.split('X70_MENU_ITEM_OF_FEATURE(', 1)[1].split())


def test_a_feature_switch_is_no_function_of_a_button_or_of_q(tmp_path):
    """A card body lists every row that is not excluded: 27 switches stood in the X-S10's lists, MATTE among them,
    where the user takes it for the setting of that name."""
    row = feature_row(tmp_path, '-DA7_CARD_TARGET=1')
    assert '.label = "MATTE"' in row
    assert '.assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,' in row
    assert 'assignment_exclusions' not in feature_row(tmp_path)     # EXR II's item has no such field
