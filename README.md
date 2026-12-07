# LINKIT — Multi-Client Chat Server with AI-Driven Fair Scheduling Under Load

**Course:** CS325L — Operating Systems Lab  
**University:** Air University Islamabad (Department of Faculty of Computing & AI)  
**Program:** BS Artificial Intelligence — Semester 5, Section A (Fall 2026)  
**Instructor:** Ms. Amna Sarwar  

## Team Members

| Name | Registration Number | Responsibility |
|---|---|---|
| Maham Fatima | 241408 | Team Lead — AI, simulation, evaluation and integration |
| Zainab Abbas | 241394 | Server, networking, concurrency and core OS implementation |

---

## Project Description

LINKIT is a multi-client TCP chat server written in C using POSIX sockets, pthreads, mutexes, condition variables, `fork()`, pipes, and signals. It schedules application-level chat messages across five policies (**FCFS**, **Round Robin**, **Token Bucket**, **Oracle**, and **AI-Fair**) and investigates whether a Python-trained Logistic Regression classifier integrated into Weighted Deficit Round Robin (WDRR) can reduce the service share of abusive/spam-like traffic while maintaining service for honest clients under load.

> **Important Scope Note:** LINKIT schedules application-level chat message delivery in user space. It does **not** modify or replace the Linux kernel CPU scheduler.

---

## Current Build Status (Phases 1–6 Complete — Mandatory System Finished)

All mandatory C server, operating systems, AI integration, testing, calibration, paired experiment, and documentation phases (Phases 1–6) are complete and verified:
- Full multi-client C TCP chat server & CLI client (`build/linkit_server`, `build/linkit_client`)
- Bounded per-client queues (`20`), global queue limit (`500`), fixed 4-worker pool, monitor thread, `fork()`+`pipe()`+`waitpid()` logger, signals & graceful shutdown
- Five scheduling policies: **FCFS**, **Round Robin**, **Token Bucket**, **Oracle**, and **AI-Fair** (Oracle & AI-Fair share one WDRR mechanism)
- Python-trained Logistic Regression (`ai/train_model.py`, `ai/export_model.py`) with verified Python/C feature & prediction parity (`< 1e-10`)
- Calibrated workloads (`normal`, `heavy`, `failure`), 50-run main paired comparison (`results/metrics.csv`), 60-run heavy-only service-cost sweep (`results/cost_sweep_metrics.csv`), and Matplotlib graphs (`results/graphs/`)
- Complete documentation (`docs/architecture.md`, `docs/protocol.md`, `docs/feature_specification.md`, `docs/testing.md`, `docs/user_guide.md`, `docs/report_outline.md`)

---

## Build Instructions (Ubuntu 22.04+ / Linux)

```bash
make clean
make
```

This builds:
- `build/linkit_server`
- `build/linkit_client`

---

## Run Instructions (Phase 1)

### 1. Start the Server

From the `LINKIT` project root:

```bash
./build/linkit_server
```

With ground-truth labels and Oracle policy:
```bash
./build/linkit_server --labels simulator/labels.txt --policy ORACLE
```

With AI-Fair (uses `ai/model_metadata.json`):
```bash
./build/linkit_server --policy AI_FAIR --labels simulator/labels.txt
```

Optional flags:
```bash
./build/linkit_server --config config/server.conf --port 8080 --model ai/model_metadata.json --service-cost 2000 --metrics-out results/run.csv
```

### AI Training Pipeline
```bash
bash scripts/train_ai.sh
```

### 2. Start CLI Clients (in separate terminals)

```bash
./build/linkit_client --host 127.0.0.1 --port 8080
```

Or supply username directly:
```bash
./build/linkit_client --username Maham
```

### CLI Commands

- `/all <message>` — Send a public message to all connected users
- `/msg <username> <message>` — Send a private message to a specific user
- `/users` — List online users
- `/quit` — Disconnect cleanly
- `/help` — Show help

---

### Run Tests

```bash
bash tests/run_tests.sh
```

### Run Experiments
```bash
bash scripts/run_experiments.sh --main
bash scripts/run_experiments.sh --cost-sweep
bash scripts/run_experiments.sh --failures
```

### Run Optional Web Dashboard & Chat UI (Phase 7)

Keep `./build/linkit_server` running, then start the separate bridge and React frontend:

```bash
# Terminal A (Bridge)
cd bridge && npm install && node server.js

# Terminal B (Frontend)
cd frontend && npm install && npm run dev
```

Open `http://localhost:5173` in your browser.

## Directory Overview

