"""Session fixture `camera`: one strict graph-board SD boot of the film-sims card (film_camera.py)."""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

from decomp.mods.film_sims.xpp.tests.film_camera import camera  # noqa: E402,F401
