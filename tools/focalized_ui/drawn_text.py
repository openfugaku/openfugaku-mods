"""The texts Focalized UI last drew, read from the host's layer tree.

Mirrors of focal_layer_tree.h and focal_display_list.h, whose structs with
pointers have an ARM32 and an LP64 (AArch64) layout. A text counts when
its layer is reachable from the screen layer, not hidden, and was composed
with a nonempty box and nonzero opacity at the last draw.
"""
import ctypes

LAYER_NONE = 0xffff
LAYER_HIDDEN = 1 << 2
DL_TEXT = 2


class Span(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in
                ('first', 'count', 'text_first', 'text_bytes')]


class LayerModel(ctypes.Structure):
    _fields_ = [('id', ctypes.c_uint32),
                ('parent', ctypes.c_uint16), ('first_child', ctypes.c_uint16),
                ('next_sibling', ctypes.c_uint16), ('flags', ctypes.c_uint16),
                ('paints', ctypes.c_uint16), ('filter', ctypes.c_uint8),
                ('dim', ctypes.c_uint8)] + [
                (name, ctypes.c_float) for name in (
                    'frame_x', 'frame_y', 'width', 'height', 'bounds_origin_x',
                    'bounds_origin_y', 'position_x', 'position_y', 'scale_x',
                    'scale_y', 'anchor_x', 'anchor_y', 'opacity', 'halo')] + [
                ('content', Span), ('content_revision', ctypes.c_uint32)]


class LayerPlacement(ctypes.Structure):
    _fields_ = [(name, ctypes.c_float) for name in ('scale_x', 'scale_y', 'x', 'y')]


class LayerDraw(ctypes.Structure):
    _fields_ = [('changes', ctypes.c_uint16), ('dirty_count', ctypes.c_uint8),
                ('drawn_dim', ctypes.c_uint8),
                ('drawn_flags', ctypes.c_uint16),
                ('dirty', ctypes.c_int16 * 8), ('drawn_box', ctypes.c_int16 * 4),
                ('map_state', ctypes.c_uint16), ('drawn_opacity', ctypes.c_float),
                ('drawn_x', ctypes.c_float), ('drawn_y', ctypes.c_float),
                ('map', LayerPlacement)]


class Layer(ctypes.Structure):
    _fields_ = [('model', LayerModel), ('draw', LayerDraw)]


def _tree_fields(pointer):
    return [('layers', pointer), ('capacity', ctypes.c_uint16),
            ('count', ctypes.c_uint16), ('free_list', ctypes.c_uint16),
            ('arena', pointer), ('compact_spans', pointer),
            ('removed_box', ctypes.c_int16 * 4), ('find_slots', pointer),
            ('map_steps', pointer), ('filter_removed', pointer),
            ('content_generation', ctypes.c_uint32)]


def _arena_fields(pointer):
    return [('items', pointer), ('item_capacity', ctypes.c_uint32),
            ('items_used', ctypes.c_uint32), ('text', pointer),
            ('text_capacity', ctypes.c_uint32), ('text_used', ctypes.c_uint32)]


class Tree(ctypes.Structure):
    _fields_ = _tree_fields(ctypes.c_uint32)


class Arena(ctypes.Structure):
    _fields_ = _arena_fields(ctypes.c_uint32)


class TreeLP64(ctypes.Structure):
    _fields_ = _tree_fields(ctypes.c_uint64)


class ArenaLP64(ctypes.Structure):
    _fields_ = _arena_fields(ctypes.c_uint64)


def lp64(symbols):
    """Whether the build is AArch64: the X-Processor 5 half of the runtime is
    the one that is."""
    return 'FM_FocalHostXp5_state' in symbols


class Item(ctypes.Structure):
    _fields_ = [('op', ctypes.c_uint8), ('a', ctypes.c_uint8), ('b', ctypes.c_uint8),
                ('c', ctypes.c_uint8), ('x', ctypes.c_int16), ('y', ctypes.c_int16),
                ('w', ctypes.c_int16), ('h', ctypes.c_int16),
                ('rgba', ctypes.c_uint32), ('arg', ctypes.c_uint32)]


