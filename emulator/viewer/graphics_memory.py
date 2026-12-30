"""Straight-alpha OSD composition from checked RAM window descriptions."""

def compose_graphics(read, canvas_width, canvas_height, planes):
    """Read the ordered native OSD windows, preserving their straight alpha."""
    from PIL import Image
    result = Image.new('RGBA', (canvas_width, canvas_height))
    for plane in planes:
        if plane['layer'] != 1 or not plane.get('visible', True):
            continue
        width, height, stride = plane['width'], plane['height'], plane['stride_bytes']
        alpha, scale = plane['alpha_field'], plane.get('scale', 1)
        if (plane['packing'] != 'ABGR byte order, byte 0 straight alpha'
                or not 0 < width <= stride // 4 <= 4096 or stride % 4
                or not 0 < height <= 2160 or not 0 <= alpha <= 128
                or not 1 <= scale <= 4):
            raise RuntimeError('Unsupported native OSD window format')
        raw = read(int(plane['source'], 0), (height - 1) * stride + width * 4)
        # The final row need not contain stride padding.
        padded = raw + bytes(stride * height - len(raw))
        image = Image.frombytes('RGBA', (stride // 4, height), padded, 'raw', 'ABGR').crop((0, 0, width, height))
        if alpha != 128:
            image.putalpha(image.getchannel('A').point(lambda value: (value * alpha + 64) // 128))
        if scale != 1:
            image = image.resize((width * scale, height * scale), Image.Resampling.NEAREST)
        result.alpha_composite(image, tuple(plane['origin']))
    return result

