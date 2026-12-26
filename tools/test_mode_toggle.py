"""Device test: face default, same button reducer toggles to text and back.
Uses synthetic USB audio; physical button and on-screen appearance are not measured.
"""
import argparse
import re
import serial
import struct
import time
import wave

p=argparse.ArgumentParser()
p.add_argument("wav")
p.add_argument("--port",required=True)
a=p.parse_args()
with wave.open(a.wav) as w:
    assert (w.getnchannels(),w.getsampwidth(),w.getframerate())==(1,2,16000)
    n=w.getnframes()
    packet=b"RLME"+struct.pack("<IB",n,0)+w.readframes(n)
with serial.Serial(a.port,115200,timeout=.2,write_timeout=5) as s:
    time.sleep(.5)
    s.reset_input_buffer()
    def wait(prefix,timeout=30):
        lines=[]
        end=time.monotonic()+timeout
        while time.monotonic()<end:
            x=s.readline().decode(errors="replace").strip()
            if x:
                print(x,flush=True)
                lines.append(x)
                if x.startswith(prefix):return lines
        raise AssertionError(f"timeout {prefix}")
    def send(b):
        for off in range(0,len(b),2048):
            s.write(b[off:off+2048]);s.flush();time.sleep(.001)
    def mode(expected):
        send(b"INFO")
        assert f"ui={expected}" in wait("READY")[-1]
    def toggle(expected):
        send(b"BTN"+struct.pack("<H",1200))
        lines=wait("UI_MODE")
        assert lines[-1]==f"UI_MODE {expected}",lines
        # A long press must not also start the microphone or repeat the toggle.
        send(b"INFO")
        lines=wait("READY")
        assert f"ui={expected}" in lines[-1],lines
        assert not any(x.startswith(("UI_MODE","MIC_READY","VAD_")) for x in lines[:-1]),lines
        return lines
    def order(lines,*prefix):
        idx=[next(i for i,x in enumerate(lines) if x.startswith(q)) for q in prefix]
        assert idx==sorted(set(idx)),lines
    def t(line):return int(re.search(r"t_ms=(\d+)",line)[1])
    mode("face")
    toggle("text")
    send(packet)
    lines=wait("DISPLAY_OK")
    order(lines,"TEXT OK","DISPLAY_HEARD","LM OK","DISPLAY_REPLY","TTS_FIRST_QUEUE","TTS DONE","DISPLAY_OK")
    assert not any(x.startswith("FACE_RENDER") for x in lines),lines
    h,r,q=[next(x for x in lines if x.startswith(z)) for z in ("DISPLAY_HEARD","DISPLAY_REPLY","TTS_FIRST_QUEUE")]
    assert "reply_pages=0" in h and t(h)<t(r)<=t(q)
    print(f"PASS text: recognition to reply={t(r)-t(h)}ms reply to queue={t(q)-t(r)}ms",flush=True)
    toggle("face")
    send(packet)
    lines=wait("TTS DONE")
    if not any(x.startswith("FACE_END") for x in lines):lines+=wait("FACE_END",3)
    order(lines,"TEXT OK","FACE_STATE state=thinking","LM OK","FACE_STATE state=speaking","TTS_FIRST_QUEUE","FACE_AUDIO","TTS DONE")
    assert not any(x.startswith("DISPLAY_") for x in lines),lines
    x=next(x for x in lines if x.startswith("FACE_AUDIO "))
    d={k:int(v) for k,v in re.findall(r"(\w+)=(-?\d+)",x)}
    assert d["attached"]==1 and d["voiced_frames"]>0 and d["mouth_open_frames"]>0
    assert 0<=d["onset_lag_ms"]<=100 and d["max_gap_ms"]<=100
    end=next(x for x in lines if x.startswith("FACE_END "))
    assert -20<=int(re.search(r"close_lag_ms=(-?\d+)",end)[1])<=110
    mode("face")
    print("PASS both modes, default face, exclusive LCD ownership and TX PCM lip sync",flush=True)
