# LINKIT Feature Specification

This document is the written specification shared by `ai/feature_spec.py` (Python) and `server/features.c` (C). Both implementations must use identical feature order, window boundaries, normalization rules, and edge-case behavior.

---

## 1. Exact Feature Order

The Logistic Regression classifier receives a 6-element feature vector in this exact order:

1. `messages_1s`
2. `messages_5s`
3. `mean_interarrival`
4. `variance_interarrival`
5. `duplicate_ratio`
6. `mean_message_length`

---

## 2. Time Windows

For a client message history evaluated at reference timestamp `t` (monotonic seconds):

- **1-second window:** `(t - 1.0, t]` — includes timestamps `ts` where `ts > t - 1.0` and `ts <= t`.
- **5-second window:** `(t - 5.0, t]` — includes timestamps `ts` where `ts > t - 5.0` and `ts <= t`.

Messages with `ts <= t - 5.0` or `ts > t` are excluded from the 5-second window.

---

## 3. Mathematical Definitions

Let `W5` be the chronologically ordered list of messages `(ts_0, content_0), ..., (ts_{n-1}, content_{n-1})` in `(t - 5.0, t]`.

### Feature 1 — `messages_1s`
Count of messages in `(t - 1.0, t]`. Returns `0.0` if none.

### Feature 2 — `messages_5s`
`n = len(W5)`, the count of messages in `(t - 5.0, t]`. Returns `0.0` if `n == 0`.

### Feature 3 — `mean_interarrival`
For consecutive timestamps in `W5`, compute gaps `g_k = ts_{k+1} - ts_k` for `k = 0, ..., n - 2`.
- If `n < 2`, return `0.0`.
- Otherwise return `(1 / (n - 1)) * sum(g_k)`.

### Feature 4 — `variance_interarrival`
Population variance (`ddof = 0`) of the `n - 1` interarrival gaps in `W5`:
- If `n < 2`, return `0.0`.
- Otherwise return `(1 / (n - 1)) * sum((g_k - mean_interarrival)^2)`.

### Feature 5 — `duplicate_ratio`
- If `n == 0`, return `0.0`.
- For each message in `W5` in chronological order:
  - Trim leading and trailing ASCII whitespace (`' '`, `'\t'`, `'\r'`, `'\n'`, `'\v'`, `'\f'`).
  - **Preserve letter case** (`"Hello"` and `"hello"` are distinct).
  - Count the message as a duplicate if its normalized text equals an **earlier** message in `W5`.
- Return `duplicate_count / n`.

### Feature 6 — `mean_message_length`
- If `n == 0`, return `0.0`.
- Compute the arithmetic mean of the raw message content byte lengths (`strlen(content)` in C / `len(content.encode("utf-8"))` in Python) over `W5`, excluding protocol metadata.

---

## 4. Preprocessing & Cold-Start Behavior

- **Scaling:** `StandardScaler` (`x_scaled[i] = (x[i] - mean[i]) / scale[i]`), exported from Python to `ai/model_metadata.json` and `ai/model_weights.h`.
- **Logistic Regression probability:** `z = intercept + sum(coef[i] * x_scaled[i])`, `P(abusive) = 1 / (1 + exp(-z))`.
- **Cold-start (new client with empty history):** Construct `[0.0, 0.0, 0.0, 0.0, 0.0, 0.0]`, apply the exported scaler and Logistic Regression model to obtain `p0`, and convert to weight via `max(0.20, min(1.00, 1.0 - 0.8 * p0))`.

---

## 5. Edge Cases Covered by Parity Tests

- Empty history (`n = 0` -> all zeros)
- Single message (`n = 1` -> `messages_1s=1`, `messages_5s=1`, interarrival mean/var = `0.0`, `duplicate_ratio=0.0`)
- Multiple messages with identical timestamps (`gap = 0.0`, mean/var = `0.0`)
- Exact boundary timestamps (`t - 5.0` excluded, `t - 1.0` excluded from 1s window but included in 5s window, `t` included in both)
- Empty message content (`mean_message_length = 0.0`)
- Repeated messages with leading/trailing whitespace differences (counted as duplicates)
- Case differences (`"Spam"` vs `"spam"`, NOT counted as duplicates)
- Messages older than 5 seconds (`<= t - 5.0`, excluded)
