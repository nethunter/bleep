const clamp = (value, min, max) => Math.max(min, Math.min(max, value));
const clamp01 = (value) => clamp(value, 0, 1);
const lerp = (a, b, t) => a + (b - a) * t;

const params = new URLSearchParams(window.location.search);
const isScreenshot = params.get("screenshot") === "1";
const forcedReducedMotion = params.get("reducedMotion") === "1";
const rawP = params.get("p");
const forcedP =
  rawP !== null && rawP !== "" && Number.isFinite(Number(rawP))
    ? clamp01(Number(rawP))
    : null;

document.documentElement.classList.add("js");
if (isScreenshot) document.documentElement.classList.add("is-screenshot");
if (forcedReducedMotion) document.documentElement.classList.add("reduced-motion");

const motionMedia = window.matchMedia("(prefers-reduced-motion: reduce)");
const finePointerMedia = window.matchMedia("(pointer: fine)");

const isReducedMotion = () => forcedReducedMotion || motionMedia.matches;
const canUsePointerParallax = () =>
  finePointerMedia.matches && !isReducedMotion() && !isScreenshot;
const isPortraitMobile = () => window.innerWidth < window.innerHeight;

const stageLoader = document.getElementById("stage-loader");
const headerEl = document.getElementById("site-header");
const brandButtonEl = document.querySelector("[data-scroll-top]");
const desktopTocEl = document.querySelector("[data-desktop-toc]");
const tocIndicatorEl = document.querySelector("[data-toc-indicator]");
const desktopTocItems = [...document.querySelectorAll(".desktop-toc-link")];
const scrollCueEl = document.querySelector("[data-scroll-cue]");
const tocWrapEl = document.querySelector("[data-toc-wrap]");
const tocToggleEl = document.querySelector("[data-toc-toggle]");
const tocPanelEl = document.querySelector("[data-toc-panel]");
const tocProgressEl = document.querySelector("[data-toc-progress]");
const tocSceneItems = [...document.querySelectorAll("[data-toc-scene]")];
const tocSectionItems = [...document.querySelectorAll(".toc-panel [data-toc-section]")];
const scrollTrack = document.getElementById("scroll-track");
const coverLogoEl = document.querySelector("[data-cover-logo]");
const coverTitleEl = document.querySelector("[data-cover-title]");
const hubVeilEl = document.querySelector("[data-hub-veil]");
const hubParallaxEls = [...document.querySelectorAll("[data-hub-parallax]")];

const tocAnchorTargets = [
  { id: "demo-sequence", section: "demo-sequence" },
  { id: "demo-hardware", section: "demo-hardware" },
  { id: "demo-light", section: "demo-light" },
  { id: "problem-solution", section: "problem-solution" },
  { id: "supported-gear", section: "supported-gear" },
  { id: "compatibility-matrix", section: "supported-gear" },
  { id: "contribute-build", section: "contribute-build" },
  { id: "faq", section: "faq" },
]
  .map((item) => ({ ...item, el: document.getElementById(item.id) }))
  .filter((item) => item.el);

const HUB_BAND_DEFS = [
  { id: "demo-sequence", sceneId: 5 },
  { id: "demo-light", sceneId: 3 },
  { id: "problem-solution", sceneId: 2 },
  { id: "supported-gear", sceneId: 4 },
  { id: "contribute-build", sceneId: 6 },
];
const HUB_SCENE_IDS = [2, 3, 4, 5, 6];

const sceneGroups = new Map();
document.querySelectorAll(".scene-group[data-scene]").forEach((group) => {
  sceneGroups.set(Number(group.dataset.scene), group);
});

const layers = new Map();
document.querySelectorAll("[data-layer]").forEach((img) => {
  layers.set(img.dataset.layer, img);
});

function setVisible(el, active) {
  if (!el) return;
  el.classList.toggle("is-active", active);
}

function setLayerVisibility(name, visible) {
  const el = layers.get(name);
  if (!el) return;
  el.style.visibility = visible ? "" : "hidden";
}

// Asymmetric edge-clamp keeps cut borders offscreen while allowing outward tucking.
function clampAnchor(tx, ty, anchor) {
  const buf = 1.4;
  switch (anchor) {
    case "left":
      return [Math.min(tx, buf), clamp(ty, -buf, buf)];
    case "right":
      return [Math.max(tx, -buf), clamp(ty, -buf, buf)];
    case "top":
      return [clamp(tx, -buf, buf), Math.min(ty, buf)];
    case "bottom":
      return [clamp(tx, -buf, buf), Math.max(ty, -buf)];
    case "bottom-left":
      return [Math.min(tx, buf), Math.max(ty, -buf)];
    case "bottom-right":
      return [Math.max(tx, -buf), Math.max(ty, -buf)];
    case "top-left":
      return [Math.min(tx, buf), Math.min(ty, buf)];
    case "top-right":
      return [Math.max(tx, -buf), Math.min(ty, buf)];
    case "frame":
      return [clamp(tx, -buf, buf), clamp(ty, -buf, buf)];
    default:
      return [tx, ty];
  }
}

function applyLayerTransform(
  name,
  tx,
  ty,
  scale = 1,
  anchor = "none",
  blurPx = 0,
  panX = 0,
) {
  const el = layers.get(name);
  if (!el) return;
  const [cx, cy] = clampAnchor(tx, ty, anchor);
  el.style.transform = `translate3d(${(cx + panX).toFixed(3)}%, ${cy.toFixed(3)}%, 0) scale(${scale.toFixed(4)})`;
  if (blurPx > 0.05) {
    el.style.filter = `blur(${blurPx.toFixed(2)}px)`;
  } else if (el.style.filter && el.style.filter !== "none") {
    el.style.filter = "none";
  }
}

function clearClip(group) {
  if (!group) return;
  if (group.style.clipPath) group.style.clipPath = "";
}

const pointerState = { targetX: 0, targetY: 0, x: 0, y: 0 };
let currentP = 0;
let rafId = 0;
let syncSeqPanHook = null;

