"""Deterministic trace replay, false-throttling, calibration, and experiment runner for LINKIT."""

from __future__ import annotations

import argparse
import csv
import json
import math
import os
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
from collections import defaultdict
from typing import Dict, List, Optional, Tuple

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT_DIR not in sys.path:
    sys.path.insert(0, ROOT_DIR)

from simulator.traffic_generator import (
    HEAVY_WORKLOAD_SEED,
    NORMAL_WORKLOAD_SEED,
    generate_trace,
    write_labels_txt,
)

POLICIES = ["FCFS", "RR", "TOKEN_BUCKET", "ORACLE", "AI_FAIR"]


def load_workload_config(path: str) -> Dict:
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)


def build_trace_from_workload(workload_cfg: Dict, seed: int) -> Dict:
    return generate_trace(
        workload_type=workload_cfg["workload_id"],
        seed=seed,
        duration_sec=float(workload_cfg["duration_sec"]),
        client_counts=workload_cfg["client_counts"],
        rate_scale=float(workload_cfg.get("rate_scale", 1.0)),
        public_prob=float(workload_cfg.get("public_prob", 0.70)),
    )


def estimate_offered_delivery_work(trace: Dict) -> Dict[str, float]:
    """Estimate offered recipient deliveries per second for calibration."""
    n_clients = len(trace["clients"])
    duration = max(1e-6, float(trace["duration_sec"]))
    total_msgs = len(trace["events"])
    total_recipient_ops = 0
    for ev in trace["events"]:
        if ev["is_public"]:
            total_recipient_ops += max(0, n_clients - 1)
        else:
            total_recipient_ops += 1
    return {
        "clients": float(n_clients),
        "duration_sec": duration,
        "total_messages": float(total_msgs),
        "total_recipient_ops": float(total_recipient_ops),
        "offered_msgs_per_sec": total_msgs / duration,
        "offered_delivery_work_per_sec": total_recipient_ops / duration,
    }


def compute_false_throttling(
    fcfs_rows: Dict[int, Dict],
    tested_rows: Dict[int, Dict],
) -> Dict:
    """Compare tested policy against paired FCFS run using stable trace message IDs."""
    fcfs_honest_delivered = sum(
        1 for r in fcfs_rows.values() if r["label"] == "honest" and r["delivered"] == 1
    )
    tested_honest_delivered = sum(
        1 for r in tested_rows.values() if r["label"] == "honest" and r["delivered"] == 1
    )
    tested_honest_dropped = sum(
        1 for r in tested_rows.values() if r["label"] == "honest" and r["delivered"] == 0
    )

    matched_honest = 0
    falsely_throttled = 0

    for trace_msg_id, f_row in fcfs_rows.items():
        if f_row["label"] != "honest" or f_row["delivered"] != 1:
            continue
        t_row = tested_rows.get(trace_msg_id)
        if t_row is None or t_row["label"] != "honest" or t_row["delivered"] != 1:
            continue

        matched_honest += 1
        fcfs_wait = float(f_row["queue_wait_ms"])
        tested_wait = float(t_row["queue_wait_ms"])
        tolerance = max(5.0, 0.10 * fcfs_wait)
        if tested_wait > fcfs_wait + tolerance:
            falsely_throttled += 1

    if matched_honest == 0:
        rate = "unavailable"
    else:
        rate = falsely_throttled / matched_honest

    return {
        "honest_delivered_policy": tested_honest_delivered,
        "honest_delivered_fcfs": fcfs_honest_delivered,
        "honest_dropped_policy": tested_honest_dropped,
        "matched_honest_count": matched_honest,
        "falsely_throttled_count": falsely_throttled,
        "false_throttling_rate": rate,
    }


