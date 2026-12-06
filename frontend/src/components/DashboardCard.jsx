import React from "react";

export default function DashboardCard({ title, value, subtitle, accentColor }) {
  return (
    <div
      className="stat-card card-hover"
      style={accentColor ? { borderTopColor: accentColor } : undefined}
    >
      <div className="stat-top">
        <span className="stat-title">{title}</span>
      </div>
      <div className="stat-value tabular">{value}</div>
      {subtitle ? <div className="stat-sub">{subtitle}</div> : null}
    </div>
  );
}