const productHubEl = document.getElementById("product-hub");
const stage16x9El = document.getElementById("stage-16x9");
const demoSeqEl = document.getElementById("demo-sequence");
let cachedTrackSpan = 1;
let cachedDemoSeqTop = 1;
let cachedDocScrollable = 1;
let cachedHubRange = 1;
let cachedViewportW = window.innerWidth || 1440;
let cachedViewportH = window.innerHeight || 900;
let cachedStageWidth = cachedViewportW;
let lastViewportWidth = window.innerWidth || 1440;
let cachedHubBands = [];
let cachedTocMetrics = [];

const smoothstep = (edge0, edge1, x) => {
  const t = clamp01((x - edge0) / Math.max(1, edge1 - edge0));
  return t * t * (3 - 2 * t);
};

const PORTRAIT_SCENE_PAN = {
  1: 26, // Ivory Ble(e)p on walnut bench (desktop left)
  2: -17, // Cinema camera + slate (desktop right)
  3: 24, // Stone Ble(e)p + RGB screen (desktop left)
  4: 0, // Centered multi-brand gear rig
  5: -27, // Graphite Ble(e)p in Pelican case (desktop right)
  6: -24, // Orange & Sand Ble(e)p on cutting mat (desktop right)
};

function getPortraitPan(sceneId) {
  if (!isPortraitMobile()) return 0;
  const maxPan = Math.max(
    0,
    ((cachedStageWidth - cachedViewportW) / (2 * Math.max(1, cachedStageWidth))) * 100 - 4.0,
  );
  return clamp(PORTRAIT_SCENE_PAN[sceneId] || 0, -maxPan, maxPan);
}

function measureLayout() {
  cachedViewportW = Math.max(
    1,
    window.innerWidth || document.documentElement.clientWidth || 1440,
  );
  cachedViewportH = Math.max(
    1,
    window.innerHeight || document.documentElement.clientHeight || 900,
  );
  cachedStageWidth = stage16x9El?.offsetWidth || cachedViewportW;
  lastViewportWidth = cachedViewportW;
  const trackHeight = scrollTrack?.offsetHeight || cachedViewportH;
  cachedTrackSpan = Math.max(1, trackHeight - cachedViewportH);
  const docHeight = document.documentElement.scrollHeight || trackHeight;
  cachedDocScrollable = Math.max(1, docHeight - cachedViewportH);

  const scrollY = window.scrollY;
  cachedDemoSeqTop = demoSeqEl
    ? Math.max(1, Math.round(demoSeqEl.getBoundingClientRect().top + scrollY))
    : Math.max(1, Math.round(cachedViewportH));
  cachedHubRange = Math.max(1, cachedDocScrollable - cachedDemoSeqTop);

  cachedHubBands = HUB_BAND_DEFS.map((def) => {
    const el = document.getElementById(def.id);
    if (!el) return null;
    return {
      sceneId: def.sceneId,
      startY: el.getBoundingClientRect().top + scrollY,
    };
  }).filter(Boolean);

  cachedTocMetrics = tocAnchorTargets.map((item) => {
    const rect = item.el.getBoundingClientRect();
    return {
      section: item.section,
      top: rect.top + scrollY,
    };
  });
  syncSeqPanHook?.();
  updateDesktopTocIndicator();
}

function readScrollProgress() {
  if (isScreenshot && forcedP !== null) return forcedP;
  return clamp01(window.scrollY / Math.max(1, cachedDemoSeqTop));
}

function computeHubSceneWeights() {
  const weights = { 2: 0, 3: 0, 4: 0, 5: 0, 6: 0 };
  if (!cachedHubBands.length) {
    weights[5] = 1;
    return weights;
  }
  const probeY = window.scrollY + cachedViewportH * 0.45;
  const snap = isReducedMotion() || isScreenshot;
  const halfWin = Math.max(1, 0.22 * cachedViewportH);

  for (let i = 1; i < cachedHubBands.length; i += 1) {
    const prev = cachedHubBands[i - 1];
    const next = cachedHubBands[i];
    const boundary = next.startY;
    if (!snap && Math.abs(probeY - boundary) < halfWin) {
      const t = smoothstep(boundary - halfWin, boundary + halfWin, probeY);
      weights[prev.sceneId] = 1 - t;
      weights[next.sceneId] = t;
      return weights;
    }
  }

  let activeScene = cachedHubBands[0].sceneId;
  for (const band of cachedHubBands) {
    if (band.startY <= probeY) activeScene = band.sceneId;
  }
  weights[activeScene] = 1;
  return weights;
}

function renderHubSceneLayers(sceneId, hubT, px, py, motionScale) {
  const drift = (hubT - 0.5) * 3.0 * motionScale;
  const hDrift = isPortraitMobile() ? 0.35 : 1;
  const pan = getPortraitPan(sceneId);
  switch (sceneId) {
    case 2:
      setLayerVisibility("s2-scene", true);
      setLayerVisibility("s2-mid", true);
      setLayerVisibility("s2-near", true);
      applyLayerTransform("s2-scene", px * 0.8 - drift * 0.6 * hDrift, py * 0.5, 1.09, "none", 0, pan);
      applyLayerTransform("s2-mid", -px * 1.4, -py * 1.0 + drift * 1.4, 1.03, "bottom", 0, pan);
      applyLayerTransform("s2-near", -px * 2.2 + drift * 1.2 * hDrift, -py * 1.6, 1.04, "top-right", 0, pan);
      break;
    case 3:
      setLayerVisibility("s3-scene", true);
      setLayerVisibility("s3-mid", true);
      setLayerVisibility("s3-near", true);
      applyLayerTransform("s3-scene", px * 0.8 + drift * 0.6 * hDrift, py * 0.5, 1.09, "none", 0, pan);
      applyLayerTransform("s3-mid", -px * 1.4, -py * 1.0 + drift * 1.4, 1.03, "bottom-left", 0, pan);
      applyLayerTransform("s3-near", -px * 2.2 - drift * 1.2 * hDrift, -py * 1.6, 1.04, "top-left", 0, pan);
      break;
    case 4:
      setLayerVisibility("s4-scene", true);
      setLayerVisibility("s4-mid", true);
      setLayerVisibility("s4-near", true);
      applyLayerTransform("s4-scene", px * 0.8 + drift * 0.6 * hDrift, py * 0.5, 1.09, "none", 0, pan);
      applyLayerTransform("s4-mid", -px * 0.8, -py * 1.0 + drift * 1.3, 1.03, "bottom", 0, pan);
      applyLayerTransform("s4-near", -px * 1.2, -py * 0.9, 1.03, "frame", 0, pan);
      break;
    case 5:
      setLayerVisibility("s5-scene", true);
      setLayerVisibility("s5-mid", true);
      setLayerVisibility("s5-near", true);
      applyLayerTransform("s5-scene", px * 0.8 - drift * 0.6 * hDrift, py * 0.5, 1.09, "none", 0, pan);
      applyLayerTransform("s5-mid", -px * 1.4, -py * 1.0 + drift * 1.3, 1.04, "bottom-right", 0, pan);
      applyLayerTransform("s5-near", -px * 2.2 + drift * 1.1 * hDrift, -py * 1.6, 1.04, "top-right", 0, pan);
      break;
    case 6:
      setLayerVisibility("s6-scene", true);
      setLayerVisibility("s6-mid", true);
      setLayerVisibility("s6-near", true);
      applyLayerTransform("s6-scene", px * 0.8 + drift * 0.5 * hDrift, py * 0.5, 1.09, "none", 0, pan);
      applyLayerTransform("s6-mid", -px * 1.4, -py * 1.0 + drift * 1.3, 1.04, "bottom-right", 0, pan);
      applyLayerTransform("s6-near", -px * 2.2 - drift * 1.1 * hDrift, -py * 1.6, 1.04, "top-right", 0, pan);
      break;
  }
}

