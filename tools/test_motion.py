"""Silent physical IMU sample and injected motion/face regression."""
import argparse,serial,time,re
p=argparse.ArgumentParser();p.add_argument('--port',default='/dev/cu.usbmodem101');p.add_argument('--wait-sleep',action='store_true');a=p.parse_args()
s=serial.Serial(port=None,baudrate=115200,timeout=.3);s.port=a.port;s.dtr=False;s.rts=False;s.open()
def wait(prefix,timeout=15):
 end=time.monotonic()+timeout
 while time.monotonic()<end:
  l=s.readline().decode(errors='replace').strip()
  if l.startswith(('READY','IMU_','FACE_MOTION','FACE_RENDER','UI_MODE')):print(l,flush=True)
  if l.startswith(prefix):return l
 raise RuntimeError(prefix)
def measure():
 s.write(b'IMUS');return wait('IMU_STATUS ')
with s:
 time.sleep(3);s.write(b'INFO');wait('READY model=1')
 l=measure();assert 'valid=1 ' in l,l
 m=float(re.search(r'norm=([\d.]+)',l).group(1));assert .75<m<1.25,l
 if a.wait_sleep:
  time.sleep(32);l=measure();assert 'state=sleep' in l,l
 s.write(b'IMUT');l=wait('IMU_SIM_DONE');assert 'pass=4 total=4' in l,l
 s.write(b'INFO');wait('READY model=1')
 print('PASS real stationary IMU and simulated reactions',flush=True)
