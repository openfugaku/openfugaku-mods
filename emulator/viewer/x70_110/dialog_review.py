"""Passive ownership and scene admission for the native field review."""



def capture_pages(camera, parent_pages):
    # The dialog retains its Q/Fn/list parent cursor while RESET's native
    # scene paints it. Page admission follows that exact owner's modal.
    from ..dialog_memory import owned_review
    if owned_review(camera) is not None:
        return (0x1a2,)
    return parent_pages() if callable(parent_pages) else parent_pages


def quick_menu_parent_pages(camera, q_page):
    # Native Q cancellation can finish after the key packet is consumed.
    # Require the shooting scene once its cursor closes, rather than
    # waiting for another Q publication that the controller will not draw.
    active = camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active'])
    return (q_page,) if active else camera._shooting_pages()
