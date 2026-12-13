(() => {
  const header = document.querySelector("[data-header]");
  const nav = document.querySelector("[data-nav]");
  const navToggle = document.querySelector("[data-nav-toggle]");
  const yearTarget = document.querySelector("[data-year]");
  const params = new URLSearchParams(window.location.search);
  const forcedReducedMotion = params.get("reducedMotion") === "1";
  const motionMedia = window.matchMedia("(prefers-reduced-motion: reduce)");
  const finePointerMedia = window.matchMedia("(pointer: fine)");

  const isReducedMotion = () => forcedReducedMotion || motionMedia.matches;
  const canUsePointerParallax = () =>
    finePointerMedia.matches && !isReducedMotion();
  const isPortraitMobile = () => window.innerWidth < window.innerHeight;

  const clamp = (val, min, max) => Math.max(min, Math.min(max, val));
  const clamp01 = (val) => clamp(val, 0, 1);
  const smoothstep = (edge0, edge1, x) => {
    const t = clamp01((x - edge0) / Math.max(1, edge1 - edge0));
    return t * t * (3 - 2 * t);
  };

  if (yearTarget) {
    const year = Math.max(2026, new Date().getFullYear());
    yearTarget.textContent = String(year);
  }

  const syncHeaderScroll = () => {
    if (!header) return;
    header.classList.toggle("is-scrolled", window.scrollY > 16);
  };

  syncHeaderScroll();
  window.addEventListener("scroll", syncHeaderScroll, { passive: true });

  const setNavOpen = (open, restoreFocus = false) => {
    if (!nav || !navToggle) return;
    nav.classList.toggle("is-open", open);
    navToggle.setAttribute("aria-expanded", String(open));
    navToggle.textContent = open ? "Close -" : "Menu +";
    if (!open && restoreFocus) {
      navToggle.focus();
    }
  };

  if (nav && navToggle) {
    navToggle.addEventListener("click", () => {
      const isOpen = navToggle.getAttribute("aria-expanded") === "true";
      setNavOpen(!isOpen);
    });

    nav.querySelectorAll("a").forEach((link) => {
      link.addEventListener("click", () => {
        if (window.innerWidth <= 860) {
          setNavOpen(false);
        }
      });
    });

    document.addEventListener("click", (event) => {
      if (navToggle.getAttribute("aria-expanded") !== "true") return;
      if (header && !header.contains(event.target)) {
        setNavOpen(false);
      }
    });

    document.addEventListener("keydown", (event) => {
      if (
        event.key === "Escape" &&
        navToggle.getAttribute("aria-expanded") === "true"
      ) {
        setNavOpen(false, true);
      }
    });

    window.addEventListener("resize", () => {
      if (
        window.innerWidth > 860 &&
        navToggle.getAttribute("aria-expanded") === "true"
      ) {
        setNavOpen(false);
      }
    });
  }

  // 2.5D multi-plane 4K parallax backdrop + Scene 4 -> Scene 6 crossfade
  const stageEl = document.querySelector("[data-subpage-stage]");
  const sceneGroups = new Map();
  document.querySelectorAll("[data-subpage-scene]").forEach((group) => {
    sceneGroups.set(Number(group.getAttribute("data-subpage-scene")), group);
  });
  const layers = new Map();
  document.querySelectorAll("[data-subpage-layer]").forEach((img) => {
    layers.set(img.getAttribute("data-subpage-layer"), img);
  });
  const subpageParallaxEls = Array.from(
    document.querySelectorAll("[data-subpage-parallax]")
  );
  const compatNotesTrigger =
    document.getElementById("notes-title") ||
    document.querySelector(".compat-notes");
  const subpageMainEl = document.querySelector(".subpage-main");

  const PORTRAIT_SCENE_PAN = {
    1: 26,
    4: 0,
    6: -24,
  };

  let cachedViewportW = window.innerWidth || 1440;
  let cachedViewportH = window.innerHeight || 900;
  let cachedStageWidth = cachedViewportW;
  let lastViewportWidth = cachedViewportW;
  let cachedDocScrollable = 1;
  let cachedNotesTop = 0;

  const measureSubpageLayout = () => {
    cachedViewportW = Math.max(
      1,
      window.innerWidth || document.documentElement.clientWidth || 1440
    );
    cachedViewportH = Math.max(
      1,
      window.innerHeight || document.documentElement.clientHeight || 900
    );
    lastViewportWidth = cachedViewportW;
    cachedStageWidth = stageEl?.offsetWidth || cachedViewportW;
    cachedDocScrollable = Math.max(
      1,
      (document.documentElement.scrollHeight || cachedViewportH) -
        cachedViewportH
    );
    cachedNotesTop = compatNotesTrigger
      ? compatNotesTrigger.getBoundingClientRect().top + window.scrollY
      : cachedDocScrollable * 0.85;
  };

  const clampAnchor = (tx, ty, anchor) => {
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
  };

  const getPortraitPan = (sceneId) => {
    if (!isPortraitMobile()) return 0;
    const maxPan = Math.max(
      0,
      ((cachedStageWidth - cachedViewportW) /
        (2 * Math.max(1, cachedStageWidth))) *
        100 -
        4.0
    );
    return clamp(PORTRAIT_SCENE_PAN[sceneId] || 0, -maxPan, maxPan);
  };

  const applyLayerTransform = (
    name,
    tx,
    ty,
    scale = 1,
    anchor = "none",
    panX = 0
  ) => {
    const el = layers.get(name);
    if (!el) return;
    const [cx, cy] = clampAnchor(tx, ty, anchor);
    el.style.transform = `translate3d(${(cx + panX).toFixed(3)}%, ${cy.toFixed(3)}%, 0) scale(${scale.toFixed(4)})`;
  };

  const clearLayerTransforms = () => {
    layers.forEach((el) => {
      if (el.style.transform) el.style.transform = "";
    });
  };

  const renderSceneLayers = (sceneId, scrollRatio, px, py) => {
    const drift = (scrollRatio - 0.5) * 3.0;
    const hDrift = isPortraitMobile() ? 0.35 : 1;
    const pan = getPortraitPan(sceneId);
    switch (sceneId) {
      case 1:
        applyLayerTransform("s1-scene", px * 0.8, py * 0.5, 1.09, "none", pan);
        applyLayerTransform(
          "s1-near",
          -px * 2.0,
          -py * 1.4,
          1.04,
          "right",
          pan
        );
        break;
      case 4:
        applyLayerTransform(
          "s4-scene",
          px * 0.8 + drift * 0.6 * hDrift,
          py * 0.5,
          1.09,
          "none",
          pan
        );
        applyLayerTransform(
          "s4-mid",
          -px * 0.8,
          -py * 1.0 + drift * 1.3,
          1.03,
          "bottom",
          pan
        );
        applyLayerTransform("s4-near", -px * 1.2, -py * 0.9, 1.03, "frame", pan);
        break;
      case 6:
        applyLayerTransform(
          "s6-scene",
          px * 0.8 + drift * 0.5 * hDrift,
          py * 0.5,
          1.09,
          "none",
          pan
        );
        applyLayerTransform(
          "s6-mid",
          -px * 1.4,
          -py * 1.0 + drift * 1.3,
          1.04,
          "bottom-right",
          pan
        );
        applyLayerTransform(
          "s6-near",
          -px * 2.2 - drift * 1.1 * hDrift,
          -py * 1.6,
          1.04,
          "top-right",
          pan
        );
        break;
    }
  };

  const updateSubpageElementParallax = () => {
    if (!canUsePointerParallax()) {
      subpageParallaxEls.forEach((el) => {
        if (el.style.transform) el.style.transform = "";
      });
      return;
    }
    const vh = Math.max(1, cachedViewportH);
    subpageParallaxEls.forEach((el) => {
      const rect = el.getBoundingClientRect();
      const rel = clamp(
        (rect.top + rect.height * 0.5 - vh * 0.5) / (vh * 0.65),
        -1,
        1
      );
      const shiftY = clamp(rel * -10, -10, 10);
      el.style.transform = `translate3d(0, ${shiftY.toFixed(1)}px, 0)`;
    });
  };

  if (sceneGroups.size > 0) {
    let targetX = 0;
    let targetY = 0;
    let pointerX = 0;
    let pointerY = 0;
    let rafId = 0;

    const renderBackdrop = () => {
      rafId = 0;
      const reduced = isReducedMotion();
      const pointerActive = canUsePointerParallax();

      if (pointerActive) {
        pointerX += (targetX - pointerX) * 0.14;
        pointerY += (targetY - pointerY) * 0.14;
      } else {
        pointerX = 0;
        pointerY = 0;
      }

      const scrollRatio = clamp01(window.scrollY / cachedDocScrollable);

      if (sceneGroups.has(4) && sceneGroups.has(6)) {
        const halfWin = Math.max(1, 0.28 * cachedViewportH);
        const probeY = window.scrollY + cachedViewportH * 0.55;
        let t = 0;
        if (reduced) {
          t = probeY >= cachedNotesTop ? 1 : 0;
        } else {
          t = smoothstep(
            cachedNotesTop - halfWin,
            cachedNotesTop + halfWin,
            probeY
          );
        }
        const weights = { 4: 1 - t, 6: t };
        [4, 6].forEach((id) => {
          const group = sceneGroups.get(id);
          const w = weights[id];
          const active = w > 0.008;
          group.classList.toggle("is-active", active);
          group.style.opacity = active ? w.toFixed(4) : "0";
          if (active && !reduced) {
            renderSceneLayers(id, scrollRatio, pointerX, pointerY);
          }
        });
      } else if (sceneGroups.has(1)) {
        const group = sceneGroups.get(1);
        group.classList.add("is-active");
        group.style.opacity = "1";
        if (!reduced) {
          renderSceneLayers(1, scrollRatio, pointerX, pointerY);
        }
      }

      if (reduced) {
        clearLayerTransforms();
      }
      updateSubpageElementParallax();

      if (
        pointerActive &&
        (Math.abs(targetX - pointerX) > 0.002 ||
          Math.abs(targetY - pointerY) > 0.002)
      ) {
        rafId = window.requestAnimationFrame(renderBackdrop);
      }
    };

    const scheduleBackdrop = () => {
      if (!rafId) {
        rafId = window.requestAnimationFrame(renderBackdrop);
      }
    };

    measureSubpageLayout();
    renderBackdrop();

    window.addEventListener("scroll", scheduleBackdrop, { passive: true });
    window.addEventListener(
      "pointermove",
      (event) => {
        if (!canUsePointerParallax()) return;
        targetX = clamp((event.clientX / cachedViewportW - 0.5) * 2, -1, 1);
        targetY = clamp((event.clientY / cachedViewportH - 0.5) * 2, -1, 1);
        scheduleBackdrop();
      },
      { passive: true }
    );
    window.addEventListener("load", () => {
      measureSubpageLayout();
      scheduleBackdrop();
    });
    document.fonts?.ready?.then(() => {
      measureSubpageLayout();
      scheduleBackdrop();
    });
    window.addEventListener(
      "resize",
      () => {
        const nextW =
          window.innerWidth || document.documentElement.clientWidth || 1440;
        if (nextW !== lastViewportWidth || finePointerMedia.matches) {
          measureSubpageLayout();
          scheduleBackdrop();
        }
      },
      { passive: true }
    );
    if (subpageMainEl && "ResizeObserver" in window) {
      const ro = new ResizeObserver(() => {
        measureSubpageLayout();
        scheduleBackdrop();
      });
      ro.observe(subpageMainEl);
    }
    motionMedia.addEventListener?.("change", () => {
      measureSubpageLayout();
      scheduleBackdrop();
    });
  }

  // Staggered spring-arrive reveals with reduced-motion and no-JS fallback
  const revealNodes = Array.from(document.querySelectorAll(".reveal"));

  if (
    revealNodes.length > 0 &&
    !isReducedMotion() &&
    "IntersectionObserver" in window
  ) {
    document.documentElement.classList.add("js-reveal");

    revealNodes.forEach((node) => {
      const delayIndex = Number(node.getAttribute("data-delay") || 0);
      if (delayIndex > 0) {
        node.style.setProperty("--reveal-delay", `${delayIndex * 70}ms`);
      }
      const rect = node.getBoundingClientRect();
      if (rect.top < window.innerHeight * 0.94) {
        node.classList.add("is-visible");
      }
    });

    const observer = new IntersectionObserver(
      (entries) => {
        entries.forEach((entry) => {
          if (entry.isIntersecting) {
            entry.target.classList.add("is-visible");
            observer.unobserve(entry.target);
          }
        });
      },
      { rootMargin: "0px 0px -6% 0px", threshold: 0.05 }
    );

    revealNodes.forEach((node) => {
      if (!node.classList.contains("is-visible")) {
        observer.observe(node);
      }
    });
  } else {
    revealNodes.forEach((node) => node.classList.add("is-visible"));
  }

  // Progressive compatibility matrix filters + ?q= URL-synced live search
  const filterBar = document.querySelector("[data-compat-filters]");
  const matrixWrap = document.querySelector("[data-matrix-wrap]");
  const rows = Array.from(document.querySelectorAll("tbody tr[data-category]"));

  if (filterBar && rows.length > 0) {
    filterBar.hidden = false;

    const categoryButtons = Array.from(
      filterBar.querySelectorAll("[data-filter-category]")
    );
    const statusButtons = Array.from(
      filterBar.querySelectorAll("[data-filter-status]")
    );
    const searchInput = filterBar.querySelector("[data-filter-search]");
    const countLabel = filterBar.querySelector("[data-filter-count]");
    const emptyNotice = document.querySelector("[data-filter-empty]");
    const resetButtons = Array.from(
      document.querySelectorAll("[data-filter-reset]")
    );

    const initialQuery = (params.get("q") || "").trim();
    let activeCategory = "all";
    let activeStatus = "all";
    let searchQuery = initialQuery;

    if (searchInput && initialQuery) {
      searchInput.value = initialQuery;
    }

    const syncSearchUrl = (value) => {
      if (!window.history || typeof window.history.replaceState !== "function") {
        return;
      }
      const nextUrl = new URL(window.location.href);
      const trimmed = value.trim();
      if (trimmed) {
        nextUrl.searchParams.set("q", trimmed);
      } else {
        nextUrl.searchParams.delete("q");
      }
      window.history.replaceState(
        null,
        "",
        `${nextUrl.pathname}${nextUrl.search}${nextUrl.hash}`
      );
    };

    const updateButtons = (buttons, attr, activeValue) => {
      buttons.forEach((button) => {
        const value = button.getAttribute(attr);
        button.setAttribute("aria-pressed", String(value === activeValue));
      });
    };

    const applyFilters = () => {
      let visibleCount = 0;
      const needle = searchQuery.trim().toLowerCase();

      rows.forEach((row) => {
        const rowCategory = row.getAttribute("data-category") || "";
        const rowStatus = row.getAttribute("data-status") || "";
        const matchesCategory =
          activeCategory === "all" || rowCategory === activeCategory;
        const matchesStatus =
          activeStatus === "all" || rowStatus === activeStatus;
        const matchesSearch =
          !needle || (row.textContent || "").toLowerCase().includes(needle);
        const show = matchesCategory && matchesStatus && matchesSearch;

        row.hidden = !show;
        if (show) visibleCount += 1;
      });

      if (countLabel) {
        countLabel.textContent = `Showing ${visibleCount} of ${rows.length} entries`;
      }
      if (matrixWrap) {
        matrixWrap.hidden = visibleCount === 0;
      }
      if (emptyNotice) {
        emptyNotice.hidden = visibleCount !== 0;
      }
    };

    const resetFilters = () => {
      activeCategory = "all";
      activeStatus = "all";
      searchQuery = "";
      if (searchInput) {
        searchInput.value = "";
      }
      syncSearchUrl("");
      updateButtons(categoryButtons, "data-filter-category", activeCategory);
      updateButtons(statusButtons, "data-filter-status", activeStatus);
      applyFilters();
    };

    categoryButtons.forEach((button) => {
      button.addEventListener("click", () => {
        activeCategory = button.getAttribute("data-filter-category") || "all";
        updateButtons(categoryButtons, "data-filter-category", activeCategory);
        applyFilters();
      });
    });

    statusButtons.forEach((button) => {
      button.addEventListener("click", () => {
        activeStatus = button.getAttribute("data-filter-status") || "all";
        updateButtons(statusButtons, "data-filter-status", activeStatus);
        applyFilters();
      });
    });

    if (searchInput) {
      searchInput.addEventListener("input", () => {
        searchQuery = searchInput.value;
        syncSearchUrl(searchQuery);
        applyFilters();
      });
    }

    resetButtons.forEach((button) => {
      button.addEventListener("click", resetFilters);
    });

    const revealHashTarget = () => {
      const hash = window.location.hash.replace(/^#/, "");
      if (!hash) return;
      const target = document.getElementById(hash);
      if (target && target.hidden) {
        resetFilters();
        target.scrollIntoView({ block: "start" });
      }
    };

    window.addEventListener("hashchange", revealHashTarget);
    applyFilters();
    revealHashTarget();

    if (initialQuery && !window.location.hash) {
      const matrixHeading = document.getElementById("matrix-title");
      if (matrixHeading) {
        window.requestAnimationFrame(() => {
          matrixHeading.scrollIntoView({
            behavior: isReducedMotion() ? "auto" : "smooth",
            block: "start",
          });
        });
      }
    }
  }
})();
