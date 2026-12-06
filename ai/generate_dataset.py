"""Generate separate training and evaluation datasets for LINKIT AI model.

Strictly reuses simulator/traffic_generator.py and ai/feature_spec.py.
Datasets are split by complete trace/session (separate random seeds), never
row-level random sampling from the same trace.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from collections import defaultdict
from typing import Dict, List, Tuple

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT_DIR not in sys.path:
    sys.path.insert(0, ROOT_DIR)

from ai.feature_spec import FEATURE_NAMES, extract_features
from simulator.traffic_generator import (
    EVALUATION_SEED,
    TRAINING_SEED,
    generate_trace,
)

TRAIN_TRACE_SEEDS = [TRAINING_SEED + i for i in range(6)]
EVAL_TRACE_SEEDS = [EVALUATION_SEED + i for i in range(3)]


def extract_trace_samples(trace: Dict) -> List[Dict]:
    """Walk a single trace chronologically and extract features per client message."""
    histories: Dict[str, List[Tuple[float, str]]] = defaultdict(list)
    samples: List[Dict] = []

    for ev in trace["events"]:
        user = ev["username"]
        ts = float(ev["arrival_time"])
        content = ev["content"]
        histories[user].append((ts, content))
        # Prune timestamps outside the 5-second window to keep extraction O(window)
        cutoff = ts - 5.0
        histories[user] = [(t, c) for (t, c) in histories[user] if t > cutoff]

        feats = extract_features(histories[user], ts)
        samples.append({
            "trace_id": trace["trace_id"],
            "seed": trace["random_seed"],
            "username": user,
            "profile": ev["profile"],
            "label_str": ev["label"],
            "label": 1 if ev["label"] == "abusive" else 0,
            "features": feats,
        })

    return samples


def build_dataset_for_seeds(workload_type: str, seeds: List[int], duration_sec: float) -> Dict:
    all_samples: List[Dict] = []
    trace_ids: List[str] = []
    for seed in seeds:
        trace = generate_trace(workload_type=workload_type, seed=seed, duration_sec=duration_sec)
        trace_ids.append(trace["trace_id"])
        all_samples.extend(extract_trace_samples(trace))

    return {
        "feature_names": list(FEATURE_NAMES),
        "workload_type": workload_type,
        "seeds": seeds,
        "trace_ids": trace_ids,
        "samples": all_samples,
    }


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate LINKIT train and eval datasets")
    parser.add_argument("--train-out", default="build/train_dataset.json")
    parser.add_argument("--eval-out", default="build/eval_dataset.json")
    parser.add_argument("--duration", type=float, default=20.0)
    args = parser.parse_args()

    # Verify zero overlap between training and evaluation seed sets
    overlap = set(TRAIN_TRACE_SEEDS).intersection(EVAL_TRACE_SEEDS)
    if overlap:
        raise RuntimeError(f"Seed overlap detected between train and eval: {overlap}")

    train_ds = build_dataset_for_seeds("train", TRAIN_TRACE_SEEDS, args.duration)
    eval_ds = build_dataset_for_seeds("eval", EVAL_TRACE_SEEDS, args.duration)

    os.makedirs(os.path.dirname(os.path.abspath(args.train_out)), exist_ok=True)
    with open(args.train_out, "w", encoding="utf-8") as f:
        json.dump(train_ds, f)

    os.makedirs(os.path.dirname(os.path.abspath(args.eval_out)), exist_ok=True)
    with open(args.eval_out, "w", encoding="utf-8") as f:
        json.dump(eval_ds, f)

    train_pos = sum(s["label"] for s in train_ds["samples"])
    eval_pos = sum(s["label"] for s in eval_ds["samples"])
    print(
        f"Training dataset: {len(train_ds['samples'])} samples "
        f"(abusive={train_pos}, honest={len(train_ds['samples']) - train_pos}) "
        f"from seeds {TRAIN_TRACE_SEEDS} -> {args.train_out}"
    )
    print(
        f"Evaluation dataset: {len(eval_ds['samples'])} samples "
        f"(abusive={eval_pos}, honest={len(eval_ds['samples']) - eval_pos}) "
        f"from seeds {EVAL_TRACE_SEEDS} -> {args.eval_out}"
    )


if __name__ == "__main__":
    main()
