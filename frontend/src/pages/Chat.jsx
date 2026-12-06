import React, { useEffect, useRef, useState } from "react";
import ChatWindow from "../components/ChatWindow.jsx";
import UserList from "../components/UserList.jsx";

function formatTime() {
  return new Date().toLocaleTimeString([], {
    hour: "2-digit",
    minute: "2-digit",
    second: "2-digit",
  });
}

export default function Chat({ onToast }) {
  const [usernameInput, setUsernameInput] = useState("");
  const [currentUser, setCurrentUser] = useState("");
  const [connStatus, setConnStatus] = useState("Disconnected");
  const [users, setUsers] = useState([]);
  const [target, setTarget] = useState("ALL");
  const [messages, setMessages] = useState([]);
  const wsRef = useRef(null);
  const idRef = useRef(1);

  const connected = connStatus === "Connected";

  const pushMsg = (kind, sender, text) => {
    setMessages((prev) => [
      ...prev,
      { id: idRef.current++, kind, sender, text, timestamp: formatTime() },
    ]);
  };

  useEffect(() => {
    return () => {
      if (wsRef.current) {
        wsRef.current.close();
      }
    };
  }, []);

  const handleConnect = (e) => {
    e.preventDefault();
    const uname = usernameInput.trim();
    if (!uname) return;

    if (wsRef.current) {
      wsRef.current.close();
      wsRef.current = null;
    }

    setConnStatus("Connecting");
    const proto = window.location.protocol === "https:" ? "wss:" : "ws:";
    const ws = new WebSocket(`${proto}//${window.location.host}/ws`);
    wsRef.current = ws;

    ws.onopen = () => {
      ws.send(JSON.stringify({ command: `REGISTER ${uname}` }));
    };

    ws.onmessage = (evt) => {
      const payload = JSON.parse(evt.data);
      if (payload.type === "error") {
        setConnStatus("Connection Error");
        onToast?.(`Bridge error: ${payload.message}`);
        return;
      }
      if (payload.type === "closed") {
        setConnStatus("Disconnected");
        setCurrentUser("");
        setUsers([]);
        pushMsg("system", "Server", "Disconnected from LINKIT server.");
        return;
      }

      const line = payload.line || "";
      if (line.startsWith("OK Registered as ")) {
        const regName = line.replace("OK Registered as ", "").trim();
        setConnStatus("Connected");
        setCurrentUser(regName);
        pushMsg("system", "Server", `Registered as ${regName}`);
        ws.send(JSON.stringify({ command: "USERS" }));
      } else if (line.startsWith("USERS ")) {
        const list = line
          .slice(6)
          .split(",")
          .map((s) => s.trim())
          .filter(Boolean);
        setUsers(list);
      } else if (line.startsWith("CHAT ")) {
        const rest = line.slice(5);
        const sp = rest.indexOf(" ");
        if (sp > 0) {
          pushMsg("other", `${rest.slice(0, sp)} (public)`, rest.slice(sp + 1));
        }
      } else if (line.startsWith("PM ")) {
        const rest = line.slice(3);
        const sp = rest.indexOf(" ");
        if (sp > 0) {
          pushMsg("private", `Private from ${rest.slice(0, sp)}`, rest.slice(sp + 1));
        }
      } else if (line.startsWith("ERR ")) {
        const errText = line.slice(4);
        if (!connected && errText.toLowerCase().includes("register")) {
          setConnStatus("Connection Error");
        }
        pushMsg("system", "Error", errText);
        onToast?.(errText);
      } else if (line.startsWith("INFO ")) {
        pushMsg("system", "Server", line.slice(5));
      } else if (line.startsWith("OK Queued ")) {
        // Queued acknowledgment handled by live server stream
      } else if (line.startsWith("OK ")) {
        pushMsg("system", "Server", line.slice(3));
      }
    };

    ws.onerror = () => {
      setConnStatus("Connection Error");
      onToast?.("Could not connect to bridge/server. Ensure linkit_server and bridge are running.");
    };
  };

  const handleDisconnect = () => {
    if (wsRef.current) {
      if (wsRef.current.readyState === WebSocket.OPEN) {
        wsRef.current.send(JSON.stringify({ command: "QUIT" }));
      }
      wsRef.current.close();
      wsRef.current = null;
    }
    setConnStatus("Disconnected");
    setCurrentUser("");
    setUsers([]);
  };

  const handleSend = (text) => {
    if (!wsRef.current || wsRef.current.readyState !== WebSocket.OPEN || !connected) return;
    const rawCommand = target === "ALL" ? `ALL ${text}` : `MSG ${target} ${text}`;
    wsRef.current.send(JSON.stringify({ command: rawCommand }));
    pushMsg(
      target === "ALL" ? "self" : "private",
      target === "ALL" ? `${currentUser} (you)` : `${currentUser} -> ${target}`,
      text
    );
  };

  const handleRefreshUsers = () => {
    if (wsRef.current && wsRef.current.readyState === WebSocket.OPEN) {
      wsRef.current.send(JSON.stringify({ command: "USERS" }));
    }
  };

  const statusPillClass =
    connStatus === "Connected"
      ? "pill-online"
      : connStatus === "Connecting"
        ? "pill-warning"
        : connStatus === "Connection Error"
          ? "pill-offline"
          : "";

  return (
    <div style={{ display: "grid", gap: "1.15rem" }}>
      <div className="page-header" style={{ marginBottom: 0 }}>
        <div>
          <h2 className="page-title">Live Chat Workspace</h2>
          <p className="page-subtitle">
            Real-time WebSocket-to-TCP messaging session connected directly to the C server.
          </p>
        </div>

        <span className={`pill ${statusPillClass}`}>
          <span className={`dot ${connected ? "dot-pulse" : ""}`} />
          {connStatus}
        </span>
      </div>

      <div className="chat-workspace">
        <div className="chat-side-stack">
          {/* Connection Panel */}
          <div className="card">
            <h3 style={{ margin: "0 0 0.75rem", fontSize: "1rem", color: "var(--dark-ink)" }}>
              Session Setup
            </h3>

            {!connected ? (
              <form onSubmit={handleConnect} style={{ display: "grid", gap: "0.75rem" }}>
                <div>
                  <label
                    htmlFor="chat-username"
                    style={{
                      display: "block",
                      fontSize: "0.78rem",
                      fontWeight: 700,
                      color: "var(--muted-ink)",
                      marginBottom: "0.35rem",
                    }}
                  >
                    Username
                  </label>
                  <input
                    id="chat-username"
                    className="input"
                    placeholder="Enter username (e.g. Alice)"
                    value={usernameInput}
                    onChange={(e) => setUsernameInput(e.target.value)}
                    disabled={connStatus === "Connecting"}
                  />
                </div>

                <button
                  type="submit"
                  className="btn btn-primary"
                  disabled={connStatus === "Connecting" || !usernameInput.trim()}
                >
                  {connStatus === "Connecting" ? "Connecting..." : "Connect to Server"}
                </button>

                <p style={{ margin: 0, fontSize: "0.78rem", color: "var(--muted-ink)" }}>
                  Proxies directly to <code>linkit_server</code> over TCP via{" "}
                  <code>bridge/server.js</code>.
                </p>
              </form>
            ) : (
              <div style={{ display: "grid", gap: "0.75rem" }}>
                <div
                  style={{
                    padding: "0.7rem 0.85rem",
                    borderRadius: "11px",
                    background: "var(--soft-peach)",
                    border: "1px solid var(--peach-border)",
                    fontSize: "0.88rem",
                  }}
                >
                  Signed in as <strong style={{ color: "var(--deep-rust)" }}>{currentUser}</strong>
                </div>

                <button type="button" className="btn btn-secondary" onClick={handleDisconnect}>
                  Disconnect Session
                </button>
              </div>
            )}
          </div>

          <UserList
            users={users}
            currentUser={currentUser}
            target={target}
            onSelectTarget={setTarget}
            onRefresh={handleRefreshUsers}
          />
        </div>

        <ChatWindow
          messages={messages}
          connected={connected}
          username={currentUser}
          target={target}
          onTargetChange={setTarget}
          users={users}
          onSend={handleSend}
        />
      </div>
    </div>
  );
}
