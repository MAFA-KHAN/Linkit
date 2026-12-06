#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

PYTHON_BIN="python3"
if [ -x ".venv/bin/python" ]; then
    PYTHON_BIN=".venv/bin/python"
fi

if [ $# -lt 1 ]; then
    echo "Usage: $0 [--main | --cost-sweep | --failures | --calibrate]"
    exit 1
fi

if [ ! -x "build/linkit_server" ]; then
    echo "[ERROR] build/linkit_server not found. Run 'make' first."
    exit 1
fi

if [ ! -f "ai/model_metadata.json" ]; then
    echo "[ERROR] ai/model_metadata.json not found. Run 'bash scripts/train_ai.sh' first."
    exit 1
fi

mkdir -p results/graphs logs

MODE="$1"
case "$MODE" in
    --calibrate)
        echo "=== Running Workload Calibration ==="
        "$PYTHON_BIN" simulator/replay.py calibrate
        ;;
    --main)
        echo "=== Running Main Paired Comparison (5 policies x 2 workloads x 5 repeats = 50 runs) ==="
        "$PYTHON_BIN" simulator/replay.py calibrate
        "$PYTHON_BIN" simulator/replay.py experiment --mode main --repeats 5 --out results/metrics.csv
        "$PYTHON_BIN" simulator/replay.py plot --main-csv results/metrics.csv --sweep-csv results/cost_sweep_metrics.csv --graphs-dir results/graphs
        ;;
    --cost-sweep)
        echo "=== Running Heavy-Only Service-Cost Sweep (4 costs x 5 policies x 3 repeats = 60 runs) ==="
        "$PYTHON_BIN" simulator/replay.py experiment --mode cost-sweep --repeats 3 --out results/cost_sweep_metrics.csv
        "$PYTHON_BIN" simulator/replay.py plot --main-csv results/metrics.csv --sweep-csv results/cost_sweep_metrics.csv --graphs-dir results/graphs
        ;;
    --failures)
        echo "=== Running Failure & Robustness Scenarios ==="
        "$PYTHON_BIN" tests/failure_test.py
        ;;
    *)
        echo "[ERROR] Unknown option: $MODE"
        echo "Usage: $0 [--main | --cost-sweep | --failures | --calibrate]"
        exit 1
        ;;
esac

echo "=== Experiment mode '$MODE' finished cleanly ==="
