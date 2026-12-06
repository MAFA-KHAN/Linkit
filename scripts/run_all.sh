#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

echo "=== LINKIT End-to-End Pipeline ==="
bash scripts/train_ai.sh
make clean && make all tests
bash tests/run_tests.sh
bash scripts/run_experiments.sh --main
bash scripts/run_experiments.sh --cost-sweep
bash scripts/run_experiments.sh --failures
echo "=== All LINKIT Stages Complete ==="
