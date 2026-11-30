#!/usr/bin/env python3
"""Prepare private identical XMA inputs and inspect float decoder output.

The raw-frame adapter supports one mono/stereo XMA1/XMA2 stream, including frames
split across packets. It rejects multistream and malformed inputs explicitly.
No original game data is embedded in this tool or exported by release scripts.
"""
import argparse
import array
import hashlib
import json
import math
from pathlib import Path
import struct
import sys


def check(condition, message):
    if not condition:
        raise ValueError(message)


def bits(data, offset, count):
    check(0 <= offset and count >= 0 and offset + count <= len(data) * 8, "bit read out of bounds")
    first, last = offset // 8, (offset + count + 7) // 8
    return (int.from_bytes(data[first:last], "big") >> ((last * 8 - offset - count))) & ((1 << count) - 1)


def split_frames(data):
    check(data and len(data) % 2048 == 0, "partial XMA packet")
    packets = [data[i:i + 2048] for i in range(0, len(data), 2048)]
    records, manifest = [], []
    for packet_index, packet in enumerate(packets):
        packet_type = packet[2] & 7
        check(packet_type in (0, 1), "unsupported packet metadata")
        check(packet[3] in (0, 255), "multistream/interleaved packets unsupported")
        count = packet[0] >> 2 if packet_type == 1 else None
        offset = bits(packet, 6, 15)
        if packet[3] == 255:
            check(count in (None, 0), "skip packet starts frames")
            continue
        payload = packet[4:]
        if packet_index + 1 < len(packets):
            payload += packets[packet_index + 1][4:]
        index = 0
        while offset < 2044 * 8 and (count is None or index < count):
            length = bits(payload, offset, 15)
            if length in (0, 32767):
                break
            check(16 <= length < 32767, "invalid frame length")
            value = bits(payload, offset, length)
            padding = (-length) % 8
            frame = bytes([padding << 2]) + (value << padding).to_bytes((length + 7) // 8, "big")
            records.append(struct.pack("<I", len(frame)) + frame)
            manifest.append({"packet": packet_index, "bit_offset": offset + 32,
                             "length_bits": length, "crosses_packet": offset + length > 2044 * 8})
            if count is not None and index + 1 < count:
                check(value & 1, "packet frame count contradicts continuation bit")
            offset += length
            index += 1
            if not value & 1:
                break
        check(count is None or index == count, "XMA2 frame count mismatch")
    check(records, "no frames found")
    return b"".join(records), manifest


def self_test():
    # Real bit ordering, non-byte alignment, and a frame header crossing a packet.
    assert bits(bytes.fromhex("abcd"), 4, 8) == 0xbc
    frame1 = (20 << 5) | 1
    frame2 = (21 << 6)
    payload = ((frame1 << 21) | frame2) << (2044 * 8 - 41)
    packet = bytes([8, 0, 1, 0]) + payload.to_bytes(2044, "big")
    encoded, found = split_frames(packet)
    assert len(found) == 2 and found[1]["bit_offset"] == 52
    assert encoded[4] == 4 * 4
    legacy = bytes([0x98, 0, 0, 0]) + packet[4:]
    legacy_encoded, legacy_found = split_frames(legacy)
    assert legacy_encoded == encoded and legacy_found == found
    offset = 2044 * 8 - 7
    header = (1 << 26) | (offset << 11) | (1 << 8)
    value = (20 << 5) | 1
    one = header.to_bytes(4, "big") + (value >> 13).to_bytes(2044, "big")
    two = bytes([0, 1, 0x69, 0]) + ((value & 8191) << (2044 * 8 - 13)).to_bytes(2044, "big")
    encoded, found = split_frames(one + two)
    assert len(found) == 1 and found[0]["crosses_packet"]
    for bad in (b"x", bytes(2048), packet[:3] + b"\1" + packet[4:]):
        try:
            split_frames(bad)
        except ValueError:
            pass
        else:
            raise AssertionError("malformed input accepted")
    print("adapter self-test: PASS")


def prepare(manifest_path, root, output):
    fixtures = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
    if isinstance(fixtures, dict):
        fixtures = fixtures["fixtures"]
    output.mkdir(parents=True, exist_ok=True)
    for fixture in fixtures:
        check(fixture["channels"] in (1, 2), "only mono/stereo fixtures supported")
        name = fixture["name"]
        check(Path(name).name == name and name not in (".", ".."), "unsafe fixture name")
        bank = root / fixture["bank"].replace("\\", "/")
        offset, size = fixture["offset"], fixture["bytes"]
        check(offset >= 0 and 0 < size <= 64 * 1024 * 1024, "invalid fixture extent")
        with bank.open("rb") as stream:
            stream.seek(offset)
            data = stream.read(size)
        check(len(data) == size, "fixture extends beyond bank")
        digest = hashlib.sha256(data).hexdigest()
        expected_hash = fixture.get("payload_sha256", fixture.get("source_sha256"))
        if expected_hash:
            check(digest.lower() == expected_hash.lower(), "fixture hash mismatch")
        raw, frames = split_frames(data)
        (output / (name + ".xma")).write_bytes(data)
        (output / (name + ".frames")).write_bytes(raw)
        (output / (name + ".frames.json")).write_text(json.dumps({
            "fixture": fixture, "payload_sha256": digest,
            "adapter_sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
            "raw_frame_count": len(frames), "raw_sample_count": len(frames) * 512,
            "frames": frames}, indent=2) + "\n")
        print(name, "packets", size // 2048, "frames", len(frames), "crossings",
              sum(frame["crosses_packet"] for frame in frames), "sha256", digest)


def read_float(path, channels):
    values = array.array("f", path.read_bytes())
    if sys.byteorder != "little":
        values.byteswap()
    check(len(values) % channels == 0, "partial PCM sample frame")
    check(all(math.isfinite(v) for v in values), "nonfinite PCM")
    return values


def wav(path, pcm, rate, channels, gain=1):
    values = array.array("f", (value * gain for value in pcm))
    if sys.byteorder != "little":
        values.byteswap()
    data = values.tobytes()
    # IEEE float keeps original headroom. fact records the per-channel duration.
    header = b"RIFF" + struct.pack("<I", 48 + len(data)) + b"WAVEfmt "
    header += struct.pack("<IHHIIHH", 16, 3, channels, rate, rate * channels * 4, channels * 4, 32)
    header += b"fact" + struct.pack("<II", 4, len(values) // channels)
    path.write_bytes(header + b"data" + struct.pack("<I", len(data)) + data)


def difference(a, b, channels, lag=0):
    # Positive lag means b's matching sample is later than a's.
    begin_a, begin_b = max(0, -lag) * channels, max(0, lag) * channels
    count = min(len(a) - begin_a, len(b) - begin_b)
    check(count > 0, "no overlapping samples")
    peak = square = reference = 0.0
    unequal = 0
    for i in range(count):
        x, y = a[begin_a + i], b[begin_b + i]
        error = x - y
        peak = max(peak, abs(error)); square += error * error; reference += x * x
        unequal += x != y
    return {"lag_samples": lag, "compared_sample_frames": count // channels,
            "max_abs_error": peak, "rms_error": math.sqrt(square / count),
            "relative_rms_error": math.sqrt(square / reference) if reference else None,
            "unequal_sample_values": unequal}


def best_lag(a, b, channels, limit=1024):
    # Use a bounded spread of non-silent sample positions, then measure the full overlap.
    count = min(len(a), len(b)) // channels
    stride = max(1, count // 512)
    positions = [i for i in range(limit, count - limit, stride) if abs(a[i * channels]) > 0.00001]
    if not positions:
        return 0
    return min(range(-limit, limit + 1), key=lambda lag: sum(
        (a[i * channels] - b[(i + lag) * channels]) ** 2 for i in positions))


def analyze(manifest_path, output, modes):
    fixtures = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
    if isinstance(fixtures, dict):
        fixtures = fixtures["fixtures"]
    results = []
    for fixture in fixtures:
        name, channels, rate = fixture["name"], fixture["channels"], fixture["rate"]
        values = {}
        reports = {}
        for mode in modes:
            prefix = output / (name + "." + mode)
            pcm = read_float(prefix.with_suffix(prefix.suffix + ".f32"), channels)
            values[mode] = pcm
            reports[mode] = json.loads(prefix.with_suffix(prefix.suffix + ".json").read_text())
            audible = [i // channels for i, value in enumerate(pcm) if abs(value) > 0.000001]
            reports[mode]["first_sample_above_1e-6"] = audible[0] if audible else None
            reports[mode]["last_sample_above_1e-6"] = audible[-1] if audible else None
            wav(prefix.with_suffix(prefix.suffix + ".raw.wav"), pcm, rate, channels)
            # Identical -12.04 dB preview gain across modes; no peak normalization or limiter.
            wav(prefix.with_suffix(prefix.suffix + ".preview.wav"), pcm, rate, channels, .25)
        baseline = modes[0]
        comparisons = {}
        for mode in modes[1:]:
            lag = best_lag(values[baseline], values[mode], channels)
            comparisons[mode] = {"unaligned": difference(values[baseline], values[mode], channels),
                                 "aligned": difference(values[baseline], values[mode], channels, lag)}
            first = max(0, lag) * channels
            count = comparisons[mode]["aligned"]["compared_sample_frames"] * channels
            wav(output / (name + "." + mode + ".matched.preview.wav"),
                values[mode][first:first + count], rate, channels, .25)
        result = {"fixture": name, "decoder_reports": reports, "baseline": baseline,
                  "comparisons": comparisons}
        results.append(result)
        print(name, json.dumps(comparisons))
    (output / "measurements.json").write_text(json.dumps(results, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("prepare", "analyze", "self-test"))
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--root", type=Path, default=Path.cwd())
    parser.add_argument("--output", type=Path)
    parser.add_argument("--modes", nargs="+", default=["stock", "edge", "previous"])
    args = parser.parse_args()
    self_test()
    if args.action == "self-test":
        return
    check(args.manifest and args.output, "manifest and output required")
    if args.action == "prepare":
        prepare(args.manifest, args.root, args.output)
    else:
        analyze(args.manifest, args.output, args.modes)


if __name__ == "__main__":
    main()
