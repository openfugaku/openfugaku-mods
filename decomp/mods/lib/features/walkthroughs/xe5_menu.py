"""Check both visibility states for every entry in registry order."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, stock_menu


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('HIDE FEATURES in the FUJIMOD menu', role='test')
def xe5_visibility(camera, guide):
    menu = CaptureChoices(camera, guide)
    # Each linked feature contributes one {key, label pointer} record.
    first = camera.symbols['__fm_feature_registry_start']
    end = camera.symbols['__fm_feature_registry_end']
    assert end > first and (end - first) % 16 == 0
    labels = []
    for address in range(first, end, 16):
        pointer = int.from_bytes(camera.board.read_memory(address + 8, 8, 0), 'little')
        text = bytes(camera.board.read_memory(pointer, 27, 0))
        labels.append(text.split(b'\0', 1)[0].decode('ascii'))

    capacity = menu.target['menu_projection_rows']
    pages = [labels[i:i + capacity] for i in range(0, len(labels), capacity)]
    titles = ['HIDE FEATURES'] if len(pages) == 1 else [
        f'HIDE FEATURES {i + 1}/{len(pages)}' for i in range(len(pages))]
    menu.open(titles[0], extra_lists=titles)
    for page, entries in enumerate(pages):
        if page:
            menu.change_list(titles[page])
        for row, name in enumerate(entries):
            for index in (1, 0):
                menu.choose(row, name, ('SHOW', 'HIDE'), index)
    camera.return_to_shooting()
