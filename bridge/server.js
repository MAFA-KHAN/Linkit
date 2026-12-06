const fs = require("fs");
const http = require("http");
const net = require("net");
const path = require("path");
const { WebSocketServer } = require("ws");

const ROOT_DIR = path.resolve(__dirname, "..");
const BRIDGE_PORT = Number(process.env.LINKIT_BRIDGE_PORT || 8090);
const TCP_HOST = process.env.LINKIT_SERVER_HOST || "127.0.0.1";
const TCP_PORT = Number(process.env.LINKIT_SERVER_PORT || 8080);

const LIVE_STATUS_PATH = path.join(ROOT_DIR, "logs", "live_status.json");
const MAIN_CSV_PATH = path.join(ROOT_DIR, "results", "metrics.csv");
const SWEEP_CSV_PATH = path.join(ROOT_DIR, "results", "cost_sweep_metrics.csv");
const MODEL_META_PATH = path.join(ROOT_DIR, "ai", "model_metadata.json");
const MODEL_REPORT_PATH = path.join(ROOT_DIR, "results", "model_report.txt");

function readJsonSafe(filePath) {
  try {
    if (!fs.existsSync(filePath)) return null;
    return JSON.parse(fs.readFileSync(filePath, "utf8"));
  } catch {
    return null;
  }
}

function parseCsv(filePath) {
  try {
    if (!fs.existsSync(filePath)) return [];
    const raw = fs.readFileSync(filePath, "utf8").trim();
    if (!raw) return [];
    const lines = raw.split(/\r?\n/);
    const headers = lines[0].split(",");
    return lines.slice(1).map((line) => {
      const vals = line.split(",");
      const obj = {};
      headers.forEach((h, idx) => {
        obj[h] = vals[idx] ?? "";
      });
      return obj;
    });
  } catch {
    return [];
  }
}

function checkTcpAlive(host, port) {
  return new Promise((resolve) => {
    const sock = net.createConnection({ host, port });
    const timer = setTimeout(() => {
      sock.destroy();
      resolve(false);
    }, 350);
    sock.on("connect", () => {
      clearTimeout(timer);
      sock.end();
      resolve(true);
    });
    sock.on("error", () => {
      clearTimeout(timer);
      resolve(false);
    });
  });
}

function sendJson(res, status, data) {
  res.writeHead(status, {
    "Content-Type": "application/json",
    "Access-Control-Allow-Origin": "*",
    "Access-Control-Allow-Methods": "GET, OPTIONS",
    "Access-Control-Allow-Headers": "Content-Type",
  });
  res.end(JSON.stringify(data));
}

