# LINKIT Testing & Verification Guide

All automated tests are executed through the single project test runner:

```bash
bash tests/run_tests.sh
```

---

## 1. Automated Test Suite (`tests/run_tests.sh` — 13 Stages)

| Stage | Test Target | What It Verifies | Status |
|---|---|---|---|
| `[1/13]` | `make all tests` | Compiles `linkit_server`, `linkit_client`, and all 7 C test binaries with `-Wall -Wextra -Werror -std=c11` | Passed |
| `[2/13]` | `./build/test_protocol` | Username/message validation, command parsing, `\r\n` and oversized-line socket framing, `ClientManager` lifecycle/reconnection | Passed (5/5) |
| `[3/13]` | `./build/test_queue` | FIFO ordering, empty queue, per-client & global capacity overflow, 4-producer/4-consumer concurrency, shutdown accounting | Passed (4/4) |
| `[4/13]` | `./build/test_scheduler` | FCFS order, Round Robin rotation, `labels.txt` validation, missing-label Oracle rejection, AI-Fair formula & missing-model rejection | Passed (4/4) |
| `[5/13]` | `./build/test_weighted_scheduler` | WDRR `1:1`, `5:1` (`1.00` vs `0.20`), `3:1` (`0.60` vs `0.20`), deficit reset on empty/re-entry, per-client FIFO, identical Oracle vs AI-Fair decisions | Passed (5/5) |
| `[6/13]` | `./build/test_rate_limiter` | Token Bucket burst capacity, client isolation under exhaustion, `CLOCK_MONOTONIC` refill, timed condition wait | Passed (2/2) |
| `[7/13]` | `./build/test_ai_predictor` | C feature edge cases (empty, 1 msg, boundaries, duplicates, whitespace/case), JSON & `model_weights.h` parity, missing model rejection | Passed (2/2) |
| `[8/13]` | `./build/test_cold_start` | Cold-start `p0`/`w0` on `[0..0]` through exported scaler, live history updates (`p_honest=0.0005`, `p_spam=0.9997`) | Passed |
| `[9/13]` | `test_feature_parity.py`, `test_ai_predictor.py` | Python/C raw feature parity (48 cases, `max_abs_diff=9.99e-11`), scaled/probability parity (30 cases, `max_prob_diff=1.39e-11`), train/eval separation | Passed |
| `[10/13]` | `test_false_throttling.py`, `test_experiment_seeds.py`, `test_load_calibration.py` | Paired ID matching, dynamic tolerance, `unavailable` empty denominator, disjoint seed groups, calibration capacity bounds | Passed |
| `[11/13]` | `tests/failure_test.py` | Invalid config, missing model, missing/invalid labels, `MAX_CLIENTS`, malformed input, mid-transmission disconnect, pending disconnect, `kill -9` logger child (`SIGPIPE`), `SIGINT` under queued load | Passed |
| `[12/13]` | `tests/stress_test.py` | 52 concurrent clients under `AI_FAIR` (`admitted=309, delivered=309, dropped=88, peak_queue=155`) | Passed |
| `[13/13]` | Live TCP & Admin Integration | Pre-registration errors, public/private chat, duplicate/oversized inputs, abrupt disconnect/reconnect, CLI client, `ORACLE`/`AI_FAIR`/`RR` admin switching, logger `AI_MODEL`/`AI_COLD_START`/`AI_UPDATE`, CSV metrics export | Passed |

---

## 2. Memory Leak & Thread-Safety Analysis (Valgrind & Helgrind)

Observed results on Ubuntu (`valgrind-3.22.0`):

1. **`valgrind --leak-check=full --show-leak-kinds=all ./build/test_protocol`**
   - `3 allocs, 3 frees`, `in use at exit: 0 bytes in 0 blocks`, `ERROR SUMMARY: 0 errors from 0 contexts`.
2. **`valgrind --leak-check=full --show-leak-kinds=all ./build/test_queue`**
   - `28 allocs, 28 frees`, `in use at exit: 0 bytes in 0 blocks`, `ERROR SUMMARY: 0 errors from 0 contexts`.
3. **`valgrind --tool=helgrind ./build/test_queue`**
   - `ERROR SUMMARY: 0 errors from 0 contexts` (zero data races, deadlocks, or lock-order inversions across 4 producers + 4 consumers).
4. **`valgrind --leak-check=full --show-leak-kinds=all ./build/linkit_server --port 18085`** (with 2 live clients chatting + `Ctrl+C` graceful shutdown)
   - Parent server (`linkit_server`): `126 allocs, 126 frees`, `in use at exit: 0 bytes in 0 blocks`, `0 errors`.
   - Forked logger child: `5 allocs, 5 frees`, `in use at exit: 0 bytes in 0 blocks`, `0 errors`.

*(Recommended targeted Valgrind checks for Phase 4/5 unit tests: `valgrind --leak-check=full ./build/test_scheduler`, `./build/test_weighted_scheduler`, `./build/test_rate_limiter`, `./build/test_ai_predictor`, `./build/test_cold_start`.)*

---

## 3. Known Limitations

1. **Modeled Delivery Cost (`SERVICE_COST_US`):** Delivery contention uses a configurable `nanosleep()` per recipient operation in `worker.c` to reproduce overload cleanly in a local lab environment; it does not represent real WAN latency.
2. **Synthetic Traffic Profiles:** The Logistic Regression classifier is trained and evaluated on deterministic synthetic chat profiles (`honest_normal`, `honest_bursty`, `abusive_flooder`, `abusive_duplicate_spammer`, `abusive_slow_spammer`) rather than real-world production chat corpora.
3. **Unauthenticated Chat Protocol:** As scoped for an OS lab project, clients register usernames without passwords; therefore policy switching is strictly restricted to the local server `stdin` administrator console.
