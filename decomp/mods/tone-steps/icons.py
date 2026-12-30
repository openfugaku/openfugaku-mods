"""Generate numeric Q glyphs using the shared stock-weight stroke renderer."""
import argparse
import importlib.util
from pathlib import Path
HERE=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('nr_glyphs',HERE.parent/'lib/menu-stock-choices/noise/icons.py')
glyphs=importlib.util.module_from_spec(spec);spec.loader.exec_module(glyphs)
r=glyphs.rect
# Numeric strokes on the same 40-unit cap grid as the existing Q values.
segments=[r(0,0,24,6),r(18,0,24,23),r(18,17,24,40),r(0,34,24,40),r(0,17,6,40),r(0,0,6,23),r(0,17,24,23)]
for ch,indices in {'0':[0,1,2,3,4,5],'1':[1,2],'2':[0,1,6,4,3],'3':[0,1,2,3,6],'4':[1,2,5,6],'5':[0,2,3,5,6]}.items():
    glyphs.LETTERS[ch]=(24,[segments[i] for i in indices])
glyphs.LETTERS['+']=(24,[r(0,17,24,23),r(9,8,15,32)])
glyphs.LETTERS['-']=(24,[r(0,17,24,23)])
glyphs.LETTERS['.']=(6,[r(0,34,6,40)])
glyphs.resources=lambda:{f'tone_q_{i}':glyphs.wordmark(value) for i,value in enumerate(('+1.5','+0.5','-0.5','-1.5','+4','+3','-3','-4','+2.5','+3.5'))}
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--out',type=Path,required=True)
    glyphs.generate(parser.parse_args().out)
