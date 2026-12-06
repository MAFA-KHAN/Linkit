#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

PYTHON_BIN="python3"
if [ -x ".venv/bin/python" ]; then
    PYTHON_BIN=".venv/bin/python"
fi

echo "=== LINKIT Test Runner ==="
echo "[1/13] Building binaries and C unit tests..."
make all tests

echo "[2/13] Running protocol and client manager unit tests..."
./build/test_protocol

echo "[3/13] Running queue unit and concurrency tests..."
./build/test_queue

echo "[4/13] Running scheduler policy unit tests (FCFS, RR, Oracle, AI-Fair)..."
./build/test_scheduler

echo "[5/13] Running weighted scheduler (WDRR) unit tests..."
./build/test_weighted_scheduler

echo "[6/13] Running rate limiter (Token Bucket) unit tests..."
./build/test_rate_limiter

echo "[7/13] Running C AI feature & predictor unit tests..."
./build/test_ai_predictor

echo "[8/13] Running C AI cold-start & dynamic weight update tests..."
./build/test_cold_start

echo "[9/13] Running Python/C feature and prediction parity tests..."
"$PYTHON_BIN" tests/test_feature_parity.py
"$PYTHON_BIN" tests/test_ai_predictor.py

echo "[10/13] Running false-throttling, seed separation, and calibration tests..."
"$PYTHON_BIN" tests/test_false_throttling.py
"$PYTHON_BIN" tests/test_experiment_seeds.py
"$PYTHON_BIN" tests/test_load_calibration.py

echo "[11/13] Running failure & robustness tests..."
"$PYTHON_BIN" tests/failure_test.py

echo "[12/13] Running 52-client concurrent stress test under AI_FAIR..."
"$PYTHON_BIN" tests/stress_test.py

echo "[13/13] Running live TCP network, AI_FAIR, Oracle, admin & logger tests..."
rm -f logs/server.log build/test_metrics.csv build/test_ai_metrics.csv
python3 - << 'PYEOF'
import os
import signal
import socket
import subprocess
import time

# A. Startup rejection tests: ORACLE without labels and AI_FAIR with missing model
r_oracle = subprocess.run(
    ["./build/linkit_server", "--policy", "ORACLE"],
    stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
    text=True,
    timeout=5,
)
assert r_oracle.returncode != 0, "ORACLE must fail to start without --labels"

r_aifair_nomodel = subprocess.run(
    ["./build/linkit_server", "--policy", "AI_FAIR", "--model", "none"],
    stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
    text=True,
    timeout=5,
)
assert r_aifair_nomodel.returncode != 0, "AI_FAIR must fail to start when model is unavailable"
print("[PASS] Missing-labels ORACLE and missing-model AI_FAIR rejected at startup.")

# B. Missing model file fails cleanly when explicitly passed, while FCFS works with --model none
r_bad_model = subprocess.run(
    ["./build/linkit_server", "--model", "ai/nonexistent.json"],
    stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
    text=True,
    timeout=5,
)
assert r_bad_model.returncode != 0, "Explicit missing --model path must fail startup"

# C. Live server with --labels simulator/labels.txt, --policy ORACLE, --metrics-out
PORT = 18082
METRICS_CSV = "build/test_metrics.csv"
srv = subprocess.Popen(
    [
        "./build/linkit_server",
        "--port", str(PORT),
        "--labels", "simulator/labels.txt",
        "--policy", "ORACLE",
        "--service-cost", "2000",
        "--metrics-out", METRICS_CSV,
    ],
    stdin=subprocess.PIPE,
    stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
    text=True,
)
time.sleep(0.4)

def connect_client(port, username=None):
    sock = socket.create_connection(("127.0.0.1", port), timeout=3)
    f = sock.makefile("r", encoding="utf-8")
    greeting = f.readline().rstrip("\r\n")
    assert greeting.startswith("INFO "), f"Unexpected greeting: {greeting}"
    if username is not None:
        sock.sendall(f"REGISTER {username}\n".encode("utf-8"))
        resp = f.readline().rstrip("\r\n")
        assert resp == f"OK Registered as {username}", f"Register failed: {resp}"
    return sock, f

def cmd(sock, f, line):
    sock.sendall((line + "\n").encode("utf-8"))
    return f.readline().rstrip("\r\n")

