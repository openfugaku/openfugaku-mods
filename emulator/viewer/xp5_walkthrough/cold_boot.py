"""The generic cold-booted XP5 camera, selected by a body's walkthrough catalog."""
from .camera import Xp5Camera


class ColdBootCamera(Xp5Camera):
    """A body whose walkthrough catalog supplies every fact: nothing body-specific lives here."""
