"""Stable saved action names/ordinals, independent of target implementation proof."""
import json
from pathlib import Path
import re

PATH = Path(__file__).with_name('action-identities.json')


def load(path=PATH):
    document=json.loads(Path(path).read_text())
    if document.get('schema') != 1:
        raise ValueError('Unsupported action identity schema')
    result={}
    for namespace,sentinel in (('bindings','stock'),('actions','unset')):
        rows=document[namespace]
        names=[]
        for index,row in enumerate(rows):
            if (set(row)!={'id','name'} or type(row['id']) is not int or row['id']!=index
                    or not isinstance(row['name'],str)
                    or not re.fullmatch(r'[a-z][a-z0-9_]*',row['name'])
                    or row['name'] in names):
                raise ValueError('Invalid or duplicate allocated action identity: '+namespace)
            names.append(row['name'])
        if not names or names[0]!=sentinel:
            raise ValueError('Action identity sentinel differs: '+namespace)
        result[namespace]=names
    for field in ('stock_names','known_stock_names'):
        names=document[field]
        if (not isinstance(names,list) or len(set(names))!=len(names)
                or any(not isinstance(n,str) or not re.fullmatch(r'[a-z][a-z0-9_]*',n) for n in names)):
            raise ValueError('Invalid stock identity names: '+field)
        result[field]=names
    if (not set(result['stock_names'])<=set(result['known_stock_names'])
            or any(not set(result['stock_names'])<=set(result[n]) for n in ('bindings','actions'))):
        raise ValueError('Stock identities lack allocated saved IDs')
    return result
