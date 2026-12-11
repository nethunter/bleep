# Home Mode Icon Generation

The PNGs in this directory are the source artwork for the 48x48 Home mode
icons embedded in the firmware. Keep this prompt recipe when adding or
regenerating an icon so the Home grid remains visually consistent.

## Successful generation recipe

The current colorful icons were cleaned up and re-exported with **Nano Banana 3**
via the Gemini API (`gemini-nano-banana-3` with `background="transparent"` and
`image/png` output), producing true 1024x1024 RGBA PNGs with native alpha
transparency. (The earlier 2026-08-03 generation used Nano Banana Pro
`gemini-3-pro-image-preview` on pure black with chroma-keying.)

Start every prompt with this shared style block:

> Fun colorful app icon for a round OLED studio remote home screen. Playful
> glossy sticker / toy-like 3D illustration, saturated cheerful colors, soft
> rounded shapes, delightful and quirky, not corporate. Output ONLY the
> standalone subject on a completely transparent background with crisp
> anti-aliased alpha edges, NO outer square frame, NO border plate, NO sticker
> outline, NO dark halo, NO drop shadow, NO text, NO watermark. Keep all dark
> interior parts (eyes, lenses, buttons, dark trim) solid and opaque with zero
> transparent holes. Square 1:1, generous padding so the glyph reads clearly at
> 48 pixels.

Append exactly one concise subject description:

- **Devices:** `Subject: a cute cartoon motorized camera slider with a tiny
  smiling camera riding the rail, cyan and electric blue accents, warm orange
  wheels.`
- **Groups:** `Subject: three cute glowing LED softbox lights clustered as a
  friendly group, lime green, magenta, and gold colors.`
- **Scenes:** `Subject: a playful film clapperboard character mid-clap, sunny
  yellow and hot pink stripes, big friendly energy.`
- **Portal:** `Subject: a whimsical Wi-Fi portal doorway / gateway arch
  shooting playful signal waves, violet and turquoise neon candy colors.`

Device-category icons (Add device / Add scene step grids):

- **Motion:** `Subject: a cute cartoon motorized camera slider with a tiny
  smiling camera riding the rail, cyan and electric blue accents, warm orange
  wheels.`
- **Lights:** `Subject: a cute glowing LED softbox light character with a warm
  friendly face, lime green and gold colors, soft glow.`
- **Cameras:** `Subject: a cute cartoon mirrorless camera with a big friendly
  lens eye and a tiny smiling face, coral red and cyan accents, glossy body.`
- **Recorders:** `Subject: a cute cartoon portable audio recorder with chunky
  knobs and a smiling VU meter face, mint green and gold accents.`
- **Switches:** `Subject: a cute chunky rounded ON/OFF toggle switch with the
  knob visibly switched on and a tiny friendly face, turquoise and electric
  cyan track, sunny yellow knob, and coral accents.`

For a new mode or category, preserve the shared block and append a similarly
concrete subject sentence. Specify recognizable objects, a small palette, and
any important count or arrangement. Generate each icon independently as a 1:1
PNG. Save category icons as `icon_cat_<name>.png`.

## Review checklist

Before accepting generated artwork:

- the subject is recognizable when reduced to 48x48;
- the outer background is truly transparent RGBA (`alpha == 0` at edges and corners) with zero dark halos, light fringes, or drop shadows;
- all dark/black interior parts (lenses, buttons, eyes, dark housings) are solid and opaque (`alpha == 255`) with no transparent holes;
- there is no enclosing app-icon frame, border plate, sticker outline, text, or watermark;
- the subject has generous padding and does not touch the image edges;
- colors and glossy, rounded forms match the existing four icons;
- the image is saved as `assets/icons/icon_<mode>.png`.

If a model adds a baked-in frame, repeat `NO outer square frame, NO border
plate` and describe the subject as a standalone glyph. If a result is too
abstract, state the exact object count and arrangement, such as “three
identical lights, one above two.”

## Embed into LVGL

The checked-in sources are 1024x1024 RGBA PNGs with native transparent
backgrounds. Regenerate the 48x48 true-color LVGL arrays after changing any
source:

```sh
uv run --with pillow python3 tools/gen_icons.py --size 48
```

(Or `python3 tools/gen_icons.py --size 48` when Pillow is installed in the
active Python environment.)

`tools/gen_icons.py` preserves native RGBA alpha directly (falling back to
corner chroma-keying only for opaque sources), crops and scales the artwork,
and writes `src/assets/ui_icons.c` and `src/assets/ui_icons.h`. Review
`sim/screenshots/01_home.png`, `sim/screenshots/03_add_device.png`, and
`sim/screenshots/22b_scenes_add_category.png` after running the UI simulator
because fine details that work at 1024x1024 may disappear on the panel.