def _word(board, address):
    return int.from_bytes(bytes(board.read_memory(address, 4, 0)), 'little')


def _pointer(board, symbols, address):
    return int.from_bytes(bytes(board.read_memory(address, 8 if lp64(symbols) else 4, 0)), 'little')


def _struct(board, cls, address):
    return cls.from_buffer_copy(bytes(board.read_memory(address, ctypes.sizeof(cls), 0)))


def _arena(board, symbols, tree):
    return _struct(board, ArenaLP64 if lp64(symbols) else Arena, tree.arena)


def _array(board, cls, address, count):
    data = bytes(board.read_memory(address, ctypes.sizeof(cls) * count, 0))
    return (cls * count).from_buffer_copy(data)


def layer_array(board, symbols, tree):
    """The tree's layers, refused when this mirror of focal_layer_tree.h is
    not the size the running build's layers are."""
    layer_bytes = _word(board, int(symbols['FM_FocalHost_layerBytes']))
    if layer_bytes != ctypes.sizeof(Layer):
        raise ValueError(f'GL layers are {layer_bytes} bytes; this mirror of '
                         f'focal_layer_tree.h is {ctypes.sizeof(Layer)}')
    return _array(board, Layer, tree.layers, tree.capacity)


def toolkit_tree(board, symbols):
    """(tree, layers) of the toolkit's layer tree, or None before the toolkit
    exists. No layer at or past the count is linked, so walks refuse a link
    there."""
    toolkit = _pointer(board, symbols, symbols['FM_FocalHost__toolkit'])
    if not toolkit:
        return None
    address = toolkit + _word(board, symbols['FM_FocalHost_treeOffset'])
    tree = _struct(board, TreeLP64 if lp64(symbols) else Tree, address)
    if not 0 < tree.count <= tree.capacity:
        raise ValueError('GL layer tree has an invalid count')
    return tree, layer_array(board, symbols, tree)


def drawn_texts(board, symbols):
    """Every text of a shown GL layer, in tree order."""
    return [text for text, _ in drawn_text_boxes(board, symbols)]


def drawn_text_boxes(board, symbols, *, text_bounds=False):
    """Texts and their screen boxes, in tree order.

    Read the bounds of the text item itself with text_bounds, or the current
    drawn bounds of its layer by default.
    """
    found_tree = toolkit_tree(board, symbols)
    if found_tree is None:
        return []
    tree, layers = found_tree
    arena = _arena(board, symbols, tree)
    texts = []
    pending, visited = [0], set()
    while pending:
        index = pending.pop()
        if index >= tree.count or index in visited:
            raise ValueError('GL layer tree has an invalid child chain')
        visited.add(index)
        layer = layers[index]
        if layer.model.flags & LAYER_HIDDEN:
            continue
        box = layer.draw.drawn_box
        if (box[2] > box[0] and box[3] > box[1] and layer.draw.drawn_opacity > 0
                and layer.model.content.count):
            items = _array(board, Item, arena.items + layer.model.content.first * ctypes.sizeof(Item),
                           layer.model.content.count)
            if text_bounds:
                x, y, sx, sy = _content_origin(layers, index, tree.capacity)
            for item in items:
                length = item.arg >> 24
                if item.op & 0x7f == DL_TEXT and length:
                    raw = bytes(board.read_memory(arena.text + (item.arg & 0xffffff), length, 0))
                    if text_bounds:
                        box = (x + sx * item.x / SUBPIXEL, y + sy * item.y / SUBPIXEL,
                               x + sx * (item.x + item.w) / SUBPIXEL,
                               y + sy * (item.y + item.h) / SUBPIXEL)
                    texts.append((raw.decode('utf-8', 'replace'), tuple(box)))
        children = []
        child = layer.model.first_child
        while child != LAYER_NONE:
            if child >= tree.count or len(children) >= tree.count:
                raise ValueError('GL layer tree has an invalid sibling chain')
            children.append(child)
            child = layers[child].model.next_sibling
        pending.extend(reversed(children))
    return texts


