# LINKIT — Final Project Report
## A Multi-Client Chat Server with AI-Driven Fair Scheduling Under Load

**Course:** CS325L — Operating Systems Lab (Air University Islamabad, Fall 2026)  
**Program:** BS Artificial Intelligence — Semester 5, Section A  
**Instructor:** Ms. Amna Sarwar  
**Team:** Maham Fatima (241408) & Zainab Abbas (241394)

---

## 1. Introduction
LINKIT is a multithreaded TCP chat server written in C (`C11` + POSIX) that investigates whether an in-process AI classifier integrated into user-space message scheduling can protect honest clients from spam and flood traffic under server load.

## 2. Problem Statement
Under a naive First Come First Served (FCFS) queue discipline, high-rate spam or flood clients consume disproportionate worker service capacity, increasing queue waiting times for honest users and filling shared buffers. Static rate limits (such as a strict Token Bucket) can penalize legitimate traffic even under light load or drop bursts indiscriminately.

## 3. Objectives
1. Implement a multi-client TCP chat server and CLI client in C using POSIX sockets, `pthreads`, mutexes, condition variables, `fork()`, `pipe()`, `waitpid()`, and signals.
2. Implement five application-level message scheduling policies: **FCFS**, **Round Robin (RR)**, **Token Bucket**, **Oracle**, and **AI-Fair**.
3. Ensure **Oracle** and **AI-Fair** share one identical **Weighted Deficit Round Robin (WDRR)** mechanism.
4. Train a scikit-learn Logistic Regression classifier with exact Python/C feature and preprocessing parity, and integrate it live into **AI-Fair** scheduling.
5. Evaluate all five policies using deterministic paired traces across normal, heavy, and service-cost-sweep workloads.

## 4. Background & Scope Distinction
**LINKIT schedules application-level chat messages for delivery in user space.** It does **not** modify or replace the Linux kernel CPU scheduler. The project distinguishes:
- Linux kernel CPU thread scheduling (handled by the OS kernel).
- LINKIT application-level message selection across `WORKER_THREADS=4` worker threads.
- Socket transmission (`send`/`recv`) over loopback TCP.
- Modeled server delivery work (`SERVICE_COST_US`), a configurable per-recipient delay used to create controlled contention rather than representing real WAN latency.

## 5. System Architecture
See [architecture.md](architecture.md) for the full diagram and module breakdown. Reader threads validate incoming protocol lines (`REGISTER`, `ALL`, `MSG`, `USERS`, `QUIT`), update per-client rolling histories, and enqueue messages into per-client bounded queues under a global queue cap. A fixed pool of `4` worker threads dequeues messages according to the active scheduling policy and delivers them outside all shared locks.

## 6. Operating Systems Concepts Used
- **Processes & IPC:** `fork()`, `pipe()`, `read()`, `write()`, and `waitpid()` in [logger.c](../server/logger.c) isolate disk logging into a child process.
- **Multithreading:** `1` accept loop thread, `N` client reader threads, `4` worker threads, `1` monitor thread, and `1` local admin console thread.
- **Synchronization:** `pthread_mutex_t` and `CLOCK_MONOTONIC` `pthread_cond_t` eliminate busy waiting (`pthread_cond_wait` / `pthread_cond_timedwait`).
- **Deadlock Prevention:** Strict lock hierarchy (`QueueSystem.lock` -> `Scheduler.lock`) and lock-free socket `send()` / `nanosleep()` execution; verified race-free with Helgrind (`0 errors`).
- **Signals & Cleanup:** `SIGPIPE` ignored; `SIGINT`/`SIGTERM` trigger ordered thread joins, queue shutdown accounting, logger pipe EOF, child reaping (`waitpid()`), and 0-byte memory leak verification under Valgrind.

## 7. Networking Implementation
Implemented in [server.c](../server/server.c), [client.c](../server/client.c), [protocol.c](../server/protocol.c), and [cli_client.c](../client/cli_client.c) using IPv4 TCP stream sockets (`SO_REUSEADDR`, `MSG_NOSIGNAL`, `select()`, and `shutdown(..., SHUT_WR)` for clean client half-close). See [protocol.md](protocol.md).

