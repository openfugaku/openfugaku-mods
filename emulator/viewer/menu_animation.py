"""Read-only gate on the stock ov48b menu animation state
(ov48b_callback_state) and its retained object lists (ov48b_object_lists)."""
import struct


def animation_state(board, address, object_lists):
    """Observe the work gate in matching ov48b_advance_animation (X70 1.10 0x1b357c0).

    enabled is configuration, not a busy flag. A finite animation returns
    without work once frame exceeds duration, retaining enabled == 1.
    """
    raw = board.read_memory(address, 0x1a, 0)
    enabled, flags = struct.unpack_from('<2I', raw)
    duration = struct.unpack_from('<H', raw, 0xa)[0]
    repeat, frame = struct.unpack_from('<IH', raw, 0x14)
    advancing = bool(enabled and (frame <= duration or repeat == 1))
    objects = False
    if advancing and flags & 0x1f:
        # ov48b_apply_animation (X70 1.10 0x1b3541c) performs no update when every
        # retained resource is disabled. Closing Fn's assignment list leaves
        # its blink configured on precisely such an inactive object list.
        heads = struct.unpack('<40I', board.read_memory(object_lists, 160, 0))[::2]
        for head in heads:
            for _ in range(128):
                if not head:
                    break
                resource = board.read_memory(head, 0x40, 0)
                head, handle = struct.unpack_from('<2I', resource)
                if handle and struct.unpack_from('<I', resource, 0x3c)[0]:
                    objects = True
                    break
            if objects:
                break
    return dict(enabled=enabled, flags=flags, duration=duration, repeat=repeat, frame=frame,
                advancing=advancing, objects=objects, pending=advancing and objects)
