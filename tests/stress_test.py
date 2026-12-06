"""Concurrent 52-client stress test against LINKIT server under AI_FAIR."""

from __future__ import annotations

import os
import sys

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT_DIR not in sys.path:
    sys.path.insert(0, ROOT_DIR)

from simulator.replay import build_trace_from_workload, load_workload_config, replay_trace_on_server
from simulator.traffic_generator import write_labels_txt


def main() -> None:
    heavy_cfg = load_workload_config(os.path.join(ROOT_DIR, "simulator", "heavy_workload.json"))
    heavy_cfg["duration_sec"] = 4.0
    trace = build_trace_from_workload(heavy_cfg, 15099)

    os.makedirs(os.path.join(ROOT_DIR, "build", "stress"), exist_ok=True)
    labels_path = os.path.join(ROOT_DIR, "build", "stress", "labels.txt")
    csv_path = os.path.join(ROOT_DIR, "build", "stress", "stress.csv")
    write_labels_txt(trace["clients"], labels_path)

    summary, _ = replay_trace_on_server(
        trace=trace,
        policy="AI_FAIR",
        service_cost_us=2000,
        port=18399,
        labels_path=labels_path,
        metrics_csv_path=csv_path,
    )

    assert summary["delivered"] > 0
    assert summary["admitted"] > 0
    assert summary["peak_queue"] > 0
    print(
        f"[PASS] Stress test (52 clients, AI_FAIR) passed: "
        f"admitted={summary['admitted']} delivered={summary['delivered']} "
        f"dropped={summary['dropped_total']} peak_queue={summary['peak_queue']}"
    )


if __name__ == "__main__":
    main()
