(() => {
  const header = document.querySelector("[data-header]");
  const nav = document.querySelector("[data-nav]");
  const navToggle = document.querySelector("[data-nav-toggle]");
  const yearTarget = document.querySelector("[data-year]");
  const params = new URLSearchParams(window.location.search);
  const reducedMotion =
    params.get("reducedMotion") === "1" ||
    window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  const coarsePointer = window.matchMedia("(pointer: coarse)").matches;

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
        if (window.innerWidth <= 780) {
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
        window.innerWidth > 780 &&
        navToggle.getAttribute("aria-expanded") === "true"
      ) {
        setNavOpen(false);
      }
    });
  }

  // Subtle desktop-only pointer + scroll parallax for 4K subpage backdrop
  const backdropLayers = Array.from(
    document.querySelectorAll("[data-subpage-layer]")
  );

  if (backdropLayers.length > 0 && !reducedMotion && !coarsePointer) {
    const depthScale = { scene: 1, mid: 1.8, near: 2.8 };
    let targetX = 0;
    let targetY = 0;
    let currentX = 0;
    let currentY = 0;
    let rafId = 0;

    const clamp = (val, min, max) => Math.max(min, Math.min(max, val));

    const renderLayers = () => {
      rafId = 0;
      currentX += (targetX - currentX) * 0.14;
      currentY += (targetY - currentY) * 0.14;

      const maxScroll = Math.max(
        1,
        document.documentElement.scrollHeight - window.innerHeight
      );
      const scrollRatio = clamp(window.scrollY / maxScroll, 0, 1);

      backdropLayers.forEach((layer) => {
        const kind = layer.getAttribute("data-subpage-layer") || "scene";
        const factor = depthScale[kind] || 1;
        const px = clamp(currentX * 9 * factor, -28, 28);
        const py = clamp(
          currentY * 7 * factor - scrollRatio * 14 * factor,
          -34,
          28
        );
        layer.style.setProperty("--px", `${px.toFixed(2)}px`);
        layer.style.setProperty("--py", `${py.toFixed(2)}px`);
      });

      if (
        Math.abs(targetX - currentX) > 0.002 ||
        Math.abs(targetY - currentY) > 0.002
      ) {
        rafId = window.requestAnimationFrame(renderLayers);
      }
    };

    const scheduleRender = () => {
      if (!rafId) {
        rafId = window.requestAnimationFrame(renderLayers);
      }
    };

    window.addEventListener(
      "pointermove",
      (event) => {
        const w = Math.max(1, window.innerWidth);
        const h = Math.max(1, window.innerHeight);
        targetX = clamp((event.clientX / w - 0.5) * 2, -1, 1);
        targetY = clamp((event.clientY / h - 0.5) * 2, -1, 1);
        scheduleRender();
      },
      { passive: true }
    );

    window.addEventListener("scroll", scheduleRender, { passive: true });
    scheduleRender();
  }

  // Staggered spring-arrive reveals with reduced-motion and no-JS fallback
  const revealNodes = Array.from(document.querySelectorAll(".reveal"));

  if (
    revealNodes.length > 0 &&
    !reducedMotion &&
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

  // Progressive compatibility matrix filters + live search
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

    let activeCategory = "all";
    let activeStatus = "all";
    let searchQuery = "";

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
  }
})();