class _ReplayClient:
    def __init__(self, host: str, port: int, username: str) -> None:
        self.username = username
        self.sock = socket.create_connection((host, port), timeout=10.0)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.ack_lines: List[str] = []
        self.ack_cond = threading.Condition()
        self.closed = False
        self.last_error = ""
        self.rx_buffer = b""

        greeting = self._readline_sync()
        if not greeting.startswith("INFO "):
            raise RuntimeError(f"{username} unexpected greeting: {greeting}")

        self.sock.sendall(f"REGISTER {username}\n".encode("utf-8"))
        reg = self._readline_sync()
        if reg != f"OK Registered as {username}":
            raise RuntimeError(f"{username} registration failed: {reg}")

        # Clear connect/register timeout so idle periods in long replays never
        # raise TimeoutError inside _reader_loop.
        self.sock.settimeout(None)
        self.rx_thread = threading.Thread(target=self._reader_loop, daemon=True)
        self.rx_thread.start()

    def _readline_sync(self) -> str:
        while b"\n" not in self.rx_buffer:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise RuntimeError(f"{self.username} socket closed unexpectedly")
            self.rx_buffer += chunk
        line, self.rx_buffer = self.rx_buffer.split(b"\n", 1)
        return line.decode("utf-8", errors="replace").rstrip("\r")

    def _reader_loop(self) -> None:
        try:
            while not self.closed:
                while b"\n" in self.rx_buffer:
                    line, self.rx_buffer = self.rx_buffer.split(b"\n", 1)
                    text = line.decode("utf-8", errors="replace").rstrip("\r")
                    if text.startswith("OK Queued #") or text.startswith("ERR Message rejected"):
                        with self.ack_cond:
                            self.ack_lines.append(text)
                            self.ack_cond.notify_all()
                chunk = self.sock.recv(4096)
                if not chunk:
                    self.last_error = "EOF from server"
                    break
                self.rx_buffer += chunk
        except OSError as exc:
            self.last_error = repr(exc)
        finally:
            with self.ack_cond:
                self.closed = True
                self.ack_cond.notify_all()

    def send_and_record(self, cmd_line: str) -> str:
        with self.ack_cond:
            prev_len = len(self.ack_lines)
        self.sock.sendall((cmd_line + "\n").encode("utf-8"))
        with self.ack_cond:
            deadline = time.monotonic() + 30.0
            while len(self.ack_lines) <= prev_len and not self.closed:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError(f"{self.username} timed out waiting for ack")
                self.ack_cond.wait(timeout=remaining)
            if len(self.ack_lines) <= prev_len:
                raise RuntimeError(
                    f"{self.username} disconnected before ack ({self.last_error})"
                )
            return self.ack_lines[prev_len]

    def close(self) -> None:
        try:
            self.sock.sendall(b"QUIT\n")
        except OSError:
            pass
        self.closed = True
        try:
            self.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self.sock.close()
        self.rx_thread.join(timeout=2.0)


def _percentile(sorted_vals: List[float], p: float) -> float:
    if not sorted_vals:
        return 0.0
    idx = max(1, min(len(sorted_vals), int(math.ceil(p * len(sorted_vals))))) - 1
    return sorted_vals[idx]


