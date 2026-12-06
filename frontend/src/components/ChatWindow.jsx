import React, { useEffect, useRef } from "react";
import LinkitMascot from "./LinkitMascot.jsx";
import MessageBubble from "./MessageBubble.jsx";
import MessageInput from "./MessageInput.jsx";

export default function ChatWindow({
  messages,
  connected,
  username,
  target,
  onTargetChange,
  users,
  onSend,
}) {
  const scrollRef = useRef(null);

  useEffect(() => {
    if (scrollRef.current) {
      scrollRef.current.scrollTop = scrollRef.current.scrollHeight;
    }
  }, [messages]);

  return (
    <div className="card chat-panel">
      <div
        style={{
          display: "flex",
          justifyContent: "space-between",
          alignItems: "center",
          gap: "0.75rem",
          marginBottom: "0.75rem",
          flexWrap: "wrap",
        }}
      >
        <div>
          <h3 style={{ margin: 0, fontSize: "1.05rem", color: "var(--dark-ink)" }}>
            Live Message Stream
          </h3>
          <span style={{ fontSize: "0.8rem", color: "var(--muted-ink)" }}>
            {connected
              ? `Signed in as ${username} · Target: ${target === "ALL" ? "Public Broadcast" : `DM -> ${target}`}`
              : "Connect a session on the left to start sending messages"}
          </span>
        </div>

        <span className={`pill ${connected ? "pill-online" : "pill-warning"}`}>
          <span className="dot" />
          {connected ? "Session Active" : "Not Connected"}
        </span>
      </div>

      <div className="chat-messages" ref={scrollRef}>
        {messages.length === 0 ? (
          <div className="chat-empty">
            <LinkitMascot pose="listening" size={125} />
            <h4 style={{ margin: "0.35rem 0 0.25rem", fontSize: "1.05rem", color: "var(--dark-ink)" }}>
              Your conversation starts here.
            </h4>
            <p style={{ margin: 0, fontSize: "0.86rem", color: "var(--muted-ink)" }}>
              Connect with a username to join the LINKIT chat server.
            </p>
          </div>
        ) : (
          messages.map((m) => <MessageBubble key={m.id} msg={m} />)
        )}
      </div>

      <MessageInput
        disabled={!connected}
        target={target}
        onTargetChange={onTargetChange}
        users={users}
        onSend={onSend}
      />
    </div>
  );
}
