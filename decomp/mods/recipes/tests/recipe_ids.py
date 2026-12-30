"""The generator of recipes' X-Processor 4 setting ids, for the tests (its directory name is no package name)."""
import importlib.util
from pathlib import Path

GENERATOR = Path(__file__).resolve().parents[2] / 'lib/stock-settings/xp4/recipe-ids/generate.py'
_spec = importlib.util.spec_from_file_location('recipes_xp4_property_ids', GENERATOR)
property_ids = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(property_ids)
