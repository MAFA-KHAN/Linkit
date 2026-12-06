import React from "react";

export default function UserList({ users, currentUser, target, onSelectTarget, onRefresh }) {
  return (
    <div className="card">
      <div
        style={{
          display: "flex",
          justifyContent: "space-between",
          alignItems: "center",
          marginBottom: "0.75rem",
        }}
      >
        <h3 style={{ margin: 0, fontSize: "1rem", color: "var(--dark-ink)" }}>
          Online Users <span className="tabular">({users.length})</span>
        </h3>
        <button
          type="button"
          className="btn btn-secondary"
          style={{ padding: "0.32rem 0.65rem", fontSize: "0.78rem" }}
          onClick={onRefresh}
        >
          Refresh
        </button>
      </div>

      <div style={{ display: "grid", gap: "0.4rem" }}>
        <button
          type="button"
          className={`nav-btn ${target === "ALL" ? "active" : ""}`}
          style={{ marginBottom: 0, padding: "0.55rem 0.75rem", fontSize: "0.86rem" }}
          onClick={() => onSelectTarget("ALL")}
        >
          Broadcast (ALL)
        </button>

        {users.length === 0 ? (
          <p style={{ margin: "0.4rem 0 0", fontSize: "0.82rem", color: "var(--muted-ink)" }}>
            No other registered users visible yet.
          </p>
        ) : (
          users.map((u) => (
            <button
              key={u}
              type="button"
              className={`nav-btn ${target === u ? "active" : ""}`}
              style={{ marginBottom: 0, padding: "0.55rem 0.75rem", fontSize: "0.86rem" }}
              onClick={() => onSelectTarget(u)}
            >
              <span>{u}</span>
              {u === currentUser ? (
                <span style={{ marginLeft: "auto", fontSize: "0.74rem", opacity: 0.85 }}>(you)</span>
              ) : null}
            </button>
          ))
        )}
      </div>
    </div>
  );
}
