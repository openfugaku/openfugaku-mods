"""Film selection identities from the linked, checked native-setting contract."""


def picker(camera, name='film_picker'):
    return camera.inventory.native_settings[camera.symbols[name]]


def selected_film(camera):
    return camera.word(picker(camera)['value_address'])
