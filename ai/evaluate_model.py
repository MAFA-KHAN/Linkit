"""Evaluate trained Logistic Regression model on separate evaluation traces."""

from __future__ import annotations

import argparse
import json
import os
import pickle
import sys

import numpy as np
from sklearn.metrics import (
    accuracy_score,
    classification_report,
    confusion_matrix,
    f1_score,
    precision_score,
    recall_score,
    roc_auc_score,
)

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT_DIR not in sys.path:
    sys.path.insert(0, ROOT_DIR)

from ai.feature_spec import cold_start_features, prob_to_weight


def main() -> None:
    parser = argparse.ArgumentParser(description="Evaluate LINKIT Logistic Regression model")
    parser.add_argument("--model", default="build/model_bundle.pkl")
    parser.add_argument("--eval-data", default="build/eval_dataset.json")
    parser.add_argument("--report-out", default="results/model_report.txt")
    args = parser.parse_args()

    with open(args.model, "rb") as f:
        bundle = pickle.load(f)
    with open(args.eval_data, "r", encoding="utf-8") as f:
        eval_ds = json.load(f)

    # Guard against accidental train/eval seed overlap
    overlap = set(bundle["train_seeds"]).intersection(eval_ds["seeds"])
    if overlap:
        raise RuntimeError(f"Data leakage detected! Overlapping seeds: {overlap}")

    pipeline = bundle["pipeline"]
    X_eval = np.array([s["features"] for s in eval_ds["samples"]], dtype=np.float64)
    y_eval = np.array([s["label"] for s in eval_ds["samples"]], dtype=np.int64)

    probs = pipeline.predict_proba(X_eval)[:, 1]
    preds = (probs >= 0.5).astype(np.int64)

    acc = accuracy_score(y_eval, preds)
    prec = precision_score(y_eval, preds, zero_division=0)
    rec = recall_score(y_eval, preds, zero_division=0)
    f1 = f1_score(y_eval, preds, zero_division=0)
    auc = roc_auc_score(y_eval, probs)
    cm = confusion_matrix(y_eval, preds)

    # Check false-positive rate specifically on bursty honest vs normal honest profiles
    bursty_idx = [i for i, s in enumerate(eval_ds["samples"]) if s["profile"] == "honest_bursty"]
    normal_idx = [i for i, s in enumerate(eval_ds["samples"]) if s["profile"] == "honest_normal"]
    bursty_fp_rate = float(np.mean(preds[bursty_idx])) if bursty_idx else 0.0
    normal_fp_rate = float(np.mean(preds[normal_idx])) if normal_idx else 0.0

    x0 = np.array([cold_start_features()], dtype=np.float64)
    p0 = float(pipeline.predict_proba(x0)[0, 1])
    w0 = prob_to_weight(p0)

    report_lines = [
        "=== LINKIT AI Classifier Evaluation Report ===",
        f"Training seeds       : {bundle['train_seeds']}",
        f"Evaluation seeds     : {eval_ds['seeds']}",
        f"Training samples     : {bundle['train_samples']}",
        f"Evaluation samples   : {len(y_eval)}",
        "",
        f"Accuracy             : {acc:.4f}",
        f"Precision (abusive)  : {prec:.4f}",
        f"Recall (abusive)     : {rec:.4f}",
        f"F1 Score (abusive)   : {f1:.4f}",
        f"ROC-AUC              : {auc:.4f}",
        "",
        "Confusion Matrix (rows=true [honest, abusive], cols=pred):",
        f"  TN={cm[0, 0]}  FP={cm[0, 1]}",
        f"  FN={cm[1, 0]}  TP={cm[1, 1]}",
        "",
        f"Honest normal FP rate: {normal_fp_rate:.4f}",
        f"Honest bursty FP rate: {bursty_fp_rate:.4f}",
        f"Cold-start prob (p0) : {p0:.6f} (weight={w0:.6f})",
        "",
        "Detailed Classification Report:",
        classification_report(y_eval, preds, target_names=["honest", "abusive"], digits=4),
    ]
    report_text = "\n".join(report_lines)

    os.makedirs(os.path.dirname(os.path.abspath(args.report_out)), exist_ok=True)
    with open(args.report_out, "w", encoding="utf-8") as f:
        f.write(report_text + "\n")

    print(report_text)
    print(f"Saved model evaluation report -> {args.report_out}")


if __name__ == "__main__":
    main()
