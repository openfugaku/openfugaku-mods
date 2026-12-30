"""Select the linked menu body and stock occurrence data independently."""
import argparse
import json
from pathlib import Path


HEADER = "fm_menu_selection.generated.h"


def plan(_target, _selection):
    from decomp.tools.mod_ninja_assets import GeneratorPlan

    return GeneratorPlan((HEADER,), inputs=())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--selection", type=Path, required=True)
    args = parser.parse_args()
    selection = set(json.loads(args.selection.read_text()))
    # lib-stock-menu-tree: stock's menu read in place, whose user (Focalized UI on X-Processor 5)
    # answers the body's functions over it.
    body = selection & {"lib-menu-provider-stock", "lib-menu-provider-stock/xpp",
                        "lib-menu-provider-stock/xp4", "lib-stock-menu-tree"}
    names = selection & {"lib-menu-provider-stock/exr2", "lib-menu-provider-stock/xpp",
                         "lib-menu-provider-stock/xp4"}
    (args.out / HEADER).write_text(
        f"#define FM_MENU_HAS_FEATURES {int('lib-features' in selection)}\n"
        f"#define FM_MENU_HAS_BODY {int(bool(body))}\n"
        f"#define FM_MENU_HAS_STOCK_NAMES {int(bool(names))}\n"
    )


if __name__ == "__main__":
    main()
