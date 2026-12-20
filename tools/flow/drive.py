#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Drive the FM-1 simulator through its console (kreisel --profile fm1 --console PORT): one command per line from the
arguments or stdin (btn, knob, key, home, shot ...; 'sleep S' waits). Screenshots are taken with 'shot FILE.bmp'; with --png
each is also written as a 3x PNG next to it.
  tools/flow/drive.py [--port 7781] [--png] "knob sel 1" "shot /tmp/a.bmp" ..."""
import socket, sys, time

def main():
    args = sys.argv[1:]
    port, png = 7781, False
    if args[:1] == ['--port']: port = int(args[1]); args = args[2:]
    if args[:1] == ['--png']: png = True; args = args[1:]
    cmds = args or [l.strip() for l in sys.stdin if l.strip() and not l.startswith('#')]
    for _ in range(50):
        try: s = socket.create_connection(('127.0.0.1', port)); break
        except OSError: time.sleep(0.1)
    else: sys.exit('drive: no console on port %d' % port)
    f = s.makefile('rw')
    for c in cmds:
        if c.startswith('sleep '): time.sleep(float(c.split()[1])); continue
        f.write(c + '\n'); f.flush()
        r = f.readline().strip()
        if not r.startswith('ok'): print('%s -> %s' % (c, r))
        if png and c.startswith('shot '):
            time.sleep(0.05)
            from PIL import Image
            p = c.split()[1]
            im = Image.open(p); im.resize((im.width * 3, im.height * 3), Image.NEAREST).save(p.rsplit('.', 1)[0] + '.png')

main()
