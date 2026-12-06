import React from "react";

export default function Navbar({ status, onNavigate, onToggleMenu }) {
  const online = Boolean(status?.server_online);
  const policy = status?.active_policy || "UNAVAILABLE";

  return (
    <header className="navbar">
      <div className="navbar-left">
        <button
          type="button"
          className="menu-toggle"
          aria-label="Toggle navigation"
          onClick={onToggleMenu}
        >
          <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2">
            <line x1="3" y1="6" x2="21" y2="6" />
            <line x1="3" y1="12" x2="21" y2="12" />
            <line x1="3" y1="18" x2="21" y2="18" />
          </svg>
        </button>

        <div className="brand" onClick={() => onNavigate("home")}>
          <div className="brand-mark">LK</div>
          <div>
            <h1 className="brand-title">LINKIT</h1>
            <p className="brand-sub">Intelligent Messaging &amp; Fair Scheduling</p>
          </div>
        </div>
      </div>

      <div className="nav-status">
        <span className={`pill ${online ? "pill-online" : "pill-offline"}`}>
          <span className={`dot ${online ? "dot-pulse" : ""}`} />
          {online ? "Server Online" : "Server Offline"}
        </span>
        <span className="pill pill-policy">
          Active Policy: <strong className="tabular">{policy}</strong>
        </span>
      </div>
    </header>
  );
}