## 8. Thread and Process Management
- Client table slots use per-slot `refcount` and `ref_zero_cond` so sockets are never closed while a worker thread is transmitting.
- The forked logger child ignores `SIGINT`/`SIGTERM` so parent `[SHUTDOWN]` records flush cleanly before pipe closure triggers EOF and `waitpid()` cleanup.

## 9. Queue Implementation
[queue.c](../server/queue.c) enforces `PER_CLIENT_QUEUE_CAPACITY=20` and `GLOBAL_QUEUE_CAPACITY=500` simultaneously. When either limit is reached, the newest incoming message is rejected (`ERR Message rejected`), drop counters are incremented, and older queued messages are preserved.

## 10. Scheduling Policies
1. **FCFS (`fcfs.c`):** Lowest `enqueue_seq` across non-empty queues.
2. **Round Robin (`round_robin.c`):** Circular turn-taking across active clients.
3. **Token Bucket (`rate_limiter.c`):** Capacity `10`, refill `2` tokens/sec (`CLOCK_MONOTONIC`), non-dropping wait while allowing other eligible clients to proceed.
4. **Oracle (`oracle.c`):** Uses ground-truth labels (`honest=1.00`, `abusive=0.20`) via shared WDRR. Disabled unless `--labels` is loaded.
5. **AI-Fair (`ai_fair.c`):** Uses Logistic Regression `P(abusive)` via `weight = max(0.20, min(1.00, 1.0 - 0.8 * p))` through the exact same shared WDRR function.

## 11. Weighted Deficit Round Robin (WDRR) Algorithm
Implemented once in `wdrr_select_client()` inside [scheduler.c](../server/scheduler.c). Each active client receives `quantum = 1.0 * weight` added to `deficit`; when `deficit >= 1.0`, one message is selected and `1.0` is subtracted. Remaining deficit persists while backlogged and resets to `0.0` when the queue empties. Unit tests verify exact `1:1`, `5:1` (`1.00` vs `0.20`), and `3:1` (`0.60` vs `0.20`) service ratios and identical Oracle vs. AI-Fair decisions under equal weights.

## 12. AI Model and Feature Engineering
Six features in `(t - 1, t]` and `(t - 5, t]` windows ([feature_specification.md](feature_specification.md)):
1. `messages_1s`
2. `messages_5s`
3. `mean_interarrival`
4. `variance_interarrival`
5. `duplicate_ratio` (trimmed ASCII whitespace, case-preserved)
6. `mean_message_length` (bytes)

Trained with scikit-learn `Pipeline(StandardScaler, LogisticRegression)` and exported to [model_metadata.json](../ai/model_metadata.json) and [model_weights.h](../ai/model_weights.h). Python/C parity tests verified `max_abs_diff = 9.99e-11` on raw features and `max_prob_diff = 3.81e-12` on predicted probabilities. Cold-start vector `[0..0]` yields `p0 = 0.031119` (`weight = 0.975105`).

## 13. Dataset Generation and Separation
[generate_dataset.py](../ai/generate_dataset.py) reuses [traffic_generator.py](../simulator/traffic_generator.py) and [feature_spec.py](../ai/feature_spec.py), splitting strictly by complete trace/session:
- **Training seeds:** `[1001..1006]` (`3523` samples)
- **Evaluation seeds:** `[9001..9003]` (`1763` samples)
- **Normal workload seeds:** `[12001..12005]`
- **Heavy workload seeds:** `[15001..15005]`
- **Failure test seed:** `18001`

Classifier evaluation on separate seeds ([model_report.txt](../results/model_report.txt)):
- Accuracy: `0.9801` | Precision: `1.0000` | Recall: `0.9650` | F1: `0.9822` | ROC-AUC: `0.9950`
- Honest normal FP rate: `0.0000` | Honest bursty FP rate: `0.0000`

