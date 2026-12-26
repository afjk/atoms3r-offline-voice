"""Silent AtomS3R UI hardware test. Use the verified target's USB port."""
import argparse
import serial
import struct
import time

p=argparse.ArgumentParser()
p.add_argument("--port",required=True)
a=p.parse_args()
with serial.Serial(a.port,115200,timeout=.2) as s:
    def send(b):
        s.write(b);s.flush()
    def wait(part,timeout=15):
        until=time.monotonic()+timeout
        while time.monotonic()<until:
            l=s.readline().decode(errors="replace").strip()
            if l:
                print(l,flush=True)
                assert not any(word in l for word in ("Guru Meditation","TTS_FIRST_QUEUE","TTS DONE")),l
            if part in l:return l
        raise RuntimeError("timeout "+part)
    def button(ms):
        send(b"BTN"+struct.pack("<H",ms))
    try:
        send(b"HFM");wait("HANDS_FREE")
        send(b"HFS");wait("HANDS_FREE 0 muted=1")
        button(100)
        wait("MIC_UI mode=preparing enabled=1")
        wait("AUTO_CALIBRATE")
        wait("MIC_UI mode=ready enabled=1")
        wait("FACE_MIC mode=ready")
        button(100);wait("HANDS_FREE 0")
        wait("FACE_MIC mode=off")
        button(900);wait("UI_MODE text")
        send(b"HFA");wait("HANDS_FREE 1 muted=1")
        wait("AUTO_CALIBRATE");wait("TEXT_MIC mode=ready")
        send(b"HFS");wait("TEXT_MIC mode=off")
        wait("HANDS_FREE 0 muted=1")
        button(900);wait("UI_MODE face");wait("FACE_MIC mode=off")
        print("MIC UI PASS: physical-button reducer via USB, face and text OFF/PREPARING/READY transitions",flush=True)
    finally:
        send(b"HFS");wait("HANDS_FREE 0 muted=1")
        send(b"HFU");wait("HANDS_FREE 0 muted=0")
