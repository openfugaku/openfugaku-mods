#!/usr/bin/env python3
"""Generate the action, menu tree, and stock projection declarations."""
import json

from decomp.mods.lib.actions.fm_declarations import (a7_placement_header, action_header, assignment_catalog, generate,
                                                     menu_catalog, menu_header, menu_records,
                                                     occurrence_catalog, projection_files)
from decomp.mods.lib.actions.fm_i18n import (PACK_DATA_FILE, SOURCE_FILE, delivers_pack, dumps as catalog_text,
                                             language_pack, locale_catalogs, pack_data_header,
                                             pack_header_lines, source_catalog, target_languages)


def outputs(declarations, components, target):
    # Every header, whatever the components link. The components are only the
    # ones that declare something (selection mode "declarations"), so a library
    # that includes these headers, such as lib/menu-tree's records.c, can be
    # linked by components that were pruned. On the X100T 1.11 the shared group
    # was lib/features and lib/menu-setup: neither links lib/menu-tree/exr2, so
    # fm_projection_records.h was not written and records.c failed to compile.
    # The content depends only on the declarations.
    del components
    # Only a body that loads the pack (fm_i18n.pack_extension) gets one and
    # compiles its reader; every other body keeps the declared English.
    catalogs = locale_catalogs() if delivers_pack(target['name']) else {}
    languages = target_languages(target.get('firmware', target['name']))[0] if catalogs else None
    # The translated text goes to the SD card in the sd-boot-v2-runtime locales extension,
    # not the image (decomp/mods/locales/README.md).
    pack = language_pack(declarations, catalogs, languages)
    return [
        ('fm_action_declarations.h', action_header(declarations, pack_header_lines(pack))),
        ('fm_assignment_catalog.generated.json', json.dumps(
            assignment_catalog(declarations), sort_keys=True, indent=2) + '\n'),
        ('fm_menu_declarations.h', menu_header(declarations)),
        ('fm_menu_catalog.json', json.dumps(menu_catalog(declarations), indent=2) + '\n'),
        ('fm_menu_occurrences.generated.json', json.dumps(
            occurrence_catalog(declarations), sort_keys=True, indent=2) + '\n'),
        ('fm_menu_a7_placements.generated.h', a7_placement_header(declarations)),
        ('fm_menu_records.json', json.dumps(menu_records(declarations), sort_keys=True, indent=2) + '\n'),
        # The English text translators work from (decomp/mods/locales/README.md).
        (SOURCE_FILE, catalog_text(source_catalog(declarations))),
        (PACK_DATA_FILE, pack_data_header(pack)),
        *projection_files(declarations),
    ]


if __name__ == '__main__':
    generate(outputs)
