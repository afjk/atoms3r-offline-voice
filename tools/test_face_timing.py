"""Real K147: known synthetic audio, actual I2S-TX PCM meter and face state order."""
import argparse,re,serial,time,struct,wave
parser=argparse.ArgumentParser(description="Verify actual I2S TX PCM lip sync using the known 16 kHz mono PCM16 synthetic おはようございます recording.")
parser.add_argument("wav")
parser.add_argument("--port",required=True,help="Verified AtomS3R USB serial port")
args=parser.parse_args()
with wave.open(args.wav) as w:
    assert (w.getnchannels(),w.getsampwidth(),w.getframerate())==(1,2,16000)
with serial.Serial(args.port,115200,timeout=.2,write_timeout=5) as s:
    time.sleep(.4);s.reset_input_buffer()
    def wait(prefix,seconds=20):
        deadline=time.monotonic()+seconds
        found=[]
        while time.monotonic()<deadline:
            x=s.readline().decode(errors='replace').strip()
            if x:found.append(x);print(x,flush=True)
            if x.startswith(prefix):return x,found
        raise AssertionError('timeout '+prefix)
    s.write(b'INFO');s.flush();ready,_=wait('READY');assert 'model=1' in ready
    with wave.open(args.wav) as w:n=w.getnframes();b=w.readframes(n)
    packet=b'RLME'+struct.pack('<IB',n,0)+b
    for off in range(0,len(packet),2048):s.write(packet[off:off+2048]);s.flush();time.sleep(.001)
    tts,lines=wait('TTS DONE',30)
    # Idle render may be scheduled immediately after TTS DONE; read it.
    if not any(x.startswith('FACE_END') for x in lines):
        end,following=wait('FACE_END',3);lines.extend(following)
    def i(prefix):
        return next(i for i,x in enumerate(lines) if x.startswith(prefix))
    assert i('TEXT OK')<i('FACE_STATE state=thinking')<i('LM OK')<i('FACE_STATE state=speaking')<i('TTS_FIRST_QUEUE')<i('FACE_AUDIO')<i('TTS DONE'),lines
    a=next(x for x in lines if x.startswith('FACE_AUDIO '))
    d={k:int(v) for k,v in re.findall(r'(\w+)=(-?\d+)',a)}
    assert d['attached']==1 and d['dma_frames']>0 and d['voiced_frames']>0 and d['mouth_open_frames']>0,a
    assert 0<=d['onset_lag_ms']<=100,a
    assert d['max_gap_ms']<=100,a
    end=next(x for x in lines if x.startswith('FACE_END '))
    e={k:int(v) for k,v in re.findall(r'(\w+)=(-?\d+)',end)}
    assert e['close_lag_ms']<=110 and e['close_lag_ms']>=-20,end
    print('PASS actual TX PCM lip-sync and display state order',flush=True)
