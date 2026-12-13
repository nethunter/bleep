# Ble(e)p website

The static marketing site for [bleep.hml.tech](https://bleep.hml.tech), hosted
with Firebase Hosting in the `hml-studio` Google Cloud project.

## Preview locally

No install or bundler is required. Serve the directory over HTTP so the 4K
parallax layers, ES modules, and 3D CAD geometry load without CORS errors:

```sh
python3 -m http.server 8765 --directory website --bind 127.0.0.1
```

For a preview with Firebase routing, clean URLs, and CSP headers:

```sh
cd website
firebase serve --only hosting --project hml-studio
```

## Two-act architecture and brand system

The site presents Ble(e)p as an open-source DIY studio controller in a Nocturnal
Indie Cinema Set palette: dark soundstage canvas (`#0b0e13`), elevated slate
cards (`#12161f` and `#181d29`), warm ivory ink (`#f4efe6` and `#d8d0c3`),
signal orange (`#f06838` with `#111318` dark ink on solid controls), and
Ble(e)p cyan (`#35c7f2`) and violet (`#9b6bff`) accents. There is no checkout or
implied finished-product availability.

### Act I: 4K Nano Banana 3 parallax stage

- `index.html`, `styles.css`, `app.js`: fixed full-viewport stage over an
  `820lvh` scroll track (`#scroll-track`) driving six uninterrupted layered 4K
  soundstage scenes (`s1` through `s6`) inside an 8% overscan `16:9` container
  (inline chapter click-out buttons removed so Act I flows cleanly as a pure
  visual story while `#site-toc-panel` handles on-demand jumps):
  - Scene 1 (`0.000..0.130`): Z-sandwiched official `assets/brand/bleep-logo.webp`
    (`.cover-logo`) and `h1.cover-subtitle` over `s1-scene` and behind
    `s1-mid` and `s1-near`, plus a first-frame frosted `.scroll-cue` pill at
    bottom-center (`opacity: 1` for `p <= 0.03`, fading out across `0.03..0.08`
    and jumping to Scene 2 on click).
  - Always-accessible navigation chrome: `.brand-button` (top-left) and
    `.header-quick-links` stay hidden and `inert` for `p < 0.04` and reveal at
    `p >= 0.04`, while `.toc-wrap` (`[data-toc-toggle]` + live
    `[data-toc-progress]` `0%..100%`) remains available from `p = 0.00` to
    `100%` to open the smoked-glass `#site-toc-panel` drawer via desktop hover,
    click, or keyboard across all Act I chapters and Act II sections.
  - Five one-way physical transitions clip incoming plates behind solid
    soundstage wipe/door layers (`w1-wipe`, `w2-wipe`, closing/opening
    `w3-door-left` + `w3-door-right`, `w4-wipe`, and `w5-wipe`) and cull
    outgoing scenes so at most 6 4K layers are active at any scroll position.
  - Fine-pointer parallax is disabled automatically on `(pointer: coarse)`,
    `prefers-reduced-motion: reduce`, and `?reducedMotion=1`.
  - Mobile stability & 60fps touch: `#scroll-track` (`820lvh`), `#stage`
    (`100lvh`), and `.stage-16x9` (`108lvh`) lock to the large viewport height
    so mobile URL-bar collapse never shifts scroll progress; `app.js` caches
    layout offsets (ignoring height-only mobile resize events), tracks touch
    1:1 without lerp lag, crossfades portrait scenes smoothly (`0 -> 1` opacity),
    idle-decodes upcoming `s2..s6` / `w1..w5` WebPs via `img.decode()`, and
    disables heavy `backdrop-filter` blur on large scrolling coarse/mobile
    cards while keeping light blur on compact floating pills.
- `assets/layers/`: 24 3840x2160 WebP plates (`s1..s6-{scene,mid,near}-3840.webp`,
  `w1-wipe-3840.webp`, `w2-wipe-3840.webp`, `w3-door-left-3840.webp`,
  `w3-door-right-3840.webp`, `w4-wipe-3840.webp`, `w5-wipe-3840.webp`).

### Act II: Continuous 4K backdrop + smoked glass hub (`#product-hub`)

Directly below `#scroll-track`, `#product-hub` sits transparently over the fixed
4K stage (`#stage`) so the continuous nocturnal soundstage world stays visible
from `0%` to `100%` scroll:

- **Unified 4K world & `.stage-hub-veil`**: as `scrollY` crosses `trackSpan`,
  `app.js` ramps `.stage-hub-veil` (`opacity: 0 -> 1`), crossfades the active 4K
  scene cleanly per section (`#problem-solution` -> Scene `1`, `#live-demo` ->
  Scene `2`, `#supported-gear` -> Scene `4`, `#contribute-build` / `#faq` /
  footer -> Scene `6`), and drives gentle 3-plane scroll + pointer parallax
  alongside `[data-hub-parallax]` drift.
- **Nocturnal Cinema Smoked Glass**: cards across Act II use translucent smoked
  glass (`rgba(13, 17, 25, 0.72)`, `backdrop-filter: blur(18px) saturate(125%)`,
  hairline ivory rim, and `inset` top highlight) with bar-free floating corner
  header controls and no rigid horizontal section dividers.
- `#problem-solution`: floating `assets/brand/bleep-mascot.webp` with
  concentric `.signal-ripple` rings, solo-studio vs. Ble(e)p contrast cards,
  five-metric hardware spec strip, and local brand wordmark strip
  (`assets/brands/*`).
- `#live-demo`:
  - `#demo-sequence`: interactive `16:9` Rendered Studio Sequence Stage
    (`.seq-illus-stage`) crossfading four pixel-locked `1920x1080` studio
    illustrations (`assets/sequence/seq-step-{0..3}.webp`, warm-decoded on
    idle) from standby to tungsten softboxes, crimson camera tally + live LCD,
    and active audio VU meters, paired with compact `.seq-hud-controller`
    (`sequence-ready.png` / `sequence-running.png`, clickable 2 o'clock side
    trigger, `[data-seq-state]`) and `.seq-hud-nodes` (`icon-lights`,
    `icon-cameras`, `icon-recorders` + 6-bar `.seq-vu` meter) that stack cleanly
    below the `16:9` stage on mobile (`<= 760px`).
  - `#demo-hardware` & `#demo-light`: two frameless open-air showcases directly
    over the studio canvas (no enclosing card boxes): `#demo-hardware` pairs
    specs, 5 body + 3 button swatches, and `screen-tour.js` controls with a
    transparent `.product-stage` where the real Three.js `0.180.0` STL CAD
    enclosure (`product-model.js`, pre-mounted via `rootMargin: "1200px 0px"`
    and idle hook with `assets/device-poster.svg` fallback) floats over
    `.stage-rings`; `#demo-light` pairs the open-air `240x240` Round Light
    Control (`CCT` / `RGB`, Kelvin, Tint, Bri, Hue Wheel, Sat,
    `TURN OFF / TURN ON`) and its reactive ambient glow with panel controls.
- `#supported-gear`: five category cards using the 3D character icons
  (`icon-cameras`, `icon-lights`, `icon-recorders`, `icon-motion`,
  `icon-switches`), exact `0.4.0` model names and evidence pills, and the
  embedded `#compatibility-matrix` (four-label evidence legend, live search,
  icon-badged category/status filter chips, and all 24 `0.4.0` rows alongside a
  link to standalone `compatibility.html`).
- `#contribute-build`: **Build Your Ble(e)p** (BOM, printable `3MF`/`STL`/`STEP`,
  firmware `0.4.0` + 24-page Owner's Guide PDF) and **Contribute to Ble(e)p
  (Apache 2.0)** (C++17 drivers + `128+` host tests + `ui_sim`, sanitized BLE
  captures via `capture-workflow.md`, open hardware gates in `device-support.md`,
  and enclosure/docs remixes).
- `#faq` & Footer: five `<details>` accordions, `bleep-logo.webp`, and links
  (`GitHub`, `YouTube`, `Compatibility`, `Owner's guide`, `Contributing`).

### Brand assets and Ble(e)p animation system

- `assets/brand/`: ten alpha-preserved WebP assets exported from official project
  artwork: `bleep-logo.webp` (`960x295`), `bleep-mascot.webp` (`320x315`), and
  eight `256x256` 3D character icons (`icon-cameras.webp`, `icon-lights.webp`,
  `icon-recorders.webp`, `icon-motion.webp`, `icon-switches.webp`,
  `icon-scenes.webp`, `icon-portal.webp`, `icon-devices.webp`).
- Favicons (`assets/favicon.png`, `assets/favicon.svg`,
  `assets/apple-touch-icon.png`): mascot-derived browser and Apple touch icons
  shared across `index.html`, `compatibility.html`, and `404.html`.
- Playful spring physics (`--spring: cubic-bezier(0.34, 1.56, 0.64, 1)`),
  `@keyframes bleep-halo` loader glow, `@keyframes mascot-bob` gentle float,
  `@keyframes signal-ripple` concentric cyan/violet/orange BLE rings, and
  staggered `IntersectionObserver` `.reveal` / `arrive` entrances. Motion freezes
  under `prefers-reduced-motion: reduce`, `?reducedMotion=1`, and `?screenshot=1`.

### Companion subpages

- `compatibility.html`: standalone `0.4.0` device compatibility ledger (24
  entries, status evidence key, external phone camera-setting guides, stable
  `#phone-pixel-evidence` and `#phones` row anchors, and closing contribution CTA
  linking to `CONTRIBUTING.md` and `capture-workflow.md`) layered over a fixed
  4K multi-plane backdrop (`s4-scene`, `s4-mid`, `s4-near`).
- `404.html`: off-script error page over a fixed 4K backdrop (`s1-scene`,
  `s1-near`) using root-relative asset URLs, official `bleep-logo.webp`, and
  floating `bleep-mascot.webp` with signal ripples so nested unknown routes
  resolve styles, fonts, images, and scripts cleanly.
- `subpages.css`: shared dark soundstage stylesheet for `compatibility.html` and
  `404.html` with fixed `100lvh` `.subpage-backdrop` + softened
  `.subpage-scrim` luminance matching `.stage-hub-veil`, Nocturnal Cinema
  Smoked Glass cards (`rgba(13, 17, 25, 0.76)`, `backdrop-filter: blur(18px)
  saturate(125%)`, switching scrolling cards to crisp `rgba(13, 17, 25, 0.86)`
  without heavy blur on coarse/mobile viewports), bar-free corner navigation,
  cyan/violet/orange accents, WCAG AA evidence status badges, spring reveals,
  and responsive card-row layout without harsh section dividers.
- `subpages.js`: mobile menu toggle, dynamic footer year, desktop-only pointer
  and scroll parallax for `[data-subpage-layer]`, staggered `.reveal` observer
  with reduced-motion/no-JS fallback, and progressive icon-badged category,
  status, and live search filtering on `compatibility.html` (auto-resetting on
  `#phone-pixel-evidence` or `#phones` hash navigation).

### Deterministic QA hooks

`app.js` exposes query-parameter hooks for repeatable browser capture and
automated contrast checks:

- `?p=<0..1>`: jump directly to an exact normalized scroll progress against
  `#scroll-track`.
- `?screenshot=1`: disables scroll smoothing, hides `#stage-loader` immediately,
  scrolls to `Math.round(p * trackSpan)`, waits for visible `<img>` decoding,
  `document.fonts.ready`, and two animation frames, then sets
  `document.body.id = "screenshot-ready"`.
- `?reducedMotion=1`: forces reduced-motion behavior (disables pointer parallax,
  ripples, and autoplay smoothing).

## Preserved 0.4.0 assets and maintenance

Three.js **0.180.0** is pinned and vendored under `assets/vendor/` with its MIT
license. `Archivo Black`, `Manrope`, and `DM Mono` are self-hosted as Latin
WOFF2 subsets under `assets/fonts/` with their SIL Open Font Licenses. Firebase
enforces a strict CSP (`script-src 'self'`, `style-src 'self' 'unsafe-inline'`,
`font-src 'self'`, `connect-src 'self'`) with zero inline `<script>` blocks,
zero inline event attributes, and zero third-party runtime requests.

The top, bottom, and button STL files under `assets/models/` are byte-for-byte
copies of `hardware/Bleep Remote {Top,Bottom,Button}.stl`. When the enclosure
changes, refresh these copies together and inspect the assembled model while
preserving original assembly coordinates. The LCD-MIANBAN display cover, USB-C
socket, and SS12D00 power switch are exported from the STEP assembly with
`tools/export_website_components.py` (Python 3.12, `cadquery-ocp==7.8.1.1`,
`vtk==9.3.1`).

Preserved `0.4.0` marketing/fallback assets and `ui_sim` captures remain under
`assets/`, `assets/screens/`, and `downloads/bleep-instruction-manual.pdf`:

| Website frame | Simulator capture |
| --- | --- |
| `sequence-ready.png` | `24_scenes_run_ready.png` |
| `sequence-running.png` | `26_scenes_armed.png` |
| `light-cct.png` | `20e_aputure_light_cct_optimistic.png` |
| `light-rgb.png` | `20f_aputure_light_rgb.png` |
| `camera-ready.png` | `12_canon_ready.png` |
| `camera-recording.png` | `13_canon_recording.png` |
| `audio-ready.png` | `19_tascam_ready.png` |
| `audio-recording.png` | `20_tascam_recording.png` |
| `motion-keypoints.png` | `06_shark_keys.png` |
| `motion-run.png` | `07_shark_run.png` |

`assets/device-poster.svg`, `assets/ui-sequence.png`, and `assets/og-card.png`
remain unchanged for static/OG/WebGL-fallback usage. A website redesign does not
regenerate `downloads/bleep-instruction-manual.pdf`.

Keep asset URLs versioned (`?v=YYYYMMDD-N`, currently `?v=20261212-6` on main
stage/sequence files and `?v=20261212-4` on subpages)
when changing CSS, JS, fonts, brand artwork, or geometry because `firebase.json`
serves static assets with a one-week immutable cache
(`max-age=604800,immutable`).

### Brand artwork sources

`assets/brands/` stores locally hosted manufacturer artwork rendered as
ink-colored CSS alpha masks with original proportions preserved. Logo use
identifies equipment and does not imply manufacturer endorsement.

| File | Official source | Preparation |
| --- | --- | --- |
| `canon.svg` | <https://global.canon/01cmn/img/common/logo-sp.svg> | Extracted five Canon wordmark paths; omitted Global text |
| `amaran.svg` | <https://amarancreators.com/> | Extracted inline header SVG |
| `insta360.svg` | <https://res.insta360.com/static/1a22851807665e5431fd7f77b62a9102/Insta360_Primary%20logo%20-%20Black%26transparent%20-%20Online.pdf> | Converted vector PDF via Poppler `pdftocairo -svg` |
| `tascam.svg` | <https://tascam.com/wp-content/themes/tascam/assets/img/logo.svg> | Tightened view box |
| `ifootage.png` | <https://www.ifootagegear.com/cdn/shop/files/cropped-ifootage-logo_2017_300x_c243c7f7-d24a-4d2c-9e1e-efef87ae692d.png?v=1613520184&width=600> | Original transparent PNG |
| `gopro.svg` | <https://gopro.com/en/us/> | Extracted inline header SVG |

## Verification

- Inspect Act I (`qa_capture.mjs`) plus Act II (`#product-hub`),
  `compatibility.html`, and `404.html` on desktop (`1440x900`, `1366x768`) and
  mobile (`390x844`) with zero horizontal overflow, zero console/network errors,
  and strict Firebase CSP compliance.
- Verify `#demo-sequence`, `#demo-hardware` (3D CAD mount/fallback, finishes,
  rotate/reset, side-button press), `#demo-light` (CCT/RGB/Hue Wheel/Power),
  `.scroll-cue`, `#site-toc-panel` (hover/click/keyboard + active section sync),
  and `#faq` accordions directly on `index.html`.
- Verify `compatibility.html` filter chips, no-JS table fallback, contribution
  links, and deep links `#phone-pixel-evidence` and `#phones`.
- Run repository checks (`python3 scripts/check_repository_artifacts.py`) and
  the full Montserrat `bleep` PlatformIO compile after changes.

## Deploy

```sh
cd website
firebase deploy --only hosting --project hml-studio
```

A local preview or successful build is not a production deployment.
