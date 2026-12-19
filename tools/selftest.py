"""Run the Iron Bastion on-device self-test over USB serial and save the log.
Usage: python tools/selftest.py COM12 [full]
The board must be on the desktop (launcher). 'full' adds the 62-level bot soak (several minutes)."""
import sys, time, serial
port = sys.argv[1]
full = len(sys.argv) > 2 and sys.argv[2] == 'full'
s = serial.Serial(); s.port = port; s.baudrate = 115200; s.timeout = 0.5
s.dtr = False; s.rts = False          # set before open: opening must not reset the board
s.open()
time.sleep(1.0)
s.reset_input_buffer()
s.write(b'XF\n' if full else b'X\n')
log, t0 = [], time.time()
while time.time() - t0 < (3600 if full else 600):
    line = s.readline().decode('ascii', 'replace').rstrip()
    if not line: continue
    print(line); log.append(line)
    if line.startswith('SELFTEST DONE'): break
open('selftest_log.txt', 'w').write('\n'.join(log) + '\n')
fails = [l for l in log if 'FAIL' in l]
done = [l for l in log if l.startswith('SELFTEST DONE')]
if not done: print('\nsaved selftest_log.txt; NO RESULT (self-test did not finish - is the board on the desktop?)'); sys.exit(2)
print('\nsaved selftest_log.txt;', 'ALL PASS' if done[0] == 'SELFTEST DONE fails=0' else f'{len(fails)} failing lines')
