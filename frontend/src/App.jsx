import React, { useEffect, useState } from "react";
import Footer from "./components/Footer.jsx";
import Navbar from "./components/Navbar.jsx";
import Sidebar from "./components/Sidebar.jsx";
import Toast from "./components/Toast.jsx";
import About from "./pages/About.jsx";
import Chat from "./pages/Chat.jsx";
import Dashboard from "./pages/Dashboard.jsx";
import Home from "./pages/Home.jsx";
import Policies from "./pages/Policies.jsx";

const VALID_PAGES = ["home", "chat", "dashboard", "policies", "about"];

function pageFromLocation() {
  const seg = window.location.pathname.replace(/^\/+|\/+$/g, "").toLowerCase();
  return VALID_PAGES.includes(seg) ? seg : "home";
}

export default function App() {
  const [page, setPage] = useState(pageFromLocation);
  const [sidebarOpen, setSidebarOpen] = useState(false);
  const [status, setStatus] = useState(null);
  const [experiments, setExperiments] = useState({ main: [], cost_sweep: [] });
  const [toast, setToast] = useState("");

  const showToast = (msg) => {
    setToast(msg);
    setTimeout(() => setToast(""), 3500);
  };

  const navigate = (nextPage) => {
    const target = VALID_PAGES.includes(nextPage) ? nextPage : "home";
    setPage(target);
    setSidebarOpen(false);
    const nextPath = `/${target}`;
    if (window.location.pathname !== nextPath) {
      window.history.pushState({ page: target }, "", nextPath);
    }
  };

  useEffect(() => {
    const onPopState = () => {
      setPage(pageFromLocation());
    };
    window.addEventListener("popstate", onPopState);
    return () => window.removeEventListener("popstate", onPopState);
  }, []);

  useEffect(() => {
    let active = true;
    const poll = async () => {
      try {
        const res = await fetch("/api/status");
        if (!res.ok) return;
        const data = await res.json();
        if (active) setStatus(data);
      } catch {
        if (active) setStatus((prev) => ({ ...(prev || {}), server_online: false }));
      }
    };
    poll();
    const timer = setInterval(poll, 1500);
    return () => {
      active = false;
      clearInterval(timer);
    };
  }, []);

  useEffect(() => {
    fetch("/api/experiments")
      .then((r) => (r.ok ? r.json() : null))
      .then((d) => {
        if (d) setExperiments(d);
      })
      .catch(() => {});
  }, []);

  return (
    <div className="app-shell">
      <Navbar
        status={status}
        onNavigate={navigate}
        onToggleMenu={() => setSidebarOpen((v) => !v)}
      />

      <div className="layout-body">
        <Sidebar
          activePage={page}
          onNavigate={navigate}
          open={sidebarOpen}
        />

        <main className="main-content">
          {page === "home" ? <Home status={status} onNavigate={navigate} /> : null}
          {page === "dashboard" ? <Dashboard status={status} experiments={experiments} /> : null}
          <div style={{ display: page === "chat" ? "block" : "none" }}>
            <Chat onToast={showToast} />
          </div>
          {page === "policies" ? <Policies status={status} /> : null}
          {page === "about" ? <About /> : null}
        </main>
      </div>

      <Footer />
      <Toast message={toast} />
    </div>
  );
}
