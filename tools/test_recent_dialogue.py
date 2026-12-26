"""Silent USB LMQ test of the real AtomS3R conversation entry point."""
import argparse,time,serial,re
p=argparse.ArgumentParser();p.add_argument('--port',default='/dev/cu.usbmodem101');a=p.parse_args()
s=serial.Serial(port=None,baudrate=115200,timeout=.3);s.port=a.port;s.dtr=False;s.rts=False;s.open()
def line_until(pred,timeout=15):
 stop=time.monotonic()+timeout
 while time.monotonic()<stop:
  l=s.readline().decode(errors='replace').strip()
  if l.startswith(('READY','MEMORY','LM ','CHIBITALK','UI_MODE','Guru','abort')):print(l,flush=True)
  if pred(l):return l
 raise RuntimeError('Timed out')
def clear():
 s.write(b'CLR');line_until(lambda l:l=='MEMORY_CLEARED')
def ask(q,expected_mode,expected_contains=None):
 b=q.encode();assert 0<len(b)<256
 print('USER:',q,flush=True);s.write(b'LMQ'+bytes([len(b)])+b)
 mode=line_until(lambda l:l.startswith('MEMORY use='))
 assert f'use={expected_mode} ' in mode,mode
 res=line_until(lambda l:l.startswith('LM OK ') or l.startswith('MEMORY_REPLY ') or l.startswith('LM ERROR '))
 assert not res.startswith('LM ERROR'),res
 answer=res.split(' ',1)[1] if res.startswith('MEMORY_REPLY ') else re.split(r'psram=\d+ ',res,maxsplit=1)[-1]
 if expected_contains:assert expected_contains in answer,(q,answer,expected_contains)
 time.sleep(.15)
 return answer
with s:
 time.sleep(2);s.write(b'INFO');line_until(lambda l:l.startswith('READY model=1'))
 clear()
 # Two independent names, context supplied to actual LLM.
 for name in ['たろう','はな']:
  clear();ask('わたしのなまえは'+name,'none')
  ask('わたしのなまえは？','context',name)
 clear()
 ask('ねこがすき','none')
 ask('なにがすきっていった？','recall_user','ねこがすき')
 clear()
 ask('いぬがすき','none')
 ask('なにがすきっていった？','recall_user','いぬがすき')
 clear()
 r=ask('おはよう','none')
 ask('きみはさっきなんていった？','recall_assistant',r.rstrip('。'))
 clear()
 ask('いぬがすき','none')
 ask('きみのなまえは？','none')
 clear()
 ask('さっきなんていった？','no_history','おぼえていない')
 clear()
 s.write(b'INFO');line_until(lambda l:l.startswith('READY model=1'))
 print('PASS real device: context names, direct recall, no unrelated history, reset',flush=True)
