import sys,struct,zlib
from pathlib import Path
import numpy as np
src=Path(sys.argv[1]); dest=Path(sys.argv[2]); dest.parent.mkdir(parents=True,exist_ok=True)
orig=src.read_bytes()
assert orig[:8]==b'KLMW8v5\0'
for bits in (3,):
    b=bytearray(orig)
    offset=48
    def take(n):
        global offset
        p=(offset+15)&~15
        offset=p+n
        return p
    def floats(n): return take(n*4)
    def mat(rows,cols):
        p=take(rows*cols); s=floats(rows)
        w=np.frombuffer(orig,dtype=np.int8,count=rows*cols,offset=p).reshape(rows,cols).astype(np.float32)
        old=np.frombuffer(orig,dtype='<f4',count=rows,offset=s)
        level=2**(bits-1)-1
        step=np.maximum(np.max(np.abs(w),axis=1,keepdims=True)/level,1e-6)
        for _ in range(8):
            q=np.clip(np.rint(w/step),-level,level)
            step=np.maximum((q*w).sum(1,keepdims=True)/np.maximum((q*q).sum(1,keepdims=True),1e-6),1e-6)
        q=np.clip(np.rint(w/step),-level,level).astype(np.int8)
        b[p:p+rows*cols]=q.tobytes()
        b[s:s+rows*4]=(old*step[:,0]).astype('<f4').tobytes()
    take(1024*40);take(918*6);mat(1024,256);floats(96*256)
    for _ in range(4):
        floats(256);mat(768,256);mat(256,256);floats(256);mat(768,256);mat(256,768)
    floats(256);mat(3,256);floats(3);floats(1);floats(2);mat(24,256);floats(48)
    for rank in (16,56,16,12):
        floats(256);floats(256);mat(rank,256);mat(256,rank)
    assert offset==len(b),(offset,len(b))
    h=2166136261
    for x in b[48:]: h=((h^x)*16777619)&0xffffffff
    struct.pack_into('<I',b,36,h)
    c=zlib.compress(b,9);dest.write_bytes(c)
    print(bits,len(b),len(c))
