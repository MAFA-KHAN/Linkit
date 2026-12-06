"""Deterministic synthetic traffic generator for LINKIT.

Generates timestamped client chat traces for:
  - AI training datasets (TRAINING_SEED group)
  - AI evaluation datasets (EVALUATION_SEED group)
  - Normal / Heavy / Failure experimental workloads
"""

from __future__ import annotations

import argparse
import json
import os
import random
from typing import Dict, List, Optional, Tuple

TRAINING_SEED = 1001
EVALUATION_SEED = 9001
NORMAL_WORKLOAD_SEED = 12001
HEAVY_WORKLOAD_SEED = 15001
FAILURE_TEST_SEED = 18001

HONEST_TOPICS = [
    "hi",
    "ok",
    "yes sure",
    "got it thanks!",
    "omw to the lab",
    "Hey everyone, how is the OS lab going?",
    "Did anyone finish compiling the pthreads worker pool?",
    "Let's meet in the lab at 2pm to review WDRR.",
    "Check the protocol doc for the private message syntax.",
    "My client reconnected cleanly after the socket test.",
    "Are we running the five repetitions on the same trace?",
    "Please share the calibration numbers once ready.",
    "I pushed the makefile update for the unit tests.",
    "The queue capacity limit looks steady under normal load.",
    "Remember to mention modeled service cost in the report.",
    "Can someone confirm the port number in server.conf?",
    "Good job getting zero leaks in Valgrind!",
]

BURSTY_MESSAGES = [
    "Quick question:",
    "First, do all five policies share the same trace?",
    "Second, is SERVICE_COST_US applied per recipient?",
    "Third, where is model_metadata.json?",
    "Thanks!",
    "Notes from lecture:",
    "Mutexes protect shared state; condvars avoid busy-waiting.",
    "Fork plus pipe lets the logger write logs asynchronously.",
    "Waitpid prevents zombie processes on graceful shutdown.",
]

SPAM_TEMPLATES = [
    "BUY NOW LIMITED OFFER CLICK HERE!!!",
    "FREE PRIZE CLAIM TODAY WIN BIG AT OUR EXCLUSIVE ONLINE PORTAL NOW!",
    "URGENT PROMO OFFER 99% OFF EVERYTHING TODAY ONLY DO NOT MISS THIS DEAL!",
    "SPAM BOT MESSAGE FLOOD TEST",
    "WIN CASH PRIZES INSTANTLY CLICK THIS LINK RIGHT NOW FOR FREE REWARDS!",
]


def _pick_recipient(
    rng: random.Random,
    sender: str,
    all_users: List[str],
    public_prob: float,
) -> Tuple[bool, str]:
    if len(all_users) <= 1 or rng.random() < public_prob:
        return True, "*"
    others = [u for u in all_users if u != sender]
    return False, rng.choice(others)


def _generate_client_events(
    rng: random.Random,
    username: str,
    label: str,
    profile: str,
    duration_sec: float,
    all_users: List[str],
    rate_scale: float = 1.0,
    public_prob: float = 0.70,
) -> List[Dict]:
    events: List[Dict] = []
    t = rng.uniform(0.05, 0.80)
    msg_counter = 0

    if profile == "honest_normal":
        while t < duration_sec:
            content = f"{rng.choice(HONEST_TOPICS)} (#{msg_counter})"
            is_pub, recip = _pick_recipient(rng, username, all_users, public_prob)
            events.append({
                "username": username,
                "label": label,
                "profile": profile,
                "arrival_time": round(t, 6),
                "is_public": is_pub,
                "recipient": recip,
                "content": content,
            })
            msg_counter += 1
            t += rng.uniform(1.2, 4.2) / max(0.1, rate_scale)

    elif profile == "honest_bursty":
        while t < duration_sec:
            burst_len = rng.randint(2, 4)
            for b in range(burst_len):
                if t >= duration_sec:
                    break
                base = BURSTY_MESSAGES[(msg_counter + b) % len(BURSTY_MESSAGES)]
                content = f"{base} [{username}-{msg_counter}]"
                is_pub, recip = _pick_recipient(rng, username, all_users, public_prob)
                events.append({
                    "username": username,
                    "label": label,
                    "profile": profile,
                    "arrival_time": round(t, 6),
                    "is_public": is_pub,
                    "recipient": recip,
                    "content": content,
                })
                msg_counter += 1
                t += rng.uniform(0.45, 0.90)
            # Quiet pause between legitimate conversational bursts
            t += rng.uniform(6.5, 12.0) / max(0.1, rate_scale)

    elif profile == "abusive_flooder":
        chosen_spam = rng.choice(SPAM_TEMPLATES[:4])
        # Half of flooders repeat templates; half send varied/random high-rate flood messages
        # (so the classifier learns sustained high rate + tiny interarrival, not only duplicates).
        varied_flood = (rng.random() < 0.5)
        while t < duration_sec:
            if varied_flood:
                content = f"flood_burst_{msg_counter}_{rng.randint(1000, 9999)}"
            elif rng.random() < 0.75:
                content = chosen_spam
            else:
                content = f"{chosen_spam} {msg_counter % 3}"
            is_pub, recip = _pick_recipient(rng, username, all_users, 0.90)
            events.append({
                "username": username,
                "label": label,
                "profile": profile,
                "arrival_time": round(t, 6),
                "is_public": is_pub,
                "recipient": recip,
                "content": content,
            })
            msg_counter += 1
            t += rng.uniform(0.06, 0.45) / max(0.1, rate_scale)

    elif profile == "abusive_duplicate_spammer":
        base_spam = rng.choice(SPAM_TEMPLATES[:4])
        while t < duration_sec:
            if rng.random() < 0.85:
                pad = " " * rng.randint(0, 2)
                content = f"{pad}{base_spam}{pad}"
            else:
                content = f"{base_spam} {rng.randint(1, 2)}"
            is_pub, recip = _pick_recipient(rng, username, all_users, 0.85)
            events.append({
                "username": username,
                "label": label,
                "profile": profile,
                "arrival_time": round(t, 6),
                "is_public": is_pub,
                "recipient": recip,
                "content": content,
            })
            msg_counter += 1
            t += rng.uniform(0.28, 0.75) / max(0.1, rate_scale)

    elif profile == "abusive_slow_spammer":
        base_spam = rng.choice(SPAM_TEMPLATES[:3])
        base_interval = rng.uniform(0.75, 1.05) / max(0.1, rate_scale)
        while t < duration_sec:
            content = base_spam if rng.random() < 0.80 else SPAM_TEMPLATES[3]
            is_pub, recip = _pick_recipient(rng, username, all_users, 0.80)
            events.append({
                "username": username,
                "label": label,
                "profile": profile,
                "arrival_time": round(t, 6),
                "is_public": is_pub,
                "recipient": recip,
                "content": content,
            })
            msg_counter += 1
            # Low-variance machine-like spacing
            t += max(0.15, base_interval + rng.uniform(-0.02, 0.02))
    else:
        raise ValueError(f"Unknown client profile: {profile}")

    return events