def replay_trace_on_server(
    trace: Dict,
    policy: str,
    service_cost_us: int,
    port: int,
    labels_path: str,
    metrics_csv_path: str,
    worker_threads: int = 4,
    per_client_cap: int = 20,
    global_cap: int = 500,
) -> Tuple[Dict, Dict[int, Dict]]:
    """Start server, replay trace deterministically, collect server metrics, stop cleanly."""
    os.makedirs(os.path.dirname(os.path.abspath(metrics_csv_path)), exist_ok=True)
    if os.path.exists(metrics_csv_path):
        os.remove(metrics_csv_path)

    with tempfile.NamedTemporaryFile("w", suffix=".conf", delete=False) as tf:
        cfg_path = tf.name
        tf.write(
            f"SERVER_PORT={port}\n"
            f"MAX_CLIENTS=100\n"
            f"WORKER_THREADS={worker_threads}\n"
            f"PER_CLIENT_QUEUE_CAPACITY={per_client_cap}\n"
            f"GLOBAL_QUEUE_CAPACITY={global_cap}\n"
            f"MONITOR_INTERVAL_MS=500\n"
            f"MAX_MESSAGE_LENGTH=1024\n"
            f"SERVICE_COST_US={service_cost_us}\n"
            f"DEFAULT_POLICY={policy}\n"
            f"TOKEN_BUCKET_CAPACITY=10\n"
            f"TOKEN_REFILL_RATE=2\n"
        )

    srv_cmd = [
        "./build/linkit_server",
        "--config", cfg_path,
        "--port", str(port),
        "--policy", policy,
        "--labels", labels_path,
        "--service-cost", str(service_cost_us),
        "--metrics-out", metrics_csv_path,
    ]
    srv = subprocess.Popen(
        srv_cmd,
        cwd=ROOT_DIR,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )

    clients: Dict[str, _ReplayClient] = {}
    stdout_lines: List[str] = []
    stdout_lock = threading.Lock()
    drained_event = threading.Event()
    sending_done = threading.Event()

    def _stdout_reader() -> None:
        assert srv.stdout is not None
        for line in srv.stdout:
            with stdout_lock:
                stdout_lines.append(line)
            if sending_done.is_set() and "Queue depth / peak : 0 /" in line:
                drained_event.set()

    out_thread = threading.Thread(target=_stdout_reader, daemon=True)
    out_thread.start()

    try:
        # Wait until TCP port accepts connections
        deadline = time.monotonic() + 5.0
        while True:
            try:
                probe = socket.create_connection(("127.0.0.1", port), timeout=0.5)
                probe.close()
                break
            except OSError:
                if srv.poll() is not None:
                    _, err = srv.communicate()
                    out_thread.join(timeout=1.0)
                    raise RuntimeError(
                        f"Server exited prematurely ({srv.returncode}): {''.join(stdout_lines)}\n{err}"
                    )
                if time.monotonic() > deadline:
                    raise TimeoutError("Timed out waiting for server to listen")
                time.sleep(0.05)

        for c in trace["clients"]:
            clients[c["username"]] = _ReplayClient("127.0.0.1", port, c["username"])

        # Per-client FIFO sending preserves exact 1-to-1 ack mapping to trace message_id
        events_by_user: Dict[str, List[Dict]] = defaultdict(list)
        for ev in trace["events"]:
            events_by_user[ev["username"]].append(ev)

        srv_to_trace: Dict[int, Dict] = {}
        map_lock = threading.Lock()
        rejected_rows: Dict[int, Dict] = {}
        t0 = time.monotonic()
        send_errors: List[str] = []

        def user_sender(uname: str, evs: List[Dict]) -> None:
            cli = clients[uname]
            try:
                for ev in evs:
                    target_t = t0 + float(ev["arrival_time"])
                    now = time.monotonic()
                    if target_t > now:
                        time.sleep(target_t - now)
                    if ev["is_public"]:
                        cmd_line = f"ALL {ev['content']}"
                    else:
                        cmd_line = f"MSG {ev['recipient']} {ev['content']}"
                    ack = cli.send_and_record(cmd_line)
                    if ack.startswith("OK Queued #"):
                        srv_id = int(ack.split("#", 1)[1])
                        with map_lock:
                            srv_to_trace[srv_id] = ev
                    else:
                        with map_lock:
                            rejected_rows[int(ev["message_id"])] = {
                                "trace_message_id": int(ev["message_id"]),
                                "sender": uname,
                                "label": ev["label"],
                                "delivered": 0,
                                "dropped": 1,
                                "queue_wait_ms": 0.0,
                                "latency_ms": 0.0,
                            }
            except Exception as exc:
                with map_lock:
                    send_errors.append(f"{uname}: {exc}")

        threads = [
            threading.Thread(target=user_sender, args=(u, evs))
            for u, evs in events_by_user.items()
        ]
        for th in threads:
            th.start()
        for th in threads:
            th.join()

        if send_errors:
            raise RuntimeError(f"Replay client errors: {send_errors[:3]}")

        sending_done.set()

        # Poll stats until queue drains to 0 (or timeout for extreme Token Bucket / 5000us cases)
        drain_deadline = time.monotonic() + max(15.0, len(trace["events"]) * 0.08)
        while not drained_event.is_set() and time.monotonic() < drain_deadline:
            if srv.poll() is not None:
                break
            try:
                assert srv.stdin is not None
                srv.stdin.write("stats\n")
                srv.stdin.flush()
            except OSError:
                break
            drained_event.wait(timeout=0.2)

        # Request clean shutdown
        try:
            assert srv.stdin is not None
            srv.stdin.write("quit\n")
            srv.stdin.flush()
        except OSError:
            srv.send_signal(signal.SIGINT)

        for cli in clients.values():
            cli.close()
        clients.clear()

        if srv.stdin is not None:
            try:
                srv.stdin.close()
            except OSError:
                pass
        stderr_text = srv.stderr.read() if srv.stderr is not None else ""
        srv.wait(timeout=10)
        out_thread.join(timeout=2.0)
        stdout_text = "".join(stdout_lines)
        if srv.returncode != 0:
            raise RuntimeError(f"Server failed on exit ({srv.returncode}): {stderr_text}\n{stdout_text}")

    finally:
        for cli in clients.values():
            try:
                cli.close()
            except Exception:
                pass
        if srv.poll() is None:
            srv.kill()
            srv.wait()
        if os.path.exists(cfg_path):
            os.remove(cfg_path)

    # Parse server CSV and join with trace_message_id
    per_msg: Dict[int, Dict] = dict(rejected_rows)
    with open(metrics_csv_path, "r", encoding="utf-8") as mf:
        reader = csv.DictReader(mf)
        for row in reader:
            srv_id = int(row["message_id"])
            ev = srv_to_trace.get(srv_id)
            if ev is None:
                continue
            t_id = int(ev["message_id"])
            delivered_flag = int(row["delivered"])
            per_msg[t_id] = {
                "trace_message_id": t_id,
                "sender": ev["username"],
                "label": ev["label"],
                "delivered": delivered_flag,
                "dropped": 0 if delivered_flag == 1 else 1,
                "queue_wait_ms": float(row["queue_wait_ms"]),
                "latency_ms": float(row["latency_ms"]),
            }

    # Parse server shutdown stats line from logs/server.log or stdout stats
    peak_queue = 0
    dropped_client = 0
    dropped_global = 0
    discarded_shutdown = 0
    admitted = len(srv_to_trace)
    for line in stdout_text.splitlines():
        if "Queue depth / peak :" in line:
            parts = line.split(":", 1)[1].strip().split("/")
            if len(parts) >= 2:
                peak_queue = max(peak_queue, int(parts[1].strip().split()[0]))
        elif "Admitted / Dropped :" in line:
            # Admitted / Dropped : X / Y (client=A, global=B)
            if "client=" in line and "global=" in line:
                c_part = line.split("client=", 1)[1].split(",", 1)[0]
                g_part = line.split("global=", 1)[1].split(")", 1)[0]
                dropped_client = int(c_part)
                dropped_global = int(g_part)

    # Compute exact summary from matched per_msg records + server shutdown log
    log_path = os.path.join(ROOT_DIR, "logs", "server.log")
    if os.path.exists(log_path):
        with open(log_path, "r", encoding="utf-8") as lf:
            for ln in reversed(lf.read().splitlines()):
                if "[SHUTDOWN]" in ln:
                    for tok in ln.split():
                        if tok.startswith("peak_queue="):
                            peak_queue = int(tok.split("=", 1)[1])
                        elif tok.startswith("dropped_client="):
                            dropped_client = int(tok.split("=", 1)[1])
                        elif tok.startswith("dropped_global="):
                            dropped_global = int(tok.split("=", 1)[1])
                        elif tok.startswith("discarded_shutdown="):
                            discarded_shutdown = int(tok.split("=", 1)[1])
                    break

    delivered_rows = [r for r in per_msg.values() if r["delivered"] == 1]
    latencies = sorted(r["latency_ms"] for r in delivered_rows)
    waits = [r["queue_wait_ms"] for r in delivered_rows]

    honest_del = sum(1 for r in delivered_rows if r["label"] == "honest")
    abusive_del = sum(1 for r in delivered_rows if r["label"] == "abusive")
    honest_drop = sum(1 for r in per_msg.values() if r["label"] == "honest" and r["delivered"] == 0)
    abusive_drop = sum(1 for r in per_msg.values() if r["label"] == "abusive" and r["delivered"] == 0)

    total_del = len(delivered_rows)
    measurement_dur = float(trace["duration_sec"])
    if delivered_rows:
        measurement_dur = max(
            float(trace["duration_sec"]),
            float(trace["duration_sec"]) + (max(latencies) / 1000.0),
        )

    summary = {
        "admitted": admitted,
        "delivered": total_del,
        "failed": sum(1 for r in per_msg.values() if r["trace_message_id"] not in rejected_rows and r["delivered"] == 0),
        "dropped_total": len(rejected_rows),
        "dropped_client": dropped_client,
        "dropped_global": dropped_global,
        "discarded_shutdown": discarded_shutdown,
        "peak_queue": peak_queue,
        "measurement_duration_s": round(measurement_dur, 4),
        "throughput_msgs_per_s": round(total_del / max(1e-6, measurement_dur), 4),
        "mean_latency_ms": round(sum(latencies) / len(latencies), 4) if latencies else 0.0,
        "median_latency_ms": round(_percentile(latencies, 0.50), 4),
        "p95_latency_ms": round(_percentile(latencies, 0.95), 4),
        "mean_queue_wait_ms": round(sum(waits) / len(waits), 4) if waits else 0.0,
        "honest_delivered": honest_del,
        "abusive_delivered": abusive_del,
        "honest_dropped": honest_drop,
        "abusive_dropped": abusive_drop,
        "abusive_service_share": round(abusive_del / total_del, 6) if total_del > 0 else "unavailable",
    }
    return summary, per_msg


