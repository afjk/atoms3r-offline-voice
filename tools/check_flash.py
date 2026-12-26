"""Check partition boundaries and exact model hashes before flashing."""
import argparse
import hashlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser()
parser.add_argument("--build-dir",default="firmware/build",help="Build directory relative to the repository root")
BUILD=ROOT/parser.parse_args().build_dir
parts=[
    (BUILD/'bootloader/bootloader.bin',0,0x8000,None),
    (BUILD/'partition_table/partition-table.bin',0x8000,0x9000,None),
    (BUILD/'atom_chibi_talk.bin',0x10000,0x170000,None),
    (ROOT/'models/chibi6.bin',0x170000,0x6b4000,'ed87092c961208a2eaef6548c14c86899c148aea440377a4261cb7e1dc524e5c'),
    (ROOT/'models/model-q3.zlib',0x6b4000,0x800000,'5c0e0600ea121dcac68d9e5485f1ea23263f5b7983cdd77e41dab64994d6ec43')]
for file,start,end,expected in parts:
    data=file.read_bytes()
    assert 0<len(data)<=end-start,(file,len(data),end-start)
    if expected: assert hashlib.sha256(data).hexdigest()==expected,file
    print(f'{start:#08x} {len(data):9,} B {file.relative_to(ROOT)}')
print('All files fit the 8 MiB layout.')
