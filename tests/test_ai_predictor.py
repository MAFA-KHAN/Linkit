"""Python vs C preprocessing, probability, cold-start, and train/eval separation tests."""

from __future__ import annotations

import json
import os
import random
import subprocess
import sys

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT_DIR not in sys.path:
    sys.path.insert(0, ROOT_DIR)

from ai.feature_spec import (
    FEATURE_NAMES,
    NUM_FEATURES,
    cold_start_features,
    extract_features,
    predict_from_params,
    prob_to_weight,
)


def run_c_eval(cases):
    lines = []
    for ref_time, history in cases:
        lines.append(f"CASE {ref_time:.12g} {len(history)}")
        for ts, content in history:
            lines.append(f"{ts:.12g}|{content}")
    payload = "\n".join(lines) + "\n"

    proc = subprocess.run(
        ["./build/test_ai_predictor", "--eval-stdin"],
        input=payload,
        text=True,
        capture_output=True,
        cwd=ROOT_DIR,
        check=True,
    )
    out_lines = [ln.strip() for ln in proc.stdout.strip().splitlines() if ln.strip()]
    results = []
    for i in range(0, len(out_lines), 3):
        raw = [float(x) for x in out_lines[i].split()[1:]]
        scaled = [float(x) for x in out_lines[i + 1].split()[1:]]
        pred_parts = out_lines[i + 2].split()
        prob = float(pred_parts[1])
        weight = float(pred_parts[2])
        results.append((raw, scaled, prob, weight))
    return results


def main() -> None:
    meta_path = os.path.join(ROOT_DIR, "ai", "model_metadata.json")
    with open(meta_path, "r", encoding="utf-8") as f:
        meta = json.load(f)

    assert tuple(meta["feature_names"]) == FEATURE_NAMES
    means = meta["scaler_mean"]
    scales = meta["scaler_scale"]
    coefs = meta["coefficients"]
    intercept = meta["intercept"]

    # Build diverse test histories: cold-start, honest normal, honest bursty, spammer, flooder
    cases = [
        (0.0, []),  # Cold start
        (10.0, [(6.2, "Hey team!"), (8.8, "Working on lab 5 now.")]),  # Honest normal
        (12.0, [(10.8, "Note 1"), (11.2, "Note 2"), (11.6, "Note 3"), (12.0, "Note 4")]),  # Bursty honest
        (10.0, [(9.0 + 0.08 * i, "BUY NOW CLICK HERE") for i in range(12)]),  # Flooder
        (10.0, [(6.0 + 0.6 * i, "  FREE PRIZE  " if i % 2 == 0 else "FREE PRIZE") for i in range(7)]),  # Dup spam
    ]

    rng = random.Random(777)
    for _ in range(25):
        ref_t = 20.0
        n = rng.randint(1, 20)
        hist = [(ref_t - rng.uniform(0.0, 4.9), rng.choice(["hi", "ok", "SPAM", "SPAM", "long honest message here"])) for _ in range(n)]
        cases.append((ref_t, hist))

    c_results = run_c_eval(cases)

    # Optional cross-check against scikit-learn pipeline pickle if available
    sklearn_pipeline = None
    bundle_path = os.path.join(ROOT_DIR, "build", "model_bundle.pkl")
    if os.path.exists(bundle_path):
        try:
            import pickle
            import numpy as np
            with open(bundle_path, "rb") as bf:
                sklearn_pipeline = pickle.load(bf)["pipeline"]
        except ImportError:
            sklearn_pipeline = None

    max_prob_diff = 0.0
    max_scale_diff = 0.0
    for idx, (ref_t, hist) in enumerate(cases):
        py_raw = extract_features(hist, ref_t)
        py_scaled, py_prob = predict_from_params(py_raw, means, scales, coefs, intercept)
        py_weight = prob_to_weight(py_prob)

        c_raw, c_scaled, c_prob, c_weight = c_results[idx]
        for j in range(NUM_FEATURES):
            sdiff = abs(py_scaled[j] - c_scaled[j])
            max_scale_diff = max(max_scale_diff, sdiff)
            assert sdiff < 1e-6, f"Scaled parity mismatch at case {idx}, feat {j}"

        pdiff = abs(py_prob - c_prob)
        max_prob_diff = max(max_prob_diff, pdiff)
        assert pdiff < 1e-6, f"Prob parity mismatch at case {idx}: py={py_prob} c={c_prob}"
        assert abs(py_weight - c_weight) < 1e-6

        if sklearn_pipeline is not None:
            import numpy as np
            sk_prob = float(sklearn_pipeline.predict_proba(np.array([py_raw]))[0, 1])
            assert abs(sk_prob - c_prob) < 1e-6, f"sklearn vs C mismatch: {sk_prob} vs {c_prob}"

    # Verify cold-start exact match with exported metadata
    _, c_cold_scaled, c_cold_prob, c_cold_weight = c_results[0]
    _, py_cold_prob = predict_from_params(cold_start_features(), means, scales, coefs, intercept)
    assert abs(c_cold_prob - meta["cold_start_prob"]) < 1e-6
    assert abs(py_cold_prob - c_cold_prob) < 1e-6
    assert abs(c_cold_weight - meta["cold_start_weight"]) < 1e-6

    # Verify train/eval separation if datasets exist in build/
    train_ds_path = os.path.join(ROOT_DIR, "build", "train_dataset.json")
    eval_ds_path = os.path.join(ROOT_DIR, "build", "eval_dataset.json")
    if os.path.exists(train_ds_path) and os.path.exists(eval_ds_path):
        with open(train_ds_path, "r", encoding="utf-8") as tf, open(eval_ds_path, "r", encoding="utf-8") as ef:
            tr = json.load(tf)
            ev = json.load(ef)
        assert set(tr["seeds"]).isdisjoint(set(ev["seeds"]))
        assert set(tr["trace_ids"]).isdisjoint(set(ev["trace_ids"]))

    print(
        f"[PASS] Python/C AI prediction & preprocessing parity verified across {len(cases)} cases "
        f"(max_scale_diff={max_scale_diff:.2e}, max_prob_diff={max_prob_diff:.2e}, "
        f"cold_start_p0={c_cold_prob:.6f})"
    )


if __name__ == "__main__":
    main()