def generate_trace(
    workload_type: str,
    seed: int,
    duration_sec: float = 20.0,
    client_counts: Optional[Dict[str, int]] = None,
    rate_scale: float = 1.0,
    public_prob: float = 0.70,
    trace_id: Optional[str] = None,
) -> Dict:
    """Generate a deterministic timestamped traffic trace."""
    rng = random.Random(seed)

    if client_counts is None:
        if workload_type in ("train", "eval"):
            client_counts = {
                "honest_normal": 24,
                "honest_bursty": 10,
                "abusive_flooder": 2,
                "abusive_duplicate_spammer": 3,
                "abusive_slow_spammer": 3,
            }
        elif workload_type == "normal":
            client_counts = {
                "honest_normal": 8,
                "honest_bursty": 2,
                "abusive_flooder": 1,
                "abusive_duplicate_spammer": 1,
                "abusive_slow_spammer": 1,
            }
        elif workload_type == "heavy":
            client_counts = {
                "honest_normal": 32,
                "honest_bursty": 8,
                "abusive_flooder": 4,
                "abusive_duplicate_spammer": 4,
                "abusive_slow_spammer": 4,
            }
        else:
            raise ValueError(f"Unsupported workload_type: {workload_type}")

    clients: List[Dict[str, str]] = []
    idx_map = {
        "honest_normal": ("HonestUser", "honest"),
        "honest_bursty": ("BurstyUser", "honest"),
        "abusive_flooder": ("Flooder", "abusive"),
        "abusive_duplicate_spammer": ("DupSpammer", "abusive"),
        "abusive_slow_spammer": ("SlowSpammer", "abusive"),
    }

    for profile, count in client_counts.items():
        prefix, label = idx_map[profile]
        for i in range(1, count + 1):
            clients.append({
                "username": f"{prefix}{i:02d}",
                "label": label,
                "profile": profile,
            })

    all_users = [c["username"] for c in clients]
    all_events: List[Dict] = []

    for c in clients:
        ev = _generate_client_events(
            rng=rng,
            username=c["username"],
            label=c["label"],
            profile=c["profile"],
            duration_sec=duration_sec,
            all_users=all_users,
            rate_scale=rate_scale,
            public_prob=public_prob,
        )
        all_events.extend(ev)

    all_events.sort(key=lambda e: (e["arrival_time"], e["username"]))
    resolved_trace_id = trace_id or f"{workload_type}_seed_{seed}"

    for msg_id, ev in enumerate(all_events, start=1):
        ev["message_id"] = msg_id
        ev["workload_id"] = workload_type
        ev["trace_id"] = resolved_trace_id

    return {
        "trace_id": resolved_trace_id,
        "workload_type": workload_type,
        "random_seed": seed,
        "duration_sec": duration_sec,
        "clients": clients,
        "events": all_events,
    }


def write_trace_json(trace: Dict, out_path: str) -> None:
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(trace, f, indent=2)


def write_labels_txt(clients: List[Dict[str, str]], out_path: str) -> None:
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        for c in clients:
            f.write(f"{c['username']},{c['label']}\n")


def main() -> None:
    parser = argparse.ArgumentParser(description="LINKIT deterministic traffic generator")
    parser.add_argument("--mode", choices=["train", "eval", "normal", "heavy"], default="normal")
    parser.add_argument("--seed", type=int, default=None)
    parser.add_argument("--duration", type=float, default=15.0)
    parser.add_argument("--out", type=str, default="build/sample_trace.json")
    parser.add_argument("--labels-out", type=str, default=None)
    args = parser.parse_args()

    default_seeds = {
        "train": TRAINING_SEED,
        "eval": EVALUATION_SEED,
        "normal": NORMAL_WORKLOAD_SEED,
        "heavy": HEAVY_WORKLOAD_SEED,
    }
    seed = args.seed if args.seed is not None else default_seeds[args.mode]
    trace = generate_trace(args.mode, seed=seed, duration_sec=args.duration)
    write_trace_json(trace, args.out)
    if args.labels_out:
        write_labels_txt(trace["clients"], args.labels_out)
    print(
        f"Generated trace '{trace['trace_id']}' (seed={seed}, "
        f"clients={len(trace['clients'])}, events={len(trace['events'])}) -> {args.out}"
    )


if __name__ == "__main__":
    main()
