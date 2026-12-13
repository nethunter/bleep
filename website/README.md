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

### Screen 1: `100lvh` 4K Cover Hero (`#scroll-track` & `#stage`)

- `index.html`, `styles.css`, `app.js`: `#scroll-track` (`100lvh`) frames the
  4K Scene 1 cover (`s1-scene`, `s1-mid`, `s1-near`, Z-sandwiched official
  `assets/brand/bleep-logo.webp`, `h1.cover-subtitle`, and first-frame
  `.scroll-cue` pill scrolling smoothly to `#demo-sequence`), while `#stage`
  retains `s1` through `s6` `.scene-group` layers inside an 8% overscan `16:9`
  container (`108lvh`) as living parallax backgrounds behind Screens 3-7:
  - Always-accessible navigation chrome: `.brand-button` (top-left) stays
    hidden and `inert` for `p < 0.04` and reveals at `p >= 0.04`; on
    `>= 960px` desktop, a fixed right-edge vertical `.desktop-toc` rail (with
    sliding vertical `[data-toc-indicator]` and right-gutter clearance across
    `960px..1460px`) tracks the active section (`Cover`, `Studio`, `3D`,
    `Touch UI`, `Why Ble(e)p`, `Gear`, `Build`, `FAQ`, plus `Devices ↗`), while on
    `< 960px` mobile the hamburger `.toc-wrap` (`[data-toc-toggle]` + live
    `[data-toc-progress]` `0%..100%`) opens `#site-toc-panel` (including `Light
    & Motion UI`).
  - Zero-lag scroll & directional idle-settle: `app.js` renders scroll progress
    synchronously pre-paint (`1:1`, zero scroll lerp), applies a per-section
    kinetic landing catch (preventing fast single flicks down or up from
    skipping past the next section boundary while immediately releasing on
    direction reversal, pause, or a fresh flick), and uses a user-only
    directional idle-settle (`160ms` + 2-RAF velocity-zero debounce, catching
    within `min(470px, 49.5%` of adjacent section gap`)` with tall-section
    protection) instead of compositor `scroll-snap-type` so wheel gestures
    remain monotonic with zero mid-gesture backward snaps.
  - Screen 1 lock: `#stage` remains locked to Scene `1` while
    `window.scrollY < cachedDemoSeqTop` so downstream scenes never flash behind
    Screen 1 as opaque `#demo-sequence` scrolls into view.
  - Fine-pointer parallax is disabled automatically on `(pointer: coarse)`,
    `prefers-reduced-motion: reduce`, and `?reducedMotion=1`.
  - Mobile stability & 60fps touch: `#scroll-track` (`100lvh`), `#stage`
    (`100lvh`), and `.stage-16x9` (`108lvh`) lock to the large viewport height
    so mobile URL-bar collapse never shifts scroll progress; `app.js` caches
    layout offsets (ignoring height-only mobile resize events), tracks touch
    1:1 without lerp lag, idle-decodes upcoming `s2..s6` and `seq-step-{1..3}`
    WebPs via `img.decode()`, and disables heavy `backdrop-filter` blur on
    large scrolling coarse/mobile cards while keeping light blur on compact
    floating pills.
- `assets/layers/`: 18 3840x2160 WebP scene/mid/near plates
  (`s1..s6-{scene,mid,near}-3840.webp`).

### Screens 2-7: Sequence, 3D Hardware, Light UI & Hub (`#product-hub`)

Directly below `#scroll-track`, `#product-hub` opens with the full-viewport
Screen 2 sequence stage and flows seamlessly into the transparent 4K stage
(`#stage`) for Screens 3-7:

- **Screen 2 (`#demo-sequence`, `100lvh`)**: opaque dark full-viewport rendered
  studio diorama inside `.seq-canvas-16x9` with scroll-driven multi-piece NB3
  masked parallax assembly/disassembly (`.seq-parallax-assembly` layering
  `assets/sequence/seq-room-empty-{dark,lit}.webp` behind four CSS-masked
  pieces `mask-{lights,camera,bleep,audio}.webp` synced to the active step,
  converging dead-still to `(0, 0)` across `0.94 -> 0.06` before crossfading
  `.seq-settled-stack` across `0.06 -> 0.01`, and bypassed under
  `prefers-reduced-motion: reduce` and `html.is-screenshot`) crossfading
  pixel-locked `1920x1080` WebPs (`assets/sequence/seq-step-{0..3}.webp` plus
  transient `seq-step-3-spot.webp` featuring the real Tascam Portacapture X8). Pressing either the pulsing
  on-device orange button hotspot (`.seq-device-hotspot`, at Ble(e)p's 2 o'clock
  button with `[data-hotspot-callout]`) or the dedicated
  `[data-launch-sequence]` button toggles virtual recording ON and OFF:
  starting from `STANDBY` cascades `step 1` (`LIGHTS SET`) -> `step 2`
  (`CAMERA ROLLING`) -> `step 3` (`RECORDING LIVE`, illuminating the Tascam
  Portacapture X8's 3.5-inch VU touchscreen with a `1000ms` overhead spotlight
  via `.has-audio-spotlight` before dissolving smoothly to clean lit
  `seq-step-3.webp` until stopped),
  while pressing either button during a take or while live immediately resets all
  gear back to `STANDBY` (`step 0`, `seq-step-0.webp`). Per-step soft overhead
  spotlights and illuminated tally/VU states are baked directly into
  `seq-step-{1,2}.webp` and `seq-step-3-spot.webp` via Nano Banana 3 (sub-pixel aligned to
  `seq-step-0.webp` with zero CSS cone overlays or floating device pills), and
  portrait mobile viewports pan `--seq-pan-x` per step (`66% -> 60% -> 37% ->
  79%`).
