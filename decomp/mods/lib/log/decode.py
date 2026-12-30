#!/usr/bin/env python3
"""Decode fujimod-log.bin from the reporting firmware's source commit.

Run this checkout's decoder. Committed definitions supply event IDs and names.
Optionally rebuild the same configuration and pass --elf for address symbols.
"""
import argparse
from pathlib import Path
import struct
import json
import re
RECORD = struct.Struct('<10I')
TEXT_PART = 12
TEXT_MAX = 48


def where(context):
    """The core and what ran on it. Task 255 is an interrupt handler and task 0 a task the
    camera could not name; neither is a task number."""
    task = context & 255
    what = 'unknown' if task == 0 else 'interrupt' if task == 255 else f'task{task}'
    return f'cpu{context >> 8 & 255}/{what}'


class Build:
    def __init__(self, path=None):
        self.events = [('Invalid', 'Invalid event')]
        self.callbacks = [('Invalid',)]
        include = Path(__file__).resolve().parent/'include'
        for line in (include/'events.def').read_text().splitlines():
            if line.startswith('LOG_EVENT('):
                match = re.fullmatch(r'LOG_EVENT\((\w+), (".*")\)', line)
                if not match: raise ValueError(f'Invalid event declaration: {line}')
                self.events.append((match[1], json.loads(match[2])))
        for line in (include/'callbacks.def').read_text().splitlines():
            if line.startswith('LOG_CALLBACK('):
                match = re.fullmatch(r'LOG_CALLBACK\((\w+)\)', line)
                if not match: raise ValueError(f'Invalid callback declaration: {line}')
                self.callbacks.append((match[1],))
        self.stream = None
        self.symbol_names = {}
        if path is not None:
            from elftools.elf.elffile import ELFFile
            self.stream = Path(path).open('rb')
            self.elf = ELFFile(self.stream)
            ranked = {}
            for symbol in self.elf.get_section_by_name('.symtab').iter_symbols():
                address, name, kind = symbol['st_value'], symbol.name, symbol['st_info']['type']
                # GCC anchors, ARM mapping symbols and section/file symbols
                # are not C identities, even when they share an address.
                if (not address or not name or name.startswith(('.L', '$'))
                        or kind not in ('STT_FUNC', 'STT_OBJECT', 'STT_NOTYPE')):
                    continue
                rank = (kind == 'STT_NOTYPE', len(name), name)
                if address not in ranked or rank < ranked[address]:
                    ranked[address] = rank
                    self.symbol_names[address] = name
    def name(self, address):
        name = self.symbol_names.get(address)
        return hex(address) if name is None else name
    def records(self, raw):
        if len(raw)%RECORD.size: raise ValueError('Partial log record')
        for offset in range(0,len(raw),RECORD.size):
            seq,ticks,fine,event,context,subject,a,b,callback,invocation=RECORD.unpack_from(raw,offset)
            if not seq: continue
            name=self.events[event][0] if event<len(self.events) else f'Unknown({event})'
            common=dict(sequence=seq,ticks=ticks,fine=fine,event=name,core=context>>8,task=context&255,where=where(context))
            if name=='Log_Text':
                # Text parts are raw: subject is the value and the last three words are text bytes.
                yield dict(common,value=subject,line=a>>16&0xffff,offset=a&255,length=a>>8&255,
                           part=struct.pack('<3I',b,callback,invocation))
                continue
            yield dict(common,owner=self.name(subject),argument0=a,argument1=b,callback=self.name(callback),invocation=invocation)
    def close(self):
        if self.stream: self.stream.close()
class TextLines:
    """Reassembles Log_Text parts into lines, with one open line per writer (core, task).

    Parts of one line share its tag, value and length, and the writer appends them
    consecutively. A part with another identity, or an offset already present, closes the
    open line. A dropped part stays a gap that prints as <missing a-b>; text is never
    filled in. add() returns the lines it finished. flush() returns the lines still open.
    """
    def __init__(self):
        self.open = {}

    def add(self, record):
        offset, length = record['offset'], record['length']
        if offset%TEXT_PART or length>TEXT_MAX or offset>=max(length,1):
            raise ValueError(f"Invalid text part at sequence {record['sequence']}")
        key = (record['core'], record['task'])
        identity = (record['line'], record['value'], length)
        finished = []
        line = self.open.get(key)
        if line is None or line['identity']!=identity or offset in line['parts']:
            if line is not None: finished.append(self._close(key))
            line = self.open[key] = dict(first=record, identity=identity, value=record['value'],
                                         length=length, parts={})
        line['parts'][offset] = record['part']
        if len(line['parts']) == len(range(0, max(length,1), TEXT_PART)):
            finished.append(self._close(key))
        return finished

    def flush(self):
        return [self._close(key) for key in list(self.open)]

    def _close(self, key):
        line = self.open.pop(key)
        first, length, pieces, complete = line['first'], line['length'], [], True
        for offset in range(0, max(length,1), TEXT_PART):
            count = min(TEXT_PART, length-offset)
            if offset in line['parts']:
                pieces.append(line['parts'][offset][:count].decode('ascii', 'backslashreplace'))
            else:
                complete = False
                pieces.append(f'<missing {offset}-{offset+count-1}>')
        return dict(sequence=first['sequence'], ticks=first['ticks'], fine=first['fine'],
                    core=first['core'], task=first['task'], where=first['where'], value=line['value'],
                    text=''.join(pieces), complete=complete)


def format_text(line):
    status = '' if line['complete'] else ' incomplete'
    return (f"{line['sequence']:8} {line['ticks']:10}:{line['fine']:05} {line['where']} "
            f"Log_Text value={line['value']:#x}{status} \"{line['text']}\"")


def print_text(line):
    print(format_text(line))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--elf',type=Path,help='Optional ELF rebuilt from the same commit and configuration')
    parser.add_argument('log',type=Path)
    args=parser.parse_args();build=Build(args.elf);lines=TextLines()
    try:
        for record in build.records(args.log.read_bytes()):
            if record['event']=='Log_Text':
                for line in lines.add(record): print_text(line)
                continue
            print('{sequence:8} {ticks:10}:{fine:05} {where} {event} {owner} a={argument0:#x} b={argument1:#x} callback={callback} invocation={invocation}'.format(**record))
        for line in lines.flush(): print_text(line)
    finally: build.close()
if __name__=='__main__':main()
