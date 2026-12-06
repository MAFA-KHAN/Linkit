"""Authoritative Python feature specification for LINKIT.

Keep strictly synchronized with server/features.c and docs/feature_specification.md.
"""

from __future__ import annotations

import math
from typing import Iterable, List, Sequence, Tuple

FEATURE_NAMES: Tuple[str, ...] = (
    "messages_1s",
    "messages_5s",
    "mean_interarrival",
    "variance_interarrival",
    "duplicate_ratio",
    "mean_message_length",
)

NUM_FEATURES = len(FEATURE_NAMES)
WINDOW_1S = 1.0
WINDOW_5S = 5.0


def normalize_for_duplicate(content: str) -> str:
    """Trim leading and trailing ASCII whitespace while preserving letter case."""
    return content.strip(" \t\r\n\v\f")


def extract_features(
    history: Iterable[Tuple[float, str]],
    ref_time: float,
) -> List[float]:
    """Extract the 6 authoritative features at reference time `ref_time`.

    Args:
        history: Iterable of (timestamp_sec, content) pairs.
        ref_time: Evaluation timestamp `t` in monotonic seconds.

    Returns:
        [messages_1s, messages_5s, mean_interarrival,
         variance_interarrival, duplicate_ratio, mean_message_length]
    """
    t1_low = ref_time - WINDOW_1S
    t5_low = ref_time - WINDOW_5S

    w5: List[Tuple[float, str]] = [
        (float(ts), str(content))
        for ts, content in history
        if (float(ts) > t5_low) and (float(ts) <= ref_time)
    ]
    w5.sort(key=lambda item: item[0])

    n5 = len(w5)
    if n5 == 0:
        return [0.0, 0.0, 0.0, 0.0, 0.0, 0.0]

    n1 = sum(1 for ts, _ in w5 if ts > t1_low)

    if n5 < 2:
        mean_inter = 0.0
        var_inter = 0.0
    else:
        gaps = [w5[i + 1][0] - w5[i][0] for i in range(n5 - 1)]
        gap_count = len(gaps)
        mean_inter = sum(gaps) / gap_count
        var_inter = sum((g - mean_inter) ** 2 for g in gaps) / gap_count

    seen = set()
    dup_count = 0
    total_bytes = 0
    for _, content in w5:
        total_bytes += len(content.encode("utf-8"))
        norm = normalize_for_duplicate(content)
        if norm in seen:
            dup_count += 1
        else:
            seen.add(norm)

    dup_ratio = dup_count / n5
    mean_len = total_bytes / n5

    return [
        float(n1),
        float(n5),
        float(mean_inter),
        float(var_inter),
        float(dup_ratio),
        float(mean_len),
    ]


def prob_to_weight(abusive_prob: float) -> float:
    """Convert predicted abusive probability to AI-Fair WDRR weight."""
    p = min(1.0, max(0.0, float(abusive_prob)))
    w = 1.0 - (0.8 * p)
    return min(1.00, max(0.20, w))


def cold_start_features() -> List[float]:
    """Return the all-zero feature vector for a brand-new client."""
    return [0.0] * NUM_FEATURES


def predict_from_params(
    raw_features: Sequence[float],
    scaler_mean: Sequence[float],
    scaler_scale: Sequence[float],
    coef: Sequence[float],
    intercept: float,
) -> Tuple[List[float], float]:
    """Apply exported StandardScaler and LogisticRegression parameters."""
    scaled = [
        (float(raw_features[i]) - float(scaler_mean[i])) / float(scaler_scale[i])
        if float(scaler_scale[i]) != 0.0
        else 0.0
        for i in range(NUM_FEATURES)
    ]
    z = float(intercept) + sum(float(coef[i]) * scaled[i] for i in range(NUM_FEATURES))
    if z >= 0.0:
        prob = 1.0 / (1.0 + math.exp(-z))
    else:
        ez = math.exp(z)
        prob = ez / (1.0 + ez)
    return scaled, prob
