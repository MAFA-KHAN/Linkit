import React from "react";
import PolicySelector from "../components/PolicySelector.jsx";

const POLICIES = [
  {
    id: "FCFS",
    tagline: "First-Come First-Served",
    category: "Baseline",
    summary:
      "Processes every incoming message strictly in global arrival order using a single shared FIFO queue.",
    mechanism: "Global lock + FIFO queue ordered by enqueue timestamp.",
    strengths: "Zero per-client state overhead; completely deterministic under light workloads.",
    tradeoffs:
      "High-rate senders saturate the shared queue and cause head-of-line blocking for low-rate users.",
  },
  {
    id: "RR",
    tagline: "Per-Client Round Robin",
    category: "Fair Queuing",
    summary:
      "Maintains isolated per-client FIFO queues and rotates across active clients equally, one message per turn.",
    mechanism: "Non-empty per-client queues polled in cyclic round-robin cursor order.",
    strengths: "Prevents high-rate burst senders from starving normal interactive participants.",
    tradeoffs:
      "All active queues receive equal 1.00 scheduling weight regardless of sender behavior.",
  },
  {
    id: "TOKEN_BUCKET",
    tagline: "Rate-Limited Fair Queuing",
    category: "Traffic Shaping",
    summary:
      "Applies per-client token buckets at admission with burst tolerance and drops excess flood frames.",
    mechanism: "Refillable per-client token counter checked before enqueueing.",
    strengths: "Caps sustained abusive throughput immediately at socket ingress.",
    tradeoffs:
      "Fixed rate caps can drop legitimate high-burst messages (false throttling).",
  },
  {
    id: "ORACLE",
    tagline: "Reference Weighted Fair Scheduler",
    category: "Reference Upper Bound",
    summary:
      "Uses explicit ground-truth labels in Weighted Deficit Round Robin (WDRR) to bound achievable fairness.",
    mechanism: "Assigns weight 1.00 to honest clients and 0.20 to abusive clients via WDRR.",
    strengths: "Protects honest latency while maintaining strict minimum progress guarantees.",
    tradeoffs: "Requires pre-known ground-truth client labels that are unavailable in production.",
  },
  {
    id: "AI_FAIR",
    tagline: "Behavioral AI-Driven WDRR",
    category: "Intelligent Production",
    summary:
      "Scores live behavioral traffic statistics with Logistic Regression + StandardScaler and adapts WDRR weights dynamically.",
    mechanism:
      "Computes max(0.20, min(1.00, 1.0 - 0.8 * P(abusive))) over live behavioral features.",
    strengths:
      "Near-Oracle protection against repeated and varied message floods without static rate-limit false drops.",
    tradeoffs: "Requires sufficient behavioral observations beyond the initial cold-start prior.",
  },
];

export default function Policies({ status }) {
  const activePolicy = status?.active_policy || "UNAVAILABLE";
  const serverOnline = Boolean(status?.server_online);

  return (
    <div style={{ display: "grid", gap: "1.25rem" }}>
      <div className="page-header" style={{ marginBottom: 0 }}>
        <div>
          <h2 className="page-title">Scheduling Intelligence</h2>
          <p className="page-subtitle">
            Architectural comparison of LINKIT&apos;s five user-space message scheduling algorithms.
          </p>
        </div>
      </div>

      <PolicySelector
        activePolicy={activePolicy}
        policies={POLICIES}
        serverOnline={serverOnline}
      />
    </div>
  );
}
