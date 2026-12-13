![LINKIT — Intelligent Messaging & Fair Scheduling](assets/linkit-banner.jpg)

# LINKIT

**A multi-client TCP messaging engine in C with pluggable application-level schedulers and in-process AI traffic classification.**

LINKIT is built on POSIX sockets, `pthreads`, bounded per-client and global queues, a dedicated `fork()`/`pipe()` logging child process, and Weighted Deficit Round Robin (WDRR) scheduling driven by a lightweight Logistic Regression behavioral classifier. Under heavy or abusive message floods, LINKIT dynamically throttles spam clients while preserving low latency and high throughput for well-behaved clients.

---

## Core Architecture

- **Concurrency & Isolation:** Dedicated accept loop, per-client reader threads, a fixed 4-worker delivery pool (`WORKER_THREADS=4`), an asynchronous `fork()`/`pipe()`/`waitpid()` disk logger, a background status monitor, and an interactive admin console.
- **Queueing & Backpressure:** Bounded per-client queues (`20` messages) inside a capped global queue (`500` messages) protect memory and enforce lock-free socket `send()` execution outside shared mutexes.
- **In-Process AI Inference:** Extracts rolling behavioral features in C (`server/features.c`) with exact floating-point parity (`< 1e-10` delta) against the Python `scikit-learn` training pipeline (`ai/feature_spec.py`), mapping abuse probability `P(abusive)` to continuous WDRR weights in `[0.2, 1.0]`.
- **Pluggable Policies:** Supports five application-level delivery policies switchable via CLI, config (`config/server.conf`), or runtime admin commands:

| Policy | Mechanism | Behavior Under Load |
|---|---|---|
| `FCFS` | Single global FIFO queue | Baseline ordering; vulnerable to flood head-of-line blocking |
| `RR` | Round Robin across active client queues | Equal per-client turn allocation regardless of traffic behavior |
| `TOKEN_BUCKET` | Per-client token bucket rate limiter | Enforces static burst (`10`) and refill (`2/s`) limits |
| `ORACLE` | WDRR with ground-truth label weights | Upper-bound reference fairness using `simulator/labels.txt` |
| `AI_FAIR` | WDRR with live Logistic Regression weights | Dynamically penalizes abusive senders while protecting honest clients |

---

## Quick Start

### 1. Build Server & CLI Client (Linux / WSL)

```bash
make clean
make
```

Outputs `build/linkit_server` and `build/linkit_client`.

### 2. Start the Server

```bash
# Default configuration (config/server.conf)
./build/linkit_server

# Run with AI-Fair scheduling
./build/linkit_server --policy AI_FAIR --model ai/model_metadata.json

# Run with Oracle ground-truth labels and CSV metrics export
./build/linkit_server --policy ORACLE --labels simulator/labels.txt --metrics-out results/run.csv
```

<details>
<summary>Server CLI Options</summary>

- `--config <path>` — Path to server config file (default `config/server.conf`)
- `--port <port>` — TCP listening port (default `8080`)
- `--policy <FCFS|RR|TOKEN_BUCKET|ORACLE|AI_FAIR>` — Active scheduling policy
- `--labels <path>` — Ground-truth label mapping (`username,honest|abusive`)
- `--model <path|none>` — Path to exported model metadata JSON (`ai/model_metadata.json`)
- `--service-cost <us>` — Modeled per-delivery work in microseconds (`0` disables artificial delay)
- `--metrics-out <csv>` — Write per-message latency and service metrics on clean shutdown

</details>

### 3. Connect CLI Clients

```bash
./build/linkit_client --host 127.0.0.1 --port 8080 --username alice
```

Supported commands: `/all <message>`, `/msg <user> <message>`, `/users`, `/help`, `/quit`.

---

## Web Dashboard & Live Chat UI

Keep `./build/linkit_server` running, then launch the WebSocket bridge (`:8090`) and React frontend (`:5173`):

```bash
# Terminal 1: WebSocket-to-TCP bridge & status API
cd bridge && npm install && node server.js

# Terminal 2: React dashboard & live chat client
cd frontend && npm install && npm run dev
```

Open `http://localhost:5173` in your browser.

---

## AI Pipeline, Tests & Benchmarks

```bash
# Re-train and export Logistic Regression weights (JSON + C header)
bash scripts/train_ai.sh

# Run full C unit suite, feature/prediction parity checks, stress & failure tests
bash tests/run_tests.sh

# Run paired policy benchmarks & service-cost sweeps
bash scripts/run_experiments.sh --main
bash scripts/run_experiments.sh --cost-sweep
bash scripts/run_experiments.sh --failures
```

---

## Repository Structure

```text
Linkit/
├── Makefile
├── config/          # Default server configuration (server.conf)
├── include/         # Core C headers (server, queue, scheduler, features, protocol)
├── server/          # C11 TCP engine, worker pool, logger, WDRR schedulers & AI predictor
├── client/          # C CLI chat client
├── ai/              # Feature spec, dataset generator, training/eval & exported weights
├── simulator/       # Deterministic traffic generator, replay tool & workload configs
├── tests/           # C unit tests, Python parity tests, stress & failure suites
├── scripts/         # Setup, training, server startup & benchmark runners
├── bridge/          # Node.js WebSocket-to-TCP proxy & live metrics REST API
├── frontend/        # React 18 + Vite + Recharts dashboard and chat client
├── docs/            # Architecture, protocol, feature spec & testing documentation
└── results/         # Benchmark CSVs, calibration reports & evaluation plots
```

---

<p align="center"><strong>Powered by MAFA</strong></p>