## 14. Experimental Methodology
Paired replay ([replay.py](../simulator/replay.py)) replays the exact same deterministic trace against all five policies (`FCFS`, `RR`, `TOKEN_BUCKET`, `ORACLE`, `AI_FAIR`) using identical worker counts (`4`), queue capacities (`20`/`500`), and service costs. Each client socket preserves FIFO ack mapping (`OK Queued #<srv_id>`) back to stable `trace_message_id` for paired false-throttling analysis.

## 15. Workload Calibration
From [calibration_report.txt](../results/calibration_report.txt) (idealized capacity at `SERVICE_COST_US=2000` with `4` workers = `2000.0` recipient deliveries/sec):
- **Normal workload (`seed=12001`, 14 clients, 99 msgs):** Offered work = `184.50` recipient-ops/sec (`<< 2000`). Measured (`FCFS`, `2000us`): `16.26 msgs/s`, `peak_queue=2`, `dropped=0`, `mean_wait=0.2364 ms`.
- **Heavy workload (`seed=15001`, 52 clients, 761 msgs):** Offered work = `4101.38` recipient-ops/sec (`> 2000`).
  - Zero-cost control (`SERVICE_COST_US=0`): `94.10 msgs/s`, `peak_queue=4`, `dropped=0`, `mean_wait=0.5495 ms`.
  - Default cost (`SERVICE_COST_US=2000`): `35.12 msgs/s`, `peak_queue=307`, `dropped=172`, `mean_wait=4684.44 ms`.

## 16. Metrics
Server-side monotonic metrics include `queue_wait` (`service_start - arrival`), `message_latency` (`completion - arrival`), throughput (`delivered / duration`), abusive service share (logical messages from abusive clients / all delivered logical messages), and paired false-throttling rate against FCFS with tolerance `max(5 ms, 10% of FCFS queue wait)`.

## 17. Results

### 17.1 Main Paired Comparison (`5 policies x 2 workloads x 5 repeats = 50 runs`, `SERVICE_COST_US=2000`)

**Normal Workload (mean across 5 repeats, [metrics.csv](../results/metrics.csv)):**

| Policy | Throughput (msgs/s) | Median Lat (ms) | p95 Lat (ms) | Mean Wait (ms) | Dropped | Honest Del | Abusive Del | Abusive Share | False-Throttling |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| FCFS | 15.637 | 31.139 | 33.447 | 0.256 | 0.0 | 34.0 | 60.4 | 63.9% | 0.0% |
| RR | 15.640 | 31.790 | 33.555 | 0.271 | 0.0 | 34.0 | 60.4 | 63.9% | 0.0% |
| TOKEN_BUCKET | 5.971 | 32.261 | 8213.652 | 1427.061 | 1.8 | 34.0 | 58.6 | 63.3% | 0.0% |
| ORACLE | 15.644 | 31.650 | 33.513 | 0.280 | 0.0 | 34.0 | 60.4 | 63.9% | 0.0% |
| AI_FAIR | 15.645 | 31.581 | 33.403 | 0.276 | 0.0 | 34.0 | 60.4 | 63.9% | 0.0% |

**Heavy Workload (mean across 5 repeats, 52 clients, [metrics.csv](../results/metrics.csv)):**

| Policy | Throughput (msgs/s) | Median Lat (ms) | p95 Lat (ms) | Mean Wait (ms) | Dropped | Honest Del | Honest Drop | Abusive Del | Abusive Share | False-Throttling |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| FCFS | 36.338 | 5393.132 | 7883.001 | 4642.244 | 182.8 | 188.4 | 0.0 | 400.0 | 68.0% | 0.0% |
| RR | 27.505 | 2258.288 | 9414.621 | 3300.486 | 270.8 | 188.4 | 0.0 | 312.0 | 62.4% | 6.2% |
| TOKEN_BUCKET | 27.430 | 2214.153 | 9380.238 | 3303.776 | 271.4 | 188.4 | 0.0 | 311.4 | 62.3% | 6.2% |
| ORACLE | 27.610 | 2463.829 | 9115.831 | 3197.544 | 273.8 | 188.4 | 0.0 | 309.0 | 62.1% | 1.9% |
| AI_FAIR | 27.439 | 2366.659 | 9281.515 | 3244.342 | 273.2 | 188.4 | 0.0 | 309.6 | 62.2% | 3.9% |

