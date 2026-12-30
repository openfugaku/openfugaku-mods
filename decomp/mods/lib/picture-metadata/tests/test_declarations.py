"""Selected MakerNote declarations respect stock, legacy owners, and capacity."""

from hashlib import sha256
import json
from pathlib import Path
from struct import pack

import pytest

from decomp.tools import mod_picture_metadata


ROOT = Path(__file__).resolve().parents[5]


def fixture():
    table = bytearray(64)
    table[:2] = pack("<H", 0x1401)
    table[32:34] = pack("<H", 0x1402)
    inventory = {
        "namespace": "EXR II MakerNote kind 2",
        "symbol": "exif_maker_directory_table",
        "address": "0x4",
        "count": 2,
        "stride": 32,
        "capacity": 16,
        "sha256": sha256(table).hexdigest(),
    }
    target = {
        "firmware": "fixture",
        "picture_metadata": {
            "maker_note": inventory,
            "retained": [
                {"owner": "film-grain", "ids": ["0x1f01", "0x1047"]},
                {"owner": "tone-steps", "ids": ["0x1f04"]},
            ],
        },
    }
    stock = [{"base": 0, "data": bytes(4) + table}]
    symbols = {inventory["symbol"]: 4}
    return target, stock, symbols


def declaration(tag, *, owner=35, kind=3, version=1):
    return list(mod_picture_metadata.declarations(pack("<IHBBII", owner, tag, kind, version, 0, 0))[0])


def validate(records=(), *, selected=("film-grain", "tone-steps"), target=None, stock=None, symbols=None):
    default_target, default_stock, default_symbols = fixture()
    mod_picture_metadata.validate(target or default_target,
                                  [("clarity", row) for row in records],
                                  default_stock if stock is None else stock,
                                  default_symbols if symbols is None else symbols,
                                  selected_owners=selected)


def test_selected_retained_tags_share_stock_and_new_declaration_capacity():
    validate([declaration(0x1f03)])


def test_stock_id_is_refused():
    with pytest.raises(ValueError, match=r"fixture EXR II MakerNote kind 2 0x1401: clarity .*conflicts with stock"):
        validate([declaration(0x1401)])


def test_retained_id_is_refused_with_its_selected_owner():
    with pytest.raises(ValueError, match=r"0x1f01: clarity .*conflicts with film-grain"):
        validate([declaration(0x1f01)])


def test_duplicate_ids_across_selected_libraries_are_refused():
    target, stock, symbols = fixture()
    records = [("clarity", declaration(0x1f03)), ("another-library", declaration(0x1f03, owner=36))]
    with pytest.raises(ValueError, match=r"0x1f03: another-library .*conflicts with clarity"):
        mod_picture_metadata.validate(target, records, stock, symbols,
                                     selected_owners={"film-grain", "tone-steps"})


def test_unselected_retained_owner_does_not_reserve_its_tag():
    validate([declaration(0x1f01)], selected=())


def test_stale_inventory_bytes_are_refused():
    target, stock, symbols = fixture()
    stock[0]["data"] = bytes(68)
    with pytest.raises(ValueError, match="stale stock writer inventory"):
        validate([declaration(0x1f03)], target=target, stock=stock, symbols=symbols)


def test_missing_inventory_is_refused_for_selected_declarations():
    target, stock, symbols = fixture()
    del target["picture_metadata"]["maker_note"]
    with pytest.raises(ValueError, match="missing stock writer inventory"):
        validate([declaration(0x1f03)], target=target, stock=stock, symbols=symbols)


def test_capacity_counts_stock_retained_and_new_rules_together():
    target, stock, symbols = fixture()
    target["picture_metadata"]["maker_note"]["capacity"] = 5
    validate(target=target, stock=stock, symbols=symbols)
    with pytest.raises(ValueError, match="2 stock rules and 5 selected declarations exceed writer capacity 5"):
        validate([declaration(0x1f03), declaration(0x1f05)], target=target, stock=stock, symbols=symbols)


def test_selected_declarations_fit_snapshot_capacity():
    records = [declaration(0x5000 + index) for index in range(33)]
    with pytest.raises(ValueError, match="36 selected declarations exceed snapshot capacity 32"):
        validate(records)
