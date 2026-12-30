"""Generate report codecs using the same pinned upstream and writer as settings."""
import argparse
import tempfile
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import sys

HERE=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('settings_generation',HERE.parent/'lib/settings/generate.py')
settings=importlib.util.module_from_spec(spec);spec.loader.exec_module(settings)

def generate(output):
    settings.checked_revision(settings.UPSTREAM,settings.GENERATOR_REVISION)
    settings.checked_revision(settings.UPSTREAM/'jsmn',settings.JSMN_REVISION)
    output=Path(output);output.mkdir(parents=True,exist_ok=True)
    metadata=dict(generator=settings.GENERATOR_REVISION,schemas={},outputs={})
    for path in sorted([*(HERE/'schemas').glob('*.schema.json'),settings.REPOSITORY/'fujimod/apps/web/src/bug/link.schema.json']):
        name=path.name.split('.')[0];schema=json.loads(path.read_bytes());root=schema['$id']
        c,h=output/(name+'.c'),output/(name+'.h')
        subprocess.run([sys.executable,str(settings.UPSTREAM/'json_schema_to_c.py'),str(path),str(c),str(h)],check=True)
        c.write_text(c.read_text()+settings.writer_code(schema))
        h.write_text(h.read_text()+f'\nstruct x70_json_writer;\nvoid json_defaults_{root}({root}_t *);\nint json_emit_{root}(const {root}_t *,const {root}_t *,struct x70_json_writer *);\nint json_write_{root}(const {root}_t *,char *,int);\n')
        metadata['schemas'][path.name]=hashlib.sha256(path.read_bytes()).hexdigest()
    # Reuse the existing committed bitmap font; report UI needs no new font engine.
    spec=importlib.util.spec_from_file_location('footer_font',HERE.parent/'fujimod/render_assets.py')
    font=importlib.util.module_from_spec(spec);spec.loader.exec_module(font)
    # The report's sentence-case exit description needs a capital D.
    glyphs={**font.FONT,'D':['####.','#...#','#...#','#...#','#...#','#...#','####.']}
    rows=[]
    for character in range(32,127):
        glyph=glyphs.get(chr(character),[])
        values=[sum((v=='#') << (4-i) for i,v in enumerate(row)) for row in glyph]
        rows.append('    {'+','.join(map(str,(values+[0]*9)[:9]))+'}')
    (output/'font.h').write_text('/* Generated from the committed FujiMod footer font. */\nstatic const unsigned char report_font[95][9]={\n'+',\n'.join(rows)+'\n};\n')
    (output/'brand.h').write_text('/* Generated from the committed FujiMod wordmark. */\nstatic const char report_brand[][57]={\n'+',\n'.join('    '+json.dumps(row) for row in font.WORDMARK)+'\n};\n')
    for p in sorted(output.iterdir()):
        if p.name!='generation.json':metadata['outputs'][p.name]=hashlib.sha256(p.read_bytes()).hexdigest()
    (output/'generation.json').write_text(json.dumps(metadata,indent=2)+'\n')

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check',action='store_true')
    parser.add_argument('--out',type=Path,default=HERE/'generated')
    args=parser.parse_args()
    if args.check:
        with tempfile.TemporaryDirectory(prefix='report-codecs-') as temporary:
            output=Path(temporary);generate(output)
            expected={p.name:p.read_bytes() for p in output.iterdir()}
            actual={p.name:p.read_bytes() for p in args.out.iterdir() if p.is_file()}
            if actual!=expected:parser.exit(1,'Report codecs differ; run generate.py\n')
    else:generate(args.out)

if __name__=='__main__':main()
