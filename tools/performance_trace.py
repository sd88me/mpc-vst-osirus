#!/usr/bin/env python3
"""Summarize live Osirus PCM shortfalls alongside callback and DSP timing."""

import argparse
from bisect import bisect_left, bisect_right
import csv
import json
from pathlib import Path


def summarize(path):
    events = {name: [] for name in ("callback", "render", "produce", "preset", "omitted")}
    with path.open(newline="") as source:
        for row in csv.DictReader(source):
            events[row["event"]].append(tuple(int(row[key]) for key in ("time_us", "a", "b", "c", "d")))
    for rows in events.values():
        rows.sort(key=lambda row: row[0])
    callbacks = events["callback"]
    callback_times = [row[0] for row in callbacks]
    produced = events["produce"]
    produce_times = [row[0] for row in produced]
    presets = events["preset"]
    preset_times = [row[0] for row in presets]
    shortfalls = []
    for time_us, requested, available, offline, _ in events["render"]:
        if offline or requested <= available:
            continue
        incident = {"time_us": time_us, "requested_frames": requested, "available_frames": available}
        callback = bisect_right(callback_times, time_us) - 1
        if callback >= 0:
            time, size, _, _, rate = callbacks[callback]
            incident["host_callback_age_us"] = time_us - time
            incident["host_block_us"] = round(size * 1_000_000 / rate) if rate else None
            if callback > 0:
                incident["host_callback_gap_us"] = time - callback_times[callback - 1]
        start = bisect_left(produce_times, time_us - 25_000)
        end = bisect_right(produce_times, time_us + 25_000)
        if start < end:
            incident["producer_max_wait_us_within_25ms"] = max(row[3] for row in produced[start:end])
            incident["producer_max_process_us_within_25ms"] = max(row[4] for row in produced[start:end])
        preset = bisect_right(preset_times, time_us) - 1
        if preset >= 0:
            start_us, bank, patch, duration, loaded = presets[preset]
            incident["last_preset"] = {"bank": bank, "patch": patch, "started_us_before": time_us - start_us,
                                       "duration_us": duration, "loaded": bool(loaded)}
        shortfalls.append(incident)
    omitted = events["omitted"]
    return {"trace": str(path), "complete": bool(omitted and not any(omitted[-1][1:4])),
            "omitted": list(omitted[-1][1:4]) if omitted else None,
            "callbacks": len(callbacks), "renders": len(events["render"]), "produced_blocks": len(produced),
            "preset_recalls": len(presets), "live_shortfalls": shortfalls}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", nargs="+", type=Path)
    args = parser.parse_args()
    try:
        result = [summarize(path) for path in args.trace]
    except (OSError, KeyError, ValueError, TypeError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
