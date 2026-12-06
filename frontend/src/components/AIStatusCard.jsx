import React from "react";

export default function AIStatusCard({ status }) {
  const modelLoaded = Boolean(status?.model_available);
  const clients = Array.isArray(status?.clients) ? status.clients : [];
  const p0 =
    status?.cold_start_prob != null
      ? Number(status.cold_start_prob).toFixed(4)
      : "Unavailable";
  const w0 =
    status?.cold_start_weight != null
      ? Number(status.cold_start_weight).toFixed(4)
      : "Unavailable";

  return (
    <section className="card">
      <div
        style={{
          display: "flex",
          justifyContent: "space-between",
          alignItems: "flex-start",
          gap: "1rem",
          flexWrap: "wrap",
          marginBottom: "1rem",
        }}
      >
        <div>
          <h3 style={{ margin: 0, fontSize: "1.12rem", color: "var(--dark-ink)" }}>
            AI Classifier &amp; Live Client Weights
          </h3>
          <p style={{ margin: "0.25rem 0 0", fontSize: "0.86rem", color: "var(--muted-ink)" }}>
            Logistic Regression + StandardScaler scoring per active session, converted to bounded
            WDRR weight <code className="tabular">max(0.20, 1.0 - 0.8 * P(abusive))</code>.
          </p>
        </div>

        <div style={{ display: "flex", alignItems: "center", gap: "0.6rem", flexWrap: "wrap" }}>
          <span className={`pill ${modelLoaded ? "pill-online" : "pill-warning"}`}>
            <span className="dot" />
            {modelLoaded ? "Model Loaded" : "Cold-Start Fallback"}
          </span>
          <span className="pill">
            Cold-Start p0: <strong className="tabular">{p0}</strong> (w0:{" "}
            <strong className="tabular">{w0}</strong>)
          </span>
        </div>
      </div>

      {clients.length === 0 ? (
        <div
          style={{
            padding: "1.25rem",
            borderRadius: "12px",
            background: "var(--ivory)",
            border: "1px dashed var(--peach-border)",
            color: "var(--muted-ink)",
            fontSize: "0.9rem",
            textAlign: "center",
          }}
        >
          No active client sessions connected right now. Connect from Live Chat or the CLI client to
          observe real-time queue depth, behavioral probability, and WDRR weights.
        </div>
      ) : (
        <div className="table-wrap">
          <table className="table">
            <thead>
              <tr>
                <th>Client</th>
                <th>Ground-Truth Label</th>
                <th>Queue</th>
                <th>AI P(abusive)</th>
                <th>AI Verdict</th>
                <th>AI Weight</th>
                <th>Active Weight</th>
              </tr>
            </thead>
            <tbody>
              {clients.map((c) => {
                const prob = c.ai_prob != null ? Number(c.ai_prob) : null;
                const isAbusive = prob != null && prob >= 0.5;
                const labelText = c.label || "unavailable";

                return (
                  <tr key={c.id ?? c.username}>
                    <td>
                      <strong style={{ color: "var(--dark-ink)" }}>
                        {c.username || `Client #${c.id}`}
                      </strong>
                    </td>
                    <td>
                      <span
                        className={`pill ${
                          labelText === "abusive"
                            ? "pill-offline"
                            : labelText === "honest"
                              ? "pill-online"
                              : ""
                        }`}
                      >
                        {labelText}
                      </span>
                    </td>
                    <td className="tabular">{c.queue_len ?? 0}</td>
                    <td className="tabular">{prob != null ? prob.toFixed(4) : "Unavailable"}</td>
                    <td>
                      {prob == null ? (
                        <span className="pill">Unavailable</span>
                      ) : (
                        <span className={`pill ${isAbusive ? "pill-offline" : "pill-online"}`}>
                          {isAbusive ? "Abusive" : "Honest"}
                        </span>
                      )}
                    </td>
                    <td className="tabular">
                      {c.ai_weight != null ? Number(c.ai_weight).toFixed(4) : "Unavailable"}
                    </td>
                    <td className="tabular" style={{ fontWeight: 700, color: "var(--deep-rust)" }}>
                      {c.active_weight != null ? Number(c.active_weight).toFixed(2) : "Unavailable"}
                    </td>
                  </tr>
                );
              })}
            </tbody>
          </table>
        </div>
      )}
    </section>
  );
}