def run_calibration(out_report: str = "results/calibration_report.txt") -> None:
    normal_cfg = load_workload_config("simulator/normal_workload.json")
    heavy_cfg = load_workload_config("simulator/heavy_workload.json")
    normal_trace = build_trace_from_workload(normal_cfg, NORMAL_WORKLOAD_SEED)
    heavy_trace = build_trace_from_workload(heavy_cfg, HEAVY_WORKLOAD_SEED)

    norm_est = estimate_offered_delivery_work(normal_trace)
    heavy_est = estimate_offered_delivery_work(heavy_trace)

    os.makedirs("build/cal", exist_ok=True)
    labels_norm = "build/cal/labels_norm.txt"
    labels_heavy = "build/cal/labels_heavy.txt"
    write_labels_txt(normal_trace["clients"], labels_norm)
    write_labels_txt(heavy_trace["clients"], labels_heavy)

    norm_sum, _ = replay_trace_on_server(
        normal_trace, "FCFS", 2000, 18101, labels_norm, "build/cal/norm_2000.csv"
    )
    heavy_0, _ = replay_trace_on_server(
        heavy_trace, "FCFS", 0, 18102, labels_heavy, "build/cal/heavy_0.csv"
    )
    heavy_2000, _ = replay_trace_on_server(
        heavy_trace, "FCFS", 2000, 18103, labels_heavy, "build/cal/heavy_2000.csv"
    )

    lines = [
        "=== LINKIT Workload Calibration Report ===",
        "Configuration: WORKER_THREADS=4, PER_CLIENT_QUEUE_CAPACITY=20, GLOBAL_QUEUE_CAPACITY=500",
        "Theoretical idealized capacity at SERVICE_COST_US=2000: 4 * (1 / 0.002) = 2000.0 recipient deliveries/sec",
        "",
        "--- Normal Workload (seed=12001) ---",
        f"  Clients                         : {int(norm_est['clients'])}",
        f"  Total logical messages          : {int(norm_est['total_messages'])}",
        f"  Offered delivery work / sec     : {norm_est['offered_delivery_work_per_sec']:.2f} recipient-ops/sec",
        f"  Measured (FCFS, cost=2000us)    : throughput={norm_sum['throughput_msgs_per_s']} msgs/s, "
        f"peak_queue={norm_sum['peak_queue']}, dropped={norm_sum['dropped_total']}, "
        f"mean_wait={norm_sum['mean_queue_wait_ms']}ms, p95_lat={norm_sum['p95_latency_ms']}ms",
        "",
        "--- Heavy Workload (seed=15001, identical trace across cost=0 vs cost=2000) ---",
        f"  Clients                         : {int(heavy_est['clients'])}",
        f"  Total logical messages          : {int(heavy_est['total_messages'])}",
        f"  Offered delivery work / sec     : {heavy_est['offered_delivery_work_per_sec']:.2f} recipient-ops/sec",
        f"  Zero-cost control (cost=0us)    : throughput={heavy_0['throughput_msgs_per_s']} msgs/s, "
        f"peak_queue={heavy_0['peak_queue']}, dropped={heavy_0['dropped_total']}, "
        f"mean_wait={heavy_0['mean_queue_wait_ms']}ms, p95_lat={heavy_0['p95_latency_ms']}ms",
        f"  Default-cost (cost=2000us)      : throughput={heavy_2000['throughput_msgs_per_s']} msgs/s, "
        f"peak_queue={heavy_2000['peak_queue']}, dropped={heavy_2000['dropped_total']}, "
        f"mean_wait={heavy_2000['mean_queue_wait_ms']}ms, p95_lat={heavy_2000['p95_latency_ms']}ms",
        "",
        "Note: SERVICE_COST_US is a modeled application-level delivery delay, not real Internet latency.",
    ]
    text = "\n".join(lines) + "\n"
    os.makedirs(os.path.dirname(os.path.abspath(out_report)), exist_ok=True)
    with open(out_report, "w", encoding="utf-8") as f:
        f.write(text)
    print(text)


