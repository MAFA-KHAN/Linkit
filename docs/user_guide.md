# LINKIT User Guide

This guide explains how to build, run, administer, and evaluate LINKIT from an Ubuntu terminal.

---

## 1. Setup & Build

From the `LINKIT` project root:

```bash
# Install Ubuntu system dependencies & Python venv (first time only)
bash scripts/setup_ubuntu.sh

# Compile the C server, CLI client, and C unit tests
make clean && make all tests
```

Binaries created in `build/`:
- `build/linkit_server` — Multi-client TCP server
- `build/linkit_client` — Interactive CLI chat client
- Unit test binaries: `test_protocol`, `test_queue`, `test_scheduler`, `test_weighted_scheduler`, `test_rate_limiter`, `test_ai_predictor`, `test_cold_start`

---

## 2. Configuration (`config/server.conf`)

Default settings loaded at startup:
- `SERVER_PORT=8080`
- `MAX_CLIENTS=100`
- `WORKER_THREADS=4`
- `PER_CLIENT_QUEUE_CAPACITY=20`
- `GLOBAL_QUEUE_CAPACITY=500`
- `MONITOR_INTERVAL_MS=500`
- `MAX_MESSAGE_LENGTH=1024`
- `SERVICE_COST_US=2000`
- `DEFAULT_POLICY=FCFS`
- `TOKEN_BUCKET_CAPACITY=10`
- `TOKEN_REFILL_RATE=2`

---

## 3. Starting the Server

```bash
# Default (FCFS, port 8080, loads ai/model_metadata.json if present)
./build/linkit_server

# With ground-truth labels and Oracle scheduling
./build/linkit_server --labels simulator/labels.txt --policy ORACLE

# With AI-Fair scheduling and CSV metrics export
./build/linkit_server --policy AI_FAIR --labels simulator/labels.txt --metrics-out results/session.csv

# Zero modeled service cost control condition
./build/linkit_server --policy AI_FAIR --service-cost 0
```

CLI flags:
- `--config <path>` — Path to config file (default `config/server.conf`)
- `--port <port>` — Override `SERVER_PORT`
- `--policy <FCFS|RR|TOKEN_BUCKET|ORACLE|AI_FAIR>` — Override `DEFAULT_POLICY`
- `--labels <path>` — Path to `username,honest|abusive` file (required for `ORACLE` and ground-truth metrics)
- `--model <path|none>` — Path to `model_metadata.json` (or `none` to disable AI model)
- `--service-cost <us>` — Override `SERVICE_COST_US` (`0` = no modeled delay)
- `--metrics-out <csv>` — Export per-message metrics CSV on clean shutdown

---

## 4. Connecting CLI Chat Clients

Open a separate terminal per user and run:

```bash
./build/linkit_client
# or directly specify host, port, and username:
./build/linkit_client --host 127.0.0.1 --port 8080 --username Maham
```

Supported CLI commands:
- `/all <message>` — Broadcast public message (plain text without `/` also sends `/all`)
- `/msg <username> <message>` — Send private message
- `/users` — List online registered users
- `/help` — Show command help
- `/quit` — Disconnect cleanly

---

## 5. Using the Local Administrator Console

Type commands directly into the **server terminal** (`stdin`). Policy switching is strictly local and never exposed over chat sockets.

- `stats` — Show active policy, AI model status, connected clients, queue depth/peak, admitted/dropped/delivered counts, throughput, latency (mean/median/p95/queue wait), and honest/abusive metrics
- `clients` — List connected clients with slot ID, IP:port, label, `ai_prob`, `ai_weight`, and `active_weight`
- `kick <username>` — Disconnect a client immediately
- `policy` — Display active policy
- `policy <FCFS|RR|TOKEN_BUCKET|ORACLE|AI_FAIR>` — Switch scheduling policy live (validates labels/model first)
- `help` — Print admin commands
- `quit` — Request graceful server shutdown

Pressing `Ctrl+C` (`SIGINT`) in the server terminal also initiates graceful shutdown.

---

## 6. Training the AI Classifier

```bash
bash scripts/train_ai.sh
```
This runs:
1. `ai/generate_dataset.py` (separate training & evaluation traces)
2. `ai/train_model.py` (`StandardScaler` + `LogisticRegression`)
3. `ai/evaluate_model.py` -> writes `results/model_report.txt`
4. `ai/export_model.py` -> writes `ai/model_metadata.json` and `ai/model_weights.h`

---

## 7. Running Tests & Experiments

```bash
# Run complete automated test suite (C unit tests, parity, failure, stress, live TCP)
bash tests/run_tests.sh

# Run calibration report
bash scripts/run_experiments.sh --calibrate

# Run 50-run paired comparison (5 policies x 2 workloads x 5 repeats) + graphs
bash scripts/run_experiments.sh --main

# Run heavy-only service-cost sweep (0, 1000, 2000, 5000 us x 3 repeats) + graphs
bash scripts/run_experiments.sh --cost-sweep

# Run failure & robustness suite
bash scripts/run_experiments.sh --failures
```

---

## 8. Reading Outputs

- `logs/server.log` — Timestamped logs written by the forked logger child process (`[SERVER]`, `[CLIENT]`, `[DELIVER]`, `[DROP]`, `[MONITOR]`, `[AI_MODEL]`, `[AI_COLD_START]`, `[AI_UPDATE]`, `[ADMIN]`, `[SHUTDOWN]`).
- `results/model_report.txt` — Evaluation accuracy, precision, recall, F1, ROC-AUC, bursty-honest false positive rate, and cold-start probability.
- `results/calibration_report.txt` — Offered delivery work vs. theoretical capacity (`2000` ops/s) and `0us` vs `2000us` pilot metrics.
- `results/metrics.csv` & `results/cost_sweep_metrics.csv` — Raw experimental rows including seeds, trace IDs, throughput, latencies, drops, abusive service share, and paired false-throttling metrics.
- `results/graphs/*.png` — Publication-ready Matplotlib charts summarizing the experiments.