function updateHubElementParallax(overHub) {
  const active = overHub && canUsePointerParallax();
  if (!active) {
    hubParallaxEls.forEach((el) => {
      if (el.style.transform) el.style.transform = "";
    });
    return;
  }
  const vh = Math.max(1, window.innerHeight);
  hubParallaxEls.forEach((el) => {
    const rect = el.getBoundingClientRect();
    const rel = clamp((rect.top + rect.height * 0.5 - vh * 0.5) / (vh * 0.65), -1, 1);
    const shiftY = clamp(rel * -10, -14, 14);
    el.style.transform = `translate3d(0, ${shiftY.toFixed(1)}px, 0)`;
  });
}

function updateDesktopTocIndicator() {
  if (!desktopTocEl || !tocIndicatorEl) return;
  const activeEl = desktopTocEl.querySelector(
    '.desktop-toc-link[aria-current="location"]',
  );
  if (!activeEl || desktopTocEl.offsetWidth === 0 || activeEl.offsetHeight === 0) {
    tocIndicatorEl.style.opacity = "0";
    return;
  }
  tocIndicatorEl.style.opacity = "1";
  tocIndicatorEl.style.width = "";
  tocIndicatorEl.style.height = `${activeEl.offsetHeight}px`;
  tocIndicatorEl.style.transform = `translate3d(0, ${activeEl.offsetTop}px, 0)`;
}

function syncTocState(p, overHub) {
  if (tocProgressEl) {
    let pct;
    if (isScreenshot && forcedP !== null) {
      pct = Math.round(forcedP * 100);
    } else {
      pct = Math.round(clamp01(window.scrollY / cachedDocScrollable) * 100);
    }
    tocProgressEl.textContent = `${pct}%`;
  }

  let activeScene = null;
  let activeSection = null;
  if (!overHub) {
    activeScene = 1;
  } else if (cachedTocMetrics.length) {
    const probeDocY = window.scrollY + cachedViewportH * 0.45;
    activeSection = cachedTocMetrics[0].section;
    for (const item of cachedTocMetrics) {
      if (item.top <= probeDocY) {
        activeSection = item.section;
      }
    }
  }

  const desktopSection = !overHub
    ? "cover"
    : activeSection === "faq"
      ? "contribute-build"
      : activeSection;

  desktopTocItems.forEach((item) => {
    const match = item.dataset.tocSection === desktopSection;
    item.classList.toggle("is-active", match);
    if (match) item.setAttribute("aria-current", "location");
    else item.removeAttribute("aria-current");
  });
  updateDesktopTocIndicator();

  tocSceneItems.forEach((item) => {
    const match = !overHub && Number(item.dataset.tocScene) === activeScene;
    item.classList.toggle("is-active", match);
    if (match) item.setAttribute("aria-current", "location");
    else item.removeAttribute("aria-current");
  });

  tocSectionItems.forEach((item) => {
    const match = overHub && item.dataset.tocSection === activeSection;
    item.classList.toggle("is-active", match);
    if (match) item.setAttribute("aria-current", "location");
    else item.removeAttribute("aria-current");
  });
}