- **Screen 3 (`#demo-hardware`, `100lvh`)**: frameless open-air 3D STL
  enclosure showcase directly below `#demo-sequence` where Three.js `0.180.0`
  (`product-model.js`, mounted eagerly after `stageLoader` hides with
  `assets/device-poster.svg` fallback), 5 body + 3 button swatches, drag/keyboard
  rotation, clickable side button, and `screen-tour.js` float directly over
  `.stage-rings`.
- **Screen 4 (`#demo-light`, Dual `240x240` Touchscreens)**: single-screen
  `.touch-duo-grid` pairing two equal-sized interactive `240x240` circular
  touchscreens side-by-side (`--u: 1.18px` desktop, `1.04px` on `<= 820px`
  stacked mobile):
  - **Left (`Studio Key`)**: interactive lighting touchscreen (`CCT` / `RGB`,
    Kelvin, Tint, Hue Wheel, Sat, Bri, `TURN OFF / TURN ON`) radiating an
    unclipped `.touch-orbit::before` ambient glow over the studio backdrop.
  - **Right (`Shark Nano II`, `[data-motion-playground]`)**: firmware-accurate
    keyframe motion controller inside `.touch-orbit.touch-orbit-motion` (cool
    cyan `#35c7f2` ambient glow) with **Keys** view (`A`..`F` keypoint rows
    moving the carriage on click), circular **Set B Joystick** overlay
    (`+ Add position` -> draggable pad -> `Save` / `Cancel`), **Settings**
    overlay (`Speed` `10%-100%`, `Hold` `0s-15s`, `Delete`, `Done`), **Run**
    view (`Standby` / `Running`, live progress bar, `Loop on/off`,
    `Forward/Reverse`), and a live horizontal keyframe track indicator below
    the bezel.
- **Screen 5 (`#problem-solution`)**: vertically centered single-screen desktop
  layout (`<= 750px` content height on `>= 960px`) pairing floating
  `assets/brand/bleep-mascot.webp` + `.signal-ripple` rings with solo-studio
  vs. Ble(e)p contrast cards, five-metric hardware spec strip, and local brand
  wordmark strip (`assets/brands/*`).
- **Screen 6 (`#supported-gear`)**: vertically centered single-screen desktop
  layout (`<= 750px` content height on `>= 960px`) with five category cards
  using 3D character icons (`icon-cameras`, `icon-lights`, `icon-recorders`,
  `icon-motion`, `icon-switches`), exact `0.4.0` model names and evidence pills,
  and a compact `.compat-launch-card` search handoff (`[data-compat-jump-input]`
  / `[data-compat-jump-btn]`) routing directly into `compatibility.html?q=...`
  alongside a `Browse all 24 compatible models` link.
- **Screen 7 (`#contribute-build`, `#faq` & Footer)**: **Build Your Ble(e)p**
  (BOM, printable `3MF`/`STL`/`STEP`, firmware `0.4.0` + 24-page Owner's Guide
  PDF), **Contribute to Ble(e)p (Apache 2.0)** (C++17 drivers + `128+` host tests
  + `ui_sim`, sanitized BLE captures via `capture-workflow.md`, open hardware
  gates in `device-support.md`, and enclosure/docs remixes), five `<details>`
  accordions, and footer links.
