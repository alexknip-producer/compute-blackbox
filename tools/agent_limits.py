"""Maximum permitted increases between two comparable COMPUTE builds or captures."""

import json
import math


TIMING = (
    "cpu0_irq_percent",
    "cpu0_firmware_percent",
    "cpu1_scheduled_percent",
    "irq_peak_us",
    "last_dma_frames",
    "peak_dma_frames",
    "dma_gap_frames",
    "late_blocks",
    "overwritten_blocks",
    "masked_blocks",
    "impulse_latency_frames",
)
MEMORY = (
    "packageBytes",
    "stateBytes",
    "splitStateBytes",
    "appBytes",
    "flashHeadroomLossBytes",
    "sramSectionBytes",
)


def limits_for(path):
    limits = dict.fromkeys((*TIMING, *MEMORY), 0)
    if path is None:
        return limits
    overrides = json.loads(path.read_text())
    if not isinstance(overrides, dict):
        raise ValueError("Regression limits must be a JSON object")
    for name, value in overrides.items():
        if name not in limits:
            raise ValueError(f"Unknown regression limit: {name}")
        if type(value) not in (int, float) or not math.isfinite(value) or value < 0:
            raise ValueError(f"Expected a finite nonnegative limit for {name}")
    return limits | overrides


def measurement(name, before, after, limit, *, loss=False):
    change = (
        None
        if before is None or after is None
        else (before - after if loss else after - before)
    )
    return {
        "metric": name,
        "base": before,
        "head": after,
        "increase": change,
        "limit": limit,
        "passed": change is not None and change <= limit,
    }


def memory_checks(before, after, limits):
    results = []
    # New modules have no old package to compare. Newly allocated sections on an
    # existing firmware image have a known previous allocation of zero bytes.
    for owner in sorted(before.keys() & after.keys()):
        for field in sorted(before[owner].keys() | after[owner].keys()):
            section = field.startswith("SRAM.")
            headroom = field == "flashFreeBytes"
            key = (
                "sramSectionBytes"
                if section
                else "flashHeadroomLossBytes"
                if headroom
                else field
            )
            previous = before[owner].get(field, 0 if section else None)
            current = after[owner].get(field, 0 if section else None)
            row = measurement(field, previous, current, limits[key], loss=headroom)
            results.append({"component": owner, **row})
    return results


def timing_checks(before, after, limits):
    return [
        measurement(key, before.get(key), after.get(key), limits[key]) for key in TIMING
    ]


def require_checks(path, checks, **context):
    failures = [row for row in checks if not row["passed"]]
    path.write_text(
        json.dumps(
            {**context, "measurements": checks, "passed": not failures},
            indent=2,
            allow_nan=False,
        )
        + "\n"
    )
    if failures:
        raise ValueError(f"Regression limits failed (see {path}): {failures}")