DL_HIT = 8  # enum Focal_DLOp
SUBPIXEL = 8  # FOCAL_DL_SUBPIXEL


def _content_origin(layers, index, capacity, *, own_origin=True):
    """Public compose_map: own bounds origin affects content, not the frame."""
    x = y = 0.0
    scale_x = scale_y = 1.0
    for depth in range(capacity):
        layer = layers[index]
        sx, sy = layer.model.scale_x, layer.model.scale_y
        ox = layer.model.bounds_origin_x if depth or own_origin else 0
        oy = layer.model.bounds_origin_y if depth or own_origin else 0
        x = (layer.model.frame_x + layer.model.anchor_x - sx * layer.model.anchor_x + layer.model.position_x
             + sx * (x - ox))
        y = (layer.model.frame_y + layer.model.anchor_y - sy * layer.model.anchor_y + layer.model.position_y
             + sy * (y - oy))
        scale_x *= sx
        scale_y *= sy
        if layer.model.parent == LAYER_NONE:
            break
        index = layer.model.parent
    return x, y, scale_x, scale_y


def _frame_box(layers, index, capacity):
    """A mask's composed frame, independent of whether its own content paints."""
    layer = layers[index]
    x, y, sx, sy = _content_origin(layers, index, capacity, own_origin=False)
    right, bottom = x + sx * layer.model.width, y + sy * layer.model.height
    return min(x, right), min(y, bottom), max(x, right), max(y, bottom)


def shown_layer_frames(board, symbols, ids):
    """{id: composed frame box (x0, y0, x1, y1)} for each of `ids` whose layer
    is reachable from the screen layer and not hidden, nor under a hidden one."""
    found_tree = toolkit_tree(board, symbols)
    if found_tree is None:
        return {}
    tree, layers = found_tree
    wanted, found, pending, visited = set(ids), {}, [0], set()
    while pending and len(found) < len(wanted):
        index = pending.pop()
        if index >= tree.count or index in visited:
            raise ValueError('GL layer tree has an invalid child chain')
        visited.add(index)
        layer = layers[index]
        if layer.model.flags & LAYER_HIDDEN:
            continue
        if layer.model.id in wanted:
            found[layer.model.id] = _frame_box(layers, index, tree.capacity)
        child = layer.model.first_child
        while child != LAYER_NONE:
            if child >= tree.count:
                raise ValueError('GL layer tree has an invalid sibling chain')
            pending.append(child)
            child = layers[child].model.next_sibling
    return found