const server = http.createServer(async (req, res) => {
  if (req.method === "OPTIONS") {
    res.writeHead(204, {
      "Access-Control-Allow-Origin": "*",
      "Access-Control-Allow-Methods": "GET, OPTIONS",
      "Access-Control-Allow-Headers": "Content-Type",
    });
    res.end();
    return;
  }

  if (req.method === "GET" && req.url === "/api/status") {
    const tcpAlive = await checkTcpAlive(TCP_HOST, TCP_PORT);
    const live = readJsonSafe(LIVE_STATUS_PATH);
    const modelMeta = readJsonSafe(MODEL_META_PATH);

    if (!live || !tcpAlive) {
      return sendJson(res, 200, {
        server_online: tcpAlive,
        snapshot_available: Boolean(live),
        active_policy: live?.active_policy || "UNAVAILABLE",
        service_cost_us: live?.service_cost_us ?? null,
        connected_clients: tcpAlive ? live?.connected_clients ?? 0 : 0,
        registered_clients: tcpAlive ? live?.registered_clients ?? 0 : 0,
        queued_messages: tcpAlive ? live?.queued_messages ?? 0 : 0,
        peak_queue: live?.peak_queue ?? 0,
        admitted: live?.admitted ?? 0,
        delivered: live?.delivered ?? 0,
        failed: live?.failed ?? 0,
        dropped_total: live?.dropped_total ?? 0,
        throughput_msgs_per_s: live?.throughput_msgs_per_s ?? 0,
        median_latency_ms: live?.median_latency_ms ?? 0,
        p95_latency_ms: live?.p95_latency_ms ?? 0,
        mean_queue_wait_ms: live?.mean_queue_wait_ms ?? 0,
        labels_available: live?.labels_available ?? false,
        honest_delivered: live?.honest_delivered ?? null,
        abusive_delivered: live?.abusive_delivered ?? null,
        abusive_service_share: live?.abusive_service_share ?? null,
        model_available: Boolean(modelMeta),
        cold_start_prob: modelMeta?.cold_start_prob ?? null,
        cold_start_weight: modelMeta?.cold_start_weight ?? null,
        clients: tcpAlive ? live?.clients || [] : [],
        note: tcpAlive
          ? "Server online"
          : "C server is not running on port " + TCP_PORT,
      });
    }

    return sendJson(res, 200, {
      server_online: true,
      snapshot_available: true,
      ...live,
    });
  }

  if (req.method === "GET" && req.url === "/api/experiments") {
    const mainRows = parseCsv(MAIN_CSV_PATH);
    const sweepRows = parseCsv(SWEEP_CSV_PATH);
    const modelMeta = readJsonSafe(MODEL_META_PATH);
    const modelReport = fs.existsSync(MODEL_REPORT_PATH)
      ? fs.readFileSync(MODEL_REPORT_PATH, "utf8")
      : null;

    return sendJson(res, 200, {
      main: mainRows,
      cost_sweep: sweepRows,
      model_metadata: modelMeta,
      model_report: modelReport,
    });
  }

  sendJson(res, 404, { error: "Not found" });
});

// Pure TCP-to-WebSocket chat proxy (never switches scheduling policies!)
const wss = new WebSocketServer({ server, path: "/ws" });

wss.on("connection", (ws) => {
  const tcp = net.createConnection({ host: TCP_HOST, port: TCP_PORT });
  let buffer = "";

  tcp.on("data", (chunk) => {
    buffer += chunk.toString("utf8");
    const parts = buffer.split("\n");
    buffer = parts.pop() ?? "";
    for (const raw of parts) {
      const line = raw.replace(/\r$/, "");
      if (line && ws.readyState === ws.OPEN) {
        ws.send(JSON.stringify({ type: "line", line }));
      }
    }
  });

  tcp.on("error", (err) => {
    if (ws.readyState === ws.OPEN) {
      ws.send(JSON.stringify({ type: "error", message: err.message }));
      ws.close();
    }
  });

  tcp.on("close", () => {
    if (ws.readyState === ws.OPEN) {
      ws.send(JSON.stringify({ type: "closed" }));
      ws.close();
    }
  });

  ws.on("message", (msg) => {
    try {
      const payload = JSON.parse(msg.toString("utf8"));
      if (typeof payload.command === "string" && !tcp.destroyed) {
        // Only allow standard chat protocol commands over TCP socket
        const cmd = payload.command.replace(/[\r\n]/g, "").trim();
        if (
          cmd.startsWith("REGISTER ") ||
          cmd.startsWith("ALL ") ||
          cmd.startsWith("MSG ") ||
          cmd === "USERS" ||
          cmd === "QUIT"
        ) {
          tcp.write(cmd + "\n");
        }
      }
    } catch {
      // Ignore malformed WebSocket JSON
    }
  });

  ws.on("close", () => {
    if (!tcp.destroyed) {
      tcp.write("QUIT\n");
      tcp.end();
    }
  });
});

server.listen(BRIDGE_PORT, "127.0.0.1", () => {
  console.log(
    `[BRIDGE] Listening on http://127.0.0.1:${BRIDGE_PORT} -> TCP ${TCP_HOST}:${TCP_PORT}`
  );
});
