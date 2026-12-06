"""Python vs C feature extraction parity tests."""

from __future__ import annotations

import os
import random
import subprocess
import sys

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT_DIR not in sys.path:
    sys.path.insert(0, ROOT_DIR)

from ai.feature_spec import NUM_FEATURES, extract_features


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
    edge_cases = [
        (10.0, []),
        (10.0, [(10.0, "hello")]),
        (10.0, [(5.0, "exact_5s_excluded"), (5.0001, "inside_5s"), (9.0, "exact_1s_excl"), (9.5, "inside_1s"), (10.0, "exact_t")]),
        (10.0, [(10.0, "same_ts"), (10.0, "same_ts"), (10.0, "  same_ts  ")]),
        (10.0, [(8.0, "Case"), (8.5, "case"), (9.0, " CASE "), (9.5, "Case")]),
        (10.0, [(9.1, ""), (9.2, "   "), (9.3, "")]),
        (10.0, [(1.0, "too_old"), (2.0, "too_old_2")]),
        (10.0, [(10.5, "future_excluded"), (9.8, "valid")]),
    ]

    rng = random.Random(2026)
    vocab = ["hello", "  hello  ", "Hello", "SPAM OFFER", "test message 123", ""]
    random_cases = []
    for _ in range(40):
        ref_t = rng.uniform(5.0, 30.0)
        n = rng.randint(0, 25)
        hist = [
            (ref_t - rng.uniform(0.0, 6.5), rng.choice(vocab))
            for _ in range(n)
        ]
        random_cases.append((ref_t, hist))

    all_cases = edge_cases + random_cases
    c_results = run_c_eval(all_cases)
    assert len(c_results) == len(all_cases)

    max_diff = 0.0
    for idx, (ref_t, hist) in enumerate(all_cases):
        py_raw = extract_features(hist, ref_t)
        c_raw = c_results[idx][0]
        assert len(py_raw) == NUM_FEATURES and len(c_raw) == NUM_FEATURES
        for j in range(NUM_FEATURES):
            diff = abs(py_raw[j] - c_raw[j])
            max_diff = max(max_diff, diff)
            assert diff < 1e-6, (
                f"Feature parity mismatch case={idx} feat={j}: py={py_raw[j]} c={c_raw[j]}"
            )

    print(
        f"[PASS] Python/C feature parity verified across {len(all_cases)} cases "
        f"(max_abs_diff={max_diff:.2e})"
    )


if __name__ == "__main__":
    main()
