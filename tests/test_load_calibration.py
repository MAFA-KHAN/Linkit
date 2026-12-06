"""Tests for workload calibration and offered delivery work (Section 16 & 23.8)."""

from __future__ import annotations

import os
import sys

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT_DIR not in sys.path:
    sys.path.insert(0, ROOT_DIR)

from simulator.replay import (
    build_trace_from_workload,
    estimate_offered_delivery_work,
    load_workload_config,
)


def main() -> None:
    normal_cfg = load_workload_config(os.path.join(ROOT_DIR, "simulator", "normal_workload.json"))
    heavy_cfg = load_workload_config(os.path.join(ROOT_DIR, "simulator", "heavy_workload.json"))

    assert len(heavy_cfg["client_counts"]) >= 1
    assert sum(heavy_cfg["client_counts"].values()) >= 50, "Heavy workload requires >= 50 clients"

    norm_trace = build_trace_from_workload(normal_cfg, normal_cfg["random_seed"])
    heavy_trace = build_trace_from_workload(heavy_cfg, heavy_cfg["random_seed"])

    norm_est = estimate_offered_delivery_work(norm_trace)
    heavy_est = estimate_offered_delivery_work(heavy_trace)

    theoretical_cap = 4 * (1.0 / 0.002)  # 2000 recipient deliveries/sec
    assert norm_est["offered_delivery_work_per_sec"] < theoretical_cap, (
        f"Normal workload exceeds theoretical capacity: {norm_est}"
    )
    assert heavy_est["offered_delivery_work_per_sec"] > theoretical_cap, (
        f"Heavy workload must exceed 2000 recipient-ops/sec: {heavy_est}"
    )

    print(
        f"[PASS] Load calibration check passed: "
        f"normal={norm_est['offered_delivery_work_per_sec']:.1f} ops/s (< 2000), "
        f"heavy={heavy_est['offered_delivery_work_per_sec']:.1f} ops/s (> 2000)"
    )


if __name__ == "__main__":
    main()
