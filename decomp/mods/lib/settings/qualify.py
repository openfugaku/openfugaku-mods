#!/usr/bin/env python3
"""Run the settings runtime/codec and persistence qualification suite."""
from pathlib import Path
import subprocess
import sys
if __name__=='__main__':
    sys.exit(subprocess.call([sys.executable,'-m','unittest','discover','-s',str(Path(__file__).resolve().parent/'tests'),'-v']))
