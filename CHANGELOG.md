# Changelog

**Vice Physique.** A standalone body-shape mod for GTA VI, running as a **direct ViceHook plugin**
under Suspect Native (VISE) — no Kerosene in the chain. It is built on
[Heavy Weight](https://github.com/sweetbellly/heavy-weight-kerosene) **1.3.4** by **sweetbellly**
(GPL-3.0-or-later) — the original work it is made from; every credit to Heavy Weight and its
sources stays.

The mod's code lives in `src/upstream/vice_physique.cpp`, with the changes from the original marked
inline — `// HW-BOUNCE`, `// HW-MENU`, `// HW-PACE`, `// HW-SHARE`, `// HW-STARTUP` — which are the
internal changelog of where it diverges from 1.3.4.

## 1.3.0 — 2027-01-01

### Added

- **Empty slot options on the Presets tab.** An empty Body slot now also offers **Save Current Body**
  (puts the body you are shaping now into the slot) and three Load rows — **Load Current Max Fat Body**,
  **Load Current Max Muscle Body**, **Load Current Min Fat Body** — which wear that current body on the
  character while the slot page is open; the Save rows then commit it into the slot, and going back takes
  it off again.

### Fixed

- **Copy Body / Paste Body between tabs.** Pasting into a tab whose body had never been shaped died
  silently; it now works on every tab, and Copy says so when the body is empty instead of putting nothing
  on the clipboard.

## 1.2.0 — 2027-01-01

### Added

- **Shared Vice Hub.** Opening the menu (F6 or LB+Down) now lands on the shared hub that lists
  Vice Smoke and Vice Physique with their install states; A opens the chosen mod, B returns to the
  hub, and B from a mod's page comes back to the hub. Works with or without Vice Smoke loaded — when
  Vice Smoke is running it owns the chord and its hub lists both, so the two hubs are one family.
- **Menu restyled** to the shared glass chrome — frosted panel, accent underline with a glow,
  selected-row glow and accent bar — in Physique's amber. The see-through slider and the tab strip
  are unchanged.

### Changed

- **Build:** the host def gained drawLine/drawBlur/drawGradient and a build script was added for the
  host shim.

## 1.1.0 — 2026-12-30

### Added

- **Edit Current Body** (Body tab) — shape the body you wear now: start from what it is with **Start From
  Current Body**, or from scratch, on the same part pages as the other editors. The shaped body is kept in
  its own file. **Hold Body** (Body tab) makes it what is worn — sleep and the night's stage and weight
  changes cannot alter it, while the Fitness app keeps running underneath; off, the body follows the stages
  as always. What the current body does not shape keeps following the stages.
- **Menu See-Through** (Status tab) — the menu panel turns translucent while it is open (0–100%), so the
  character stays in view beside it.
- **Presets tab** — twelve numbered slots for the bodies you shape, each marked Used or Empty. Open a slot to
  wear its body as a preview (it comes off when you go back), set it as Max Fat, Max Muscle or Min Fat,
  save a new one over it, or delete it. Saved bodies persist across sessions.
- **Fullness Per Bite** (Edit Stuffed Belly) — how much of the belly one bite or drink fills; food values
  are scaled so the percent is exactly what a bite fills. Default 25%: four bites fill you up. A **belly
  notification** (top right) shows how full the belly is after eating.
- The **start notice** now shows the mod's version.

### Fixed

- **Autosave** — body, stage and setting changes are kept reliably across quitting and reloading; some
  were lost before.
- The Status tab's **"Save" slot row** is gone — it only showed which game save was loaded.

## 1.0.0 — 2026-12-30

First release: the full feature set of Heavy Weight 1.3.4 plus the additions below.

### Runs without Kerosene

- A **direct ViceHook plugin**. A small host shim (`src/host/`) implements the slice of the Kerosene
  addon API the mod uses — menu, items, saved values, notifications, ticks, events — on ViceHook, and
  draws the menu on ViceHook's overlay. The addon's `vice_physique.cpp` is compiled against the
  Kerosene addon header and links against a minimal 17-export ViceHook import set.
- Upstream's `DllMain` is renamed at compile time so the host owns the real entry point; the addon's
  save-hook attach and clean-up detach still happen unchanged.

### Menu

- **Four tabs — Status | Stages | Body | Clothes** — replacing the flat Kerosene addon pages. Q/E
  cycles tabs, 1–4 jump. The former Bounce page was dissolved: its values now sit with each body's
  editor.
- **Pad controls**: LB + D-pad down opens the menu; LB/RB switch tabs while it is open; held slider
  adjust keys accelerate (×5 from the first repeat, ×10 after a second, ×20 after a third).
- **Fat/Muscle ±1** moves the preview — not the real body — while the matching preview is on.
- Belly Softness / Belly Settling renamed **Bounce** Softness / **Bounce** Settling: they govern the
  belly, breast and butt together.
- The **Min Fat** editor gains the physics rows (no fit rows — Min's fit rows would be dead below
  Low); the **Max Muscles** editor is unchanged.

### New features

- **Bounce physics** — breast and butt bounce ported from Kerosene's body shape: damped-spring
  weights that lag behind the animation, overshoot and settle. Value-gated — 0 is the game's own
  motion, so nothing changes until a value is raised. The belly's springs were already in 1.3.4; this
  adds the other two tissues and blends the Min/Max body values at the ends (the Min set below the
  game's Low, the Max set above it). Garment bones over the breasts and butt follow the swing (below).
- **Garment bones follow the bounce** — the bra's own bones (straps included) take their side's breast
  swing at 1.0, the tops' chest front at 0.6; the bottoms' rear bones take the butt's swing at 1.0,
  the pelvis and upper-thigh bones at 0.6. Fixed shares (Kerosene's `followOf` mapping), no slider.
- **Stage Pace** (Status tab, 1–4×) — multiplies the mod's own day-by-day stage changes: a calorie
  surplus night at the game's Max, a deficit night at its Low, and the levels the mod holds. The
  game's own level pace and its night message are untouched.
- **Copy Body / Paste Body** (each editor) — share a body as text through the Windows clipboard. Copy
  puts the body's file text on the clipboard; Paste takes the played character's rows back and applies
  them like a preset load.
- **Start notice** — "Vice Physique: running   Menu: F6 or LB + Down" once the world loads, in the
  other mods' start-notice form.

### Kept from 1.3.4 (unchanged)

All of upstream's features: the 18 fat stages, muscle to level 10/11, gym weights for every muscle
level, the stuffed belly, the Making Gainz logic, the presets and four editors, belly physics,
arms-avoid-hips, per-garment fit, the Fitness app and pause-menu stage names and weight, and
per-save-slot persistence.

### License

GPL-3.0-or-later. Vice Physique is a fork of **Heavy Weight by sweetbellly**; the body-control
tables and methods originate from Kerosene (ACDevkit, MIT) and related work. See
`src/upstream/LICENSE`, `CREDITS.txt` and `LICENCES.txt`. A fan project, not affiliated with
Rockstar Games or Take-Two; no game files are included.