function renderStage(p) {
  const reduced = isReducedMotion();
  const px = canUsePointerParallax() ? pointerState.x : 0;
  const py = canUsePointerParallax() ? pointerState.y : 0;
  const motionScale = reduced ? 0 : 1;
  // Lock Scene 1 until opaque #demo-sequence covers the top of the viewport.
  const overHub =
    !(isScreenshot && forcedP !== null) &&
    window.scrollY >= Math.max(1, cachedDemoSeqTop - 2);

  // Reveal left logo pill after p=0.04; desktop & mobile TOC remain accessible
  const chromeVisible = overHub || p >= 0.04;
  headerEl.classList.toggle("is-over-hub", overHub);
  if (brandButtonEl) {
    brandButtonEl.classList.toggle("is-visible", chromeVisible);
    brandButtonEl.inert = !chromeVisible;
  }

  // First-frame scroll cue: visible p<=0.04, fades smoothly 0.04..0.28, inert above 0.28
  if (scrollCueEl) {
    const cueT =
      overHub || p >= 0.28
        ? 0
        : p <= 0.04
          ? 1
          : clamp01((0.28 - p) / 0.24);
    const cueOpacity = cueT * cueT;
    const cueVisible = cueOpacity > 0.01;
    scrollCueEl.style.opacity = cueVisible ? cueOpacity.toFixed(3) : "0";
    scrollCueEl.style.visibility = cueVisible ? "visible" : "hidden";
    scrollCueEl.inert = !cueVisible;
  }

  syncTocState(p, overHub);
  updateHubElementParallax(overHub);

  if (overHub) {
    const hubVeilT = clamp01(
      (window.scrollY - cachedDemoSeqTop) / Math.max(1, cachedViewportH * 0.38),
    );
    if (hubVeilEl) {
      hubVeilEl.style.opacity = hubVeilT.toFixed(3);
    }

    // Strictly hide Scene 1 cover hero elements once inside Screens 2..7
    [coverLogoEl, coverTitleEl].forEach((el) => {
      if (!el) return;
      el.style.visibility = "hidden";
      el.style.opacity = "0";
    });

    const hubScrollT = clamp01((window.scrollY - cachedDemoSeqTop) / cachedHubRange);
    const weights = computeHubSceneWeights();
    const activeHub = HUB_SCENE_IDS.map((id) => ({
      id,
      weight: weights[id],
    }))
      .filter((entry) => entry.weight > 0.008)
      .sort((a, b) => b.weight - a.weight)
      .slice(0, 2);

    const activeIds = new Set(activeHub.map((entry) => entry.id));
    sceneGroups.forEach((group, id) => {
      const entry = activeHub.find((item) => item.id === id);
      if (entry && activeIds.has(id)) {
        setVisible(group, true);
        group.style.opacity = entry.weight.toFixed(3);
        group.style.clipPath = "none";
        renderHubSceneLayers(id, hubScrollT, px, py, motionScale);
      } else {
        setVisible(group, false);
        group.style.opacity = "";
        clearClip(group);
      }
    });
    return;
  }

  if (hubVeilEl && hubVeilEl.style.opacity !== "0") {
    hubVeilEl.style.opacity = "0";
  }

  sceneGroups.forEach((group, id) => {
    setVisible(group, id === 1);
    if (group.style.opacity) group.style.opacity = "";
    clearClip(group);
  });

  const portraitMobile = isPortraitMobile();
  const hDrift = portraitMobile ? 0.35 : 1;
  const pan1 = getPortraitPan(1);
  const s1T = clamp01(p);

  setLayerVisibility("s1-scene", true);
  setLayerVisibility("s1-mid", true);
  setLayerVisibility("s1-near", true);
  applyLayerTransform(
    "s1-scene",
    px * 0.8 - s1T * 1.4 * motionScale * hDrift,
    py * 0.5,
    1.08 + s1T * 0.03 * motionScale,
    "none",
    0,
    pan1,
  );
  applyLayerTransform(
    "s1-mid",
    -px * 1.5 - s1T * 7.5 * motionScale * hDrift,
    -py * 1.0 + s1T * 6.5 * motionScale,
    1.03,
    "bottom-left",
    0,
    pan1,
  );
  applyLayerTransform(
    "s1-near",
    -px * 2.5 + s1T * 20 * hDrift * motionScale,
    -py * 1.7 - s1T * 7 * motionScale,
    1.04,
    "top-right",
    0,
    pan1,
  );

  const coverOpacity =
    p <= 0.35 ? 1 : p >= 0.95 ? 0 : clamp01((0.95 - p) / 0.6);
  const coverActive = coverOpacity > 0.01;
  const coverDriftY = s1T * -24 * motionScale;
  const coverDriftX = -px * 8;
  const coverTransform = `translate3d(calc(-50% + ${coverDriftX.toFixed(1)}px), ${coverDriftY.toFixed(1)}px, 0)`;

  [coverLogoEl, coverTitleEl].forEach((el) => {
    if (!el) return;
    el.style.visibility = coverActive ? "" : "hidden";
    el.style.opacity = coverOpacity.toFixed(3);
    el.style.transform = coverTransform;
  });
}

function scheduleRender() {
  if (rafId) return;
  rafId = window.requestAnimationFrame(() => {
    rafId = 0;
    let needsMore = false;
    const targetP = readScrollProgress();

    if (isScreenshot || isReducedMotion() || !finePointerMedia.matches) {
      currentP = targetP;
      pointerState.x = 0;
      pointerState.y = 0;
    } else {
      const dp = targetP - currentP;
      if (Math.abs(dp) > 0.00025) {
        currentP += dp * 0.24;
        needsMore = true;
      } else {
        currentP = targetP;
      }

      if (canUsePointerParallax()) {
        const dx = pointerState.targetX - pointerState.x;
        const dy = pointerState.targetY - pointerState.y;
        if (Math.abs(dx) > 0.002 || Math.abs(dy) > 0.002) {
          pointerState.x += dx * 0.12;
          pointerState.y += dy * 0.12;
          needsMore = true;
        } else {
          pointerState.x = pointerState.targetX;
          pointerState.y = pointerState.targetY;
        }
      } else {
        pointerState.x = 0;
        pointerState.y = 0;
      }
    }

    renderStage(currentP);
    if (needsMore) scheduleRender();
  });
}

window.addEventListener("scroll", scheduleRender, { passive: true });
window.addEventListener(
  "resize",
  () => {
    if (window.innerWidth !== lastViewportWidth || finePointerMedia.matches) {
      measureLayout();
      scheduleRender();
    }
  },
  { passive: true },
);
window.addEventListener("load", () => {
  measureLayout();
  scheduleRender();
});
document.fonts?.ready?.then(() => {
  measureLayout();
  scheduleRender();
});
if ("ResizeObserver" in window && productHubEl) {
  const hubResizeObserver = new ResizeObserver(() => {
    measureLayout();
    scheduleRender();
  });
  hubResizeObserver.observe(productHubEl);
}
motionMedia.addEventListener("change", () => {
  measureLayout();
  scheduleRender();
});
finePointerMedia.addEventListener("change", () => {
  measureLayout();
  scheduleRender();
});

window.addEventListener(
  "pointermove",
  (event) => {
    if (!canUsePointerParallax()) return;
    const nx = (event.clientX / Math.max(1, window.innerWidth)) * 2 - 1;
    const ny = (event.clientY / Math.max(1, window.innerHeight)) * 2 - 1;
    pointerState.targetX = clamp(nx, -1, 1);
    pointerState.targetY = clamp(ny, -1, 1);
    scheduleRender();
  },
  { passive: true },
);

