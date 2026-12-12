#!/usr/bin/env python3
"""Headless sanity check for a pattern, using the simulator library.

Runs a pattern for a number of frames without a display, checks that it
lights up and moves, reports render time, and writes a "waterfall" PNG
preview: one row per sampled frame (time runs downwards), one column per LED
(0 on the left, 427 on the right; the apex is the middle column).

Build the library first:  pio run && make -C simulation
Usage:  python3 daily/check_pattern.py Daily --frames 1500 --png daily/preview.png
"""
import argparse
import ctypes
import struct
import sys
import time
import zlib

NUM_LEDS = 428


def write_png(path, rows, width, scale):
    raw = bytearray()
    for row in rows:
        line = bytearray()
        for i in range(width):
            line += bytes(row[i * 3:i * 3 + 3]) * scale
        for _ in range(scale):
            raw += b"\x00" + line

    def chunk(tag, data):
        c = tag + data
        return struct.pack(">I", len(data)) + c + struct.pack(">I", zlib.crc32(c))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", width * scale, len(rows) * scale, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("pattern")
    ap.add_argument("--library", default="simulation/simulation.so")
    ap.add_argument("--frames", type=int, default=1500, help="frames to run (50 per second)")
    ap.add_argument("--png", help="write a waterfall preview here")
    ap.add_argument("--every", type=int, default=3, help="sample every Nth frame for the preview")
    args = ap.parse_args()

    lib = ctypes.CDLL(args.library)
    lib.setup.argtypes = [ctypes.c_char_p]
    lib.setup.restype = ctypes.c_bool
    if not lib.setup(args.pattern.encode()):
        sys.exit(f"FAIL: unknown pattern '{args.pattern}'")

    leds = (ctypes.c_uint8 * (NUM_LEDS * 3))()
    rows, worst, total = [], 0.0, 0.0
    lit_frames = changed_frames = 0
    peak = 0
    brightness_sum = 0
    prev = None
    for f in range(args.frames):
        t0 = time.perf_counter()
        lib.render(leds)
        dt = time.perf_counter() - t0
        total += dt
        worst = max(worst, dt)
        cur = bytes(leds)
        m = max(cur)
        peak = max(peak, m)
        brightness_sum += sum(cur)
        if m > 0:
            lit_frames += 1
        if prev is not None and cur != prev:
            changed_frames += 1
        prev = cur
        if f % args.every == 0:
            rows.append(cur)

    avg_level = brightness_sum / (args.frames * NUM_LEDS * 3)
    print(f"frames={args.frames} lit={lit_frames} changed={changed_frames} "
          f"peak={peak} avg_channel={avg_level:.1f} "
          f"host_render_avg_us={total / args.frames * 1e6:.0f} host_render_max_us={worst * 1e6:.0f}")

    if args.png:
        write_png(args.png, rows, NUM_LEDS, 2)
        print(f"preview written to {args.png}")

    problems = []
    if lit_frames < args.frames * 0.5:
        problems.append("dark for more than half the frames")
    if changed_frames < args.frames * 0.2:
        problems.append("barely animates")
    if avg_level > 200:
        problems.append("very bright on average (power draw)")
    if worst > 0.005:
        problems.append("a frame took over 5 ms on the host; it will be far slower on the ESP32")
    if problems:
        print("FAIL: " + "; ".join(problems))
        sys.exit(1)
    print("OK")


if __name__ == "__main__":
    main()