try:
    s0, f0 = connect_client(PORT)
    assert cmd(s0, f0, "ALL hello").startswith("ERR Please register first")
    assert cmd(s0, f0, "USERS").startswith("ERR Please register first")
    assert cmd(s0, f0, "REGISTER bad user").startswith("ERR Invalid username")
    assert cmd(s0, f0, "REGISTER user@1").startswith("ERR Invalid username")
    assert cmd(s0, f0, "REGISTER").startswith("ERR Usage:")
    assert cmd(s0, f0, "REGISTER SingleClient") == "OK Registered as SingleClient"
    assert cmd(s0, f0, "REGISTER AnotherName").startswith("ERR Already registered")
    assert cmd(s0, f0, "USERS") == "USERS SingleClient"
    assert cmd(s0, f0, "QUIT") == "OK Goodbye"
    f0.close()
    s0.close()

    s1, f1 = connect_client(PORT, "Maham")
    s2, f2 = connect_client(PORT, "Zainab")
    s3, f3 = connect_client(PORT, "Flooder01")

    s_dup, f_dup = connect_client(PORT)
    assert cmd(s_dup, f_dup, "REGISTER Maham") == "ERR Username already in use"
    assert cmd(s_dup, f_dup, "QUIT") == "OK Goodbye"
    f_dup.close()
    s_dup.close()

    users_resp = cmd(s1, f1, "USERS")
    assert set(users_resp.replace("USERS ", "").split(",")) == {"Maham", "Zainab", "Flooder01"}

    ack = cmd(s1, f1, "ALL Hello team!")
    assert ack.startswith("OK Queued #"), f"Unexpected ALL ack: {ack}"
    assert f2.readline().rstrip("\r\n") == "CHAT Maham Hello team!"
    assert f3.readline().rstrip("\r\n") == "CHAT Maham Hello team!"

    ack_pm = cmd(s2, f2, "MSG Maham Secret check")
    assert ack_pm.startswith("OK Queued #"), f"Unexpected MSG ack: {ack_pm}"
    assert f1.readline().rstrip("\r\n") == "PM Zainab Secret check"
    s3.settimeout(0.2)
    try:
        extra = s3.recv(1024)
        assert extra == b"", f"Private message leaked to third client: {extra}"
    except socket.timeout:
        pass
    s3.settimeout(3.0)

    ack_off = cmd(s1, f1, "MSG OfflineUser hi")
    assert ack_off.startswith("OK Queued #")
    assert f1.readline().rstrip("\r\n") == "ERR User 'OfflineUser' is not online"

    ack_ab = cmd(s3, f3, "MSG Maham Spam check")
    assert ack_ab.startswith("OK Queued #")
    assert f1.readline().rstrip("\r\n") == "PM Flooder01 Spam check"

    assert cmd(s1, f1, "ALL " + ("x" * 1025)).startswith("ERR Invalid message content")
    assert cmd(s1, f1, "ALL " + ("y" * 2100)) == "ERR Line too long"
    assert cmd(s1, f1, "USERS").startswith("USERS ")

    f3.close()
    s3.close()
    time.sleep(0.2)
    users_after_drop = cmd(s1, f1, "USERS")
    assert "Flooder01" not in users_after_drop

    s3_re, f3_re = connect_client(PORT, "Flooder01")
    assert "Flooder01" in cmd(s3_re, f3_re, "USERS")

    srv.stdin.write("policy\npolicy AI_FAIR\npolicy RR\nclients\nstats\n")
    srv.stdin.flush()
    time.sleep(0.2)

    cli = subprocess.Popen(
        ["./build/linkit_client", "--host", "127.0.0.1", "--port", str(PORT), "--username", "CLITest"],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    time.sleep(0.25)
    cli_out, cli_err = cli.communicate(input="/users\n/all Hi from CLI\n/msg Maham PM from CLI\n/quit\n", timeout=3)
    assert cli.returncode == 0, f"CLI exited {cli.returncode}: {cli_err}"
    assert "[ONLINE USERS]" in cli_out
    f1_lines = {f1.readline().rstrip("\r\n"), f1.readline().rstrip("\r\n")}
    assert f1_lines == {"CHAT CLITest Hi from CLI", "PM CLITest PM from CLI"}, f"Unexpected f1 lines: {f1_lines}"
    assert f2.readline().rstrip("\r\n") == "CHAT CLITest Hi from CLI"
    assert f3_re.readline().rstrip("\r\n") == "CHAT CLITest Hi from CLI"

    for sock, fh in [(s1, f1), (s2, f2), (s3_re, f3_re)]:
        assert cmd(sock, fh, "QUIT") == "OK Goodbye"
        fh.close()
        sock.close()

    print("[PASS] All live TCP network, Oracle/AI_FAIR/RR switching & CLI tests passed.")
finally:
    try:
        srv.stdin.write("quit\n")
        srv.stdin.flush()
    except Exception:
        srv.send_signal(signal.SIGINT)
    out, err = srv.communicate(timeout=5)
    assert srv.returncode == 0, f"Server exited with {srv.returncode}: {err}\n{out}"
    assert "[ADMIN] Active policy: ORACLE" in out
    assert "[ADMIN] Scheduling policy switched to AI_FAIR" in out
    assert "[ADMIN] Scheduling policy switched to RR" in out
    assert "=== LINKIT Server Stats ===" in out
    print("[PASS] Admin console & graceful shutdown verified.")

assert os.path.exists("logs/server.log"), "Logger child did not create logs/server.log"
with open("logs/server.log", "r", encoding="utf-8") as lf:
    log_text = lf.read()
for marker in ["[SERVER]", "[CLIENT]", "[DELIVER]", "[ADMIN]", "[AI_MODEL]", "[AI_COLD_START]", "[SHUTDOWN]"]:
    assert marker in log_text, f"Missing {marker} in logs/server.log"
print("[PASS] Logger child process (including AI_MODEL & AI_COLD_START) verified.")

assert os.path.exists(METRICS_CSV), "Metrics CSV was not exported"
with open(METRICS_CSV, "r", encoding="utf-8") as mf:
    csv_lines = mf.read().strip().splitlines()
assert len(csv_lines) >= 6, f"Expected >= 6 CSV rows, got {len(csv_lines)}"
assert "Maham,honest," in "\n".join(csv_lines)
assert "Flooder01,abusive," in "\n".join(csv_lines)

# D. Live AI_FAIR server run without labels (verifies AI_FAIR works independently of labels.txt)
PORT_AI = 18083
AI_CSV = "build/test_ai_metrics.csv"
srv_ai = subprocess.Popen(
    [
        "./build/linkit_server",
        "--port", str(PORT_AI),
        "--policy", "AI_FAIR",
        "--service-cost", "0",
        "--metrics-out", AI_CSV,
    ],
    stdin=subprocess.PIPE,
    stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
    text=True,
)
time.sleep(0.4)
try:
    sa, fa = connect_client(PORT_AI, "HonestUser01")
    sb, fb = connect_client(PORT_AI, "SpamUser01")
    assert cmd(sa, fa, "ALL Hey team, running AI-Fair live test!").startswith("OK Queued #")
    assert fb.readline().rstrip("\r\n") == "CHAT HonestUser01 Hey team, running AI-Fair live test!"
    for _ in range(15):
        assert cmd(sb, fb, "ALL BUY NOW LIMITED OFFER CLICK HERE!!!").startswith("OK Queued #")
    for _ in range(15):
        assert fa.readline().rstrip("\r\n").startswith("CHAT SpamUser01 ")
    srv_ai.stdin.write("clients\n")
    srv_ai.stdin.flush()
    time.sleep(0.2)
    assert cmd(sa, fa, "QUIT") == "OK Goodbye"
    assert cmd(sb, fb, "QUIT") == "OK Goodbye"
    fa.close(); sa.close()
    fb.close(); sb.close()
finally:
    srv_ai.stdin.write("quit\n")
    srv_ai.stdin.flush()
    out_ai, err_ai = srv_ai.communicate(timeout=5)
    assert srv_ai.returncode == 0, f"AI_FAIR server exited with {srv_ai.returncode}: {err_ai}\n{out_ai}"
assert "SpamUser01" in out_ai and "ai_prob=" in out_ai and "ai_weight=" in out_ai
with open("logs/server.log", "r", encoding="utf-8") as lf:
    ai_log = lf.read()
assert "[AI_UPDATE]" in ai_log and "user=SpamUser01" in ai_log
assert os.path.exists(AI_CSV)
print("[PASS] Live AI_FAIR server independently detected SpamUser01 without labels (ai_prob & AI_UPDATE verified).")
PYEOF

echo "=== All implemented tests passed! ==="
