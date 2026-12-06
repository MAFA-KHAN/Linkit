"""Tests for seed separation and identical paired trace generation (Section 17 & 23.7)."""

from __future__ import annotations

import os
import sys

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT_DIR not in sys.path:
    sys.path.insert(0, ROOT_DIR)

from ai.generate_dataset import EVAL_TRACE_SEEDS, TRAIN_TRACE_SEEDS
from simulator.replay import POLICIES, build_trace_from_workload, load_workload_config
from simulator.traffic_generator import (
    FAILURE_TEST_SEED,
    HEAVY_WORKLOAD_SEED,
    NORMAL_WORKLOAD_SEED,
)


def main() -> None:
    normal_seeds = {NORMAL_WORKLOAD_SEED + i for i in range(5)}
    heavy_seeds = {HEAVY_WORKLOAD_SEED + i for i in range(5)}
    failure_seeds = {FAILURE_TEST_SEED}

    groups = {
        "train": set(TRAIN_TRACE_SEEDS),
        "eval": set(EVAL_TRACE_SEEDS),
        "normal": normal_seeds,
        "heavy": heavy_seeds,
        "failure": failure_seeds,
    }

    names = list(groups.keys())
    for i in range(len(names)):
        for j in range(i + 1, len(names)):
            overlap = groups[names[i]].intersection(groups[names[j]])
            assert not overlap, f"Seed overlap between {names[i]} and {names[j]}: {overlap}"

    # Verify deterministic paired trace generation across all 5 policies
    heavy_cfg = load_workload_config(os.path.join(ROOT_DIR, "simulator", "heavy_workload.json"))
    ref_trace = build_trace_from_workload(heavy_cfg, HEAVY_WORKLOAD_SEED)
    for _ in POLICIES:
        t_pol = build_trace_from_workload(heavy_cfg, HEAVY_WORKLOAD_SEED)
        assert t_pol["trace_id"] == ref_trace["trace_id"]
        assert t_pol["events"] == ref_trace["events"]

    print("[PASS] Experiment seed separation and paired trace determinism verified.")


if __name__ == "__main__":
    main()
