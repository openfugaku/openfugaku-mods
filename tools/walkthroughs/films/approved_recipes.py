"""Resolve approved cross-camera film recipes from their shared tone reference."""


def remapped_recipe(document, slug, firmware_id):
    """Combine a film's X70 color data, shared approved tone, and body overrides."""
    film = next((row for row in document['films'] if row['slug'] == slug), None)
    if film is None:
        return None

    by_firmware = document.get('by_firmware', {})
    tone_firmware = document['tone_reference_firmware']
    tone = next(row for row in by_firmware[tone_firmware] if row['slug'] == slug)
    body = next((row for row in by_firmware.get(firmware_id, ()) if row['slug'] == slug), {})
    return {**film, 'segments': tone['segments'], 'points': tone['points'], **body}
