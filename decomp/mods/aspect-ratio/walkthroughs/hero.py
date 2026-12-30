"""IMAGE SIZE, DESQUEEZE and DESQUEEZE JPEG card previews."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.framing.outcomes import image_size as selected_size
from tools.walkthroughs.framing.size import choose_size, linked_size_keys, xt20_image_size
from .image_size import SIZES, SIZE_KEYS, size_item


@walkthrough('IMAGE SIZE: L, M and S', role='hero', feature='aspect_ratio', hero=size_item)
def image_size(camera, guide):
    """Apply and verify each native image size option."""
    if keys := linked_size_keys(camera):
        for index, label in enumerate(SIZES):
            choose_size(camera, guide, index)
            camera.open_menu_item(size_item)
            with guide.step(f'IMAGE SIZE: {label}', hold=1.2, still=index == 0):
                assert camera.menu()['selected_item']['value'] == keys[index]
                assert xt20_image_size(camera) == index
            camera.return_to_shooting()
        return
    for index, label in enumerate(SIZES):
        choose_size(camera, guide, index)
        camera.return_to_shooting()

        def verify(camera, guide, index=index, label=label):
            camera.return_to_shooting()
            with guide.step(t'Choose {size_item.path()}'):
                camera.select_menu_item(size_item)
            camera.open_menu_item(size_item)
            with guide.step(f'IMAGE SIZE: {label}', hold=1.2, still=index == 0):
                assert camera.menu()['selected_item']['value'] == SIZE_KEYS[index]
                assert selected_size(camera) == index
            camera.press('back', navigation=True)
            camera.return_to_shooting()

        camera.verify_option('shape_image_size_menu', index, verify)
