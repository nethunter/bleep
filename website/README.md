# Ble(e)p website

The static marketing site for [bleep.hml.tech](https://bleep.hml.tech), hosted
with Firebase Hosting in the `hml-studio` Google Cloud project.

## Preview locally

No install or bundler is required. Serve the directory over HTTP so the 3D
model can load its local modules and geometry:

```sh
python3 -m http.server 8765 --directory website --bind 127.0.0.1
```

For a preview with Firebase routing and headers:

```sh
cd website
firebase serve --only hosting --project hml-studio
```

## Design and interactions

The site presents Ble(e)p as an open-source DIY studio gadget. Warm ivory,
signal orange, olive, and oversized Archivo Black headlines frame a real CAD
model and an interactive studio illustration. There is no checkout or implied
finished-product availability.

- `index.html`: product story, lights/camera/audio sequence illustration,
  brightness preview, model-specific compatibility links, build CTA, and FAQ.
- `styles.css`: shared responsive marketing and compatibility design.
- `script.js`: navigation, finite user-started sequence playback, brightness
  preview, and model loading within 120 px of the viewport. Reduced motion shows the final sequence
  state immediately; each step remains individually selectable.
- `screen-tour.js`: five automatically cycling firmware-screen chapters
  (Sequences, Lighting, Cameras, Audio, Motion), illustrative tap pulses, and
  state crossfades on a 240×240 canvas texture. Pause and Next are keyboard
  accessible. Reduced motion disables autoplay; Next still selects functions.
  Hidden/offscreen/context-lost views stop the clock, and unchanged frames
  sleep between transitions. Failed tour loading retains the static screen.
- `product-model.js`: Three.js rendering from the actual top/bottom/button STL
  exports and display cover, USB-C socket, and power-switch parts extracted
  from the STEP assembly. Drag, arrow buttons, and keyboard arrows rotate the device; Home or
  Reset restores it. Body finishes (Ivory, Graphite, Sand, Stone, Orange) and
  button colors (Orange, Blue, Black) change independently through labeled
  swatches. Stone uses procedural object-space speckles, preserving alignment
  across the two shell parts. Clicking the model's side button depresses it
  and releases in one short animation; Enter/Space on the canvas provides the
  same push. Dragging rotates the enclosure. No separate Press control is rendered,
  and the push does not change the screen tour. Render work stops offscreen
  and when the tab is hidden.
- `assets/device-poster.svg`: lightweight illustrated fallback for unavailable
  WebGL, failed model assets, disabled JavaScript, or Save-Data.
- `compatibility.html`: existing dated evidence ledger, restyled without
  promoting model support. Detailed repository notes remain authoritative.

The sequence and brightness interactions are marketing illustrations, not
remote hardware controls or firmware UI emulators. Camera and audio start in
order, not with frame synchronization. The model uses the real enclosure
geometry, firmware screenshots, illustrative fasteners, and selectable finish
materials; it is not a promise of a manufactured finish.

## Assets and maintenance

Three.js **0.180.0** is pinned and vendored under `assets/vendor/`; its MIT
license is included. No CDN scripts or runtime package installation are needed.
Archivo Black, Manrope, and DM Mono are self-hosted as Latin WOFF2 subsets
under `assets/fonts/`, with their SIL Open Font Licenses. The site makes no
third-party runtime requests.

The top, bottom, and button STL files under `assets/models/` are byte-for-byte copies of the
matching `hardware/Bleep Remote {Top,Bottom,Button}.stl` files. When the enclosure
changes, refresh these copies together and inspect the assembled model. The
original assembly coordinates must be preserved. The LCD-MIANBAN display cover,
USB-C socket, and SS12D00 power switch are exported from the STEP assembly with
`tools/export_website_components.py` (Python 3.12, `cadquery-ocp==7.8.1.1`,
`vtk==9.3.1`). The display cover fills the 42.1 mm case opening; its rounded
shoulder rises from z=0 to the flat touch face at z=1.9 mm. The animated
32.8 mm display and its annular border replace the cover's solid front cap
at z=1.9 mm, eliminating overlapping triangles beneath the screen. Camera
clipping planes follow the device bounds to preserve mobile depth precision.
The model adds a dark socket mouth and insulating tongue to the
single-material connector CAD part to match the physical reference. Raw user
photos are not included in the repository. `ui-sequence.png` is an
existing firmware UI screenshot used as the static fallback. `assets/screens/`
contains fresh, unchanged captures from the full `ui_sim` traversal in this
checkout. These show simulator states, not physical-device recordings:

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

Rebuild `ui_sim`, run `.pio/build/ui_sim/program`, and refresh the paired
captures together when the firmware UI changes. Tap pulses are illustrative;
lighting/motion screens show separate controls and do not imply synchronized
motion inside a sequence. Existing photography and the owner's-guide
PDF remain available; a website redesign does not regenerate the manual.

Keep asset URLs versioned when changing JS/CSS: Firebase serves them with a
one-week immutable cache. Increment the HTML script/style URLs and the dynamic
model import together. When updating model dependencies or geometry, version
their import/fetch URLs as well.

## Verification

Inspect desktop and mobile layouts, the compatibility table, navigation,
keyboard rotation/reset, drag rotation, play/pause/replay, step selection,
brightness keyboard input, FAQ, reduced motion, missing-model fallback, and
JavaScript-disabled content. Check against Firebase's configured CSP as well
as the plain static server. The existing repository policy also requires the
full Montserrat `bleep` compile after code changes; no flashing from worktrees
without explicit approval.

## Deploy

```sh
cd website
firebase deploy --only hosting --project hml-studio
```

A local preview or successful build is not a production deployment.

### Equipment logos and phone-family presentation (2026-09-06)

`assets/brands/` contains locally hosted manufacturer artwork, displayed as
CSS alpha masks in the site's ink color. Original letterforms and proportions
are preserved. SVG view boxes are tightened to the artwork; Canon's separate
“Global” header label is omitted. The iFootage PNG is unchanged. Logo use
identifies equipment; it does not imply manufacturer endorsement.

| File | Official source | Preparation |
| --- | --- | --- |
| `canon.svg` | <https://global.canon/01cmn/img/common/logo-sp.svg> | Extracted the five Canon wordmark paths; omitted separate Global text. |
| `amaran.svg` | <https://amarancreators.com/> | Extracted the inline `amaran Logo` SVG from the header. |
| `insta360.svg` | <https://res.insta360.com/static/1a22851807665e5431fd7f77b62a9102/Insta360_Primary%20logo%20-%20Black%26transparent%20-%20Online.pdf> | Converted official vector PDF using Poppler `pdftocairo -svg`; cropped view box to paths. |
| `tascam.svg` | <https://tascam.com/wp-content/themes/tascam/assets/img/logo.svg> | Added/tightened the view box. |
| `ifootage.png` | <https://www.ifootagegear.com/cdn/shop/files/cropped-ifootage-logo_2017_300x_c243c7f7-d24a-4d2c-9e1e-efef87ae692d.png?v=1613520184&width=600> | Original transparent PNG. |
| `gopro.svg` | <https://gopro.com/en/us/> | Extracted the inline header-logo SVG. |

Phones appear within the homepage Cameras category and alongside the camera
rows in the compatibility matrix. iPhone, Samsung Galaxy, OnePlus, and
Xiaomi/Redmi are named examples of the **existing
experimental iOS/Android candidates** in `docs/device-support.md`, not newly
supported devices or expanded verification. Pixel 9 retains its observed
reconnect/shutter evidence; other Pixel models remain unverified. Manufacturer
camera-setting links support only the volume-key convention, not Ble(e)p BLE
pairing, reconnect, video behavior, or exact-model compatibility. Support
classifications, firmware, and manual content are unchanged.

### Modern web guidance review (2026-09-07)

Applied the skill's accessibility and performance guides to the static site.
The 3D preview reserves its complete layout before loading, defers its optional
modules/geometry until near the viewport, and yields between large STL chunks.
`scheduler.yield()` uses a small `setTimeout` fallback. Critical local heading
and body fonts are preloaded. Button hit testing first rejects misses against
the small button mesh before checking the detailed enclosure for occlusion.

Skip links move keyboard focus to the main content. The canvas has a short
accessible name, separately associated instructions, and a contrasting focus
outline; Enter activates on keydown and Space on keyup. The compatibility table
has a screen-reader caption. Existing no-JavaScript navigation, poster fallback,
Save-Data behavior, and reduced-motion controls remain in place.

Local Chrome checks measured a fixed 730 px phone preview before/after loading
(previously 580 to 730 px), zero 3D requests outside the preload margin, and
3.8 ms for a synthetic 60-event hover sample (previously 394.2 ms). These are
local regression measurements, not real-user Core Web Vitals. Automated Axe
checks and responsive layouts passed; manual screen-reader and physical-phone
verification remain separate checks.