document.querySelectorAll("[data-scroll-top]").forEach((btn) => {
  btn.addEventListener("click", () => {
    window.scrollTo({
      top: 0,
      behavior: isReducedMotion() || isScreenshot ? "auto" : "smooth",
    });
  });
});

if (scrollCueEl) {
  scrollCueEl.addEventListener("click", () => {
    const targetTop = demoSeqEl
      ? Math.round(demoSeqEl.getBoundingClientRect().top + window.scrollY)
      : Math.round(cachedDemoSeqTop);
    window.scrollTo({
      top: targetTop,
      behavior: isReducedMotion() || isScreenshot ? "auto" : "smooth",
    });
  });
}

document.querySelectorAll("[data-scroll-p]").forEach((btn) => {
  if (btn.closest("#site-toc-panel")) return;
  btn.addEventListener("click", () => {
    const pTarget = clamp01(Number(btn.dataset.scrollP));
    const yTarget = Math.round(pTarget * cachedDemoSeqTop);
    window.scrollTo({
      top: yTarget,
      behavior: isReducedMotion() || isScreenshot ? "auto" : "smooth",
    });
  });
});

// Always-accessible hover / hamburger Table of Contents drawer
if (tocWrapEl && tocToggleEl && tocPanelEl) {
  const hoverTocMedia = window.matchMedia("(hover: hover) and (pointer: fine)");
  let tocPinnedOpen = false;
  let tocHoverTimer = 0;

  const canHoverToc = () => !isScreenshot && hoverTocMedia.matches;

  const openToc = (pin = false) => {
    window.clearTimeout(tocHoverTimer);
    if (pin) tocPinnedOpen = true;
    tocPanelEl.hidden = false;
    tocToggleEl.setAttribute("aria-expanded", "true");
    tocWrapEl.classList.add("is-open");
  };

  const closeToc = ({ restoreFocus = false } = {}) => {
    window.clearTimeout(tocHoverTimer);
    tocPinnedOpen = false;
    tocPanelEl.hidden = true;
    tocToggleEl.setAttribute("aria-expanded", "false");
    tocWrapEl.classList.remove("is-open");
    if (restoreFocus) tocToggleEl.focus();
  };

  tocToggleEl.addEventListener("click", (event) => {
    event.stopPropagation();
    if (tocPinnedOpen) closeToc();
    else openToc(true);
  });

  tocWrapEl.addEventListener("mouseenter", () => {
    if (!canHoverToc() || tocPinnedOpen) return;
    openToc(false);
  });

  tocWrapEl.addEventListener("mouseleave", () => {
    if (tocPinnedOpen) return;
    window.clearTimeout(tocHoverTimer);
    tocHoverTimer = window.setTimeout(() => {
      if (!tocPinnedOpen) closeToc();
    }, 180);
  });

  document.addEventListener("click", (event) => {
    if (!tocPanelEl.hidden && !tocWrapEl.contains(event.target)) {
      closeToc();
    }
  });

  document.addEventListener("keydown", (event) => {
    if (event.key === "Escape" && !tocPanelEl.hidden) {
      closeToc({ restoreFocus: true });
    }
  });

  tocPanelEl.querySelectorAll("[data-scroll-p]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const pTarget = clamp01(Number(btn.dataset.scrollP));
      const yTarget = Math.round(pTarget * cachedDemoSeqTop);
      const longJump = Math.abs(window.scrollY - yTarget) > window.innerHeight * 2;
      closeToc();
      window.scrollTo({
        top: yTarget,
        behavior: isReducedMotion() || isScreenshot || longJump ? "auto" : "smooth",
      });
    });
  });

  tocPanelEl.querySelectorAll("a").forEach((link) => {
    link.addEventListener("click", () => closeToc());
  });
}

// In-page anchor navigation respecting reduced motion and full-screen page locks
document.querySelectorAll('a[href^="#"]').forEach((link) => {
  link.addEventListener("click", (event) => {
    const id = link.getAttribute("href")?.slice(1);
    if (!id) return;
    const target = document.getElementById(id);
    if (!target) return;
    event.preventDefault();
    const targetTop = target.getBoundingClientRect().top + window.scrollY;
    const distance = Math.abs(targetTop - window.scrollY);
    const instant =
      isReducedMotion() || isScreenshot || distance > window.innerHeight * 2;
    window.scrollTo({
      top: Math.max(0, Math.round(targetTop)),
      behavior: instant ? "auto" : "smooth",
    });
  });
});

// Dynamic copyright year
document.querySelectorAll("[data-year]").forEach((el) => {
  el.textContent = String(new Date().getFullYear());
});

// Staggered Act II arrival animation
const arriveEls = [...document.querySelectorAll("[data-arrive]")];
if (arriveEls.length) {
  if (
    isReducedMotion() ||
    isScreenshot ||
    !("IntersectionObserver" in window)
  ) {
    arriveEls.forEach((el) => el.classList.add("is-arrived"));
  } else {
    const arriveObserver = new IntersectionObserver(
      (entries) => {
        entries.forEach((entry) => {
          if (!entry.isIntersecting) return;
          entry.target.classList.add("is-arrived");
          arriveObserver.unobserve(entry.target);
        });
      },
      { rootMargin: "0px 0px -8% 0px", threshold: 0.06 },
    );
    arriveEls.forEach((el) => arriveObserver.observe(el));
  }
}

// Pre-mount Three.js CAD once Act II hardware lab approaches (or on idle after loader)
const modelWrap = document.querySelector("[data-model-wrap]");
let mountProductPromise = null;
function ensureProductMounted() {
  if (!modelWrap || navigator.connection?.saveData) return;
  if (mountProductPromise) return;
  mountProductPromise = import("./product-model.js?v=20261213-4")
    .then((mod) => mod.mountProduct(modelWrap))
    .catch(() => {
      const ctrl = document.querySelector("[data-model-controls]");
      if (ctrl) ctrl.hidden = true;
    });
}
if (modelWrap && !navigator.connection?.saveData) {
  const modelObserver = new IntersectionObserver(
    (entries) => {
      if (!entries.some((entry) => entry.isIntersecting)) return;
      modelObserver.disconnect();
      ensureProductMounted();
    },
    { rootMargin: "1200px 0px" },
  );
  modelObserver.observe(modelWrap);
}