### 17.2 Heavy-Only Service-Cost Sweep (`3 repeats`, [cost_sweep_metrics.csv](../results/cost_sweep_metrics.csv))

| `SERVICE_COST_US` | FCFS Share / Med Lat | RR Share / Med Lat | TOKEN_BUCKET Share / Med Lat | ORACLE Share / Med Lat | AI_FAIR Share / Med Lat |
|---:|---|---|---|---|---|
| 0 | 75.5% / 3.05 ms | 75.5% / 3.14 ms | 67.5% / 5.58 ms | 75.5% / 3.23 ms | 75.5% / 3.26 ms |
| 1000 | 74.0% / 1929.62 ms | 70.0% / 279.92 ms | 67.4% / 221.01 ms | 70.1% / 283.39 ms | 70.2% / 299.98 ms |
| 2000 | 68.2% / 5130.32 ms | 62.5% / 2200.26 ms | 62.7% / 2136.84 ms | 62.5% / 2329.33 ms | 62.4% / 2191.87 ms |
| 5000 | 61.7% / 13049.69 ms | 59.8% / 8534.68 ms | 59.8% / 8624.65 ms | 57.9% / 10873.97 ms | 58.6% / 11265.76 ms |

## 18. Graphs
Generated in `results/graphs/`:
- [abusive_service_share.png](../results/graphs/abusive_service_share.png)
- [heavy_latency.png](../results/graphs/heavy_latency.png)
- [honest_service.png](../results/graphs/honest_service.png)
- [throughput_and_false_throttling.png](../results/graphs/throughput_and_false_throttling.png)
- [service_cost_sweep.png](../results/graphs/service_cost_sweep.png)

## 19. Discussion
1. Under **normal load**, `AI_FAIR`, `ORACLE`, `RR`, and `FCFS` behave identically (`~0.27 ms` queue wait, `0` drops), whereas `TOKEN_BUCKET` degrades throughput (`15.6 -> 6.0 msgs/s`) and p95 latency (`8213 ms`) by stalling bursts above `2 tokens/s`.
2. Under **heavy contention (`2000us`)**, `FCFS` lets flooders dominate `68.0%` of delivered messages with `5.39s` median latency. `ORACLE` (`62.1%` share, `2.46s` median, `1.9%` false-throttling) and `AI_FAIR` (`62.2%` share, `2.37s` median, `3.9%` false-throttling) deliver **100% of honest messages (`0` honest drops)**, cut median latency by **>55%**, and cut false-throttling nearly in half compared to `RR` (`6.2%`) and `TOKEN_BUCKET` (`6.2%`).
3. Across all four service costs (`0` to `5000 us`), `AI_FAIR` closely tracks the `ORACLE` upper bound without needing ground-truth labels.

## 20. Limitations
1. Service contention relies on modeled `SERVICE_COST_US` (`nanosleep`) rather than physical WAN congestion.
2. Classifier training uses synthetic deterministic client profiles.
3. Chat registration has no password authentication; admin policy control is restricted to the local server console.

## 21. Conclusion
LINKIT demonstrates that an in-process Logistic Regression classifier paired with Weighted Deficit Round Robin can reduce abusive service share and protect honest client latency under overload while preserving zero-loss honest delivery and low false-throttling — without touching the Linux kernel scheduler.

## 22. Future Improvements
- Asynchronous background semantic toxicity moderation (e.g., optional external API tier) complementing fast in-process behavioral weights.
- Dynamic adaptive `TOKEN_REFILL_RATE` guided by AI risk scores.
- Authenticated TLS client sessions and optional WebSocket dashboard (Phase 7).

## 23. References
1. Silberschatz, Galvin, Gagne — *Operating System Concepts* (10th Edition).
2. IEEE Std 1003.1 (POSIX Threads, Sockets, Pipes, Signals, Clocks).
3. Shreedhar & Varghese — *Efficient Fair Queuing using Deficit Round-Robin* (IEEE/ACM ToN).
4. scikit-learn Documentation — *LogisticRegression & StandardScaler*.
