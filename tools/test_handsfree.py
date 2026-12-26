"""Silent hardware test; USB PCM is injected digitally, never played.
Use a quiet-boot build. Pauses automatic capture before exiting.
"""
import argparse
import serial
import struct
import time
import wave

p=argparse.ArgumentParser()
p.add_argument("wav")
p.add_argument("--port",required=True)
p.add_argument("--windows",type=int,default=5)
a=p.parse_args()
with wave.open(a.wav) as w:
    assert (w.getnchannels(),w.getsampwidth(),w.getframerate())==(1,2,16000)
    raw=b'\0'*12800+w.readframes(w.getnframes())+b'\0'*38400
with serial.Serial(a.port,115200,timeout=.2,write_timeout=5) as s:
    def wait(prefix,timeout=30):
        end=time.monotonic()+timeout
        while time.monotonic()<end:
            line=s.readline().decode(errors='replace').strip()
            if line:
                print(line,flush=True)
                assert not any(x in line for x in ('Guru Meditation','abort()','TTS_FIRST_QUEUE','TTS DONE')),line
            if line.startswith(prefix):return line
        raise RuntimeError('timeout '+prefix)
    def send(b):
        for off in range(0,len(b),2048):
            s.write(b[off:off+2048]);s.flush();time.sleep(.002)
    try:
        send(b'HFM');assert 'muted=1' in wait('HANDS_FREE')
        send(b'HFA');assert 'HANDS_FREE 1 muted=1' in wait('HANDS_FREE')
        assert 'muted=1' in wait('AUTO_READY')
        for _ in range(a.windows):wait('AUTO_IDLE',15)
        send(b'HFS');assert 'HANDS_FREE 0 muted=1' in wait('HANDS_FREE')
        send(b'RLMV'+struct.pack('<IB',len(raw)//2,0)+raw)
        line=wait('AUTO_PROBE',15)
        assert 'onset=1 result=2' in line or 'onset=1 result=3' in line,line
        wait('VAD_END')
        wait('TEXT OK')
        wait('LM OK')
        send(b'TTS');wait('TTS MUTED')
        send(b'HFA');assert 'muted=1' in wait('HANDS_FREE')
        wait('AUTO_READY');wait('AUTO_IDLE',15)
        print('PASS: live mic quiet windows, synthetic endpoint→ASR→LLM, mute gate',flush=True)
    finally:
        send(b'HFS')
        try:wait('HANDS_FREE',15)
        except:pass
