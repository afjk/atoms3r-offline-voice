"""Silent semantic-memory regression with a power-cycle between phases.
Run stage learn, reset target, run stage resume; finally clears synthetic data.
"""
import argparse,serial,time
p=argparse.ArgumentParser()
p.add_argument('--port',default='/dev/cu.usbmodem101');p.add_argument('stage',choices=['learn','resume'])
a=p.parse_args()
s=serial.Serial(port=None,baudrate=115200,timeout=.3);s.port=a.port;s.dtr=False;s.rts=False;s.open()
def wait(pred,timeout=15):
 end=time.monotonic()+timeout
 while time.monotonic()<end:
  l=s.readline().decode(errors='replace').strip()
  if l.startswith(('READY','SEM_','MEMORY','PROACTIVE','LM ','UI_MODE','Guru','abort')):print(l,flush=True)
  if pred(l):return l
 raise RuntimeError('timeout')
def status():
 s.write(b'SEM');rows=[]
 def collect(l):
  if l.startswith(('SEM_STATUS','SEM_TOPIC')):rows.append(l)
  return l=='SEM_DONE'
 wait(collect);return '\n'.join(rows)
def ask(q,contains=None):
 b=q.encode();print('USER:',q,flush=True);s.write(b'LMQ'+bytes([len(b)])+b)
 l=wait(lambda l:l.startswith(('LM OK ','LM ERROR ','SEM_REPLY ','MEMORY_REPLY ')))
 if contains:assert contains in l,(q,l,contains)
 time.sleep(.2);return l
def next_topic(t):
 s.write(b'NXT');l=wait(lambda l:l.startswith('PROACTIVE '));assert 'topic='+t+' ' in l,l;time.sleep(.2);return l
def clear():
 s.write(b'CLM');wait(lambda l:l=='SEM_CLEARED');s.write(b'CLR');wait(lambda l:l=='MEMORY_CLEARED')
with s:
 time.sleep(2);s.write(b'INFO');wait(lambda l:l.startswith('READY model=1'))
 if a.stage=='learn':
  assert 'persistent=1 name= evidence=0' in status(),'Expected fresh memory before synthetic test'
  ask('わたしのなまえはたろう');ask('ねこがすき');ask('ねこがすき');ask('いぬがすき')
  r=status();assert 'name=たろう' in r and 'text=ねこ weight=3 evidence=2' in r and 'text=いぬ weight=2 evidence=1' in r,r
  ask('きみはとりがすき？');assert 'text=とり' not in status()
  s.write(b'CLR');wait(lambda l:l=='MEMORY_CLEARED')
  ask('わたしのなまえは？','SEM_REPLY たろう')
  next_topic('ねこ')
  next_topic('いぬ')
  print('PASS learn and silent proactive choice; reset target now',flush=True)
 else:
  r=status();assert 'persistent=1 name=たろう' in r and 'text=ねこ weight=3 evidence=2 offered=1' in r and 'text=いぬ weight=2 evidence=1 offered=1' in r,r
  ask('わたしのなまえは？','SEM_REPLY たろう')
  ask('ねこがすきじゃない');r=status();assert 'text=ねこ weight=-2' in r,r
  next_topic('いぬ')
  ask('わたしのなまえははな');ask('わたしのなまえは？','SEM_REPLY はな')
  ask('ありがとう');ask('なにをいった？','MEMORY_REPLY さっき、ありがとう')
  clear();r=status();assert 'name= evidence=0' in r and 'SEM_TOPIC' not in r,r
  s.write(b'NXT');wait(lambda l:l=='PROACTIVE none')
  print('PASS reboot, correction, name update, short-term recall, erase and no topic',flush=True)
