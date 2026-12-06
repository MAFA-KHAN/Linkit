import React from "react";
import {
  Bar,
  BarChart,
  CartesianGrid,
  Legend,
  ResponsiveContainer,
  Tooltip,
  XAxis,
  YAxis,
} from "recharts";

const POLICIES = ["FCFS", "RR", "TOKEN_BUCKET", "ORACLE", "AI_FAIR"];

function aggregateHeavy(rows) {
  if (!rows || rows.length === 0) return [];
  return POLICIES.map((pol) => {
    const sub = rows.filter(
      (r) => r.workload_type === "heavy" && r.scheduling_policy === pol
    );
    if (sub.length === 0) {
      return { policy: pol, abusiveShare: 0, medianLatency: 0, falseThrottling: 0 };
    }
    const avg = (key, scale = 1) => {
      const nums = sub
        .map((r) => Number(r[key]))
        .filter((v) => !Number.isNaN(v));
      if (nums.length === 0) return 0;
      return Number(((nums.reduce((a, b) => a + b, 0) / nums.length) * scale).toFixed(2));
    };
    return {
      policy: pol,
      abusiveShare: avg("abusive_service_share", 100),
      medianLatency: avg("median_latency_ms", 1),
      falseThrottling: avg("false_throttling_rate", 100),
    };
  });
}

export default function PerformanceChart({ mainRows }) {
  const data = aggregateHeavy(mainRows);

  if (data.length === 0) {
    return (
      <div className="card">
        <h3 style={{ marginTop: 0, color: "var(--dark-ink)" }}>
          Experimental Results (Heavy Workload)
        </h3>
        <p style={{ marginBottom: 0, color: "var(--muted-ink)" }}>
          No benchmark CSV loaded yet. Run <code>bash scripts/run_experiments.sh --main</code> to
          populate policy comparison charts.
        </p>
      </div>
    );
  }

  return (
    <div className="grid-2">
      <div className="card">
        <div style={{ marginBottom: "0.75rem" }}>
          <h3 style={{ margin: 0, fontSize: "1.05rem", color: "var(--dark-ink)" }}>
            Abusive Share (%) &amp; False-Throttling (%)
          </h3>
          <p style={{ margin: "0.2rem 0 0", fontSize: "0.82rem", color: "var(--muted-ink)" }}>
            Heavy workload benchmark averages across 5 scheduling policies
          </p>
        </div>
        <ResponsiveContainer width="100%" height={270}>
          <BarChart data={data}>
            <CartesianGrid strokeDasharray="3 3" stroke="#eedad0" />
            <XAxis dataKey="policy" tick={{ fontSize: 12, fill: "#6d5c54" }} />
            <YAxis tick={{ fontSize: 12, fill: "#6d5c54" }} />
            <Tooltip
              contentStyle={{
                borderRadius: "12px",
                border: "1px solid #eedad0",
                backgroundColor: "#ffffff",
              }}
            />
            <Legend />
            <Bar
              dataKey="abusiveShare"
              name="Abusive Share (%)"
              fill="#B9360B"
              radius={[6, 6, 0, 0]}
            />
            <Bar
              dataKey="falseThrottling"
              name="False Throttling (%)"
              fill="#D97706"
              radius={[6, 6, 0, 0]}
            />
          </BarChart>
        </ResponsiveContainer>
      </div>

      <div className="card">
        <div style={{ marginBottom: "0.75rem" }}>
          <h3 style={{ margin: 0, fontSize: "1.05rem", color: "var(--dark-ink)" }}>
            Median Server Latency (ms)
          </h3>
          <p style={{ margin: "0.2rem 0 0", fontSize: "0.82rem", color: "var(--muted-ink)" }}>
            End-to-end server arrival to worker delivery time under heavy load
          </p>
        </div>
        <ResponsiveContainer width="100%" height={270}>
          <BarChart data={data}>
            <CartesianGrid strokeDasharray="3 3" stroke="#eedad0" />
            <XAxis dataKey="policy" tick={{ fontSize: 12, fill: "#6d5c54" }} />
            <YAxis tick={{ fontSize: 12, fill: "#6d5c54" }} />
            <Tooltip
              contentStyle={{
                borderRadius: "12px",
                border: "1px solid #eedad0",
                backgroundColor: "#ffffff",
              }}
            />
            <Legend />
            <Bar
              dataKey="medianLatency"
              name="Median Latency (ms)"
              fill="#922D0A"
              radius={[6, 6, 0, 0]}
            />
          </BarChart>
        </ResponsiveContainer>
      </div>
    </div>
  );
}