CSV_FIELDS = [
    "experiment_id",
    "workload_type",
    "trace_id",
    "random_seed",
    "scheduling_policy",
    "service_cost_us",
    "worker_count",
    "per_client_queue_capacity",
    "global_queue_capacity",
    "repeat_number",
    "measurement_duration_s",
    "admitted",
    "delivered",
    "failed",
    "dropped_total",
    "dropped_client",
    "dropped_global",
    "discarded_shutdown",
    "throughput_msgs_per_s",
    "mean_latency_ms",
    "median_latency_ms",
    "p95_latency_ms",
    "mean_queue_wait_ms",
    "honest_delivered",
    "abusive_delivered",
    "honest_dropped",
    "abusive_dropped",
    "abusive_service_share",
    "matched_honest_count",
    "falsely_throttled_count",
    "false_throttling_rate",
    "honest_delivered_fcfs",
    "peak_queue",
]


def run_paired_experiments(
    mode: str,
    repeats: int,
    out_csv: str,
    base_port: int = 18200,
) -> None:
    os.makedirs("build/exp", exist_ok=True)
    os.makedirs(os.path.dirname(os.path.abspath(out_csv)), exist_ok=True)

    rows: List[Dict] = []
    port_cursor = base_port

    if mode == "main":
        configs = [
            (load_workload_config("simulator/normal_workload.json"), NORMAL_WORKLOAD_SEED, 2000),
            (load_workload_config("simulator/heavy_workload.json"), HEAVY_WORKLOAD_SEED, 2000),
        ]
        jobs = [
            (wcfg, seed_base + rep, rep + 1, cost)
            for wcfg, seed_base, cost in configs
            for rep in range(repeats)
        ]
    elif mode == "cost-sweep":
        heavy_cfg = load_workload_config("simulator/heavy_workload.json")
        costs = [0, 1000, 2000, 5000]
        jobs = [
            (heavy_cfg, HEAVY_WORKLOAD_SEED + rep, rep + 1, cost)
            for cost in costs
            for rep in range(repeats)
        ]
    else:
        raise ValueError(f"Unsupported experiment mode: {mode}")

    total_runs = len(jobs) * len(POLICIES)
    run_idx = 0

    with open(out_csv, "w", newline="", encoding="utf-8") as csv_file:
        writer = csv.DictWriter(csv_file, fieldnames=CSV_FIELDS, extrasaction="ignore")
        writer.writeheader()
        csv_file.flush()

        for wcfg, seed, rep_num, cost_us in jobs:
            trace = build_trace_from_workload(wcfg, seed)
            labels_path = f"build/exp/labels_{wcfg['workload_id']}_s{seed}.txt"
            write_labels_txt(trace["clients"], labels_path)

            paired_fcfs_rows: Optional[Dict[int, Dict]] = None

            for policy in POLICIES:
                run_idx += 1
                port_cursor += 1
                if port_cursor > 19900:
                    port_cursor = base_port + 1
                exp_id = f"{mode}_{wcfg['workload_id']}_c{cost_us}_r{rep_num}_{policy}"
                raw_csv = f"build/exp/{exp_id}.csv"
                print(
                    f"[{run_idx}/{total_runs}] Running {exp_id} "
                    f"(trace={trace['trace_id']}, seed={seed})...",
                    flush=True,
                )

                summary, per_msg = replay_trace_on_server(
                    trace=trace,
                    policy=policy,
                    service_cost_us=cost_us,
                    port=port_cursor,
                    labels_path=labels_path,
                    metrics_csv_path=raw_csv,
                )

                if policy == "FCFS":
                    paired_fcfs_rows = per_msg
                    ft = {
                        "honest_delivered_fcfs": summary["honest_delivered"],
                        "matched_honest_count": summary["honest_delivered"],
                        "falsely_throttled_count": 0,
                        "false_throttling_rate": 0.0 if summary["honest_delivered"] > 0 else "unavailable",
                    }
                else:
                    assert paired_fcfs_rows is not None
                    ft = compute_false_throttling(paired_fcfs_rows, per_msg)

                row = {
                    "experiment_id": exp_id,
                    "workload_type": wcfg["workload_id"],
                    "trace_id": trace["trace_id"],
                    "random_seed": seed,
                    "scheduling_policy": policy,
                    "service_cost_us": cost_us,
                    "worker_count": 4,
                    "per_client_queue_capacity": 20,
                    "global_queue_capacity": 500,
                    "repeat_number": rep_num,
                    **summary,
                    "matched_honest_count": ft["matched_honest_count"],
                    "falsely_throttled_count": ft["falsely_throttled_count"],
                    "false_throttling_rate": (
                        round(ft["false_throttling_rate"], 6)
                        if isinstance(ft["false_throttling_rate"], float)
                        else ft["false_throttling_rate"]
                    ),
                    "honest_delivered_fcfs": ft["honest_delivered_fcfs"],
                }
                rows.append(row)
                writer.writerow(row)
                csv_file.flush()

    print(f"Saved {len(rows)} experiment rows -> {out_csv}")


