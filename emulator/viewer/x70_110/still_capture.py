"""Read-only browser observation of files produced by the guest's SD writes.

Capture hardware is selected by the checked board graph and runs entirely
from register traffic. This UI observer never arms a peripheral, reads a
firmware descriptor, installs an instruction hook or advances device state.
"""
from tools.emulator.prepare.card import CardFiles, CardBusy, CardUnavailable
from tools.emulator.prepare.card import InvalidFile
from tools.photo_files import photo_metadata
import re

PROFILE='register-capture-readonly-card-observation'


class StillCapture:
    def __init__(self,session,*,profile):
        if profile!=PROFILE:raise ValueError('Unknown capture observation profile')
        self.session,self.profile=session,profile
        self.completed=0;self.last=None;self.revision=None
        self.baseline=set()
        self.card=CardFiles.for_board(session.board)
        self.baseline={entry['path'] for entry in self.files()}

    def files(self):
        entries=self.card.tree()['entries']
        dcim=next((e for e in entries if e['path']=='/DCIM' and e['kind']=='directory'),None)
        if dcim is None:return []
        folders=[e for e in dcim['children'] if e['kind']=='directory'
                 and re.fullmatch(r'[1-9][0-9]{2}_[A-Z0-9]{4}',e['name'])]
        if len(folders)>32:raise InvalidFile('Camera file listing exceeds 32-folder bound')
        files=[e for folder in folders for e in folder['children']
               if e['kind']=='file' and re.fullmatch(r'DSCF[0-9]{4}\.JPG',e['name'])]
        if len(files)>1024:raise InvalidFile('Camera file listing exceeds 1024-file bound')
        return sorted(files,key=lambda e:e['path'])

    def pump(self):
        state=CardFiles.for_board(self.session.board).state()
        if state['busy'] or not state['present'] or state['revision']==self.revision:return
        # A card revision is not a guest file-close signal. Report only a
        # completely decodable JPEG already present on drained external media.
        try:
            entries=self.files()
            for entry in entries:
                if entry['path'] in self.baseline:continue
                payload=self.card.read(entry['path'],revision=state['revision'])
                metadata=photo_metadata(payload,entry['path'])
                self.last=metadata;self.baseline.add(entry['path']);self.completed+=1
        except (InvalidFile,CardBusy,CardUnavailable):
            return  # Firmware may still be building the FAT chain/file.
        self.revision=state['revision']

    @property
    def active(self):return False

    def state(self):
        return dict(profile=self.profile,completed=self.completed,
            phase='photo-on-card' if self.completed else 'waiting-for-photo-on-card',photo=self.last)
