"""Offline temporal comparison; no game/runtime state or production changes.

Reference Hz is a model parameter, not proof of the title's console cadence.
Native/current builds store 8-bit history; float models keep pre-quantized output.
"""
import argparse
import csv
import json
import math
import struct
from pathlib import Path


def q8(value):
    return min(255, max(0, math.floor(value * 255 + .5))) / 255


def f16(value):
    return struct.unpack("e", struct.pack("e", value))[0]


def step(method, current, history, native_weight, dt, reference_hz):
    exponent = min(1., reference_hz * dt)
    weight = native_weight
    if method.endswith("_timed") and .2 < native_weight <= .900001:
        weight = .2 + min(1., (native_weight - .2) / .7) * (.9 ** exponent - .2)
    result = current + (history-current) * weight
    if method == "build56":
        current_code, history_code, output_code = (round(v * 255) for v in (q8(current), q8(history), q8(result)))
        difference = current_code-history_code
        direction = (difference > 0)-(difference < 0)
        if .5 < native_weight <= .900001 and 1 <= abs(difference) <= 5 and output_code in (history_code, history_code+direction):
            result = (history_code+direction)/255
    if method.startswith("fp16"):
        return f16(result)
    if method.startswith("float"):
        return result
    return q8(result)


def decay(method, fps, initial, current, reference_hz):
    history = initial
    snapshots = {}
    first_zero = None
    for frame in range(1, 4*fps+1):
        history = step(method, current, history, .9, 1/fps, reference_hz)
        if q8(history) == q8(current) and first_zero is None:
            first_zero = frame/fps
        if frame in (fps//6, fps//3, fps//2, fps, 2*fps, 4*fps):
            snapshots[str(frame/fps)] = history
    return {"first_quantized_current_seconds": first_zero, "snapshots": snapshots,
            "final_history": history, "final_error_bytes": (history-current)*255}


def moving_bar(method, fps, reference_hz):
    width, speed, bar_width = 256, 64., 8.
    history = [0.] * width
    for frame in range(1, fps+1):
        right = 64 + speed*frame/fps
        current = [1. if right-bar_width <= x+.5 < right else 0. for x in range(width)]
        history = [step(method, c, h, .9, 1/fps, reference_hz) for c, h in zip(current, history)]
    # At t=1 the bar occupies [120,128). Its left side is the visible trailing region.
    trail = history[:120]
    return {"trail_energy": sum(trail), "peak_trail": max(trail),
            "visible_trail_pixels_above_2_codes": sum(v > 2/255 for v in trail),
            "profile": history}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference-hz", type=float, default=60.)
    parser.add_argument("--output", type=Path, default=Path("evidence/windows-emitter-54/temporal-model.json"))
    args = parser.parse_args()
    methods = ("native8", "build56", "float_native", "fp16_native", "float_timed", "fp16_timed")
    results = []
    checks = 0
    for fps in (30, 60, 144):
        for method in methods:
            row = {"fps": fps, "method": method, "reference_hz_assumption": args.reference_hz,
                   "bright_decay": decay(method, fps, 1., 0., args.reference_hz),
                   "dark_decay": decay(method, fps, 10/255, 3/255, args.reference_hz),
                   "moving_bar": moving_bar(method, fps, args.reference_hz)}
            results.append(row)
            # Exact neutral scenes do not gain an offset in any tested approach.
            for value in (0., 64/255, 1.):
                history = value
                for _ in range(fps): history = step(method, value, history, .9, 1/fps, args.reference_hz)
                assert q8(history) == q8(value), (method, fps, value)
                checks += 1
            if method == "float_timed":
                measured = row["bright_decay"]["snapshots"]["1.0"]
                assert abs(measured-.9**min(fps, args.reference_hz)) < 1e-12
                checks += 1
    # One second of timed high-precision history is rate-independent. Native history
    # is not: its decay exponent is the number of presents, regardless of wall time.
    output = {"reference_hz_is_explicit_pc_timing_reference": True, "reference_hz": args.reference_hz,
              "below_reference_keeps_native_per_frame_strength": True,
              "checks": checks, "results": results,
              "limitations": ["CPU arithmetic prototype, not a production GPU implementation",
                              "Moving bar is sampled at each frame end, so its crossings differ by up to one frame",
                              "No alpha, velocity blur, gamma, or colour grading is changed or modelled"]}
    args.output.write_text(json.dumps(output, indent=2)+"\n")
    csv_path = args.output.with_suffix(".csv")
    with csv_path.open("w", newline="") as file:
        out = csv.writer(file)
        out.writerow(("fps", "method", "bright_500ms", "bright_1s", "dark_clear_seconds", "dark_final_error_bytes", "moving_trail_energy", "moving_trail_pixels"))
        for row in results:
            out.writerow((row["fps"], row["method"], row["bright_decay"]["snapshots"]["0.5"],
                          row["bright_decay"]["snapshots"]["1.0"], row["dark_decay"]["first_quantized_current_seconds"],
                          row["dark_decay"]["final_error_bytes"], row["moving_bar"]["trail_energy"],
                          row["moving_bar"]["visible_trail_pixels_above_2_codes"]))
    print(f"PASS {checks} temporal-model neutral/rate assertions; reference {args.reference_hz:g} Hz is an explicit assumption")
    print(csv_path.read_text())


if __name__ == "__main__": main()
