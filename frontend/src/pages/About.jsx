import React from "react";
import LinkitMascot from "../components/LinkitMascot.jsx";

export default function About() {
  return (
    <div style={{ display: "grid", gap: "1.25rem" }}>
      {/* Product Overview Hero */}
      <section
        className="card"
        style={{
          background: "linear-gradient(135deg, #FFFFFF 0%, #FFF1E9 100%)",
          borderColor: "var(--peach-border)",
          display: "flex",
          justifyContent: "space-between",
          alignItems: "center",
          gap: "1.5rem",
          flexWrap: "wrap",
        }}
      >
        <div style={{ flex: "1 1 380px" }}>
          <span className="hero-eyebrow" style={{ marginBottom: "0.5rem" }}>
            Platform Architecture &amp; Technical Overview
          </span>
          <h2 className="page-title" style={{ marginBottom: "0.5rem" }}>
            About LINKIT
          </h2>
          <p style={{ margin: 0, color: "var(--muted-ink)", fontSize: "0.95rem", maxWidth: "66ch" }}>
            LINKIT is a multi-client messaging server engineered in C to deliver low-latency
            communication alongside deterministic and AI-assisted workload scheduling. It combines
            native POSIX networking, multithreaded synchronization, behavioral machine learning, and
            live observability in one integrated software system.
          </p>
        </div>

        <LinkitMascot pose="explainer" size={145} />
      </section>

      {/* Core Capabilities */}
      <section className="grid-3">
        <article className="card card-hover">
          <h3 style={{ margin: "0 0 0.4rem", fontSize: "1.02rem", color: "var(--deep-rust)" }}>
            POSIX Socket Concurrency
          </h3>
          <p style={{ margin: 0, fontSize: "0.88rem", color: "var(--muted-ink)" }}>
            Dedicated reader threads handle TCP socket framing concurrently with non-blocking
            signaling and clean disconnect recovery.
          </p>
        </article>

        <article className="card card-hover">
          <h3 style={{ margin: "0 0 0.4rem", fontSize: "1.02rem", color: "var(--deep-rust)" }}>
            Worker Pool Synchronization
          </h3>
          <p style={{ margin: 0, fontSize: "0.88rem", color: "var(--muted-ink)" }}>
            Fixed worker threads synchronize via mutexes and condition variables across shared or
            per-client priority queues.
          </p>
        </article>

        <article className="card card-hover">
          <h3 style={{ margin: "0 0 0.4rem", fontSize: "1.02rem", color: "var(--deep-rust)" }}>
            Unified WDRR Core
          </h3>
          <p style={{ margin: 0, fontSize: "0.88rem", color: "var(--muted-ink)" }}>
            Round Robin, Oracle, and AI-Fair execute on one parameterized Weighted Deficit Round
            Robin engine for zero behavior drift.
          </p>
        </article>

        <article className="card card-hover">
          <h3 style={{ margin: "0 0 0.4rem", fontSize: "1.02rem", color: "var(--deep-rust)" }}>
            Offline-Trained C Inference
          </h3>
          <p style={{ margin: 0, fontSize: "0.88rem", color: "var(--muted-ink)" }}>
            Trained Python weights are exported directly into native C headers so message scoring
            runs inline with zero external runtime latency.
          </p>
        </article>

        <article className="card card-hover">
          <h3 style={{ margin: "0 0 0.4rem", fontSize: "1.02rem", color: "var(--deep-rust)" }}>
            Isolated Logger Process
          </h3>
          <p style={{ margin: 0, fontSize: "0.88rem", color: "var(--muted-ink)" }}>
            Asynchronous event persistence runs in a child process created with{" "}
            <code>fork()</code>, <code>pipe()</code>, and reaped safely via <code>waitpid()</code>.
          </p>
        </article>

        <article className="card card-hover">
          <h3 style={{ margin: "0 0 0.4rem", fontSize: "1.02rem", color: "var(--deep-rust)" }}>
            Live Web Telemetry Bridge
          </h3>
          <p style={{ margin: 0, fontSize: "0.88rem", color: "var(--muted-ink)" }}>
            A lightweight Node.js proxy exposes WebSocket chat sessions and atomic server telemetry
            snapshots to the web interface.
          </p>
        </article>
      </section>

      {/* System Architecture Diagram */}
      <section className="card" style={{ display: "grid", gap: "1rem" }}>
        <div>
          <h3 style={{ margin: 0, fontSize: "1.08rem", color: "var(--dark-ink)" }}>
            System Dataflow Architecture
          </h3>
          <p style={{ margin: "0.2rem 0 0", fontSize: "0.84rem", color: "var(--muted-ink)" }}>
            End-to-end execution path from client socket ingress to worker dispatch, AI adaptation,
            and telemetry logging.
          </p>
        </div>

        <div>
          <div
            style={{
              fontSize: "0.75rem",
              fontWeight: 700,
              textTransform: "uppercase",
              color: "var(--muted-ink)",
              marginBottom: "0.45rem",
            }}
          >
            Primary Messaging Path
          </div>
          <div className="arch-flow">
            <span className="arch-node">TCP &amp; WebSocket Clients</span>
            <span className="arch-arrow">-&gt;</span>
            <span className="arch-node">Client Reader Threads</span>
            <span className="arch-arrow">-&gt;</span>
            <span className="arch-node">Admission &amp; Rate Controls</span>
            <span className="arch-arrow">-&gt;</span>
            <span className="arch-node highlight">Scheduling Engine (FCFS / WDRR)</span>
            <span className="arch-arrow">-&gt;</span>
            <span className="arch-node">POSIX Worker Pool</span>
            <span className="arch-arrow">-&gt;</span>
            <span className="arch-node">Recipient Sockets</span>
          </div>
        </div>

        <div className="grid-2">
          <div>
            <div
              style={{
                fontSize: "0.75rem",
                fontWeight: 700,
                textTransform: "uppercase",
                color: "var(--muted-ink)",
                marginBottom: "0.45rem",
              }}
            >
              AI Behavioral Adaptation Loop
            </div>
            <div className="arch-flow">
              <span className="arch-node">Live Client Stats</span>
              <span className="arch-arrow">-&gt;</span>
              <span className="arch-node">StandardScaler</span>
              <span className="arch-arrow">-&gt;</span>
              <span className="arch-node highlight">Logistic Regression</span>
              <span className="arch-arrow">-&gt;</span>
              <span className="arch-node">WDRR Client Weights</span>
            </div>
          </div>

          <div>
            <div
              style={{
                fontSize: "0.75rem",
                fontWeight: 700,
                textTransform: "uppercase",
                color: "var(--muted-ink)",
                marginBottom: "0.45rem",
              }}
            >
              Asynchronous IPC Logging
            </div>
            <div className="arch-flow">
              <span className="arch-node">Server Events</span>
              <span className="arch-arrow">-&gt;</span>
              <span className="arch-node">POSIX pipe()</span>
              <span className="arch-arrow">-&gt;</span>
              <span className="arch-node highlight">fork() Logger Child</span>
              <span className="arch-arrow">-&gt;</span>
              <span className="arch-node">logs/ + waitpid()</span>
            </div>
          </div>
        </div>
      </section>

      {/* Technical Specifications */}
      <section className="grid-3">
        <div className="card">
          <h4 style={{ margin: "0 0 0.45rem", color: "var(--dark-ink)" }}>
            Protocol &amp; Concurrency
          </h4>
          <p style={{ margin: 0, fontSize: "0.84rem", color: "var(--muted-ink)" }}>
            Line-oriented TCP commands (<code>REGISTER</code>, <code>ALL</code>, <code>MSG</code>,{" "}
            <code>USERS</code>, <code>QUIT</code>) backed by POSIX threads, mutexes, and bounded
            queues.
          </p>
        </div>

        <div className="card">
          <h4 style={{ margin: "0 0 0.45rem", color: "var(--dark-ink)" }}>Scheduling Engine</h4>
          <p style={{ margin: 0, fontSize: "0.84rem", color: "var(--muted-ink)" }}>
            Supports <code>FCFS</code>, <code>RR</code>, <code>TOKEN_BUCKET</code>,{" "}
            <code>ORACLE</code>, and <code>AI_FAIR</code> selectable via server startup flags.
          </p>
        </div>

        <div className="card">
          <h4 style={{ margin: "0 0 0.45rem", color: "var(--dark-ink)" }}>
            Behavioral Classifier
          </h4>
          <p style={{ margin: 0, fontSize: "0.84rem", color: "var(--muted-ink)" }}>
            6-feature StandardScaler + Logistic Regression predictor exported cleanly into C with
            numerical parity verification against scikit-learn.
          </p>
        </div>

        <div className="card">
          <h4 style={{ margin: "0 0 0.45rem", color: "var(--dark-ink)" }}>
            Reproducible Benchmarks
          </h4>
          <p style={{ margin: 0, fontSize: "0.84rem", color: "var(--muted-ink)" }}>
            Automated Python traffic generators evaluate honest and abusive workloads across
            repeated runs and service-cost sweeps.
          </p>
        </div>

        <div className="card">
          <h4 style={{ margin: "0 0 0.45rem", color: "var(--dark-ink)" }}>Real-Time Bridge</h4>
          <p style={{ margin: 0, fontSize: "0.84rem", color: "var(--muted-ink)" }}>
            Express + WebSocket bridge relays browser chat frames to raw TCP sockets and serves
            runtime status plus experiment datasets over JSON APIs.
          </p>
        </div>

        <div className="card">
          <h4 style={{ margin: "0 0 0.45rem", color: "var(--dark-ink)" }}>Web Application</h4>
          <p style={{ margin: 0, fontSize: "0.84rem", color: "var(--muted-ink)" }}>
            React Single-Page Interface with persistent live chat sessions, real-time KPI telemetry,
            and comparative scheduling charts.
          </p>
        </div>
      </section>

      {/* Operational Scope Clarification */}
      <section
        className="card"
        style={{
          borderLeft: "4px solid var(--terracotta)",
          background: "var(--white)",
        }}
      >
        <h3 style={{ margin: "0 0 0.35rem", fontSize: "1rem", color: "var(--dark-ink)" }}>
          Operational Scope
        </h3>
        <p style={{ margin: 0, fontSize: "0.9rem", color: "var(--muted-ink)" }}>
          LINKIT schedules application-level chat message delivery across its user-space worker
          pool. It does not replace or modify the Linux kernel CPU scheduler.
        </p>
      </section>
    </div>
  );
}
