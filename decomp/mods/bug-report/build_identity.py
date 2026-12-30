"""Build identity only; the report codecs themselves are committed generated C."""
import argparse
import json
import importlib.util
import os
from pathlib import Path
import re
import subprocess
import sys

# A tree without Git records Git's null object id; the report then says that it has no commit.
NO_COMMIT='0'*40

p=argparse.ArgumentParser();p.add_argument('--out',type=Path,required=True);a=p.parse_args()
root=Path(__file__).resolve().parents[3]
from decomp.tools.mod_source_identity import source_is_dirty
from tools.release import version as release_version
spec=importlib.util.spec_from_file_location('settings_generation',root/'decomp/mods/lib/settings/generate.py')
generation=importlib.util.module_from_spec(spec);spec.loader.exec_module(generation)
for checkout,revision in {
    'microtar':'27076e1b9290e9c7842bb7890a54fcf172406c84',
    'qr-code-generator':'3c6d0b3cefb4e049dc337e82237c9644399716a8',
}.items():
    generation.checked_revision(root/'repos'/checkout,revision)
if 'FUJIMOD_COMMIT' in os.environ:
    commit=os.environ['FUJIMOD_COMMIT']
    dirty_value=os.environ.get('FUJIMOD_DIRTY')
    if not re.fullmatch('[0-9a-f]{40}',commit) or dirty_value not in ('0','1'):
        raise ValueError('Invalid captured FujiMod source identity')
    dirty=dirty_value=='1'
else:
    try:
        commit=subprocess.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip()
        dirty=source_is_dirty(root)
    except (OSError,subprocess.CalledProcessError):
        commit,dirty=NO_COMMIT,False
a.out.mkdir(parents=True,exist_ok=True)
version=release_version.current()
build=version+'-'+(os.environ.get('FUJIMOD_SHA') or ('nocommit' if commit==NO_COMMIT else commit[:7]))
(a.out/'identity.c').write_text('/* Build-generated identity. */\nconst char report_commit[41]='+json.dumps(commit)+';\nconst char report_version[]='+json.dumps(version)+';\nconst char report_build[]='+json.dumps(build)+';\nconst int report_build_dirty='+str(int(dirty))+';\n')
