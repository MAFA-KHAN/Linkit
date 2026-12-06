import React from "react";

/**
 * Official LINKIT Soft-3D Robot Mascot.
 * Consistent ivory-white & terracotta-orange character with contextual expressions:
 *   pose = "welcome" | "listening" | "monitoring" | "pointing" | "explainer"
 */
export default function LinkitMascot({ pose = "welcome", size = 180 }) {
  const isListening = pose === "listening";
  const isMonitoring = pose === "monitoring";
  const isPointing = pose === "pointing";
  const isExplainer = pose === "explainer";

  return (
    <svg
      width={size}
      height={size}
      viewBox="0 0 220 220"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
      role="img"
      aria-label={`LINKIT mascot (${pose})`}
      className="mascot-float"
    >
      <defs>
        <radialGradient id="lkBodyGrad" cx="38%" cy="30%" r="70%">
          <stop offset="0%" stopColor="#FFFFFF" />
          <stop offset="65%" stopColor="#FFF5EE" />
          <stop offset="100%" stopColor="#F4DCD0" />
        </radialGradient>
        <linearGradient id="lkEarGrad" x1="0" y1="0" x2="1" y2="1">
          <stop offset="0%" stopColor="#D64917" />
          <stop offset="100%" stopColor="#922D0A" />
        </linearGradient>
        <linearGradient id="lkVisorGrad" x1="0" y1="0" x2="0" y2="1">
          <stop offset="0%" stopColor="#2F2520" />
          <stop offset="100%" stopColor="#1B1411" />
        </linearGradient>
        <filter id="lkSoftShadow" x="-15%" y="-15%" width="130%" height="135%">
          <feDropShadow dx="0" dy="10" stdDeviation="8" floodColor="#922D0A" floodOpacity="0.16" />
        </filter>
      </defs>

      {/* Soft ground shadow */}
      <ellipse cx="110" cy="204" rx="52" ry="8" fill="#B9360B" fillOpacity="0.12" />

      {/* Antenna */}
      <line x1="110" y1="22" x2="110" y2="38" stroke="#922D0A" strokeWidth="5" strokeLinecap="round" />
      <circle cx="110" cy="18" r="7" fill="url(#lkEarGrad)" />
      <circle cx="108" cy="16" r="2.2" fill="#FFF8F4" fillOpacity="0.85" />

      {/* Terracotta Ear Panels */}
      <rect x="34" y="64" width="16" height="40" rx="8" fill="url(#lkEarGrad)" />
      <rect x="170" y="64" width="16" height="40" rx="8" fill="url(#lkEarGrad)" />
      {isListening && (
        <>
          <path d="M24 72 C18 80, 18 88, 24 96" stroke="#B9360B" strokeWidth="3" strokeLinecap="round" />
          <path d="M196 72 C202 80, 202 88, 196 96" stroke="#B9360B" strokeWidth="3" strokeLinecap="round" />
        </>
      )}

      {/* Head */}
      <g filter="url(#lkSoftShadow)">
        <rect x="46" y="36" width="128" height="92" rx="34" fill="url(#lkBodyGrad)" stroke="#EEDAD0" strokeWidth="2" />
      </g>

      {/* Dark Digital Face Visor */}
      <rect x="60" y="52" width="100" height="58" rx="22" fill="url(#lkVisorGrad)" />

      {/* Contextual Eyes & Expression */}
      {isMonitoring ? (
        <>
          <rect x="78" y="72" width="18" height="10" rx="5" fill="#FCE8DD" />
          <rect x="124" y="72" width="18" height="10" rx="5" fill="#FCE8DD" />
          <rect x="97" y="92" width="26" height="4" rx="2" fill="#E86F2C" />
        </>
      ) : isListening ? (
        <>
          <circle cx="88" cy="77" r="8" fill="#FCE8DD" />
          <circle cx="132" cy="77" r="8" fill="#FCE8DD" />
          <circle cx="90" cy="75" r="2.5" fill="#B9360B" />
          <circle cx="134" cy="75" r="2.5" fill="#B9360B" />
          <path d="M102 92 Q110 97 118 92" stroke="#FCE8DD" strokeWidth="3" strokeLinecap="round" fill="none" />
        </>
      ) : (
        <>
          <ellipse cx="88" cy="76" rx="8" ry="10" fill="#FCE8DD" />
          <ellipse cx="132" cy="76" rx="8" ry="10" fill="#FCE8DD" />
          <circle cx="86" cy="73" r="2.6" fill="#FFFFFF" />
          <circle cx="130" cy="73" r="2.6" fill="#FFFFFF" />
          <path d="M98 92 Q110 100 122 92" stroke="#FCE8DD" strokeWidth="3" strokeLinecap="round" fill="none" />
        </>
      )}

      {/* Body Torso */}
      <g filter="url(#lkSoftShadow)">
        <rect x="64" y="132" width="92" height="60" rx="24" fill="url(#lkBodyGrad)" stroke="#EEDAD0" strokeWidth="2" />
      </g>

      {/* Left Arm (waving on welcome, pointing on policies) */}
      {pose === "welcome" ? (
        <path d="M64 148 C42 138, 36 118, 44 108" stroke="url(#lkBodyGrad)" strokeWidth="14" strokeLinecap="round" />
      ) : isPointing ? (
        <path d="M64 152 L32 142" stroke="url(#lkBodyGrad)" strokeWidth="14" strokeLinecap="round" />
      ) : (
        <rect x="46" y="140" width="14" height="36" rx="7" fill="url(#lkBodyGrad)" stroke="#EEDAD0" strokeWidth="1.5" />
      )}

      {/* Right Arm (pointing/explaining gesture) */}
      {isPointing ? (
        <path d="M156 150 L190 132" stroke="url(#lkEarGrad)" strokeWidth="13" strokeLinecap="round" />
      ) : isExplainer ? (
        <path d="M156 150 C174 144, 182 130, 178 120" stroke="url(#lkBodyGrad)" strokeWidth="14" strokeLinecap="round" />
      ) : (
        <rect x="160" y="140" width="14" height="36" rx="7" fill="url(#lkBodyGrad)" stroke="#EEDAD0" strokeWidth="1.5" />
      )}

      {/* Chest LINKIT Emblem */}
      <rect x="92" y="148" width="36" height="24" rx="8" fill="url(#lkEarGrad)" />
      <text
        x="110"
        y="164"
        textAnchor="middle"
        fill="#FFFFFF"
        fontSize="11"
        fontWeight="800"
        fontFamily="Manrope, Inter, sans-serif"
      >
        LK
      </text>
    </svg>
  );
}
