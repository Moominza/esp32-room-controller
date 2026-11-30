"""Decode a raw radar recording independently of the firmware.

    python scripts/analyze_capture.py radar-capture.txt [--examples N]

Input lines are "milliseconds,hex bytes" as served by GET /api/radar/capture.
This decoder shares no code with the firmware, so a difference between them
points at the firmware, and agreement points at the sensor.
"""
import argparse
import collections

HEADER = bytes.fromhex("AAFF0300")
TAIL = bytes.fromhex("55CC")
FRAME = 30


def signed(low, high):
    magnitude = ((high & 0x7F) << 8) | low
    return magnitude if high & 0x80 else -magnitude


def load(path):
    stream, times = bytearray(), []
    with open(path, encoding="utf-8") as handle:
        for line in handle:
            line = line.strip()
            if not line:
                continue
            ms, hex_bytes = line.split(",", 1)
            data = bytes.fromhex(hex_bytes)
            times.extend([int(ms)] * len(data))
            stream += data
    return bytes(stream), times


def frames(stream, times):
    """Yield (time, 30-byte frame); also count bytes outside any frame."""
    position, used = 0, 0
    found = []
    while True:
        position = stream.find(HEADER, position)
        if position < 0 or position + FRAME > len(stream):
            break
        frame = stream[position:position + FRAME]
        if frame[-2:] == TAIL:
            found.append((times[position], frame))
            used += FRAME
            position += FRAME
        else:
            position += 1
    return found, len(stream) - used


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("capture")
    parser.add_argument("--examples", type=int, default=3)
    args = parser.parse_args()

    stream, times = load(args.capture)
    if not stream:
        raise SystemExit("The recording is empty")
    found, outside = frames(stream, times)
    seconds = (times[-1] - times[0]) / 1000
    print(f"{len(stream)} bytes over {seconds:.1f} s: {len(found)} complete frames, "
          f"{outside} bytes outside frames")
    if not found:
        return

    by_count = collections.Counter()
    slot_used = [0, 0, 0]
    examples = collections.defaultdict(list)
    for ms, frame in found:
        slots = [frame[4 + 8 * i:12 + 8 * i] for i in range(3)]
        occupied = [any(slot) for slot in slots]
        count = sum(occupied)
        by_count[count] += 1
        for i, used in enumerate(occupied):
            slot_used[i] += used
        if len(examples[count]) < args.examples:
            examples[count].append((ms, frame, slots))

    print("frames by number of non-empty slots:",
          ", ".join(f"{n}: {by_count[n]}" for n in range(4)))
    print("frames in which each slot was non-empty:",
          ", ".join(f"slot {i + 1}: {slot_used[i]}" for i in range(3)))
    gaps = [b[0] - a[0] for a, b in zip(found, found[1:])]
    if gaps:
        print(f"frame interval ms: average {sum(gaps) / len(gaps):.0f}, longest {max(gaps)}")

    for count in sorted(examples, reverse=True):
        print(f"\nexample frames with {count} non-empty slot(s):")
        for ms, frame, slots in examples[count]:
            print(f"  t={(ms - times[0]) / 1000:7.2f}s {frame.hex(' ').upper()}")
            for i, s in enumerate(slots):
                if any(s):
                    print(f"      slot {i + 1}: x={signed(s[0], s[1])} y={signed(s[2], s[3])} mm, "
                          f"speed={signed(s[4], s[5])} cm/s, resolution={s[6] | (s[7] << 8)} mm")

    several = by_count[2] + by_count[3]
    print()
    if several:
        print(f"RESULT: the sensor sent {several} frames with two or more targets.")
    else:
        print("RESULT: no frame carried more than one target. The sensor did not report a "
              "second target in this recording.")


if __name__ == "__main__":
    main()
