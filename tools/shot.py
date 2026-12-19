# shot.py PORT out.hex [cmd...] : run T/H commands (tap:x,y hold:x,y,ms wait:s) then dump a frame
import serial, time, sys
s = serial.Serial(); s.port = sys.argv[1]; s.baudrate = 115200; s.timeout = 0.3; s.dtr = False; s.rts = False; s.open()
for c in sys.argv[3:]:
    k, _, v = c.partition(':')
    if k == 'tap': x, y = v.split(','); s.write(f'T {x} {y} 80\n'.encode()); time.sleep(0.4)
    elif k == 'hold': x, y, ms = v.split(','); s.write(f'H {x} {y} {ms}\n'.encode()); time.sleep(int(ms) / 1000 + 0.15)
    elif k == 'wait':
        t = time.time(); out = b''
        while time.time() - t < float(v): out += s.read(4096)
        for l in out.decode('ascii', 'replace').splitlines():
            if l.startswith(('E ', 'W ')) or 'Guru' in l or 'abort' in l: print(l)
s.reset_input_buffer(); s.write(b'S\n'); t = time.time(); out = b''
while time.time() - t < 70:
    out += s.read(65536)
    if b'FRAME_END' in out[-200:]: break
print("got", len(out), out[:120], out[-120:])
i = out.rfind(b'FRAME_BEGIN'); body = out[i:].decode('ascii', 'replace').split('FRAME_END')[0]
rows = [r.strip() for r in body.splitlines()[1:] if len(r.strip()) == 1600][:240]
open(sys.argv[2], 'w').write('\n'.join(rows)); print('rows', len(rows))
