import React from "react";
import AIStatusCard from "../components/AIStatusCard.jsx";
import DashboardCard from "../components/DashboardCard.jsx";
import LinkitMascot from "../components/LinkitMascot.jsx";
import PerformanceChart from "../components/PerformanceChart.jsx";

export default function Dashboard({ status, experiments }) {
  const online = Boolean(status?.server_online);
  const labelsAvail = Boolean(status?.labels_available);

  const shareText =
    labelsAvail && status?.abusive_service_share != null
      ? `${(Number(status.abusive_service_share) * 100).toFixed(2)}%`
      : "Unavailable";

  const honestText =
    labelsAvail && status?.honest_delivered != null
      ? `${status.honest_delivered} / ${status.abusive_delivered ?? 0}`
      : "Unavailable";

  return (
    <div style={{ display: "grid", gap: "1.25rem" }}>
      {/* Control Center Header */}
      <div className="page-header" style={{ marginBottom: 0 }}>
        <div>
          <h2 className="page-title">Operations Control Center</h2>
          <p className="page-subtitle">
            Live queue telemetry, AI behavioral weights, and multi-policy benchmark analytics.
          </p>
        </div>

        <div style={{ display: "flex", alignItems: "center", gap: "0.75rem" }}>
          <LinkitMascot pose="monitoring" size={76} />
        </div>
      </div>

      {!online ? (
        <div
          className="card"
          style={{
            borderLeft: "4px solid var(--error)",
            background: "var(--error-bg)",
            borderColor: "var(--error-border)",
          }}
        >
          <strong style={{ color: "var(--error)" }}>C Server Offline:</strong> Start{" "}
          <code>./build/linkit_server</code> to stream live runtime counters. Experimental
          benchmark charts below use recorded data from <code>results/metrics.csv</code>.
        </div>
      ) : null}

      {/* Primary KPI Grid */}
      <div className="grid-4">
        <DashboardCard
          title="Connected Clients"
          value={status?.connected_clients ?? 0}
          subtitle={`${status?.registered_clients ?? 0} registered`}
        />
        <DashboardCard
          title="Active Policy"
          value={status?.active_policy || "UNAVAILABLE"}
          subtitle={
            status?.service_cost_us != null
              ? `Service cost: ${status.service_cost_us} us`
              : "Service cost: unavailable"
          }
        />
        <DashboardCard
          title="Queue Depth / Peak"
          value={`${status?.queued_messages ?? 0} / ${status?.peak_queue ?? 0}`}
          subtitle={`Global cap: ${status?.global_capacity ?? 500}`}
        />
        <DashboardCard
          title="Admitted / Delivered"
          value={`${status?.admitted ?? 0} / ${status?.delivered ?? 0}`}
          subtitle={`Dropped: ${status?.dropped_total ?? 0}`}
        />
      </div>

      {/* Latency & Fairness KPI Grid */}
      <div className="grid-4">
        <DashboardCard
          title="Throughput"
          value={`${Number(status?.throughput_msgs_per_s ?? 0).toFixed(2)} msg/s`}
          subtitle="Live server rate"
          accentColor="#922D0A"
        />
        <DashboardCard
          title="Median Latency"
          value={`${Number(status?.median_latency_ms ?? 0).toFixed(2)} ms`}
          subtitle={`Mean queue wait: ${Number(status?.mean_queue_wait_ms ?? 0).toFixed(2)} ms`}
          accentColor="#922D0A"
        />
        <DashboardCard
          title="p95 Latency"
          value={`${Number(status?.p95_latency_ms ?? 0).toFixed(2)} ms`}
          subtitle="Server-side arrival to completion"
          accentColor="#922D0A"
        />
        <DashboardCard
          title="Abusive Share"
          value={shareText}
          subtitle={
            labelsAvail
              ? `Honest / Abusive del: ${honestText}`
              : "No ground-truth labels loaded"
          }
          accentColor="#922D0A"
        />
      </div>

      <AIStatusCard status={status} />
      <PerformanceChart mainRows={experiments?.main || []} />
    </div>
  );
}
