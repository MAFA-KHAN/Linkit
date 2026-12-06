# LINKIT System Architecture

LINKIT is a multi-client TCP chat server written in C (`C11` + POSIX) that demonstrates operating systems concurrency, bounded-queue resource management, IPC logging, application-level scheduling policies, and live integration with a Python-trained Logistic Regression classifier.

> **Important Architectural Distinction:** LINKIT schedules **application-level chat message delivery** across its user-space worker thread pool. It does **not** modify or replace the Linux kernel CPU scheduler.

---

## 1. High-Level Architecture Diagram

```mermaid
flowchart LR
    subgraph Clients["TCP Chat Clients (CLI / Replay)"]
        C1["Client 1 (Honest)"]
        C2["Client 2 (Bursty Honest)"]
        C3["Client N (Spammer / Flooder)"]
    end

    subgraph Server["linkit_server (Parent Process)"]
        ACCEPT["Accept Loop (select + accept)"]
        RT["Per-Client Reader Threads (1 per client)"]
        FEAT["C Feature Extractor (server/features.c)"]
        AIPRED["C AI Predictor (server/ai_predictor.c)"]
        QS["Per-Client Queues (cap=20) + Global Limit (cap=500)"]
        SCHED["Scheduler (FCFS / RR / Token Bucket / Shared WDRR)"]
        WP["Fixed Worker Pool (WORKER_THREADS=4)"]
        SC["Modeled Service Cost (SERVICE_COST_US)"]
        MET["Metrics Collector (CLOCK_MONOTONIC)"]
        MON["Monitor Thread (500ms)"]
        ADM["Local Admin Console (stdin)"]
    end

    subgraph LoggerProc["Logger Child Process (fork)"]
        PIPE["POSIX Pipe"]
        LOG["logs/server.log"]
    end

    C1 & C2 & C3 -->|TCP Socket| ACCEPT
    ACCEPT --> RT
    RT -->|Admission Check| FEAT
    FEAT --> AIPRED
    AIPRED -->|P(abusive) -> AI-Fair Weight| SCHED
    RT -->|Enqueue + cond_signal| QS
    QS -->|cond_wait / timedwait| SCHED
    SCHED --> WP
    WP -->|Deliver without locks| Clients
    WP --> SC
    WP --> MET
    MON --> PIPE
    RT & WP & ADM --> PIPE
    PIPE --> LOG
```

---

## 2. Core Components

### 2.1 TCP Server & Client Lifecycle (`server/server.c`, `server/client.c`, `server/protocol.c`)
- `server_init()` loads and validates `config/server.conf`, initializes synchronization primitives, spawns the logger child process, loads ground-truth labels (`--labels`) and exported AI model (`--model`), starts the fixed worker pool and monitor thread, and binds/listens on `SERVER_PORT` (`8080`).
- `server_run()` uses `select()` with a 250ms timeout around `accept()` so `SIGINT`/`SIGTERM` triggers shutdown cleanly without hanging.
- Each connected client gets a `ClientSlot` in `ClientManager` and a dedicated reader thread.
- `ClientManager` uses per-slot `refcount`, `ref_zero_cond`, and `send_lock` so `ClientManager.lock` is **never held during TCP `send()` calls** and sockets are never closed while another thread is writing to them.

### 2.2 Per-Client Queues & Global Queue Limit (`server/queue.c`)
- Every client slot owns a circular ring buffer of capacity `PER_CLIENT_QUEUE_CAPACITY` (`20`).
- A shared `global_count` is bounded by `GLOBAL_QUEUE_CAPACITY` (`500`).
- Both limits apply simultaneously. If either is full, the **newest incoming message is rejected** (`ERR Message rejected (...)`), dropped counters are incremented, and existing queued messages are preserved.
- `QueueSystem.not_empty` uses a `CLOCK_MONOTONIC` condition variable so workers sleep without busy-waiting and Token Bucket waits accurately.

### 2.3 Fixed Worker Pool & Modeled Service Cost (`server/worker.c`)
- Spawns `WORKER_THREADS` (`4`) persistent pthreads at startup.
- Workers call `scheduler_pop_next()`, record `service_start_time`, release all queue/scheduler/client locks, deliver the message (`CHAT` for public, `PM` for private), apply `simulate_delivery_cost(service_cost_us)` once per intended recipient delivery operation using `nanosleep()`, record `completion_time`, and update `MetricsCollector` and `Logger`.
- `SERVICE_COST_US` is an intentional, configurable **modeled application-level delivery work delay** (`2000` us default, `0` us control) used to create repeatable contention in lab experiments; it is not real Internet network latency.

### 2.4 Five Scheduling Policies & Shared WDRR (`server/scheduler.c`, `fcfs.c`, `round_robin.c`, `rate_limiter.c`, `oracle.c`, `ai_fair.c`)
- **FCFS:** Pops the head message with the lowest `enqueue_seq`.
- **Round Robin (RR):** Visits non-empty client queues circularly, serving 1 message per turn.
- **Token Bucket:** Gives each client a bucket (`TOKEN_BUCKET_CAPACITY=10`, `TOKEN_REFILL_RATE=2/s` on `CLOCK_MONOTONIC`). Exhausted clients remain queued (not dropped) while other eligible clients proceed; workers use `pthread_cond_timedwait` when all pending clients lack tokens.
- **Oracle & AI-Fair (Shared WDRR):** Both policies call the **exact same `wdrr_select_client()`** implementation (base quantum `1.0 * weight`, message cost `1.0`, deficit preserved while backlogged, deficit reset to `0.0` when empty):
  - **Oracle:** Assigns `honest = 1.00`, `abusive = 0.20` from `labels.txt`. Unavailable if no label file is loaded.
  - **AI-Fair:** Assigns `weight = max(0.20, min(1.00, 1.0 - 0.8 * P(abusive)))` from the C Logistic Regression predictor.

### 2.5 AI Pipeline & Live C Inference (`ai/`, `server/features.c`, `server/ai_predictor.c`)
- Six features in `(t - 1, t]` and `(t - 5, t]` windows: `messages_1s`, `messages_5s`, `mean_interarrival`, `variance_interarrival`, `duplicate_ratio`, `mean_message_length`.
- Python (`StandardScaler` + `LogisticRegression`) trains on trace-separated synthetic traffic and exports parameters to `ai/model_metadata.json` and `ai/model_weights.h`.
- On client registration, C computes cold-start probability `p0` on `[0,0,0,0,0,0]` through the exported scaler and logs `[AI_COLD_START]`. On every admitted message, C updates the client's 5-second rolling history, predicts `P(abusive)`, and updates the client's WDRR weight live.

### 2.6 Process Management, Signals & Graceful Shutdown (`server/logger.c`, `server/monitor.c`, `server/admin.c`)
- `logger_init()` creates a POSIX `pipe()` and calls `fork()`. The child ignores `SIGINT`/`SIGTERM`, appends pipe data to `logs/server.log`, and exits on pipe EOF.
- `SIGPIPE` is ignored globally so sudden client socket drops cannot kill the server.
- `SIGINT`, `SIGTERM`, or local admin `quit` executes an ordered shutdown: stop accepting -> disconnect & join reader threads -> join admin console & monitor thread -> `queue_system_shutdown()` -> join workers -> log `[SHUTDOWN]` summary & export metrics CSV -> close logger pipe and `waitpid()` on the child process -> free all memory.
- **Lock Ordering:** `QueueSystem.lock` is always acquired before `Scheduler.lock` to eliminate circular-wait deadlocks.
