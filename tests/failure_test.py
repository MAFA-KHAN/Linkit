"""Robustness & failure tests for LINKIT (Section 15.3 & 23.5)."""

from __future__ import annotations

import os
import signal
import socket
import subprocess
import sys
import tempfile
import time

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def start_server(args, port):
    srv = subprocess.Popen(
        ["./build/linkit_server", "--port", str(port)] + args,
        cwd=ROOT_DIR,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    deadline = time.monotonic() + 4.0
    while time.monotonic() < deadline:
        try:
            s = socket.create_connection(("127.0.0.1", port), timeout=0.5)
            s.close()
            time.sleep(0.05)
            return srv
        except OSError:
            if srv.poll() is not None:
                out, err = srv.communicate()
                raise RuntimeError(f"Server failed to start: {out}\n{err}")
            time.sleep(0.05)
    raise TimeoutError("Server listen timeout")


def test_startup_failures():
    # 1. Invalid configuration file
    with tempfile.NamedTemporaryFile("w", suffix=".conf", delete=False) as tf:
        bad_cfg = tf.name
        tf.write("SERVER_PORT=999999\n")
    r_cfg = subprocess.run(
        ["./build/linkit_server", "--config", bad_cfg],
        cwd=ROOT_DIR, capture_output=True, text=True, timeout=5,
    )
    os.remove(bad_cfg)
    assert r_cfg.returncode != 0, "Invalid config port must fail startup"

    # 2. Missing model file
    r_mod = subprocess.run(
        ["./build/linkit_server", "--model", "ai/missing_model_file.json"],
        cwd=ROOT_DIR, capture_output=True, text=True, timeout=5,
    )
    assert r_mod.returncode != 0, "Explicit missing model must fail startup"

    # 3. Missing label file with ORACLE
    r_lbl_miss = subprocess.run(
        ["./build/linkit_server", "--policy", "ORACLE"],
        cwd=ROOT_DIR, capture_output=True, text=True, timeout=5,
    )
    assert r_lbl_miss.returncode != 0, "ORACLE without labels must fail startup"

    # 4. Invalid label file
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as lf:
        bad_lbl = lf.name
        lf.write("BadUser,not_a_valid_label\n")
    r_lbl_bad = subprocess.run(
        ["./build/linkit_server", "--labels", bad_lbl],
        cwd=ROOT_DIR, capture_output=True, text=True, timeout=5,
    )
    os.remove(bad_lbl)
    assert r_lbl_bad.returncode != 0, "Invalid label file must fail startup"
    print("[PASS] Startup failure checks (invalid config, missing model, missing/invalid labels).")


def test_max_clients_and_disconnects():
    with tempfile.NamedTemporaryFile("w", suffix=".conf", delete=False) as tf:
        cfg_path = tf.name
        tf.write(
            "SERVER_PORT=18401\nMAX_CLIENTS=2\nWORKER_THREADS=2\n"
            "PER_CLIENT_QUEUE_CAPACITY=10\nGLOBAL_QUEUE_CAPACITY=20\n"
            "MONITOR_INTERVAL_MS=500\nMAX_MESSAGE_LENGTH=1024\n"
            "SERVICE_COST_US=5000\nDEFAULT_POLICY=FCFS\n"
            "TOKEN_BUCKET_CAPACITY=10\nTOKEN_REFILL_RATE=2\n"
        )
    srv = start_server(["--config", cfg_path], 18401)
    try:
        # Connect 2 clients (max_clients=2)
        s1 = socket.create_connection(("127.0.0.1", 18401), timeout=2)
        f1 = s1.makefile("r", encoding="utf-8")
        f1.readline()
        s1.sendall(b"REGISTER UserA\n")
        assert f1.readline().startswith("OK ")

        s2 = socket.create_connection(("127.0.0.1", 18401), timeout=2)
        f2 = s2.makefile("r", encoding="utf-8")
        f2.readline()
        s2.sendall(b"REGISTER UserB\n")
        assert f2.readline().startswith("OK ")

        # 3rd connection exceeds MAX_CLIENTS=2
        s3 = socket.create_connection(("127.0.0.1", 18401), timeout=2)
        f3 = s3.makefile("r", encoding="utf-8")
        assert "maximum client capacity" in f3.readline()
        f3.close()
        s3.close()

        # Client 1 sends partial line (disconnect mid-transmission) + malformed command
        s1.sendall(b"GARBAGE_CMD\n")
        assert f1.readline().startswith("ERR ")
        s1.sendall(b"ALL partial_unterminated")
        f1.close()
        s1.close()

        # Client 2 queues pending messages and immediately disconnects
        for i in range(5):
            s2.sendall(f"ALL pending_{i}\n".encode())
        f2.close()
        s2.close()
        time.sleep(0.2)
    finally:
        srv.send_signal(signal.SIGINT)
        out, err = srv.communicate(timeout=5)
        os.remove(cfg_path)
        assert srv.returncode == 0, f"Server failed cleanup: {err}\n{out}"
    print("[PASS] Max client limit, malformed input, disconnect mid-transmission, and pending disconnect.")


def test_logger_kill_and_sigint_under_load():
    srv = start_server(["--service-cost", "10000"], 18402)
    try:
        # Find logger child process of srv.pid and terminate it with SIGKILL
        ps_out = subprocess.check_output(["ps", "-eo", "pid,ppid,comm"], text=True)
        child_pids = []
        for line in ps_out.splitlines()[1:]:
            parts = line.split()
            if len(parts) >= 3 and int(parts[1]) == srv.pid:
                child_pids.append(int(parts[0]))
        assert len(child_pids) == 1, f"Expected 1 logger child for {srv.pid}, got {child_pids}"
        os.kill(child_pids[0], signal.SIGKILL)
        time.sleep(0.1)

        # Server must survive logger termination and continue accepting & queueing messages
        s1 = socket.create_connection(("127.0.0.1", 18402), timeout=2)
        f1 = s1.makefile("r", encoding="utf-8")
        f1.readline()
        s1.sendall(b"REGISTER LoadUser\n")
        assert f1.readline().startswith("OK ")
        for i in range(15):
            s1.sendall(f"ALL load_msg_{i}\n".encode())
            assert f1.readline().startswith("OK Queued")

        # Send SIGINT while messages are queued under 10ms service cost
        srv.send_signal(signal.SIGINT)
        out, err = srv.communicate(timeout=5)
        f1.close()
        s1.close()
        assert srv.returncode == 0, f"Server crashed on logger kill or SIGINT under load: {err}\n{out}"
    finally:
        if srv.poll() is None:
            srv.kill()
            srv.communicate()
    print("[PASS] Logger child termination (SIGPIPE safety) & SIGINT under queued load.")


def main() -> None:
    test_startup_failures()
    test_max_clients_and_disconnects()
    test_logger_kill_and_sigint_under_load()
    print("All failure & robustness tests passed.")


if __name__ == "__main__":
    main()
