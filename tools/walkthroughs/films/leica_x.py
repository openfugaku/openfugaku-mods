"""The LEICA X film and recipe files CARD FILMS ships."""
from pathlib import Path

PACK = Path(__file__).resolve().parents[3] / 'decomp/mods/card-films/builtin/leica-x'
FILM = PACK / 'FUJIMOD/FILMS/213LEICA.JSN'
RECIPE = PACK / 'FUJIMOD/RECIPES/LEICAX.JSN'
SLOT = 213
