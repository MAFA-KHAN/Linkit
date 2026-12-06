import React from "react";
import LinkitMascot from "../components/LinkitMascot.jsx";

export default function Home({ status, onNavigate }) {
  const online = Boolean(status?.server_online);
  const policy = status?.active_policy || "UNAVAILABLE";
  const clients = status?.connected_clients ?? 0;
  const modelLoaded = Boolean(status?.model_available);

  return (
    <div style={{ display: "grid", gap: "1.25rem" }}>
      {/* Split Hero */}
      <section className="hero-split">
        <div>
          <span className="hero-eyebrow">Real-Time Messaging Architecture</span>
          <h2 className="hero-heading">Intelligent Messaging. Fair Scheduling.</h2>
          <p className="hero-desc">
            LINKIT combines real-time multi-client messaging with intelligent workload management to
            deliver balanced, responsive communication under varying server loads.
          </p>
          <div className="hero-actions">
            <button type="button" className="btn btn-primary" onClick={() => onNavigate("chat")}>
              Open Live Chat
            </button>
            <button
              type="button"
              className="btn btn-secondary"
              onClick={() => onNavigate("dashboard")}
            >
              View Dashboard
            </button>
            <button type="button" className="btn btn-link" onClick={() => onNavigate("policies")}>
              Explore Policies -&gt;
            </button>
          </div>
        </div>

        <div className="mascot-stage">
          <LinkitMascot pose="welcome" size={205} />
        </div>
      </section>

      {/* Three Product Feature Cards */}
      <section className="grid-3">
        <article className="card card-hover">
          <div className="icon-box">
            <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
              <rect x="2" y="3" width="20" height="8" rx="2" />
              <rect x="2" y="13" width="20" height="8" rx="2" />
              <circle cx="7" cy="7" r="1" />
              <circle cx="7" cy="17" r="1" />
            </svg>
          </div>
          <h3 style={{ margin: "0 0 0.45rem", fontSize: "1.06rem", color: "var(--dark-ink)" }}>
            Real-Time Server
          </h3>
          <p style={{ margin: 0, fontSize: "0.9rem", color: "var(--muted-ink)" }}>
            Multithreaded TCP communication with independent client handling and coordinated message
            processing.
          </p>
        </article>

        <article className="card card-hover">
          <div className="icon-box">
            <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
              <path d="M12 3v18" />
              <path d="M5 8h14" />
              <path d="M3 14h6l-3 5-3-5z" />
              <path d="M15 14h6l-3 5-3-5z" />
            </svg>
          </div>
          <h3 style={{ margin: "0 0 0.45rem", fontSize: "1.06rem", color: "var(--dark-ink)" }}>
            Five Scheduling Policies
          </h3>
          <p style={{ margin: 0, fontSize: "0.9rem", color: "var(--muted-ink)" }}>
            Compare FCFS, Round Robin, Token Bucket, Oracle, and AI-Fair scheduling strategies.
          </p>
        </article>

        <article className="card card-hover">
          <div className="icon-box">
            <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
              <path d="M12 2a4 4 0 0 1 4 4v2h2a3 3 0 0 1 3 3v3a3 3 0 0 1-3 3h-2v2a4 4 0 0 1-8 0v-2H6a3 3 0 0 1-3-3v-3a3 3 0 0 1 3-3h2V6a4 4 0 0 1 4-4z" />
              <circle cx="9.5" cy="12" r="1" />
              <circle cx="14.5" cy="12" r="1" />
            </svg>
          </div>
          <h3 style={{ margin: "0 0 0.45rem", fontSize: "1.06rem", color: "var(--dark-ink)" }}>
            Live AI Integration
          </h3>
          <p style={{ margin: 0, fontSize: "0.9rem", color: "var(--muted-ink)" }}>
            Use behavioral classification and dynamically adjusted client weights to support fair
            message scheduling.
          </p>
        </article>
      </section>

      {/* Full-Width Live Server Snapshot */}
      <section className="card" style={{ padding: "1.1rem 1.35rem" }}>
        <div
          style={{
            display: "flex",
            justifyContent: "space-between",
            alignItems: "center",
            gap: "0.75rem",
            flexWrap: "wrap",
          }}
        >
          <div>
            <h3 style={{ margin: 0, fontSize: "1rem", color: "var(--dark-ink)" }}>
              Live Server Snapshot
            </h3>
            <p style={{ margin: "0.15rem 0 0", fontSize: "0.82rem", color: "var(--muted-ink)" }}>
              Real-time runtime state streamed directly from the C messaging engine
            </p>
          </div>
          <button
            type="button"
            className="btn btn-secondary"
            style={{ padding: "0.45rem 0.85rem", fontSize: "0.82rem" }}
            onClick={() => onNavigate("dashboard")}
          >
            Open Telemetry
          </button>
        </div>

        <div className="status-strip">
          <div className="status-item">
            <span style={{ color: "var(--muted-ink)", fontWeight: 600 }}>Server</span>
            <span className={`pill ${online ? "pill-online" : "pill-offline"}`}>
              <span className="dot" />
              {online ? "Online" : "Offline"}
            </span>
          </div>

          <div className="status-item">
            <span style={{ color: "var(--muted-ink)", fontWeight: 600 }}>Active Policy</span>
            <strong className="tabular" style={{ color: "var(--deep-rust)" }}>
              {policy}
            </strong>
          </div>

          <div className="status-item">
            <span style={{ color: "var(--muted-ink)", fontWeight: 600 }}>Connected Clients</span>
            <strong className="tabular" style={{ color: "var(--dark-ink)" }}>
              {clients}
            </strong>
          </div>

          <div className="status-item">
            <span style={{ color: "var(--muted-ink)", fontWeight: 600 }}>AI Model</span>
            <span className={`pill ${modelLoaded ? "pill-online" : "pill-warning"}`}>
              {modelLoaded ? "Loaded" : "Cold-Start"}
            </span>
          </div>
        </div>
      </section>
    </div>
  );
}
