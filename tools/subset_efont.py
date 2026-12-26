from pathlib import Path
import re,ast,struct
root=Path('firmware/managed_components/m5stack__m5gfx/src/lgfx/Fonts/efont')
src=root/'lgfx_efont_ja.c'
t=src.read_text()
start=re.search(r'PROGMEM const uint8_t lgfx_efont_ja_12\[(\d+)\]\s*=\s*',t)
assert start
end=t.find('\n#endif',start.end())
region=t[start.end():end].split(';\n',1)[0]
lits=re.findall(r'"(?:\\.|[^"\\])*"',region)
raw=b''.join(ast.literal_eval('b'+lit) for lit in lits)+b'\0'
print('original',len(raw),start.group(1))
assert len(raw)==int(start.group(1))
be=lambda b,i: int.from_bytes(b[i:i+2],'big')
ascii_data=bytearray(); unicode_data=bytearray()
wanted=set(range(0x3041,0x30a0))|set(range(0x30a0,0x3100))|set(range(0x3000,0x3040))|set(range(0xff01,0xff61))|{0x2026,0x25a1}
wanted |= {ord(c) for c in "操作方法短押会話開始停止長秒顔文字切替"}
allfound={}
p=23
while raw[p+1]:
 n=raw[p+1]; c=raw[p]
 if 0x20<=c<=0x7e: ascii_data+=raw[p:p+n];allfound[c]=raw[p+2:p+n]
 p+=n
ascii_data+=b'\0\0'
u=23+be(raw,21); q=u
# First LUT offset points to initial Unicode glyph.
p=u+be(raw,u)
while be(raw,p)!=0:
 c=be(raw,p); n=raw[p+2]
 assert n>=3
 if c in wanted: unicode_data+=raw[p:p+n];allfound[c]=raw[p+3:p+n]
 p+=n
unicode_data+=b'\0\0\0'
# One lookup block accepts all 16-bit characters. Missing characters terminate safely.
h=bytearray(raw[:23])
h[0]=len(allfound)%256;h[17:21]=bytes(4);h[21:23]=len(ascii_data).to_bytes(2,'big')
sub=h+ascii_data+b'\0\4\xff\xff'+unicode_data
assert len(sub)<14000
assert all(ord(c) in allfound for c in 'こんにちは。おはようございます！きょうはいいてんきです？やったーっぁゃゅょゔ０１２操作方法短押会話開始停止長秒顔文字切替')
print('subset',len(sub),'glyphs',len(allfound))
out=Path('firmware/main/efont_kana.h')
out.write_text('// Subset of M5GFX efont-ja 12px. /efont/ copyright; see efont-COPYRIGHT.txt.\n#pragma once\n#include <stdint.h>\nstatic const uint8_t efont_kana_12[] = {\n'+''.join('    '+','.join(str(b) for b in sub[p:p+20])+',\n' for p in range(0,len(sub),20))+'};\n')
Path('firmware/main/efont-COPYRIGHT.txt').write_bytes((root/'COPYRIGHT.txt').read_bytes())
