# LINKIT TCP Chat Protocol Specification

LINKIT uses a simple, line-oriented UTF-8/ASCII text protocol over TCP.  
Every request and response is terminated by a newline character (`\n`). Incoming `\r\n` endings are also accepted and stripped.

- **Maximum incoming line length:** `2047` bytes (excluding `\n`; lines >= `2048` bytes are drained and rejected with `ERR Line too long`).
- **Maximum message content length:** Configured by `MAX_MESSAGE_LENGTH` in `config/server.conf` (default `1024` bytes).

---

## 1. Connection & Registration

When a client opens a TCP connection, the server greets it with:

```text
INFO Welcome to LINKIT. Please register with: REGISTER <username>
```

Before sending chat messages or requesting online users, the client must register a unique username:

```text
REGISTER <username>
```

### Username Validation Rules
- Length: `1` to `32` characters.
- Allowed characters: ASCII letters (`A-Z`, `a-z`), digits (`0-9`), underscore (`_`), and hyphen (`-`).
- Must be unique among currently connected, registered clients.

### Server Responses
- Success:
  ```text
  OK Registered as <username>
  ```
- Invalid format:
  ```text
  ERR Invalid username (1-32 chars: letters, digits, _, -)
  ```
- Already taken:
  ```text
  ERR Username already in use
  ```
- Already registered on this connection:
  ```text
  ERR Already registered as <username>
  ```

---

## 2. Public Messages

Broadcasts a message to all other currently registered clients:

```text
ALL <message>
```

### Message Validation Rules
- Length: `1` to `MAX_MESSAGE_LENGTH` (default `1024` bytes).
- Must contain at least one non-whitespace character.
- Must not contain embedded `\r`, `\n`, `\0`, or non-tab ASCII control characters (`< 32`).

### Server Responses
- To sender:
  ```text
  OK Delivered #<message_id> to <recipient_count> recipients
  ```
- To each other registered client:
  ```text
  CHAT <sender> <message>
  ```

---

## 3. Private Messages

Sends a message to one specific online client:

```text
MSG <recipient> <message>
```

### Server Responses
- If `<recipient>` is online:
  - To sender:
    ```text
    OK Private message #<message_id> sent to <recipient>
    ```
  - To recipient:
    ```text
    PM <sender> <message>
    ```
- If `<recipient>` is not online:
  ```text
  ERR User '<recipient>' is not online
  ```

---

## 4. Online User List

Requests a comma-separated list of currently registered usernames:

```text
USERS
```

### Server Response
```text
USERS <user1>,<user2>,...
```

---

## 5. Error Responses

Unrecognized commands, commands sent before registration, malformed arguments, or oversized messages receive an `ERR` response without closing the connection:

```text
ERR <reason>
```

Common error responses:
- `ERR Please register first using REGISTER <username>`
- `ERR Usage: REGISTER <username>`
- `ERR Usage: ALL <message>`
- `ERR Usage: MSG <username> <message>`
- `ERR Invalid message content or length limit exceeded`
- `ERR Line too long`
- `ERR Unknown or malformed command`
- `ERR Server is at maximum client capacity` (sent immediately before closing if `MAX_CLIENTS` is reached)

---

## 6. Disconnect Behavior

### Graceful Disconnect
Client sends:
```text
QUIT
```
Server replies:
```text
OK Goodbye
```
and closes the socket, removes the client slot, frees the username for reuse, and joins/cleans up the slot safely.

### Abrupt Disconnect / Network Drop
If a client closes the TCP connection without sending `QUIT` (e.g. `Ctrl+C` or socket drop), `recv()` returns `0` or an error. The reader thread immediately removes the client from the active table, closes the file descriptor after any in-flight sends complete, and frees the username for reconnection.

### Server Shutdown (`SIGINT` / `SIGTERM`)
The server stops accepting new connections, calls `shutdown(..., SHUT_RDWR)` on active client sockets, joins all reader threads cleanly, destroys synchronization primitives, and exits cleanly.
