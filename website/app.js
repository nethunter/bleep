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

const WIPE_CONFIG = {
  w1: { centerPct: 50 },
  w2: { centerPct: 52 },
  w4: { centerPct: 50 },
  w5: { centerPct: 50 },
};

const stageLoader = document.getElementById("stage-loader");
const headerEl = document.getElementById("site-header");
const brandButtonEl = document.querySelector("[data-scroll-top]");
const headerLinksEl = document.querySelector("[data-header-links]");
const scrollCueEl = document.querySelector("[data-scroll-cue]");
const tocWrapEl = document.querySelector("[data-toc-wrap]");
const tocToggleEl = document.querySelector("[data-toc-toggle]");
const tocPanelEl = document.querySelector("[data-toc-panel]");
const tocProgressEl = document.querySelector("[data-toc-progress]");
const tocSceneItems = [...document.querySelectorAll("[data-toc-scene]")];
const tocSectionItems = [...document.querySelectorAll("[data-toc-section]")];
const scrollTrack = document.getElementById("scroll-track");
const storyLiveRegion = document.getElementById("story-live-region");
const coverLogoEl = document.querySelector("[data-cover-logo]");
const coverTitleEl = document.querySelector("[data-cover-title]");
const hubVeilEl = document.querySelector("[data-hub-veil]");
const hubSections = [
  ...document.querySelectorAll(
    "#problem-solution, #live-demo, #supported-gear, #contribute-build, #faq, .hub-footer",
  ),
];
const hubParallaxEls = [...document.querySelectorAll("[data-hub-parallax]")];

const tocAnchorTargets = [
  { id: "problem-solution", section: "problem-solution" },
  { id: "demo-sequence", section: "demo-sequence" },
  { id: "demo-hardware", section: "demo-hardware" },
  { id: "demo-light", section: "demo-hardware" },
  { id: "supported-gear", section: "compatibility-matrix" },
  { id: "compatibility-matrix", section: "compatibility-matrix" },
  { id: "contribute-build", section: "contribute-build" },
  { id: "faq", section: "faq" },
]
  .map((item) => ({ ...item, el: document.getElementById(item.id) }))
  .filter((item) => item.el);

const HUB_SCENE_MAP = {
  "problem-solution": 1,
  "live-demo": 2,
  "supported-gear": 4,
  "contribute-build": 6,
  faq: 6,
};
const HUB_SCENE_IDS = [1, 2, 4, 6];
const hubWeights = { 1: 0, 2: 0, 4: 0, 6: 1 };

const sceneGroups = new Map();
document.querySelectorAll(".scene-group[data-scene]").forEach((group) => {
  sceneGroups.set(Number(group.dataset.scene), group);
});

const layers = new Map();
document.querySelectorAll("[data-layer]").forEach((img) => {
  layers.set(img.dataset.layer, img);
});

const chapters = new Map();
document.querySelectorAll(".chapter-copy[data-chapter]").forEach((el) => {
  chapters.set(Number(el.dataset.chapter), el);
});

function setVisible(el, active) {
  if (!el) return;
  el.classList.toggle("is-active", active);
}

function setLayerVisibility(name, visible) {
  const el = layers.get(name);
  if (!el) return;
  if (el.classList.contains("layer-wipe")) {
    el.classList.toggle("is-active", visible);
  } else {
    el.style.visibility = visible ? "" : "hidden";
  }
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

function chapterFade(p, start, end, holdEnd = false) {
  if (p < start || p > end) return 0;
  const fadeIn = clamp01((p - start) / 0.015);
  if (holdEnd) return fadeIn;
  const fadeOut = clamp01((end - p) / 0.015);
  return Math.min(fadeIn, fadeOut);
}

function setChapterState(chapterNum, opacity) {
  const el = chapters.get(chapterNum);
  if (!el) return;
  const active = opacity > 0.01;
  el.classList.toggle("is-active", active);
  el.style.opacity = active ? opacity.toFixed(3) : "0";
  const interactive = opacity >= 0.25;
  el.classList.toggle("is-interactive", interactive);
  el.inert = !interactive;
}

const pointerState = { targetX: 0, targetY: 0, x: 0, y: 0 };
let currentP = 0;
let rafId = 0;

const productHubEl = document.getElementById("product-hub");
const stage16x9El = document.getElementById("stage-16x9");
let cachedTrackSpan = 1;
let cachedDocScrollable = 1;
let cachedHubRange = 1;
let cachedViewportW = window.innerWidth || 1440;
let cachedViewportH = window.innerHeight || 900;
let cachedStageWidth = cachedViewportW;
let lastViewportWidth = window.innerWidth || 1440;
let cachedHubMetrics = [];
let cachedTocMetrics = [];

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
  const trackHeight = scrollTrack?.offsetHeight || cachedViewportH * 8.2;
  cachedTrackSpan = Math.max(1, trackHeight - cachedViewportH);
  const docHeight = document.documentElement.scrollHeight || trackHeight;
  cachedDocScrollable = Math.max(1, docHeight - cachedViewportH);
  cachedHubRange = Math.max(1, cachedDocScrollable - cachedTrackSpan);

  const scrollY = window.scrollY;
  cachedHubMetrics = hubSections.map((el) => {
    const rect = el.getBoundingClientRect();
    return {
      sceneId: HUB_SCENE_MAP[el.id] || 6,
      top: rect.top + scrollY,
      bottom: rect.bottom + scrollY,
    };
  });
  cachedTocMetrics = tocAnchorTargets.map((item) => {
    const rect = item.el.getBoundingClientRect();
    return {
      section: item.section,
      top: rect.top + scrollY,
    };
  });
}

