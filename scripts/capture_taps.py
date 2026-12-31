"""Collect TermTank top-tap traces. Requires pyserial and -DTT_TAP_DIAGNOSTICS=ON.

Example: python scripts/capture_taps.py PORT --label light --seconds 30
For a guided session, pass --control PATH and write the current label or STOP
to that file. The device reports FIFO read times. Sample times within each
batch are estimates at the nominal 250 Hz rate, not hardware timestamps.
"""

import argparse
import csv
from datetime import datetime
from pathlib import Path
import struct
import time

import serial


def decode(line):
    _, seq, newest, prism, reset, flags, hits, payload = line.split()
    data = bytes.fromhex(payload)
    n = len(data) // 6
    if not 1 <= n <= 32 or len(data) % 6 or not 0 <= int(hits) < 1 << n:
        raise ValueError("invalid FIFO batch")
    flags = int(flags)
    latest_only, invalid_tail = flags & 1, flags & 2
    counts_per_g = 16384 if flags & 4 else 4096
    for i, xyz in enumerate(struct.iter_unpack("<hhh", data)):
        used = int(prism) and (not latest_only or i == n - 1) and not (invalid_tail and i == n - 1)
        yield (int(seq), i, int(newest) - 4000 * (n - 1 - i), int(prism),
               int(reset) if i == 0 else 0, int(used), *(v / counts_per_g for v in xyz), (int(hits) >> i) & 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("--seconds", type=float, default=30)
    parser.add_argument("--label", default="idle")
    parser.add_argument("--control", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    path = args.output or Path("build/taps") / datetime.now().strftime("%Y%m%d-%H%M%S.csv")
    path.parent.mkdir(parents=True, exist_ok=True)
    port = serial.Serial(port=None, baudrate=115200, timeout=0.25)
    port.dtr = port.rts = False
    port.port = args.port
    with port, path.open("x", newline="", encoding="utf-8") as out:
        writer = csv.writer(out)
        writer.writerow("host_s,label,seq,index,estimated_us,prism,reset,used,x_g,y_g,z_g,hit".split(","))
        port.reset_input_buffer()
        start = time.monotonic()
        print(path, flush=True)
        label = args.label
        last = None
        samples = hits = gaps = errors = resets = 0
        report = 0
        status = "waiting for IMU"
        while (elapsed := time.monotonic() - start) < args.seconds:
            if args.control:
                try:
                    current = args.control.read_text(encoding="utf-8-sig").strip()
                except (FileNotFoundError, PermissionError):
                    # Windows may temporarily lock the control file while its label is updated.
                    current = label
                if current == "STOP":
                    break
                label = current or label
            if elapsed >= report:
                out.flush()
                print(f"{elapsed:.1f}s {label} {status} samples={samples} hits={hits} "
                      f"gaps={gaps} resets={resets} errors={errors}", flush=True)
                report = elapsed + 5
            line = port.readline().decode("ascii", "replace").strip()
            if line.startswith("TT:IMU "):
                status = "visible/prism/sensor=" + line[7:]
            if not line.startswith("TT:TAP "):
                continue
            try:
                rows = list(decode(line))
            except ValueError:
                errors += 1
                continue
            seq = rows[0][0]
            gaps += int(last is not None and seq != last + 1)
            last = seq
            resets += rows[0][4]
            for row in rows:
                writer.writerow((round(elapsed, 4), label, *row))
                samples += 1
                hits += row[-1]
        print(f"{status} samples={samples} hits={hits} gaps={gaps} resets={resets} errors={errors}")
        if not samples:
            raise SystemExit("No samples. Check diagnostics build, IMU, screen and menu state.")


if __name__ == "__main__":
    main()
