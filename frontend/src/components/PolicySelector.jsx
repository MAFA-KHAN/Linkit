import React from "react";
import LinkitMascot from "./LinkitMascot.jsx";

function PolicyIcon({ id }) {
  switch (id) {
    case "FCFS":
      return (
        <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
          <line x1="4" y1="6" x2="20" y2="6" />
          <line x1="4" y1="12" x2="16" y2="12" />
          <line x1="4" y1="18" x2="12" y2="18" />
        </svg>
      );
    case "RR":
      return (
        <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
          <polyline points="23 4 23 10 17 10" />
          <polyline points="1 20 1 14 7 14" />
          <path d="M3.51 9a9 9 0 0 1 14.85-3.36L23 10M1 14l4.64 4.36A9 9 0 0 0 20.49 15" />
        </svg>
      );
    case "TOKEN_BUCKET":
      return (
        <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
          <ellipse cx="12" cy="5" rx="7" ry="3" />
          <path d="M5 5v14c0 1.66 3.13 3 7 3s7-1.34 7-3V5" />
          <path d="M5 12c0 1.66 3.13 3 7 3s7-1.34 7-3" />
        </svg>
      );
    case "ORACLE":
      return (
        <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
          <path d="M1 12s4-7 11-7 11 7 11 7-4 7-11 7-11-7-11-7z" />
          <circle cx="12" cy="12" r="3" />
        </svg>
      );
    default:
      return (
        <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
          <path d="M12 2L15 8.5L22 9.5L17 14.2L18.3 21L12 17.6L5.7 21L7 14.2L2 9.5L9 8.5L12 2Z" />
        </svg>
      );
  }
}

export default function PolicySelector({ activePolicy, policies, serverOnline }) {
  const activeMeta = policies.find((p) => p.id === activePolicy);

  return (
    <div style={{ display: "grid", gap: "1.25rem" }}>
      {/* Active Server Policy Read-Only Banner */}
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
        <div style={{ flex: "1 1 340px" }}>
          <span className="hero-eyebrow" style={{ marginBottom: "0.5rem" }}>
            Active Server Policy (Read-Only)
          </span>
          <div style={{ display: "flex", alignItems: "center", gap: "0.75rem", flexWrap: "wrap" }}>
            <h3 style={{ margin: 0, fontSize: "1.5rem", color: "var(--dark-ink)" }}>
              {activePolicy || "UNAVAILABLE"}
            </h3>
            <span className={`pill ${serverOnline ? "pill-online" : "pill-offline"}`}>
              <span className="dot" />
              {serverOnline ? "Reported Live by C Server" : "Server Offline"}
            </span>
          </div>
          <p style={{ margin: "0.55rem 0 0", color: "var(--muted-ink)", fontSize: "0.92rem" }}>
            {activeMeta
              ? activeMeta.summary
              : "Start the LINKIT C server with --policy <NAME> to report the active runtime policy."}
          </p>
          <p style={{ margin: "0.55rem 0 0", color: "var(--muted-ink)", fontSize: "0.82rem" }}>
            Policy selection is locked at server startup via <code>--policy</code> so runtime telemetry
            reflects true server execution without remote mutation.
          </p>
        </div>

        <div style={{ display: "flex", justifyContent: "center" }}>
          <LinkitMascot pose="pointing" size={135} />
        </div>
      </section>

      {/* Five Policy Architecture Cards */}
      <div className="grid-2">
        {policies.map((pol) => {
          const isActive = activePolicy === pol.id;
          return (
            <article
              key={pol.id}
              className="card card-hover"
              style={
                isActive
                  ? {
                      background: "var(--soft-peach)",
                      borderColor: "var(--terracotta)",
                      borderWidth: "1.5px",
                    }
                  : undefined
              }
            >
              <div
                style={{
                  display: "flex",
                  justifyContent: "space-between",
                  alignItems: "flex-start",
                  gap: "0.75rem",
                }}
              >
                <div style={{ display: "flex", alignItems: "center", gap: "0.75rem" }}>
                  <div
                    className="icon-box"
                    style={
                      isActive
                        ? {
                            background: "var(--terracotta)",
                            color: "var(--white)",
                            marginBottom: 0,
                          }
                        : { marginBottom: 0 }
                    }
                  >
                    <PolicyIcon id={pol.id} />
                  </div>
                  <div>
                    <h4 style={{ margin: 0, fontSize: "1.06rem", color: "var(--dark-ink)" }}>
                      {pol.id}
                    </h4>
                    <span style={{ fontSize: "0.8rem", color: "var(--deep-rust)", fontWeight: 600 }}>
                      {pol.tagline}
                    </span>
                  </div>
                </div>

                {isActive ? (
                  <span
                    className="pill"
                    style={{
                      background: "var(--terracotta)",
                      color: "var(--white)",
                      borderColor: "var(--deep-rust)",
                    }}
                  >
                    Active
                  </span>
                ) : (
                  <span className="pill">{pol.category}</span>
                )}
              </div>

              <p style={{ margin: "0.9rem 0 0.75rem", fontSize: "0.9rem", color: "var(--dark-ink)" }}>
                {pol.summary}
              </p>

              <div
                style={{
                  display: "grid",
                  gap: "0.35rem",
                  paddingTop: "0.7rem",
                  borderTop: "1px solid var(--border)",
                  fontSize: "0.82rem",
                  color: "var(--muted-ink)",
                }}
              >
                <div>
                  <strong style={{ color: "var(--dark-ink)" }}>Mechanism:</strong> {pol.mechanism}
                </div>
                <div>
                  <strong style={{ color: "var(--dark-ink)" }}>Strengths:</strong> {pol.strengths}
                </div>
                <div>
                  <strong style={{ color: "var(--dark-ink)" }}>Trade-offs:</strong> {pol.tradeoffs}
                </div>
              </div>
            </article>
          );
        })}
      </div>
    </div>
  );
}