def generate_graphs(
    main_csv: str = "results/metrics.csv",
    sweep_csv: str = "results/cost_sweep_metrics.csv",
    graphs_dir: str = "results/graphs",
) -> None:
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    import numpy as np

    os.makedirs(graphs_dir, exist_ok=True)
    colors = ["#4A6FA5", "#6B8E23", "#E09F3E", "#2A9D8F", "#D85A18"]

    if os.path.exists(main_csv):
        with open(main_csv, "r", encoding="utf-8") as f:
            rows = list(csv.DictReader(f))

        def agg(workload: str, metric: str) -> Tuple[List[float], List[float]]:
            means, stds = [], []
            for pol in POLICIES:
                vals = []
                for r in rows:
                    if r["workload_type"] == workload and r["scheduling_policy"] == pol:
                        v = r[metric]
                        if v != "unavailable" and v != "":
                            vals.append(float(v))
                means.append(float(np.mean(vals)) if vals else 0.0)
                stds.append(float(np.std(vals)) if vals else 0.0)
            return means, stds

        x = np.arange(len(POLICIES))
        width = 0.35

        # 1. Abusive Service Share (Normal vs Heavy)
        fig, ax = plt.subplots(figsize=(9, 5))
        m_norm, s_norm = agg("normal", "abusive_service_share")
        m_heavy, s_heavy = agg("heavy", "abusive_service_share")
        ax.bar(x - width / 2, [v * 100 for v in m_norm], width, yerr=[v * 100 for v in s_norm],
               label="Normal Workload", color="#F28C28", capsize=4)
        ax.bar(x + width / 2, [v * 100 for v in m_heavy], width, yerr=[v * 100 for v in s_heavy],
               label="Heavy Workload", color="#A83D0B", capsize=4)
        ax.set_ylabel("Abusive Service Share (%)")
        ax.set_title("Abusive Service Share by Policy (Normal vs Heavy, 5 Repeats)")
        ax.set_xticks(x)
        ax.set_xticklabels(POLICIES)
        ax.legend()
        ax.grid(axis="y", linestyle="--", alpha=0.4)
        fig.tight_layout()
        fig.savefig(os.path.join(graphs_dir, "abusive_service_share.png"), dpi=150)
        plt.close(fig)

        # 2. Latency (Median & p95 under Heavy Workload)
        fig, ax = plt.subplots(figsize=(9, 5))
        m_med, s_med = agg("heavy", "median_latency_ms")
        m_p95, s_p95 = agg("heavy", "p95_latency_ms")
        ax.bar(x - width / 2, m_med, width, yerr=s_med, label="Median Latency (ms)", color="#2A9D8F", capsize=4)
        ax.bar(x + width / 2, m_p95, width, yerr=s_p95, label="p95 Latency (ms)", color="#D85A18", capsize=4)
        ax.set_ylabel("Server-Side Latency (ms)")
        ax.set_title("Heavy Workload Server-Side Latency by Policy (cost=2000us)")
        ax.set_xticks(x)
        ax.set_xticklabels(POLICIES)
        ax.legend()
        ax.grid(axis="y", linestyle="--", alpha=0.4)
        fig.tight_layout()
        fig.savefig(os.path.join(graphs_dir, "heavy_latency.png"), dpi=150)
        plt.close(fig)

        # 3. Honest Delivered & Dropped Messages (Heavy)
        fig, ax = plt.subplots(figsize=(9, 5))
        m_hdel, _ = agg("heavy", "honest_delivered")
        m_hdrop, _ = agg("heavy", "honest_dropped")
        ax.bar(x - width / 2, m_hdel, width, label="Honest Delivered", color="#2A9D8F")
        ax.bar(x + width / 2, m_hdrop, width, label="Honest Dropped", color="#E63946")
        ax.set_ylabel("Message Count")
        ax.set_title("Honest Client Messages Delivered vs Dropped (Heavy Workload)")
        ax.set_xticks(x)
        ax.set_xticklabels(POLICIES)
        ax.legend()
        ax.grid(axis="y", linestyle="--", alpha=0.4)
        fig.tight_layout()
        fig.savefig(os.path.join(graphs_dir, "honest_service.png"), dpi=150)
        plt.close(fig)

        # 4. Throughput & False Throttling Rate (Heavy)
        fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.5))
        m_thr, s_thr = agg("heavy", "throughput_msgs_per_s")
        m_ft, s_ft = agg("heavy", "false_throttling_rate")
        ax1.bar(x, m_thr, yerr=s_thr, color=colors, capsize=4)
        ax1.set_title("Heavy Workload Throughput")
        ax1.set_ylabel("Messages / second")
        ax1.set_xticks(x)
        ax1.set_xticklabels(POLICIES, rotation=15)
        ax1.grid(axis="y", linestyle="--", alpha=0.4)

        ax2.bar(x, [v * 100 for v in m_ft], yerr=[v * 100 for v in s_ft], color=colors, capsize=4)
        ax2.set_title("False-Throttling Rate vs FCFS (Heavy)")
        ax2.set_ylabel("False-Throttling Rate (%)")
        ax2.set_xticks(x)
        ax2.set_xticklabels(POLICIES, rotation=15)
        ax2.grid(axis="y", linestyle="--", alpha=0.4)
        fig.tight_layout()
        fig.savefig(os.path.join(graphs_dir, "throughput_and_false_throttling.png"), dpi=150)
        plt.close(fig)

    if os.path.exists(sweep_csv):
        with open(sweep_csv, "r", encoding="utf-8") as f:
            srows = list(csv.DictReader(f))
        costs = sorted({int(r["service_cost_us"]) for r in srows})
        fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.5))
        for pol, col in zip(POLICIES, colors):
            thr_means = []
            share_means = []
            for c in costs:
                sub = [r for r in srows if r["scheduling_policy"] == pol and int(r["service_cost_us"]) == c]
                thr_means.append(float(np.mean([float(r["throughput_msgs_per_s"]) for r in sub])) if sub else 0.0)
                shares = [float(r["abusive_service_share"]) * 100 for r in sub if r["abusive_service_share"] != "unavailable"]
                share_means.append(float(np.mean(shares)) if shares else 0.0)
            ax1.plot(costs, thr_means, marker="o", label=pol, color=col)
            ax2.plot(costs, share_means, marker="o", label=pol, color=col)

        ax1.set_title("Service-Cost Sweep: Throughput (Heavy)")
        ax1.set_xlabel("SERVICE_COST_US (microseconds)")
        ax1.set_ylabel("Throughput (msgs/s)")
        ax1.legend()
        ax1.grid(True, linestyle="--", alpha=0.4)

        ax2.set_title("Service-Cost Sweep: Abusive Share (Heavy)")
        ax2.set_xlabel("SERVICE_COST_US (microseconds)")
        ax2.set_ylabel("Abusive Service Share (%)")
        ax2.legend()
        ax2.grid(True, linestyle="--", alpha=0.4)
        fig.tight_layout()
        fig.savefig(os.path.join(graphs_dir, "service_cost_sweep.png"), dpi=150)
        plt.close(fig)

    print(f"Generated graphs in {graphs_dir}")