// Interactive 3-step studio sequence demo (on-device hotspot, start/stop toggle & launch button)
const demo = document.querySelector("[data-demo]");
if (demo) {
  const seqCanvasEl = demo.querySelector(".seq-canvas-16x9");
  const button = demo.querySelector("[data-play-demo]");
  const launchButton = demo.querySelector("[data-launch-sequence]");
  const hotspotTitleEl = demo.querySelector("[data-hotspot-title]");
  const hotspotSubEl = demo.querySelector("[data-hotspot-sub]");
  const seqStateEl = demo.querySelector("[data-seq-state]");
  const steps = [...demo.querySelectorAll("[data-scene-step]")];
  const captions = [
    "Your next take starts here.",
    "The look is set. Step into the light.",
    "Camera rolling. The frame is yours.",
    "Lights, camera, and audio rolling. Press Ble(e)p to stop.",
  ];
  const stateLabels = [
    "STANDBY",
    "LIGHTS SET",
    "CAMERA ROLLING",
    "RECORDING LIVE",
  ];
  const SEQ_PAN_X_TARGET = { 0: 66, 1: 60, 2: 37, 3: 79 };
  let timer;
  let playing = false;
  let step = 0;

  const syncSeqPan = () => {
    if (!seqCanvasEl) return;
    if (!isPortraitMobile()) {
      seqCanvasEl.style.setProperty("--seq-pan-x", "0%");
      return;
    }
    const canvasW = seqCanvasEl.offsetWidth || Math.max(1, cachedViewportH * (16 / 9));
    const maxPan = Math.max(
      0,
      ((canvasW - cachedViewportW) / (2 * Math.max(1, canvasW))) * 100 - 1.5,
    );
    const targetPct = SEQ_PAN_X_TARGET[step] ?? 66;
    const pan = clamp(50 - targetPct, -maxPan, maxPan);
    seqCanvasEl.style.setProperty("--seq-pan-x", `${pan.toFixed(2)}%`);
  };
  syncSeqPanHook = syncSeqPan;

  const syncSequenceControls = () => {
    let title = "Press Ble(e)p's button";
    let sub = "Start studio sequence";
    let ariaLabel =
      "Press Ble(e)p's orange physical button to start studio sequence";
    let launchLabel = "Launch sequence";
    if (playing) {
      title = "Starting studio...";
      sub = "Press button to stop";
      ariaLabel =
        "Starting studio. Press Ble(e)p's orange button to stop and return to standby";
      launchLabel = "Stop & turn off";
    } else if (step === 3) {
      title = "Recording live";
      sub = "Press button to stop & turn off";
      ariaLabel =
        "Recording live. Press Ble(e)p's orange button to stop recording and return studio gear to standby";
      launchLabel = "Stop recording";
    } else if (step > 0) {
      title = "Press button to turn off";
      sub = "Return all studio gear to standby";
      ariaLabel =
        "Studio gear active. Press Ble(e)p's orange button to turn off and return to standby";
      launchLabel = "Turn studio off";
    }
    const recordingLive = step === 3;
    const activeOrPlaying = playing || step > 0;
    if (hotspotTitleEl) hotspotTitleEl.textContent = title;
    if (hotspotSubEl) hotspotSubEl.textContent = sub;
    if (seqStateEl) {
      seqStateEl.classList.toggle("is-recording", recordingLive);
    }
    if (button) {
      button.setAttribute("aria-label", ariaLabel);
      button.setAttribute("aria-pressed", String(activeOrPlaying));
    }
    if (launchButton) {
      launchButton.textContent = launchLabel;
      launchButton.classList.toggle("is-recording", playing || recordingLive);
      launchButton.setAttribute("aria-pressed", String(activeOrPlaying));
    }
  };

  const showStep = (value, statusOverride = "") => {
    step = value;
    demo.dataset.step = String(value);
    steps.forEach((el) =>
      el.setAttribute(
        "aria-pressed",
        String(Number(el.dataset.sceneStep) === value),
      ),
    );
    if (seqStateEl) {
      seqStateEl.textContent = stateLabels[value] || stateLabels[0];
    }
    const line = statusOverride || captions[value];
    demo.querySelector("[data-scene-caption]").textContent = line;
    demo.querySelector("[data-demo-status]").textContent = value
      ? `Step ${value} of 3. ${line}`
      : line;
    syncSeqPan();
    syncSequenceControls();
  };

  const stop = () => {
    clearTimeout(timer);
    playing = false;
    syncSequenceControls();
  };

  const advance = () => {
    const next = step + 1;
    if (next >= 3) {
      playing = false;
      showStep(3);
      return;
    }
    showStep(next);
    timer = setTimeout(advance, 2000);
  };

  const togglePlayback = () => {
    clearTimeout(timer);
    if (playing || step > 0) {
      const wasLive = step === 3;
      playing = false;
      showStep(
        0,
        wasLive
          ? "Recording stopped. All studio gear back in standby."
          : "Studio stopped. All gear back in standby.",
      );
      return;
    }
    if (isReducedMotion()) {
      playing = false;
      showStep(3);
      return;
    }
    playing = true;
    advance();
  };

  button?.addEventListener("click", togglePlayback);
  launchButton?.addEventListener("click", togglePlayback);

  steps.forEach((el) =>
    el.addEventListener("click", () => {
      clearTimeout(timer);
      playing = false;
      showStep(Number(el.dataset.sceneStep));
    }),
  );

  document.addEventListener("visibilitychange", () => {
    if (document.hidden && playing) stop();
  });
  new IntersectionObserver(
    (entries) => {
      if (!entries[0].isIntersecting && playing) stop();
    },
    { threshold: 0 },
  ).observe(demo);
  motionMedia.addEventListener("change", () => {
    if (motionMedia.matches && playing) stop();
  });
  syncSeqPan();
  syncSequenceControls();
}

