"""Name the files generate.py writes, from the schemas alone.

The Ninja plans read this while planning, so it runs no generator.
"""
import json
from pathlib import Path

SCHEMAS = Path(__file__).resolve().parent / 'schemas'
# The stock-choice section's body-selected stored form: the X-T20's c1..c7
# custom-profile snapshots. It is generated beside the shared codecs but
# compiled only by the persistence library a body selects. A body without
# profile copy stores the current values through stock_choices.generated.
STOCK_CHOICE_STORAGE_SCHEMAS = ('stock_choice_storage.schema.json',)
# Generated per build from that build's action catalog, never checked in.
VOCABULARY = ('actions.generated.h', 'actions.c', 'bindings.generated.h', 'bindings.c')
# Written whatever the schemas declare.
FIXED = ('af_config.def', 'codecs.h', 'stock_choice_limits.generated.h',
         'film-file.schema.json', 'recipe-file.schema.json', 'settings.schema.json')


def codec_basename(file_name, document):
    """The path, without suffix, of one schema's C codec, or None if it has none."""
    stem = file_name.removesuffix('.json')
    if (document.get('x-lossless-codec') or stem in ('settings.schema', 'controls.schema')
            or stem.endswith('-file.schema')):
        return None
    name = document.get('x-output-basename', file_name.split('.')[0])
    return 'stock-choice/' + name if file_name in STOCK_CHOICE_STORAGE_SCHEMAS else name


def output_names(schemas=SCHEMAS):
    """Every generated file, relative to the output directory."""
    codecs = []
    for source in sorted(Path(schemas).glob('*.schema.json')):
        name = codec_basename(source.name, json.loads(source.read_text()))
        if name is not None:
            codecs += (name + '.c', name + '.h')
    return (*codecs, *FIXED, *VOCABULARY)
