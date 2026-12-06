"""Train scikit-learn Logistic Regression classifier for LINKIT AI-Fair."""

from __future__ import annotations

import argparse
import json
import os
import pickle
import sys

import numpy as np
from sklearn.linear_model import LogisticRegression
from sklearn.pipeline import Pipeline
from sklearn.preprocessing import StandardScaler

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT_DIR not in sys.path:
    sys.path.insert(0, ROOT_DIR)

from ai.feature_spec import FEATURE_NAMES


def main() -> None:
    parser = argparse.ArgumentParser(description="Train LINKIT Logistic Regression model")
    parser.add_argument("--train-data", default="build/train_dataset.json")
    parser.add_argument("--model-out", default="build/model_bundle.pkl")
    args = parser.parse_args()

    with open(args.train_data, "r", encoding="utf-8") as f:
        train_ds = json.load(f)

    if tuple(train_ds["feature_names"]) != FEATURE_NAMES:
        raise ValueError("Feature order mismatch in training dataset")

    X_train = np.array([s["features"] for s in train_ds["samples"]], dtype=np.float64)
    y_train = np.array([s["label"] for s in train_ds["samples"]], dtype=np.int64)

    pipeline = Pipeline([
        ("scaler", StandardScaler()),
        ("clf", LogisticRegression(max_iter=1000, random_state=1001, class_weight="balanced")),
    ])
    pipeline.fit(X_train, y_train)

    train_acc = float(pipeline.score(X_train, y_train))
    bundle = {
        "pipeline": pipeline,
        "feature_names": list(FEATURE_NAMES),
        "train_seeds": train_ds["seeds"],
        "train_trace_ids": train_ds["trace_ids"],
        "train_samples": len(y_train),
        "train_accuracy": train_acc,
    }

    os.makedirs(os.path.dirname(os.path.abspath(args.model_out)), exist_ok=True)
    with open(args.model_out, "wb") as f:
        pickle.dump(bundle, f)

    print(
        f"Trained LogisticRegression on {len(y_train)} samples "
        f"(train_accuracy={train_acc:.4f}) -> {args.model_out}"
    )


if __name__ == "__main__":
    main()