// Interactive 240x240 Light Screen playground
const lightPlayground = document.querySelector("[data-light-playground]");
if (lightPlayground) {
  const state = {
    mode: "cct",
    on: true,
    kelvin: 4300,
    tint: 0,
    cctBri: 72,
    hue: 225,
    sat: 80,
    rgbBri: 72,
  };
  const modeButtons = [
    ...lightPlayground.querySelectorAll("[data-light-mode]"),
  ];
  const cctPanel = lightPlayground.querySelector('[data-light-panel="cct"]');
  const rgbPanel = lightPlayground.querySelector('[data-light-panel="rgb"]');
  const kelvinInput = lightPlayground.querySelector("[data-light-kelvin]");
  const tintInput = lightPlayground.querySelector("[data-light-tint]");
  const cctBriInput = lightPlayground.querySelector("[data-light-cct-bri]");
  const satInput = lightPlayground.querySelector("[data-light-sat]");
  const rgbBriInput = lightPlayground.querySelector("[data-light-rgb-bri]");
  const wheel = lightPlayground.querySelector("[data-light-wheel]");
  const powerButton = lightPlayground.querySelector("[data-light-power]");
  const statusEl = lightPlayground.querySelector("[data-light-status]");
  const announceEl = lightPlayground.querySelector("[data-light-announcement]");

  const setSliderPct = (input) => {
    const min = Number(input.min);
    const max = Number(input.max);
    const pct = ((Number(input.value) - min) / (max - min)) * 100;
    input.style.setProperty("--pct", `${pct.toFixed(2)}%`);
  };

  const kelvinToRgb = (k, tintValue) => {
    const temp = Math.max(1000, Math.min(40000, k)) / 100;
    let r;
    let g;
    let b;
    if (temp <= 66) {
      r = 255;
      g = 99.4708025861 * Math.log(temp) - 161.1195681661;
      b =
        temp <= 19
          ? 0
          : 138.5177312231 * Math.log(temp - 10) - 305.0447927307;
    } else {
      r = 329.698727446 * Math.pow(temp - 60, -0.1332047592);
      g = 288.1221695283 * Math.pow(temp - 60, -0.0755148492);
      b = 255;
    }
    const shift = (tintValue / 1000) * 32;
    g -= shift;
    r += shift * 0.5;
    b += shift * 0.5;
    const clampByte = (v) => Math.max(0, Math.min(255, Math.round(v)));
    return [clampByte(r), clampByte(g), clampByte(b)];
  };

  const hsvToRgb = (h, s, v) => {
    const c = (v / 100) * (s / 100);
    const x = c * (1 - Math.abs(((h / 60) % 2) - 1));
    const m = v / 100 - c;
    let r = 0;
    let g = 0;
    let b = 0;
    if (h < 60) [r, g, b] = [c, x, 0];
    else if (h < 120) [r, g, b] = [x, c, 0];
    else if (h < 180) [r, g, b] = [0, c, x];
    else if (h < 240) [r, g, b] = [0, x, c];
    else if (h < 300) [r, g, b] = [x, 0, c];
    else [r, g, b] = [c, 0, x];
    return [
      Math.round((r + m) * 255),
      Math.round((g + m) * 255),
      Math.round((b + m) * 255),
    ];
  };

  const renderLight = () => {
    modeButtons.forEach((btn) => {
      btn.setAttribute(
        "aria-pressed",
        String(btn.dataset.lightMode === state.mode),
      );
    });
    cctPanel.hidden = state.mode !== "cct";
    rgbPanel.hidden = state.mode !== "rgb";

    lightPlayground.querySelector("[data-kelvin-value]").textContent =
      `${state.kelvin}K`;
    lightPlayground.querySelector("[data-tint-value]").textContent =
      state.tint >= 0 ? `+${state.tint}` : String(state.tint);
    lightPlayground.querySelector("[data-cct-bri-value]").textContent =
      `${state.cctBri}%`;
    lightPlayground.querySelector("[data-sat-value]").textContent =
      `${state.sat}%`;
    lightPlayground.querySelector("[data-rgb-bri-value]").textContent =
      `${state.rgbBri}%`;

    [kelvinInput, tintInput, cctBriInput, satInput, rgbBriInput].forEach(
      setSliderPct,
    );

    const rad = ((180 - state.hue) * Math.PI) / 180;
    const radius = 30.5;
    wheel.style.setProperty("--kx", (Math.sin(rad) * radius).toFixed(2));
    wheel.style.setProperty("--ky", (-Math.cos(rad) * radius).toFixed(2));
    wheel.style.setProperty("--knob-color", `hsl(${state.hue}, 100%, 50%)`);
    wheel.setAttribute("aria-valuenow", String(Math.round(state.hue)));

    powerButton.classList.toggle("is-on", state.on);
    powerButton.setAttribute("aria-pressed", String(state.on));
    powerButton.textContent = state.on ? "TURN OFF" : "TURN ON";
    statusEl.textContent = state.on ? "Ready / confirmed" : "Off / confirmed";

    if (!state.on) {
      lightPlayground.style.setProperty(
        "--light-glow",
        "rgba(24, 28, 36, 0.14)",
      );
      return;
    }
    const bri = state.mode === "cct" ? state.cctBri : state.rgbBri;
    const [r, g, b] =
      state.mode === "cct"
        ? kelvinToRgb(state.kelvin, state.tint)
        : hsvToRgb(state.hue, state.sat, 100);
    const alpha = (0.14 + (bri / 100) * 0.45).toFixed(2);
    lightPlayground.style.setProperty(
      "--light-glow",
      `rgba(${r}, ${g}, ${b}, ${alpha})`,
    );
  };

  modeButtons.forEach((btn) =>
    btn.addEventListener("click", () => {
      state.mode = btn.dataset.lightMode;
      renderLight();
      announceEl.textContent = `Switched to ${state.mode.toUpperCase()} mode.`;
    }),
  );

  kelvinInput.addEventListener("input", () => {
    state.kelvin = Number(kelvinInput.value);
    renderLight();
  });
  tintInput.addEventListener("input", () => {
    state.tint = Number(tintInput.value);
    renderLight();
  });
  cctBriInput.addEventListener("input", () => {
    state.cctBri = Number(cctBriInput.value);
    renderLight();
  });
  satInput.addEventListener("input", () => {
    state.sat = Number(satInput.value);
    renderLight();
  });
  rgbBriInput.addEventListener("input", () => {
    state.rgbBri = Number(rgbBriInput.value);
    renderLight();
  });

  const updateHueFromPointer = (event) => {
    const rect = wheel.getBoundingClientRect();
    const dx = event.clientX - (rect.left + rect.width / 2);
    const dy = event.clientY - (rect.top + rect.height / 2);
    const deg = (Math.atan2(dx, -dy) * 180) / Math.PI;
    state.hue = Math.round((((180 - deg) % 360) + 360) % 360);
    renderLight();
  };

  let draggingWheel = false;
  wheel.addEventListener("pointerdown", (event) => {
    if (event.button !== 0) return;
    draggingWheel = true;
    wheel.setPointerCapture(event.pointerId);
    updateHueFromPointer(event);
  });
  wheel.addEventListener("pointermove", (event) => {
    if (draggingWheel) updateHueFromPointer(event);
  });
  ["pointerup", "pointercancel", "lostpointercapture"].forEach((name) =>
    wheel.addEventListener(name, () => {
      draggingWheel = false;
    }),
  );
  wheel.addEventListener("keydown", (event) => {
    const step = event.shiftKey ? 15 : 5;
    if (event.key === "ArrowRight" || event.key === "ArrowUp") {
      event.preventDefault();
      state.hue = (state.hue + step) % 360;
      renderLight();
    } else if (event.key === "ArrowLeft" || event.key === "ArrowDown") {
      event.preventDefault();
      state.hue = (state.hue - step + 360) % 360;
      renderLight();
    } else if (event.key === "Home") {
      event.preventDefault();
      state.hue = 0;
      renderLight();
    } else if (event.key === "End") {
      event.preventDefault();
      state.hue = 359;
      renderLight();
    }
  });

  powerButton.addEventListener("click", () => {
    state.on = !state.on;
    renderLight();
    announceEl.textContent = state.on
      ? "Light turned on."
      : "Light turned off.";
  });

  renderLight();
}

