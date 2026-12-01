import math
import random
import struct
from pathlib import Path

from tools.audio_wav_check import inspect

RATE = 48000
DURATION = 2


def signal():
    rng = random.Random(1234)
    result = []
    for i in range(RATE * DURATION):
        t = i / RATE
        envelope = 0.55 + 0.35 * math.sin(2 * math.pi * 1.1 * t) ** 2
        music = 0.20 * math.sin(2 * math.pi * 220 * t) + 0.10 * math.sin(2 * math.pi * 440 * t + 0.2)
        result.append(envelope * (music + rng.uniform(-0.002, 0.002)))
    return result


def write_float_wav(path, samples):
    payload = struct.pack("<" + "f" * len(samples), *samples)
    header = b"RIFF" + struct.pack("<I", 36 + len(payload)) + b"WAVEfmt "
    header += struct.pack("<IHHIIHH", 16, 3, 1, RATE, RATE * 4, 4, 32)
    header += b"data" + struct.pack("<I", len(payload))
    Path(path).write_bytes(header + payload)


def events(result, kind):
    return [event for channel in result["channels"] for event in channel["events"] if event["type"] == kind]


def test_clean_mix_is_clean(tmp_path):
    path = tmp_path / "clean.wav"
    write_float_wav(path, signal())
    assert inspect(path)["verdict"] == "CLEAN"


def test_click_detected_near_injection(tmp_path):
    samples = signal()
    at = int(0.75 * RATE)
    samples[at] += 0.9
    path = tmp_path / "click.wav"
    write_float_wav(path, samples)
    result = inspect(path)
    clicks = events(result, "click")
    assert result["verdict"] == "SUSPECT"
    assert clicks and min(abs(event["time"] - at / RATE) for event in clicks) <= 3 / RATE


def test_20ms_dropout_detected_at_time(tmp_path):
    samples = signal()
    start = int(1.1 * RATE)
    samples[start:start + RATE // 50] = [0.0] * (RATE // 50)
    path = tmp_path / "dropout.wav"
    write_float_wav(path, samples)
    result = inspect(path)
    dropouts = events(result, "dropout")
    assert result["verdict"] == "SUSPECT"
    assert dropouts and abs(dropouts[0]["start"] - start / RATE) <= 1 / RATE
    assert abs(dropouts[0]["duration"] - 0.02) <= 1 / RATE


def test_clipping_detected(tmp_path):
    samples = signal()
    start = int(1.4 * RATE)
    samples[start:start + 64] = [1.0] * 64
    path = tmp_path / "clipped.wav"
    write_float_wav(path, samples)
    result = inspect(path)
    assert result["verdict"] == "SUSPECT"
    assert result["channels"][0]["clipped_samples"] >= 64
