#!/usr/bin/env python3
"""Inspect WAV audio (or raw little-endian PCM16 with explicit --rate/--channels)."""
import argparse
import json
import math
import struct
from pathlib import Path


def load_audio(path, rate=None, channels=None):
    if rate is not None or channels is not None:
        if not rate or not channels:
            raise ValueError("raw Bink dumps require both --rate and --channels")
        raw = Path(path).read_bytes()
        usable = len(raw) // (2 * channels) * (2 * channels)
        vals = struct.unpack("<" + "h" * (usable // 2), raw[:usable])
        return [[v / 32768.0 for v in vals[c::channels]] for c in range(channels)], rate
    raw = Path(path).read_bytes()
    if raw[:4] != b"RIFF" or raw[8:12] != b"WAVE":
        raise ValueError("not a RIFF/WAVE file")
    fmt_tag = channels = rate = bits = None
    data = None
    pos = 12
    while pos + 8 <= len(raw):
        tag, size = raw[pos:pos+4], struct.unpack_from("<I", raw, pos+4)[0]
        body = raw[pos+8:pos+8+size]
        if tag == b"fmt " and size >= 16:
            fmt_tag, channels, rate = struct.unpack_from("<HHI", body)
            bits = struct.unpack_from("<H", body, 14)[0]
        elif tag == b"data":
            data = body
        pos += 8 + size + (size & 1)
    if data is None or not channels or not rate:
        raise ValueError("WAV is missing fmt or data chunk")
    width = bits // 8
    if width == 2:
        vals = [v / 32768.0 for v in struct.unpack("<" + "h" * (len(data) // 2), data)]
    elif width == 4:
        if fmt_tag == 3:
            vals = list(struct.unpack("<" + "f" * (len(data) // 4), data))
        else:
            vals = [v / 2147483648.0 for v in struct.unpack("<" + "i" * (len(data) // 4), data)]
    elif width == 1 and fmt_tag == 1:
        vals = [(v - 128) / 128.0 for v in data]
    else:
        raise ValueError(f"unsupported sample width: {width}")
    return [vals[c::channels] for c in range(channels)], rate


def analyze_channel(samples, rate):
    n = len(samples)
    duration = n / rate if rate else 0
    rms = math.sqrt(sum(x * x for x in samples) / n) if n else 0.0
    peak = max((abs(x) for x in samples), default=0.0)
    clipped = sum(abs(x) >= 0.999 for x in samples)
    dc = sum(samples) / n if n else 0.0
    events = []
    # A dropout is a >=5 ms near-digital-zero run surrounded by non-silent material.
    min_run = max(1, math.ceil(rate * 0.005))
    i = 0
    while i < n:
        if abs(samples[i]) > 1e-6:
            i += 1
            continue
        j = i + 1
        while j < n and abs(samples[j]) <= 1e-6:
            j += 1
        if j - i >= min_run and i > 0 and j < n and any(abs(x) > 1e-5 for x in samples[max(0, i-rate//20):i]) and any(abs(x) > 1e-5 for x in samples[j:min(n, j+rate//20)]):
            events.append({"type": "dropout", "start": i / rate, "end": j / rate, "duration": (j-i)/rate})
        i = j
    # Second difference suppresses ordinary level/slope changes. Compare against a local
    # 20 ms median excluding +/-2 ms around the candidate; require both 8x baseline and 0.05.
    d2 = [0.0] * n
    for i in range(1, n - 1):
        d2[i] = abs(samples[i+1] - 2 * samples[i] + samples[i-1])
    radius, exclusion = max(8, rate // 100), max(2, rate // 500)
    clicks = []
    for i in range(2, n - 2):
        if d2[i] <= 0.05:
            continue
        lo, hi = max(1, i-radius), min(n-1, i+radius+1)
        env = sorted(d2[j] for j in range(lo, hi) if abs(j-i) > exclusion)
        med = env[len(env)//2] if env else 0.0
        if d2[i] > max(0.05, 8 * med) and (not clicks or i-clicks[-1] > exclusion):
            clicks.append(i)
    events.extend({"type": "click", "time": i / rate, "magnitude": d2[i]} for i in clicks)
    return {"rms": rms, "peak": peak, "clipped_samples": clipped, "dc_offset": dc,
            "duration": duration, "events": sorted(events, key=lambda e: e.get("start", e.get("time", 0)))}


def inspect(path, rate=None, channels=None):
    audio, rate = load_audio(path, rate, channels)
    result = {"file": str(path), "rate": rate, "channels": []}
    suspect = False
    for index, samples in enumerate(audio):
        stats = analyze_channel(samples, rate)
        stats["channel"] = index
        result["channels"].append(stats)
        suspect |= stats["clipped_samples"] > 0 or bool(stats["events"])
    result["verdict"] = "SUSPECT" if suspect else "CLEAN"
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav")
    parser.add_argument("--json", dest="json_path")
    parser.add_argument("--rate", type=int, help="sample rate for raw PCM16 Bink dumps")
    parser.add_argument("--channels", type=int, help="channel count for raw PCM16 Bink dumps")
    args = parser.parse_args()
    result = inspect(args.wav, args.rate, args.channels)
    text = json.dumps(result, indent=2)
    if args.json_path:
        Path(args.json_path).write_text(text + "\n", encoding="utf-8")
    for ch in result["channels"]:
        print(f"channel {ch['channel']}: RMS={ch['rms']:.6f} peak={ch['peak']:.6f} clipped={ch['clipped_samples']} DC={ch['dc_offset']:.6f}")
        for event in ch["events"]:
            t = event.get("start", event.get("time", 0))
            print(f"  {event['type']} at {t:.3f}s" + (f"–{event['end']:.3f}s" if "end" in event else ""))
    print(result["verdict"])
    return 0 if result["verdict"] == "CLEAN" else 1


if __name__ == "__main__":
    raise SystemExit(main())