function getTrackSpan() {
  return cachedTrackSpan;
}

function readScrollProgress() {
  if (isScreenshot && forcedP !== null) return forcedP;
  return clamp01(window.scrollY / cachedTrackSpan);
}

function getHubTargetScene() {
  const probeDocY = window.scrollY + cachedViewportH * 0.45;
  let matched = 6;
  for (const item of cachedHubMetrics) {
    if (item.top <= probeDocY && item.bottom >= probeDocY) {
      return item.sceneId;
    }
    if (item.top <= probeDocY) {
      matched = item.sceneId;
    }
  }
  return matched;
}

function renderHubSceneLayers(sceneId, hubT, px, py, motionScale) {
  const drift = (hubT - 0.5) * 3.0 * motionScale;
  const hDrift = isPortraitMobile() ? 0.35 : 1;
  const pan = getPortraitPan(sceneId);
  switch (sceneId) {
    case 1:
      setLayerVisibility("s1-scene", true);
      setLayerVisibility("s1-mid", true);
      setLayerVisibility("s1-near", true);
      applyLayerTransform("s1-scene", px * 0.8 + drift * 0.6 * hDrift, py * 0.5, 1.09, "none", 0, pan);
      applyLayerTransform("s1-mid", -px * 1.4, -py * 1.0 + drift * 1.4, 1.03, "bottom-left", 0, pan);
      applyLayerTransform("s1-near", -px * 2.2 - drift * 1.2 * hDrift, -py * 1.6, 1.04, "top-right", 0, pan);
      if (coverLogoEl) {
        coverLogoEl.style.opacity = "0";
        coverLogoEl.style.visibility = "hidden";
      }
      if (coverTitleEl) {
        coverTitleEl.style.opacity = "0";
        coverTitleEl.style.visibility = "hidden";
      }
      break;
    case 2:
      setLayerVisibility("s2-scene", true);
      setLayerVisibility("s2-mid", true);
      setLayerVisibility("s2-near", true);
      applyLayerTransform("s2-scene", px * 0.8 - drift * 0.6 * hDrift, py * 0.5, 1.09, "none", 0, pan);
      applyLayerTransform("s2-mid", -px * 1.4, -py * 1.0 + drift * 1.4, 1.03, "bottom", 0, pan);
      applyLayerTransform("s2-near", -px * 2.2 + drift * 1.2 * hDrift, -py * 1.6, 1.04, "top-right", 0, pan);
      break;
    case 4:
      setLayerVisibility("s4-scene", true);
      setLayerVisibility("s4-mid", true);
      setLayerVisibility("s4-near", true);
      applyLayerTransform("s4-scene", px * 0.8 + drift * 0.6 * hDrift, py * 0.5, 1.09, "none", 0, pan);
      applyLayerTransform("s4-mid", -px * 0.8, -py * 1.0 + drift * 1.3, 1.03, "bottom", 0, pan);
      applyLayerTransform("s4-near", -px * 1.2, -py * 0.9, 1.03, "frame", 0, pan);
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
    if (p < 0.13) activeScene = 1;
    else if (p < 0.31) activeScene = 2;
    else if (p < 0.49) activeScene = 3;
    else if (p < 0.68) activeScene = 4;
    else if (p < 0.85) activeScene = 5;
    else activeScene = 6;
  } else if (cachedTocMetrics.length) {
    const probeDocY = window.scrollY + cachedViewportH * 0.45;
    activeSection = cachedTocMetrics[0].section;
    for (const item of cachedTocMetrics) {
      if (item.top <= probeDocY) {
        activeSection = item.section;
      }
    }
  }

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
  const trackSpan = getTrackSpan();
  const overHub = !(isScreenshot && forcedP !== null) && window.scrollY > trackSpan + 8;

  // Reveal left logo pill & center quick-links after p=0.04; keep TOC pill always accessible
  const chromeVisible = overHub || p >= 0.04;
  headerEl.classList.toggle("is-over-hub", overHub);
  if (brandButtonEl) {
    brandButtonEl.classList.toggle("is-visible", chromeVisible);
    brandButtonEl.inert = !chromeVisible;
  }
  if (headerLinksEl) {
    headerLinksEl.classList.toggle("is-visible", chromeVisible);
    headerLinksEl.inert = !chromeVisible;
  }

  // First-frame scroll cue: visible p<=0.03, fades smoothly 0.03..0.08, inert above 0.08
  if (scrollCueEl) {
    const cueT =
      overHub || p >= 0.08
        ? 0
        : p <= 0.03
          ? 1
          : clamp01((0.08 - p) / 0.05);
    const cueOpacity = cueT * cueT;
    const cueVisible = cueOpacity > 0.01;
    scrollCueEl.style.opacity = cueVisible ? cueOpacity.toFixed(3) : "0";
    scrollCueEl.style.visibility = cueVisible ? "visible" : "hidden";
    scrollCueEl.inert = !cueVisible;
  }

  syncTocState(p, overHub);

  if (storyLiveRegion) {
    storyLiveRegion.inert = overHub;
  }

  updateHubElementParallax(overHub);

  if (overHub) {
    const hubVeilT = clamp01(
      (window.scrollY - trackSpan) / Math.max(1, cachedViewportH * 0.38),
    );
    if (hubVeilEl) {
      hubVeilEl.style.opacity = hubVeilT.toFixed(3);
    }

    // Hide cover hero, wipes & Act I story chapters smoothly as the veil enters
    [coverLogoEl, coverTitleEl].forEach((el) => {
      if (!el) return;
      el.style.visibility = "hidden";
      el.style.opacity = "0";
    });
    ["w1-wipe", "w2-wipe", "w3-door-left", "w3-door-right", "w4-wipe", "w5-wipe"].forEach(
      (name) => setLayerVisibility(name, false),
    );
    setChapterState(2, 0);
    setChapterState(3, 0);
    setChapterState(4, 0);
    setChapterState(5, 0);
    setChapterState(
      6,
      chapterFade(p, 0.9, 1.0, true) * (1 - clamp01(hubVeilT * 2.2)),
    );

    const hubScrollT = clamp01((window.scrollY - trackSpan) / cachedHubRange);

    const activeHub = HUB_SCENE_IDS.map((id) => ({
      id,
      weight: hubWeights[id],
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
  hubWeights[1] = 0;
  hubWeights[2] = 0;
  hubWeights[4] = 0;
  hubWeights[6] = 1;

  const portraitMobile = isPortraitMobile();
  const hDrift = portraitMobile ? 0.35 : 1;
  const pan1 = getPortraitPan(1);
  const pan2 = getPortraitPan(2);
  const pan3 = getPortraitPan(3);
  const pan4 = getPortraitPan(4);
  const pan5 = getPortraitPan(5);
  const pan6 = getPortraitPan(6);

  // Transition progress variables
  const inT1 = p >= 0.13 && p <= 0.18;
  const t1 = inT1 ? (p - 0.13) / 0.05 : p > 0.18 ? 1 : 0;

  const inT2 = p >= 0.31 && p <= 0.36;
  const t2 = inT2 ? (p - 0.31) / 0.05 : p > 0.36 ? 1 : 0;

  const inT3 = p >= 0.49 && p <= 0.55;
  const t3 = inT3 ? (p - 0.49) / 0.06 : p > 0.55 ? 1 : 0;

  const inT4 = p >= 0.68 && p <= 0.73;
  const t4 = inT4 ? (p - 0.68) / 0.05 : p > 0.73 ? 1 : 0;

  const inT5 = p >= 0.85 && p <= 0.9;
  const t5 = inT5 ? (p - 0.85) / 0.05 : p > 0.9 ? 1 : 0;

  // Active scene visibility (portrait crossfades vs desktop physical wipes)
  const s1Active = p <= 0.18;
  const s2Active = p >= 0.13 && p <= 0.36;
  const s3Active = portraitMobile ? p >= 0.31 && p <= 0.55 : p >= 0.31 && p < 0.52;
  const s4Active = portraitMobile ? p >= 0.49 && p <= 0.73 : p >= 0.52 && p <= 0.73;
  const s5Active = p >= 0.68 && p <= 0.9;
  const s6Active = p >= 0.85;

  setVisible(sceneGroups.get(1), s1Active);
  setVisible(sceneGroups.get(2), s2Active);
  setVisible(sceneGroups.get(3), s3Active);
  setVisible(sceneGroups.get(4), s4Active);
  setVisible(sceneGroups.get(5), s5Active);
  setVisible(sceneGroups.get(6), s6Active);

  if (portraitMobile) {
    const opacities = [
      [1, s1Active ? "1" : ""],
      [2, s2Active ? (inT1 ? t1.toFixed(3) : "1") : ""],
      [3, s3Active ? (inT2 ? t2.toFixed(3) : "1") : ""],
      [4, s4Active ? (inT3 ? t3.toFixed(3) : "1") : ""],
      [5, s5Active ? (inT4 ? t4.toFixed(3) : "1") : ""],
      [6, s6Active ? (inT5 ? t5.toFixed(3) : "1") : ""],
    ];
    opacities.forEach(([id, val]) => {
      const group = sceneGroups.get(id);
      if (!group) return;
      group.style.opacity = val;
      clearClip(group);
    });
  } else {
    sceneGroups.forEach((group) => {
      if (group.style.opacity) group.style.opacity = "";
    });
  }

  // Scene 1 layers + Z-sandwiched official Ble(e)p logo & subtitle
  if (s1Active) {
    const s1T = clamp01(p / 0.13);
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
    const s1NearVisible = portraitMobile || !inT1 || t1 < 0.28;
    setLayerVisibility("s1-near", s1NearVisible);
    if (s1NearVisible) {
      const s1NearOut = (s1T * 26 + (inT1 && !portraitMobile ? t1 * 28 : 0)) * hDrift;
      applyLayerTransform(
        "s1-near",
        -px * 2.5 + s1NearOut * motionScale,
        -py * 1.7 - s1T * 7 * motionScale,
        1.04,
        "top-right",
        0,
        pan1,
      );
    }

    const coverOpacity =
      p <= 0.07 ? 1 : p >= 0.13 ? 0 : clamp01((0.13 - p) / 0.06);
    const coverActive = coverOpacity > 0.01;
    const coverDriftY = s1T * -36 * motionScale;
    const coverDriftX = -px * 8;
    const coverTransform = `translate3d(calc(-50% + ${coverDriftX.toFixed(1)}px), ${coverDriftY.toFixed(1)}px, 0)`;

    [coverLogoEl, coverTitleEl].forEach((el) => {
      if (!el) return;
      el.style.visibility = coverActive ? "" : "hidden";
      el.style.opacity = coverOpacity.toFixed(3);
      el.style.transform = coverTransform;
    });
  } else {
    [coverLogoEl, coverTitleEl].forEach((el) => {
      if (!el) return;
      el.style.visibility = "hidden";
      el.style.opacity = "0";
    });
  }

  // Wipe 1 & Scene 2
  setLayerVisibility("w1-wipe", !portraitMobile && inT1);
  if (!portraitMobile && inT1) {
    const tx1 = 120 - 240 * t1;
    applyLayerTransform("w1-wipe", tx1, 0, 1.02);
    const clipLeft = clamp(WIPE_CONFIG.w1.centerPct + tx1, 0, 100);
    sceneGroups.get(2).style.clipPath = `inset(0 0 0 ${clipLeft.toFixed(2)}%)`;
  } else if (s2Active) {
    clearClip(sceneGroups.get(2));
  }

  if (s2Active) {
    const s2T = clamp01((p - 0.18) / 0.13);
    applyLayerTransform(
      "s2-scene",
      px * 0.8 + (1 - s2T) * 1.6 * motionScale * hDrift,
      py * 0.5,
      1.09 + s2T * 0.03 * motionScale,
      "none",
      0,
      pan2,
    );
    const s2MidVisible = portraitMobile || !inT2 || t2 < 0.44;
    setLayerVisibility("s2-mid", s2MidVisible);
    if (s2MidVisible) {
      applyLayerTransform(
        "s2-mid",
        -px * 1.5 + s2T * 8 * motionScale * hDrift,
        -py * 1.0 + s2T * 7 * motionScale,
        1.04,
        "bottom-right",
        0,
        pan2,
      );
    }
    const s2NearVisible = portraitMobile || !inT1 || t1 >= 0.28;
    setLayerVisibility("s2-near", s2NearVisible);
    if (s2NearVisible) {
      applyLayerTransform(
        "s2-near",
        -px * 0.6,
        -py * 1.4 + s2T * 8 * motionScale,
        1.04 + s2T * 0.04 * motionScale,
        "bottom",
        0,
        pan2,
      );
    }
  }

  // Wipe 2 & Scene 3
  setLayerVisibility("w2-wipe", !portraitMobile && inT2);
  if (!portraitMobile && inT2) {
    const ty2 = 118 - 236 * t2;
    applyLayerTransform("w2-wipe", 0, ty2, 1.02);
    const clipTop = clamp(WIPE_CONFIG.w2.centerPct + ty2, 0, 100);
    sceneGroups.get(3).style.clipPath = `inset(${clipTop.toFixed(2)}% 0 0 0)`;
  } else if (s3Active) {
    clearClip(sceneGroups.get(3));
  }

  if (s3Active) {
    const s3T = clamp01((p - 0.36) / 0.13);
    applyLayerTransform(
      "s3-scene",
      px * 0.8 - s3T * 1.6 * motionScale * hDrift,
      py * 0.5,
      1.09 + s3T * 0.03 * motionScale,
      "none",
      0,
      pan3,
    );
    applyLayerTransform(
      "s3-mid",
      -px * 1.5 - s3T * 8 * motionScale * hDrift,
      -py * 1.0 + s3T * 7 * motionScale,
      1.04,
      "bottom-left",
      0,
      pan3,
    );
    const s3NearVisible = portraitMobile || !inT2 || t2 >= 0.44;
    setLayerVisibility("s3-near", s3NearVisible);
    if (s3NearVisible) {
      applyLayerTransform(
        "s3-near",
        -px * 2.4 - s3T * 11 * motionScale * hDrift,
        -py * 1.8 - s3T * 8 * motionScale,
        1.04,
        "top-left",
        0,
        pan3,
      );
    }
  }

  // T3: Symmetrical parting doors on desktop (portrait crossfades Scene 3 -> 4 cleanly)
  setLayerVisibility("w3-door-left", !portraitMobile && inT3);
  setLayerVisibility("w3-door-right", !portraitMobile && inT3);
  if (!portraitMobile && inT3) {
    let txLeft = 1.0;
    let txRight = -1.0;
    if (p < 0.517) {
      const u = clamp01((p - 0.49) / 0.027);
      txLeft = lerp(-54, 1.0, u);
      txRight = lerp(54, -1.0, u);
    } else if (p > 0.523) {
      const u = clamp01((p - 0.523) / 0.027);
      txLeft = lerp(1.0, -54, u);
      txRight = lerp(-1.0, 54, u);
    }
    applyLayerTransform("w3-door-left", txLeft, 0, 1.02);
    applyLayerTransform("w3-door-right", txRight, 0, 1.02);
  }

  // Scene 4 + T4 optical zoom-out blur on s4-near (fine-pointer desktop only)
  if (s4Active) {
    clearClip(sceneGroups.get(4));
    const s4T = clamp01((p - 0.55) / 0.13);
    applyLayerTransform(
      "s4-scene",
      px * 0.8 + (s4T - 0.5) * 2.0 * motionScale * hDrift,
      py * 0.5,
      1.09 + s4T * 0.03 * motionScale,
      "none",
      0,
      pan4,
    );
    const s4MidVisible = portraitMobile || !inT4 || t4 < 0.5;
    setLayerVisibility("s4-mid", s4MidVisible);
    if (s4MidVisible) {
      const extraDrop = inT4 && !portraitMobile ? t4 * 26 * motionScale : 0;
      applyLayerTransform(
        "s4-mid",
        -px * 0.6,
        -py * 1.0 + s4T * 16 * motionScale + extraDrop,
        1.03,
        "bottom",
        0,
        pan4,
      );
    }
    const nearScale =
      1.02 + s4T * 0.05 * motionScale + (inT4 && !portraitMobile ? t4 * 0.36 * motionScale : 0);
    const nearBlur =
      inT4 && !reduced && !portraitMobile && finePointerMedia.matches ? 5.0 * t4 : 0;
    applyLayerTransform(
      "s4-near",
      -px * 1.0,
      -py * 0.8,
      nearScale,
      "frame",
      nearBlur,
      pan4,
    );
  } else {
    applyLayerTransform("s4-near", 0, 0, 1.02, "frame", 0, pan4);
  }

  // Wipe 4 & Scene 5
  setLayerVisibility("w4-wipe", !portraitMobile && inT4);
  if (!portraitMobile && inT4) {
    const tx4 = -120 + 240 * t4;
    applyLayerTransform("w4-wipe", tx4, 0, 1.02);
    const clipRight = clamp(100 - (WIPE_CONFIG.w4.centerPct + tx4), 0, 100);
    sceneGroups.get(5).style.clipPath = `inset(0 ${clipRight.toFixed(2)}% 0 0)`;
  } else if (s5Active) {
    clearClip(sceneGroups.get(5));
  }

  if (s5Active) {
    const s5T = clamp01((p - 0.73) / 0.12);
    applyLayerTransform(
      "s5-scene",
      px * 0.8 + s5T * 1.4 * motionScale * hDrift,
      py * 0.5,
      1.09 + s5T * 0.03 * motionScale,
      "none",
      0,
      pan5,
    );
    const s5MidVisible = portraitMobile || !inT5 || t5 < 0.5;
    setLayerVisibility("s5-mid", s5MidVisible);
    if (s5MidVisible) {
      applyLayerTransform(
        "s5-mid",
        -px * 1.5 + s5T * 8 * motionScale * hDrift,
        -py * 1.0 + s5T * 7 * motionScale,
        1.04,
        "bottom-right",
        0,
        pan5,
      );
    }
    const s5NearVisible = portraitMobile || !inT4 || t4 >= 0.5;
    setLayerVisibility("s5-near", s5NearVisible);
    if (s5NearVisible) {
      applyLayerTransform(
        "s5-near",
        -px * 2.5 + s5T * 12 * motionScale * hDrift,
        -py * 1.8 - s5T * 8 * motionScale,
        1.04,
        "top-right",
        0,
        pan5,
      );
    }
  }

  // Wipe 5 & Scene 6
  setLayerVisibility("w5-wipe", !portraitMobile && inT5);
  if (!portraitMobile && inT5) {
    const ty5 = 118 - 236 * t5;
    applyLayerTransform("w5-wipe", 0, ty5, 1.02);
    const clipTop = clamp(WIPE_CONFIG.w5.centerPct + ty5, 0, 100);
    sceneGroups.get(6).style.clipPath = `inset(${clipTop.toFixed(2)}% 0 0 0)`;
  } else if (s6Active) {
    clearClip(sceneGroups.get(6));
  }

  if (s6Active) {
    const s6T = clamp01((p - 0.9) / 0.1);
    applyLayerTransform(
      "s6-scene",
      px * 0.8 + (s6T - 0.5) * 1.6 * motionScale * hDrift,
      py * 0.5,
      1.09 + s6T * 0.03 * motionScale,
      "none",
      0,
      pan6,
    );
    applyLayerTransform(
      "s6-mid",
      -px * 1.5 + s6T * 7 * motionScale * hDrift,
      -py * 1.0 + s6T * 6 * motionScale,
      1.04,
      "bottom-right",
      0,
      pan6,
    );
    const s6NearVisible = portraitMobile || !inT5 || t5 >= 0.5;
    setLayerVisibility("s6-near", s6NearVisible);
    if (s6NearVisible) {
      applyLayerTransform(
        "s6-near",
        -px * 2.5 + s6T * 10 * motionScale * hDrift,
        -py * 1.8 - s6T * 7 * motionScale,
        1.04,
        "top-right",
        0,
        pan6,
      );
    }
  }

  // Chapter copy windows (hidden cleanly once scrolled past trackSpan into Act II)
  setChapterState(2, overHub ? 0 : chapterFade(p, 0.18, 0.31));
  setChapterState(3, overHub ? 0 : chapterFade(p, 0.36, 0.49));
  setChapterState(4, overHub ? 0 : chapterFade(p, 0.55, 0.68));
  setChapterState(5, overHub ? 0 : chapterFade(p, 0.73, 0.85));
  setChapterState(6, overHub ? 0 : chapterFade(p, 0.9, 1.0, true));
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

    const trackSpan = getTrackSpan();
    const inHub =
      !(isScreenshot && forcedP !== null) && window.scrollY > trackSpan + 8;
    if (inHub) {
      const targetScene = getHubTargetScene();
      const snap = isScreenshot || isReducedMotion();
      for (const id of HUB_SCENE_IDS) {
        const goal = id === targetScene ? 1 : 0;
        if (snap) {
          hubWeights[id] = goal;
        } else {
          const dw = goal - hubWeights[id];
          if (Math.abs(dw) > 0.004) {
            hubWeights[id] += dw * 0.11;
            needsMore = true;
          } else {
            hubWeights[id] = goal;
          }
        }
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
    window.scrollTo({
      top: Math.round(0.24 * getTrackSpan()),
      behavior: isReducedMotion() || isScreenshot ? "auto" : "smooth",
    });
  });
}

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
      const yTarget = Math.round(pTarget * getTrackSpan());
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

// In-page anchor navigation respecting reduced motion and Act I->II jumps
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
    target.scrollIntoView({
      behavior: instant ? "auto" : "smooth",
      block: "start",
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
  mountProductPromise = import("./product-model.js?v=20261212-6")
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

// Interactive 3-step studio sequence demo
const demo = document.querySelector("[data-demo]");
if (demo) {
  const button = demo.querySelector("[data-play-demo]");
  const playTrigger = demo.querySelector("[data-play-trigger]");
  const seqStateEl = demo.querySelector("[data-seq-state]");
  const steps = [...demo.querySelectorAll("[data-scene-step]")];
  const nodeSteps = [...demo.querySelectorAll("[data-node-step]")];
  const captions = [
    "Your next take starts here.",
    "The look is set. Step into the light.",
    "Camera rolling. The frame is yours.",
    "Sound rolling. Now make something good.",
  ];
  const stateLabels = [
    "STANDBY",
    "LIGHTS SET",
    "CAMERA ROLLING",
    "TAKE LOCKED",
  ];
  let timer;
  let playing = false;
  let step = 0;

  const showStep = (value) => {
    step = value;
    demo.dataset.step = String(value);
    steps.forEach((el) =>
      el.setAttribute(
        "aria-pressed",
        String(Number(el.dataset.sceneStep) === value),
      ),
    );
    nodeSteps.forEach((el) =>
      el.setAttribute(
        "aria-pressed",
        String(Number(el.dataset.nodeStep) === value),
      ),
    );
    if (seqStateEl) {
      seqStateEl.textContent = stateLabels[value] || stateLabels[0];
    }
    demo.querySelector("[data-scene-caption]").textContent = captions[value];
    demo.querySelector("[data-demo-status]").textContent = value
      ? `Step ${value} of 3. ${captions[value]}`
      : captions[value];
  };

  const stop = () => {
    clearTimeout(timer);
    playing = false;
    button.textContent = step ? "Replay the sequence" : "Play the sequence";
    if (playTrigger) {
      playTrigger.setAttribute("aria-pressed", "false");
    }
  };

  const advance = () => {
    showStep(step + 1);
    if (step < 3) timer = setTimeout(advance, 2200);
    else timer = setTimeout(stop, 2200);
  };

  const togglePlayback = () => {
    if (playing) {
      stop();
      return;
    }
    clearTimeout(timer);
    if (isReducedMotion()) {
      showStep(3);
      stop();
      return;
    }
    playing = true;
    button.textContent = "Pause the sequence";
    if (playTrigger) {
      playTrigger.setAttribute("aria-pressed", "true");
    }
    showStep(0);
    advance();
  };

  button.addEventListener("click", togglePlayback);
  playTrigger?.addEventListener("click", togglePlayback);

  steps.forEach((el) =>
    el.addEventListener("click", () => {
      showStep(Number(el.dataset.sceneStep));
      stop();
    }),
  );

  nodeSteps.forEach((el) =>
    el.addEventListener("click", () => {
      showStep(Number(el.dataset.nodeStep));
      stop();
    }),
  );

  document.addEventListener("visibilitychange", () => {
    if (document.hidden) stop();
  });
  new IntersectionObserver(
    (entries) => {
      if (!entries[0].isIntersecting) stop();
    },
    { threshold: 0 },
  ).observe(demo);
  motionMedia.addEventListener("change", () => {
    if (motionMedia.matches) stop();
  });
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

// Embedded 0.4.0 model-by-model compatibility matrix filters & search
const compatRoot = document.querySelector("#compatibility-matrix");
const compatFilters = compatRoot?.querySelector("[data-compat-filters]");
if (compatRoot && compatFilters) {
  compatFilters.hidden = false;

  const rows = [...compatRoot.querySelectorAll("tbody tr[data-category]")];
  const categoryButtons = [
    ...compatFilters.querySelectorAll("[data-filter-category]"),
  ];
  const statusButtons = [
    ...compatFilters.querySelectorAll("[data-filter-status]"),
  ];
  const searchInput = compatFilters.querySelector("[data-filter-search]");
  const countEl = compatFilters.querySelector("[data-filter-count]");
  const emptyEl = compatRoot.querySelector("[data-filter-empty]");
  const wrapEl = compatRoot.querySelector("[data-matrix-wrap]");
  const resetBtn = compatRoot.querySelector("[data-filter-reset]");

  let activeCategory = "all";
  let activeStatus = "all";
  let searchQuery = "";

  const applyCompatFilters = () => {
    const query = searchQuery.trim().toLowerCase();
    let visible = 0;

    rows.forEach((row) => {
      const catOk =
        activeCategory === "all" || row.dataset.category === activeCategory;
      const statusOk =
        activeStatus === "all" || row.dataset.status === activeStatus;
      const textOk =
        !query || row.textContent.toLowerCase().includes(query);
      const match = catOk && statusOk && textOk;
      row.hidden = !match;
      if (match) visible += 1;
    });

    if (countEl) {
      countEl.textContent = `Showing ${visible} of ${rows.length} entries`;
    }
    if (emptyEl) emptyEl.hidden = visible !== 0;
    if (wrapEl) wrapEl.hidden = visible === 0;
  };

  const resetCompatFilters = () => {
    activeCategory = "all";
    activeStatus = "all";
    searchQuery = "";
    if (searchInput) searchInput.value = "";
    categoryButtons.forEach((b) =>
      b.setAttribute("aria-pressed", String(b.dataset.filterCategory === "all")),
    );
    statusButtons.forEach((b) =>
      b.setAttribute("aria-pressed", String(b.dataset.filterStatus === "all")),
    );
    applyCompatFilters();
  };

  categoryButtons.forEach((btn) =>
    btn.addEventListener("click", () => {
      activeCategory = btn.dataset.filterCategory || "all";
      categoryButtons.forEach((b) =>
        b.setAttribute("aria-pressed", String(b === btn)),
      );
      applyCompatFilters();
    }),
  );

  statusButtons.forEach((btn) =>
    btn.addEventListener("click", () => {
      activeStatus = btn.dataset.filterStatus || "all";
      statusButtons.forEach((b) =>
        b.setAttribute("aria-pressed", String(b === btn)),
      );
      applyCompatFilters();
    }),
  );

  searchInput?.addEventListener("input", () => {
    searchQuery = searchInput.value;
    applyCompatFilters();
  });

  resetBtn?.addEventListener("click", resetCompatFilters);

  const revealHashTarget = () => {
    const { hash } = window.location;
    if (!hash || hash === "#") return;
    const target = document.getElementById(hash.slice(1));
    if (target && compatRoot.contains(target) && target.hidden) {
      resetCompatFilters();
    }
  };

  window.addEventListener("hashchange", revealHashTarget);
  revealHashTarget();
  applyCompatFilters();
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
    "w1-wipe",
    "s3-scene",
    "s3-mid",
    "s3-near",
    "w2-wipe",
    "s4-scene",
    "s4-mid",
    "s4-near",
    "w3-door-left",
    "w3-door-right",
    "s5-scene",
    "s5-mid",
    "s5-near",
    "w4-wipe",
    "s6-scene",
    "s6-mid",
    "s6-near",
    "w5-wipe",
  ];
  const seqIllusQueue = [...document.querySelectorAll('.seq-illus[decoding="async"]')];
  const queue = [
    ...priority.map((name) => layers.get(name)).filter(Boolean),
    ...seqIllusQueue,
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
  const trackSpan = getTrackSpan();
  if (forcedP !== null) {
    window.scrollTo(0, Math.round(forcedP * trackSpan));
  }
  currentP = readScrollProgress();
  if (!(isScreenshot && forcedP !== null) && window.scrollY > trackSpan + 8) {
    const initialScene = getHubTargetScene();
    HUB_SCENE_IDS.forEach((id) => {
      hubWeights[id] = id === initialScene ? 1 : 0;
    });
  }
  renderStage(currentP);

  if (isScreenshot) {
    if (stageLoader) stageLoader.style.display = "none";
    const visibleImages = [...layers.values()].filter((img) => {
      const group = img.closest(".scene-group");
      if (group && !group.classList.contains("is-active")) return false;
      if (img.classList.contains("layer-wipe")) {
        return img.classList.contains("is-active");
      }
      return img.style.visibility !== "hidden";
    });
    if (coverLogoEl && currentP <= 0.13) visibleImages.push(coverLogoEl);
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
    window.requestIdleCallback(() => ensureProductMounted(), { timeout: 2000 });
  } else {
    window.setTimeout(() => ensureProductMounted(), 800);
  }
}

boot();