def drawn_scroll_view(board, symbols, labels):
    """Observe one vertical clipped content layer containing the named texts.

    Read only the published runtime tree and public compositor/display-list
    structs. Text extents, not a shared layer's extent, establish visibility.
    """
    found_tree = toolkit_tree(board, symbols)
    if found_tree is None:
        return None
    tree, layers = found_tree
    arena = _arena(board, symbols, tree)
    labels = set(labels)
    views, visited, pending = {}, set(), [0]
    while pending:
        index = pending.pop()
        if index >= tree.capacity or index in visited:
            raise ValueError('GL layer tree has an invalid child chain')
        visited.add(index)
        layer = layers[index]
        if layer.model.flags & LAYER_HIDDEN or layer.model.opacity <= 0 or layer.draw.drawn_opacity <= 0:
            continue
        child = layer.model.first_child
        while child != LAYER_NONE:
            if child >= tree.capacity or child in pending:
                raise ValueError('GL layer tree has an invalid sibling chain')
            pending.append(child)
            child = layers[child].model.next_sibling
        if layer.draw.drawn_opacity <= 0 or not layer.model.content.count:
            continue
        # Find the nearest clipping ancestor and its direct content child.
        content, clip, ancestors = index, layer.model.parent, {index}
        while clip != LAYER_NONE:
            if clip >= tree.capacity or clip in ancestors:
                raise ValueError('GL layer tree has an invalid parent chain')
            ancestors.add(clip)
            if layers[clip].model.flags & (1 << 4):  # FOCAL_LAYER_MASKS_TO_BOUNDS
                break
            content, clip = clip, layers[clip].model.parent
        if clip == LAYER_NONE:
            continue
        viewport = layers[clip]
        # current_box() intersects ancestor frame masks, not their painted
        # drawn_box. A nonpainting scroll container has an empty drawn_box.
        clip_box = _frame_box(layers, 0, tree.capacity)
        ancestor, chain = clip, set()
        while ancestor != LAYER_NONE:
            if ancestor >= tree.capacity or ancestor in chain:
                raise ValueError('GL layer tree has an invalid parent chain')
            chain.add(ancestor)
            mask = layers[ancestor]
            if mask.model.flags & (1 << 4):
                bounds = _frame_box(layers, ancestor, tree.capacity)
                clip_box = (max(clip_box[0], bounds[0]), max(clip_box[1], bounds[1]),
                            min(clip_box[2], bounds[2]), min(clip_box[3], bounds[3]))
            ancestor = mask.model.parent
        if (viewport.model.width <= 0 or viewport.model.height <= 0
                or clip_box[2] <= clip_box[0] or clip_box[3] <= clip_box[1]):
            continue
        items = _array(board, Item, arena.items + layer.model.content.first * ctypes.sizeof(Item),
                       layer.model.content.count)
        x, y, sx, sy = _content_origin(layers, index, tree.capacity)
        if sx <= 0 or sy <= 0:
            raise ValueError('Vertical text observation requires positive layer scales')
        for item in items:
            length = item.arg >> 24
            if item.op != DL_TEXT or not length or not item.rgba >> 24:
                continue
            raw = bytes(board.read_memory(arena.text + (item.arg & 0xffffff), length, 0))
            text = raw.decode('utf-8', 'replace')
            if text not in labels:
                continue
            view = views.setdefault((clip, content), dict(
                offset=layers[content].model.bounds_origin_y,
                content=layers[content].model.height, viewport=viewport.model.height, boxes={}))
            box = (x + sx * item.x / SUBPIXEL, y + sy * item.y / SUBPIXEL,
                   x + sx * (item.x + item.w) / SUBPIXEL,
                   y + sy * (item.y + item.h) / SUBPIXEL)
            # A clipped fragment is not evidence that the whole name was shown.
            if (box[2] > box[0] and box[3] > box[1]
                    and clip_box[0] <= box[0] and clip_box[1] <= box[1]
                    and box[2] <= clip_box[2] and box[3] <= clip_box[3]):
                view['boxes'][text] = box
    if len(views) > 1:
        raise ValueError('Named texts belong to multiple drawn scroll views')
    return next(iter(views.values()), None)


