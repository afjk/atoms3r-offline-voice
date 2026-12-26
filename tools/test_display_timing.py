"""Exercise staged display on the actual AtomS3R via known synthetic speech."""
import argparse
import re
import serial
import time
import struct
import wave

parser=argparse.ArgumentParser(description="Verify staged UI on AtomS3R using a synthetic recording of おはようございます (PCM 16-bit, 16 kHz mono).")
parser.add_argument("wav",help="Synthetic おはようございます WAV; no visitor recordings")
parser.add_argument("--port",required=True,help="Verified AtomS3R USB serial port")
args=parser.parse_args()
with wave.open(args.wav) as w:
    assert (w.getnchannels(),w.getsampwidth(),w.getframerate())==(1,2,16000), "Expected mono PCM16 / 16 kHz"

with serial.Serial(args.port,115200,timeout=.2,write_timeout=5) as s:
    time.sleep(.5)
    s.reset_input_buffer()

    def wait_prefix(prefix, seconds=20):
        deadline=time.monotonic()+seconds
        lines=[]
        while time.monotonic()<deadline:
            line=s.readline().decode(errors='replace').strip()
            if line:
                lines.append(line)
                print(line,flush=True)
            if line.startswith(prefix):
                return line,lines
        raise AssertionError(f'Timed out: {prefix}')

    def no_earlier(lines,*prefixes):
        assert not any(line.startswith(prefixes) for line in lines[:-1]),lines

    def send_pcm(mode):
        with wave.open(args.wav) as w:
            n=w.getnframes()
            data=w.readframes(n)
        packet=mode+struct.pack('<IB',n,0)+data
        for at in range(0,len(packet),2048):
            s.write(packet[at:at+2048]);s.flush();time.sleep(.001)

    def t(line):
        return int(re.search(r't_ms=(\d+)',line)[1])

    s.write(b'INFO');s.flush()
    ready,_=wait_prefix('READY')
    assert 'model=1' in ready
    q='こんにちは'.encode()
    s.write(b'LMQ'+bytes([len(q)])+q);s.flush()
    heard,lines=wait_prefix('DISPLAY_HEARD')
    no_earlier(lines,'LM ','DISPLAY_REPLY','TTS_FIRST_QUEUE')
    assert 'reply_pages=0' in heard
    lm,lines=wait_prefix('LM ')
    assert lm.startswith('LM OK')
    no_earlier(lines,'DISPLAY_REPLY','TTS_FIRST_QUEUE')
    reply,lines=wait_prefix('DISPLAY_REPLY')
    no_earlier(lines,'TTS_FIRST_QUEUE')
    wait_prefix('DISPLAY_OK')
    print('PASS text-input stages, no speaker',flush=True)

    send_pcm(b'RLMA')
    text,lines=wait_prefix('TEXT ')
    assert 'TEXT OK' in text and 'おはようございます' in text
    no_earlier(lines,'DISPLAY_HEARD','DISPLAY_REPLY','TTS_FIRST_QUEUE')
    heard,lines=wait_prefix('DISPLAY_HEARD')
    assert 'reply_pages=0' in heard
    no_earlier(lines,'LM ','DISPLAY_REPLY','TTS_FIRST_QUEUE')
    print('PASS ASR-only immediate recognition display',flush=True)

    send_pcm(b'RLME')
    text,lines=wait_prefix('TEXT ')
    assert 'TEXT OK' in text and 'おはようございます' in text
    no_earlier(lines,'DISPLAY_HEARD','DISPLAY_REPLY','TTS_FIRST_QUEUE')
    heard,lines=wait_prefix('DISPLAY_HEARD')
    assert 'reply_pages=0' in heard
    no_earlier(lines,'LM ','DISPLAY_REPLY','TTS_FIRST_QUEUE')
    lm,lines=wait_prefix('LM ')
    assert lm.startswith('LM OK') and 'おはよお' in lm
    no_earlier(lines,'DISPLAY_REPLY','TTS_FIRST_QUEUE')
    reply,lines=wait_prefix('DISPLAY_REPLY')
    no_earlier(lines,'TTS_FIRST_QUEUE','TTS DONE')
    queued,lines=wait_prefix('TTS_FIRST_QUEUE')
    no_earlier(lines,'TTS DONE')
    tts,lines=wait_prefix('TTS ')
    assert tts.startswith('TTS DONE')
    wait_prefix('DISPLAY_OK')
    assert t(heard)<t(reply)<=t(queued)
    print(f'PASS full stages: recognized→reply_display_ms={t(reply)-t(heard)} reply_display→first_queue_ms={t(queued)-t(reply)}',flush=True)
