"""Extract a standard XPP confirmation preview fixture from local ARM32 captures."""

import argparse
import json
from pathlib import Path
import struct

from tools.focalized_ui.xpp_glyph_fixture import encode


# The shared XPP mod build uses AAPCS32 and -fshort-enums. These are native
# capture layouts, separate from the browser fixture schema.
_MENU_NODE_BYTES = 208
_DIALOG_BYTES = 1968
_DIALOG_TEXT = (16, 424, 616, 1384, 1576)
_MENU_PAGE, _MENU_VALUE, _MENU_COMMAND, _MENU_INFO = 0, 2, 3, 4
_NO_OPTION = 0xffffffff


def _text(data, offset, capacity):
    text = data[offset:offset + capacity]
    end = text.find(b'\0')
    if end == -1:
        raise ValueError(f'no terminator in captured text at offset {offset}')
    return text[:end].decode('utf-8')


def _dialog(data):
    if len(data) != _DIALOG_BYTES or data[1960] != 2 or any(data[1768:1960]):
        raise ValueError('expected an XPP confirmation with two inline lines and two responses')
    return [_text(data, offset, 192) for offset in _DIALOG_TEXT]


def _node(data):
    if len(data) != _MENU_NODE_BYTES:
        raise ValueError(f'expected a {_MENU_NODE_BYTES}-byte XPP menu node')
    identity, kind, status, children, action, item_view, detail_view = struct.unpack_from(
        '<IBB2xiI4xII', data)
    if (kind not in (_MENU_PAGE, _MENU_VALUE, _MENU_COMMAND, _MENU_INFO) or
            status > 2 or item_view or data[203]):
        raise ValueError(f'unsupported XPP row layout for menu node {identity:#x}')
    label, value, title = (_text(data, offset, 48) for offset in (32, 84, 144))
    for offset in (28, 80, 140):
        resource, = struct.unpack_from('<I', data, offset)
        if resource:
            raise ValueError(f'unresolved text resource {resource:#x} in menu node {identity:#x}')
    opens, custom, row_kind, value_max_width = struct.unpack_from('<BBBxH', data, 200)
    return dict(id=identity, kind=kind, status=status, action=action, item_view=item_view,
                label=label, value=value, title=title,
                icon=list(struct.unpack_from('<B3xI', data, 132)),
                value_icon=list(struct.unpack_from('<B3xI', data, 192)),
                opens=opens, custom=custom, row_kind=row_kind,
                value_max_width=value_max_width), children, detail_view


def _menu(page_data, children, actions, confirmation_row):
    page, child_count, detail_view = _node(page_data)
    if page['kind'] != _MENU_PAGE or detail_view or not 1 <= child_count <= 128:
        raise ValueError('confirmation fixture needs a standard page with 1 to 128 children')
    if set(children) != set(range(child_count)):
        raise ValueError(f'incomplete child capture for page {page["id"]:#x}')
    rows = []
    for index in range(child_count):
        row, _, _ = _node(children[index])
        if row['kind'] == _MENU_VALUE:
            action = row['action']
            if action not in actions or len(actions[action]) < 12:
                raise ValueError(f'missing action capture for value row {row["id"]:#x}')
            kind, enabled, count, current = struct.unpack_from('<BB2xiI', actions[action])
            if (kind > 3 or enabled != (row['status'] == 0) or
                    count != 0 or current != _NO_OPTION):
                raise ValueError(f'value row {row["id"]:#x} needs a richer action fixture')
            row['action_kind'] = kind
        rows.append(row)
    if not any(row['id'] == confirmation_row and row['kind'] == _MENU_COMMAND and
               row['status'] == 0 for row in rows):
        raise ValueError(f'confirmation row {confirmation_row:#x} is not an enabled command')
    return page, rows


def extract(menu_capture, dialog, cache, pages, output, *, size, output_size, disclosure,
            accent, page_id, confirmation_row):
    """Translate recorded provider returns and renderer memory into preview inputs."""
    manifest = json.loads((menu_capture / 'captured.json').read_text(encoding='utf-8'))
    records = {}
    for name, argument, index, filename in manifest['captures']:
        key = (name, argument, index)
        if key in records or Path(filename).name != filename:
            raise ValueError(f'invalid or duplicate provider capture {key}')
        records[key] = menu_capture / filename

    def captured(path):
        data = path.read_bytes()
        # Older provider traces also copied the four bytes following a node.
        return data[:_MENU_NODE_BYTES] if len(data) == _MENU_NODE_BYTES + 4 else data

    key = ('FM_Menu_getNode', page_id, 0)
    if key not in records:
        raise ValueError(f'missing menu page capture {page_id:#x}')
    write_fixture(
        captured(records[key]),
        {index: captured(path) for (name, parent, index), path in records.items()
         if name == 'FM_Menu_getChildNode' and parent == page_id},
        {action: path.read_bytes() for (name, action, _), path in records.items()
         if name == 'FM_Action_get'},
        dialog.read_bytes(), cache.read_bytes(), pages.read_bytes(), output,
        size=size, output_size=output_size, disclosure=disclosure, accent=accent,
        page_id=page_id, confirmation_row=confirmation_row,
    )


def write_fixture(page_data, children, actions, dialog, cache, pages, output, *,
                  size, output_size=None, disclosure, accent=0, page_id, confirmation_row):
    """Validate the native capture and write the inputs consumed by the review."""
    page, rows = _menu(page_data, children, actions, confirmation_row)
    if page['id'] != page_id:
        raise ValueError(f'captured node does not match page {page_id:#x}')
    menu = dict(width=size[0], height=size[1], disclosure=disclosure, accent=accent,
                confirmation_row=confirmation_row, page=page, rows=rows)
    if output_size is not None:
        menu['output_size'] = output_size
    dialog_text = _dialog(dialog)
    glyphs = encode(cache, pages)
    output.mkdir(parents=True, exist_ok=True)
    (output / 'menu.json').write_text(json.dumps(menu, ensure_ascii=False, indent=2) + '\n',
                                      encoding='utf-8')
    (output / 'dialog.json').write_text(json.dumps(dialog_text, ensure_ascii=False) + '\n',
                                        encoding='utf-8')
    (output / 'glyphs.bin').write_bytes(glyphs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    number = lambda value: int(value, 0)
    parser.add_argument('menu_capture', type=Path, help='directory with captured.json and provider returns')
    parser.add_argument('dialog', type=Path, help='Focal_Confirmation memory capture')
    parser.add_argument('cache', type=Path, help='XPP glyph cache metadata from the open dialog')
    parser.add_argument('pages', type=Path, help='glyph coverage pages from the same cache capture')
    parser.add_argument('output', type=Path)
    parser.add_argument('--size', nargs=2, type=int, required=True, metavar=('WIDTH', 'HEIGHT'))
    parser.add_argument('--output-size', nargs=2, type=int, metavar=('WIDTH', 'HEIGHT'))
    parser.add_argument('--disclosure', type=number, required=True)
    parser.add_argument('--accent', type=int, default=0)
    parser.add_argument('--page', dest='page_id', type=number, required=True)
    parser.add_argument('--confirmation-row', type=number, required=True)
    extract(**vars(parser.parse_args()))


if __name__ == '__main__':
    main()