- **Unified 4K world, `.stage-hub-veil` & Nocturnal Glass**: across Screens 3-7,
  `app.js` deterministically blends adjacent section scenes via boundary
  `smoothstep` (`demo-hardware` -> Scene `5`, `demo-light` -> Scene `3`,
  `problem-solution` -> Scene `2`, `supported-gear` -> Scene `4`,
  `contribute-build` / `faq` / footer -> Scene `6`), applies gentle 3-plane
  parallax + `[data-hub-parallax]` drift, and renders directional Nocturnal
  Glass panels (`--panel-bg` gradient, `backdrop-filter: blur(18px)
  saturate(125%)`, multi-layered `--panel-shadow` with `inset` specular top
  highlights, machined dark-titanium `.touch-orbit` bezels, beveled concave icon
  sockets, and polished pill/button gradients) with architectural hairline
  `.hub-kicker` headers.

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
  `#phone-pixel-evidence` and `#phones` row anchors, aligned topbar links with
  `Devices`, and closing contribution CTA linking to `CONTRIBUTING.md` and
  `capture-workflow.md`) layered over a fixed `.subpage-stage-16x9` 4K
  multi-plane parallax world (`data-subpage-scene="4"` `s4-*` for Hero +
  Searchable Matrix -> `data-subpage-scene="6"` `s6-*` for Notes / Open Gates /
  Footer).
- `404.html`: off-script error page over a fixed `.subpage-stage-16x9` 4K
  backdrop (`data-subpage-scene="1"` `s1-scene`, `s1-near`) using root-relative
  asset URLs, official `bleep-logo.webp`, and floating `bleep-mascot.webp`
  with signal ripples so nested unknown routes resolve styles, fonts, images,
  and scripts cleanly.
- `subpages.css`: shared dark soundstage stylesheet for `compatibility.html` and
  `404.html` with fixed `100lvh` `.subpage-backdrop`, `.subpage-stage-16x9`
  (`108lvh`), `.subpage-scene-group`, softened `.subpage-scrim`, matching
  Nocturnal Glass panels (`--panel-bg` gradient, `backdrop-filter: blur(18px)
  saturate(125%)`, `--panel-shadow` specular top highlights, switching scrolling
  cards to `--panel-bg-mobile` without heavy blur on coarse/mobile viewports),
  color-tinted `.status` gradients, recessed/orange `.filter-chip` pills,
  architectural hairline `.eyebrow` and `.section-kicker` headers, bar-free
  corner navigation, cyan/violet/orange accents, WCAG AA evidence status
  badges, spring reveals, and responsive card-row layout without harsh section
  dividers.
- `subpages.js`: mobile menu toggle, dynamic footer year, 2.5D multi-plane
  scroll + fine-pointer parallax across desktop and mobile (`smoothstep`
  Scene `4` -> Scene `6` crossfade around `#notes-title` / `.compat-notes`,
  asymmetric `clampAnchor`, portrait panning, `[data-subpage-parallax]` vertical
  drift, and zero motion transforms under `prefers-reduced-motion: reduce` /
  `?reducedMotion=1`), staggered `.reveal` observer, and progressive
  icon-badged category, status, and `?q=` URL-synced live search filtering on
  `compatibility.html` (reading `?q=` on load, scrolling smoothly to
  `#matrix-title`, syncing via `history.replaceState`, and auto-resetting on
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

`assets/device-poster.svg` and `assets/ui-sequence.png` remain unchanged for
static/WebGL-fallback usage; `assets/og-card.jpg` (`1200x630`, `< 90 KB`
progressive JPEG, mirrored to `assets/og-card.png`) and
`assets/og-compatibility.jpg` (`1200x630`, `< 80 KB` progressive JPEG) serve
WhatsApp and X (`twitter:card="summary_large_image"`) social share cards. A
website redesign does not regenerate `downloads/bleep-instruction-manual.pdf`.

Keep asset URLs versioned (`?v=YYYYMMDD-N`, currently `og-card.jpg?v=20261213-19`,
`og-compatibility.jpg?v=20261213-19`, `app.js?v=20261213-20`, `styles.css?v=20261213-19`,
`seq-step-3-spot.webp?v=20261213-18`, `?v=20261213-17`
on `seq-step-{0..3}.webp` and `mask-audio.webp`, `subpages.css?v=20261213-14`,
`?v=20261213-11` on empty room plates, `?v=20261213-6` on other sequence
masks/3D JS, and `?v=20261213-4` on shared subpage JS/assets)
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
  rotate/reset, side-button press), `#demo-light` (Studio Key CCT/RGB/Hue
  Wheel/Power + Shark Nano II Keys/Joystick/Settings/Run/Loop), `.scroll-cue`,
  `#site-toc-panel` (hover/click/keyboard + active section sync), and `#faq`
  accordions directly on `index.html`.
- Verify `compatibility.html` filter chips, no-JS table fallback, contribution
  links, and deep links `#phone-pixel-evidence` and `#phones`.
- Run repository checks (`python3 scripts/check_repository_artifacts.py`) and
  the full Montserrat `bleep` PlatformIO compile after changes.

## Deploy

For previews prior to production approval, serve locally over HTTP (`python3 -m
http.server 8765 --directory website --bind 127.0.0.1` or `firebase serve`) and
expose via a Cloudflare tunnel; do not run `firebase deploy` without explicit
production deployment approval.

```sh
cd website
firebase deploy --only hosting --project hml-studio
```

A local or tunnel preview is not a production deployment.
