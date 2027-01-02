![Vice Physique](banner.png)

# Vice Physique

A body-shape mod for GTA VI (Xbox Series build 1.0.2.1 on PC), running as a **direct ViceHook
plugin** — no Kerosene. Current version **1.0.0**.

Vice Physique is built on [Heavy Weight](https://github.com/sweetbellly/heavy-weight-kerosene)
1.3.4 by **sweetbellly** (GPL-3.0-or-later) — the original work this mod is made from; every credit
to it and to the other sources stays (see **Credits & licenses** below). The mod's code lives in
`src/upstream/vice_physique.cpp`, with the changes from the original marked inline (`// HW-BOUNCE`,
`// HW-MENU`, `// HW-PACE`, `// HW-SHARE`, `// HW-STARTUP`); a small host shim (`src/host/`)
implements the slice of the Kerosene addon API the mod uses on ViceHook and draws its menu on the
overlay. See [CHANGELOG.md](CHANGELOG.md) for what it adds: bounce physics for the breasts and butt,
garment bones that follow the swing, a four-tab menu with pad controls, a Stage Pace knob,
copy/paste bodies, and a start notice.

## Requirements

- GTA VI, Xbox Series build 1.0.2.1 (offline story mode), run under Suspect Native (VISE)
- ViceHook (the installed one works; the shim links a minimal 19-export import set — eventSubscribe/eventEmit joined for the Vice Hub)

## In game

- **F6** opens/closes the menu; on a pad, **LB + D-pad down**. The menu has four tabs —
  **Status | Stages | Body | Clothes** (Q/E cycles, 1–4 jump; LB/RB switch tabs on a pad):
  - **Status** — the toggles (Enabled, Stuffed Belly, Belly Physics, Arms Avoid Hips, Clothes Fit,
    Unlock Weight Gain After Making Gainz) and the Stage Pace knob.
  - **Stages** — Fat/Muscle ±1, the stage previews, Back to the Game's Level.
  - **Body** — the four editors (Max Fat, Min Fat, Max Muscles, Stuffed Belly), Load Preset, and
    Copy Body / Paste Body.
  - **Clothes** — per-garment fit.
- A start notice ("Vice Physique: running") fires once when the world loads.
- **Insert** reloads plugins (ViceHook hot reload); `ViceHook.log` / `vise.log` carry the mod's logs.
- Per-save-slot stages live in `plugins\vice-physique\saves.ini`; saved menu values in `values.ini`;
  the stuffed belly in `stuffed.ini`; garment sizes in `garments.ini`.

## Notes

- The save-slot watch hooks the layer's `CreateFileW` imports; under Suspect Native it patches every
  non-Windows, non-game module, so the events arrive from the layer's own file I/O.
- The pose routine is hooked through a shared stub with retry and conflict detection: if another mod
  already hooked it, the mod reports it in the log rather than fighting over it. The pause-menu hooks
  chain in front of any hook already there (VISE's, for instance).
- License & credits: GPL-3.0-or-later — see **Credits & licenses** below.

## Credits & licenses

**Vice Physique is a fork of [Heavy Weight](https://github.com/sweetbellly/heavy-weight-kerosene) by
sweetbellly** (GPL-3.0-or-later) — the original mod, and the reason this one exists. This fork keeps
that license: root `LICENSE`, plus `src/upstream/LICENSE`, `src/upstream/CREDITS.txt` and
`src/upstream/LICENCES.txt` for the full notices. In brief:

- **Heavy Weight — sweetbellly** (GPL-3.0-or-later): the mod this forks — the eighteen fat stages,
  muscle levels, gym weights, stuffed belly, Making Gainz, presets and editors, belly physics,
  arms-avoid-hips, garment fit, the Fitness app / pause-menu text, per-save-slot persistence.
- **KLVS and Z-ROX** (GPL-3.0-or-later): the body controls' store, its setter and the bone look-up.
- **Modmee** (GPL-3.0-or-later): the Modmee Character Editor
  (https://github.com/Modmee/modmee-character-editor), whose method of shaping bodies, clothes and
  bounce this follows.
- **ACDevkit and the Kerosene contributors** (MIT): Kerosene
  (https://github.com/ACDevkit/Kerosene), its Body Shape code — the pose hook, the skeleton's reading
  and the springs (and this fork's breast/butt bounce port) come from there.
- **NaVAWU**: Kerosene's addon API.
- **letilav0** (MIT): VISE (https://github.com/letilav0/VISE), the runtime's text labels.
- **0x000NULL / Ethan Aldrich** (MIT): ViceHook
  (https://github.com/0x000NULL/vicehook), the script hook this plugin runs on.
- **modpapi** (CC BY 4.0): GTA VI NativeDB, the native names.

The SDK headers bundled in `src/sdk/` (the ViceHook SDK and `kerosene_addon.h`) are third-party
files, unmodified, under the licenses above. A fan project, not affiliated with Rockstar Games or
Take-Two. No game files are included.