def main() -> None:
    parser = argparse.ArgumentParser(description="LINKIT trace replay & experiment runner")
    sub = parser.add_subparsers(dest="cmd", required=True)

    sub.add_parser("calibrate", help="Run workload calibration and write calibration_report.txt")

    p_exp = sub.add_parser("experiment", help="Run main or cost-sweep experiments")
    p_exp.add_argument("--mode", choices=["main", "cost-sweep"], required=True)
    p_exp.add_argument("--repeats", type=int, default=5)
    p_exp.add_argument("--out", required=True)

    p_plot = sub.add_parser("plot", help="Generate Matplotlib graphs from CSV results")
    p_plot.add_argument("--main-csv", default="results/metrics.csv")
    p_plot.add_argument("--sweep-csv", default="results/cost_sweep_metrics.csv")
    p_plot.add_argument("--graphs-dir", default="results/graphs")

    args = parser.parse_args()
    if args.cmd == "calibrate":
        run_calibration()
    elif args.cmd == "experiment":
        run_paired_experiments(mode=args.mode, repeats=args.repeats, out_csv=args.out)
    elif args.cmd == "plot":
        generate_graphs(main_csv=args.main_csv, sweep_csv=args.sweep_csv, graphs_dir=args.graphs_dir)


if __name__ == "__main__":
    main()
