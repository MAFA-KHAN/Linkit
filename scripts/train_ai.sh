#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

PYTHON_BIN="python3"
if [ -x ".venv/bin/python" ]; then
    PYTHON_BIN=".venv/bin/python"
fi

echo "=== LINKIT AI Training Pipeline ==="
"$PYTHON_BIN" ai/generate_dataset.py
"$PYTHON_BIN" ai/train_model.py
"$PYTHON_BIN" ai/evaluate_model.py
"$PYTHON_BIN" ai/export_model.py
echo "=== AI Pipeline Complete ==="
