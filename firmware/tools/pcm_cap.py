#!/usr/bin/env python3
# cap.py SECONDS OUT [BAUD] [reset]: read /dev/ttyUSB0 with DTR/RTS released (the ESP32 runs).
# With "reset": pulse EN low first (RTS asserted alone, the Saola's auto-reset circuit).
import serial, sys, time
secs, out = float(sys.argv[1]), sys.argv[2]
baud = int(sys.argv[3]) if len(sys.argv) > 3 else 3000000
s = serial.Serial(); s.port = "/dev/ttyUSB0"; s.baudrate = baud; s.timeout = 0.2
s.dtr = False; s.rts = False
s.open()
if len(sys.argv) > 4:
    s.rts = True; time.sleep(0.1); s.rts = False
buf = bytearray(); t0 = time.time()
while time.time() - t0 < secs: buf += s.read(65536)
s.close()
open(out, "wb").write(buf); print(len(buf), "bytes")
