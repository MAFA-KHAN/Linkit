import React, { useState } from "react";

export default function MessageInput({ disabled, target, onTargetChange, users, onSend }) {
  const [text, setText] = useState("");

  function submit(e) {
    e.preventDefault();
    const trimmed = text.trim();
    if (!trimmed) return;
    onSend(trimmed);
    setText("");
  }

  return (
    <form
      onSubmit={submit}
      style={{
        display: "grid",
        gridTemplateColumns: "155px 1fr auto",
        gap: "0.6rem",
        alignItems: "center",
      }}
    >
      <select
        className="select"
        value={target}
        onChange={(e) => onTargetChange(e.target.value)}
        disabled={disabled}
        aria-label="Message recipient"
      >
        <option value="ALL">Broadcast (ALL)</option>
        {users.map((u) => (
          <option key={u} value={u}>
            DM: {u}
          </option>
        ))}
      </select>

      <input
        className="input"
        type="text"
        placeholder={
          disabled ? "Connect first to send messages..." : "Type a message to send via TCP..."
        }
        value={text}
        onChange={(e) => setText(e.target.value)}
        disabled={disabled}
      />

      <button className="btn btn-primary" type="submit" disabled={disabled || !text.trim()}>
        Send
      </button>
    </form>
  );
}