```text
LINKIT/
├── Makefile
├── README.md
├── .gitignore
├── config/server.conf
├── docs/
│   ├── architecture.md
│   ├── feature_specification.md
│   ├── protocol.md
│   ├── report_outline.md
│   ├── testing.md
│   └── user_guide.md
├── include/            # C headers (common, server, client, queue, worker, scheduler, rate_limiter, monitor, features, ai_predictor, metrics, logger, protocol, admin)
├── server/             # C server & OS modules
├── client/             # C CLI chat client
├── ai/                 # Feature spec, dataset gen, train/eval/export, model_weights.h, model_metadata.json
├── simulator/          # Traffic generator, replay.py, workloads, labels.txt
├── tests/              # C & Python test suites + single runner tests/run_tests.sh
├── scripts/            # setup_ubuntu.sh, train_ai.sh, start_server.sh, run_experiments.sh, run_all.sh
├── results/            # metrics.csv, cost_sweep_metrics.csv, model_report.txt, calibration_report.txt, graphs/
├── bridge/             # OPTIONAL Phase 7: WebSocket-to-TCP chat proxy + read-only status API
├── frontend/           # OPTIONAL Phase 7: React 18 + Vite + Recharts UI (Powered by Mafa)
├── build/
└── logs/
```

---

## Mandatory Acceptance Checklist

### Core chat server
- [x] C TCP server compiles and runs.
- [x] Multiple clients can connect.
- [x] Public messaging works.
- [x] Private messaging works.
- [x] Online-user list works.
- [x] CLI client works.
- [x] Client validation works.
- [x] Disconnect and reconnect work.

### Operating systems concepts (Phase 3)
- [x] Reader threads work.
- [x] Fixed worker pool works.
- [x] Per-client queues work.
- [x] Global queue limit works.
- [x] Mutex protection is implemented.
- [x] Condition variables are implemented.
- [x] Logger child process uses `fork()`.
- [x] Parent-child communication uses a pipe.
- [x] Child cleanup uses `waitpid()`.
- [x] Signal handling works (`SIGINT`, `SIGPIPE`).
- [x] Graceful shutdown works.
- [x] Memory cleanup is verified (Valgrind & Helgrind: 0 leaks, 0 errors).

### Queue, capacity & scheduling (Phase 4)
- [x] Per-client capacity is enforced.
- [x] Global capacity is enforced.
- [x] Drops are counted correctly.
- [x] Modeled service cost works (`SERVICE_COST_US`, including `0` control).
- [x] Locks are not held during modeled delays or slow sends.
- [x] FCFS works.
- [x] Round Robin works.
- [x] Token Bucket works.
- [x] Oracle works with valid labels.
- [x] AI-Fair weight interface and WDRR work (model integration in Phase 5).
- [x] Oracle and AI-Fair share the same WDRR mechanism.
### AI (Phase 5)
- [x] Feature specification is documented (`docs/feature_specification.md`).
- [x] Python features work (`ai/feature_spec.py`).
- [x] C features work (`server/features.c`).
- [x] Feature order is identical.
- [x] Preprocessing is identical (`StandardScaler`).
- [x] Python/C feature parity passes.
- [x] Python/C prediction parity passes.
- [x] Dataset generation reuses the shared traffic generator.
- [x] Model training works (`ai/train_model.py`).
- [x] Evaluation uses separate traces (`results/model_report.txt`).
- [x] Model export works (`ai/model_metadata.json`, `ai/model_weights.h`).
- [x] AI predictions affect actual scheduling (`AI_FAIR` via WDRR).
- [x] New-client cold-start behavior works (`tests/test_cold_start.c`).

### Metrics, Experiments & Quality (Phase 6)
- [x] Server-side latency, queue wait, throughput, abusive share, and paired false-throttling metrics work.
- [x] Training, evaluation, normal, heavy, and failure seeds are strictly separated (`tests/test_experiment_seeds.py`).
- [x] Normal & heavy workloads are calibrated (`results/calibration_report.txt`).
- [x] 50-run main comparison (`results/metrics.csv`) & 60-run heavy cost sweep (`results/cost_sweep_metrics.csv`) completed.
- [x] Matplotlib graphs generated in `results/graphs/`.
- [x] All 13 stages of `tests/run_tests.sh` (including failure & 52-client stress tests) pass.
- [x] Documentation and final report (`docs/architecture.md`, `docs/testing.md`, `docs/user_guide.md`, `docs/report_outline.md`) complete.

*(Remaining sections—Scheduling, AI, Metrics, Experiments, Quality—will be checked off as Phases 2–6 are implemented and tested.)* powered by MAFA 