// Compatibility matrix search handoff (navigates to compatibility.html?q=...)
const compatJumpInput = document.querySelector("[data-compat-jump-input]");
const compatJumpBtn = document.querySelector("[data-compat-jump-btn]");
if (compatJumpInput && compatJumpBtn) {
  const goCompat = () => {
    const q = compatJumpInput.value.trim();
    window.location.href = q
      ? `compatibility.html?q=${encodeURIComponent(q)}`
      : "compatibility.html";
  };
  compatJumpBtn.addEventListener("click", goCompat);
  compatJumpInput.addEventListener("keydown", (event) => {
    if (event.key === "Enter") {
      event.preventDefault();
      goCompat();
    }
  });
}

function waitForImage(img, timeoutMs = 6000) {
  if (!img || (img.complete && img.naturalWidth > 0)) return Promise.resolve();
  return new Promise((resolve) => {
    let settled = false;
    const done = () => {
      if (settled) return;
      settled = true;
      img.removeEventListener("load", done);
      img.removeEventListener("error", done);
      resolve();
    };
    img.addEventListener("load", done, { once: true });
    img.addEventListener("error", done, { once: true });
    window.setTimeout(done, timeoutMs);
  });
}

function warmDecodeRemainingLayers() {
  const priority = [
    "s2-scene",
    "s2-mid",
    "s2-near",
    "s3-scene",
    "s3-mid",
    "s3-near",
    "s4-scene",
    "s4-mid",
    "s4-near",
    "s5-scene",
    "s5-mid",
    "s5-near",
    "s6-scene",
    "s6-mid",
    "s6-near",
  ];
  const seqIllusQueue = [...document.querySelectorAll('.seq-illus[decoding="async"]')];
  const queue = [
    ...seqIllusQueue,
    ...priority.map((name) => layers.get(name)).filter(Boolean),
  ];
  let idx = 0;
  const step = () => {
    if (idx >= queue.length) return;
    const img = queue[idx++];
    const next = () => {
      if ("requestIdleCallback" in window) {
        window.requestIdleCallback(step, { timeout: 600 });
      } else {
        window.setTimeout(step, 40);
      }
    };
    if (typeof img.decode === "function") {
      img.decode().catch(() => {}).finally(next);
    } else {
      next();
    }
  };
  if ("requestIdleCallback" in window) {
    window.requestIdleCallback(step, { timeout: 800 });
  } else {
    window.setTimeout(step, 150);
  }
}

async function boot() {
  measureLayout();
  if (forcedP !== null) {
    window.scrollTo(0, Math.round(forcedP * cachedDemoSeqTop));
  }
  currentP = readScrollProgress();
  renderStage(currentP);
  updateDesktopTocIndicator();

  if (isScreenshot) {
    if (stageLoader) stageLoader.style.display = "none";
    const visibleImages = [...layers.values()].filter((img) => {
      const group = img.closest(".scene-group");
      if (group && !group.classList.contains("is-active")) return false;
      return img.style.visibility !== "hidden";
    });
    if (coverLogoEl && currentP < 0.95) visibleImages.push(coverLogoEl);
    await Promise.all([
      ...visibleImages.map((img) =>
        waitForImage(img, 12000).then(() =>
          typeof img.decode === "function" ? img.decode().catch(() => {}) : undefined,
        ),
      ),
      document.fonts.ready,
    ]);
    await new Promise((resolve) =>
      window.requestAnimationFrame(() =>
        window.requestAnimationFrame(resolve),
      ),
    );
    document.body.id = "screenshot-ready";
    return;
  }

  const beatZeroImages = [
    coverLogoEl,
    ...["s1-scene", "s1-mid", "s1-near"].map((name) => layers.get(name)),
  ].filter(Boolean);
  await Promise.all(beatZeroImages.map((img) => waitForImage(img, 4500)));
  stageLoader?.classList.add("is-done");
  warmDecodeRemainingLayers();
  if ("requestIdleCallback" in window) {
    window.requestIdleCallback(() => ensureProductMounted(), { timeout: 600 });
  } else {
    window.setTimeout(() => ensureProductMounted(), 120);
  }
}

boot();
