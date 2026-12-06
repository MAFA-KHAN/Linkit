"""Unit tests for paired false-throttling metric (Section 14.6 & 23.6)."""

from __future__ import annotations

import os
import sys

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT_DIR not in sys.path:
    sys.path.insert(0, ROOT_DIR)

from simulator.replay import compute_false_throttling


def main() -> None:
    # 1. Paired matching, honest-only filtering, dynamic tolerance max(5ms, 10% of FCFS wait)
    fcfs_rows = {
        1: {"label": "honest", "delivered": 1, "queue_wait_ms": 10.0},   # tol=5.0 -> thresh 15.0
        2: {"label": "honest", "delivered": 1, "queue_wait_ms": 100.0},  # tol=10.0 -> thresh 110.0
        3: {"label": "honest", "delivered": 1, "queue_wait_ms": 20.0},   # dropped in tested -> not matched
        4: {"label": "abusive", "delivered": 1, "queue_wait_ms": 5.0},   # abusive -> ignored
    }
    tested_rows = {
        1: {"label": "honest", "delivered": 1, "queue_wait_ms": 14.9},   # NOT throttled (<= 15.0)
        2: {"label": "honest", "delivered": 1, "queue_wait_ms": 110.5},  # THROTTLED (> 110.0)
        3: {"label": "honest", "delivered": 0, "queue_wait_ms": 0.0},    # dropped -> counted separately
        4: {"label": "abusive", "delivered": 1, "queue_wait_ms": 999.0}, # abusive -> ignored
    }

    res = compute_false_throttling(fcfs_rows, tested_rows)
    assert res["honest_delivered_fcfs"] == 3
    assert res["honest_delivered_policy"] == 2
    assert res["honest_dropped_policy"] == 1
    assert res["matched_honest_count"] == 2
    assert res["falsely_throttled_count"] == 1
    assert abs(res["false_throttling_rate"] - 0.5) < 1e-9

    # 2. Empty matched denominator MUST report "unavailable", NEVER 0
    empty_res = compute_false_throttling(
        {1: {"label": "honest", "delivered": 1, "queue_wait_ms": 5.0}},
        {1: {"label": "honest", "delivered": 0, "queue_wait_ms": 0.0}},
    )
    assert empty_res["matched_honest_count"] == 0
    assert empty_res["false_throttling_rate"] == "unavailable"

    print("[PASS] False-throttling tests passed (paired IDs, dynamic tolerance, unavailable denominator).")


if __name__ == "__main__":
    main()
