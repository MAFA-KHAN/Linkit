import React from "react";

export default function MessageBubble({ msg }) {
  const cls =
    msg.kind === "system"
      ? "bubble system"
      : msg.kind === "self"
        ? "bubble self"
        : msg.kind === "private"
          ? "bubble private"
          : "bubble";

  return (
    <div className={cls}>
      <div className="bubble-head">
        <span>{msg.sender || "Server"}</span>
        {msg.timestamp ? <span className="bubble-time tabular">{msg.timestamp}</span> : null}
      </div>
      <div style={{ whiteSpace: "pre-wrap", wordBreak: "break-word" }}>{msg.text}</div>
    </div>
  );
}