def scroll_view_diagnostic(board, symbols, labels):
    """Retain raw public layer/text observations, without eligibility filtering."""
    result = dict(expected_labels=sorted(set(labels)), layers=[], texts=[],
                  available_entrypoints={name: address for name, address in symbols.items()
                      if name.startswith(('Focal_ScrollView_', 'FM_FocalHost_'))
                      or name == 'FM_FocalHost__toolkit'})
    result['toolkit'] = _pointer(board, symbols, symbols['FM_FocalHost__toolkit'])
    found_tree = toolkit_tree(board, symbols)
    if found_tree is None:
        return result
    tree, layers = found_tree
    result['tree'] = dict(count=tree.count, capacity=tree.capacity)
    arena = _arena(board, symbols, tree)
    pending, visited = [(0, False)], set()
    while pending:
        index, hidden = pending.pop()
        if index >= tree.capacity or index in visited:
            raise ValueError('GL layer tree has an invalid child chain')
        visited.add(index)
        layer = layers[index]
        hidden = hidden or bool(layer.model.flags & LAYER_HIDDEN)
        children, child = set(), layer.model.first_child
        while child != LAYER_NONE:
            if child >= tree.capacity or child in children:
                raise ValueError('GL layer tree has an invalid sibling chain')
            children.add(child)
            pending.append((child, hidden))
            child = layers[child].model.next_sibling
        ancestors, ancestor = [], layer.model.parent
        while ancestor != LAYER_NONE:
            if ancestor >= tree.capacity or ancestor in ancestors or ancestor == index:
                raise ValueError('GL layer tree has an invalid parent chain')
            ancestors.append(ancestor)
            ancestor = layers[ancestor].model.parent
        clips = [i for i in ancestors if layers[i].model.flags & (1 << 4)]
        geometry = dict(index=index, id=layer.model.id, parent=layer.model.parent, flags=layer.model.flags,
            hidden=hidden, frame=[layer.model.frame_x, layer.model.frame_y, layer.model.width, layer.model.height],
            bounds_origin=[layer.model.bounds_origin_x, layer.model.bounds_origin_y],
            position=[layer.model.position_x, layer.model.position_y], scale=[layer.model.scale_x, layer.model.scale_y],
            opacity=layer.model.opacity, drawn_opacity=layer.draw.drawn_opacity,
            drawn_box=list(layer.draw.drawn_box), clipping_ancestors=clips,
            content_first=layer.model.content.first, content_count=layer.model.content.count)
        result['layers'].append(geometry)
        if not layer.model.content.count:
            continue
        items = _array(board, Item, arena.items + layer.model.content.first * ctypes.sizeof(Item),
                       layer.model.content.count)
        x, y, sx, sy = _content_origin(layers, index, tree.capacity)
        for ordinal, item in enumerate(items):
            length = item.arg >> 24
            if item.op & 0x7f != DL_TEXT or not length:
                continue
            raw = bytes(board.read_memory(arena.text + (item.arg & 0xffffff), length, 0))
            text = raw.decode('utf-8', 'replace')
            result['texts'].append(dict(text=text, matches_label=text in labels, layer=index,
                item=ordinal, op=item.op, rgba=item.rgba, alpha=item.rgba >> 24,
                extent=[item.x / SUBPIXEL, item.y / SUBPIXEL,
                        item.w / SUBPIXEL, item.h / SUBPIXEL],
                composed_box=[x + sx * item.x / SUBPIXEL, y + sy * item.y / SUBPIXEL,
                    x + sx * (item.x + item.w) / SUBPIXEL,
                    y + sy * (item.y + item.h) / SUBPIXEL],
                layer_drawn_visible=not hidden and layer.draw.drawn_opacity > 0
                    and layer.draw.drawn_box[2] > layer.draw.drawn_box[0]
                    and layer.draw.drawn_box[3] > layer.draw.drawn_box[1]))
    result['native_visible_texts'] = drawn_text_boxes(board, symbols)
    return result


def drawn_hit_boxes(board, symbols):
    """[(element id, screen box x0, y0, x1, y1)] of each shown GL layer that
    has hit regions, one list per layer in tree order (back to front)."""
    found_tree = toolkit_tree(board, symbols)
    if found_tree is None:
        return []
    tree, layers = found_tree
    arena = _arena(board, symbols, tree)
    shown, pending, visited = [], [0], set()
    while pending:
        index = pending.pop()
        if index >= tree.count or index in visited:
            raise ValueError('GL layer tree has an invalid child chain')
        visited.add(index)
        layer = layers[index]
        if layer.model.flags & LAYER_HIDDEN:
            continue
        box = layer.draw.drawn_box
        if box[2] > box[0] and box[3] > box[1] and layer.draw.drawn_opacity > 0 and layer.model.content.count:
            items = _array(board, Item, arena.items + layer.model.content.first * ctypes.sizeof(Item),
                           layer.model.content.count)
            hits = [item for item in items if item.op & 0x7f == DL_HIT]
            if hits:
                x, y, sx, sy = _content_origin(layers, index, tree.capacity)
                shown.append([(item.arg, (x + sx * item.x / SUBPIXEL, y + sy * item.y / SUBPIXEL,
                                          x + sx * (item.x + item.w) / SUBPIXEL,
                                          y + sy * (item.y + item.h) / SUBPIXEL))
                              for item in hits])
        children = []
        child = layer.model.first_child
        while child != LAYER_NONE:
            if child >= tree.count or len(children) >= tree.count:
                raise ValueError('GL layer tree has an invalid sibling chain')
            children.append(child)
            child = layers[child].model.next_sibling
        pending.extend(reversed(children))
    return shown
