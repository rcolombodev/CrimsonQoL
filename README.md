# CrimsonQoL

**CrimsonQoL** (`CrimsonQoL.asi`) is a Quality-of-Life ASI plugin with an in-game DirectX 12 / ImGui overlay for **Crimson Desert**, built on top of [Master Looter](https://github.com/shin2344234/master-looter).

> [!NOTE]
> **Credits:** CrimsonQoL is a fork/extension of **[Master Looter](https://github.com/shin2344234/master-looter)** by `shin2344234`. All core auto-loot hooks, signature scanning, item/creature/node databases, and storage/stack integrations originate from Master Looter.

---

## Features

### Collection Checklist & Progression Tracker
- **10 Collection Categories:** Gear, Lore, Mounts & Pets, Housing, Cooking, Abyss, Ships, Keys, Abyss Gear, and Materials — with sub-categories and live progress tracking.
- **Visual Cards & Table Views:** Browse items as visual cards or detailed table rows, with item icons, sources, sets, coordinates, and Brazilian Portuguese (`pt-BR`) item names.
- **Discovery Toasts & History:** Animated toast notifications when discovering new items, milestone alerts, and a recent discovery history.
- **Spoiler-Free Mode:** Option to hide undiscovered item names until obtained.
- **Legacy Import:** Supports importing existing progress from `%LOCALAPPDATA%\CrimsonQoL\CrimsonQoL.owned.tsv`.

### Native Map Markers, Pins & Tactical Radar
- **Native Map Markers:** Displays missing collection items directly on the in-game world map with configurable radius, icon size/opacity, limit, and filters by category, tier, and rarity.
- **Persistent Map Pins:** Save and follow custom pins or auto-pinned chests, resources, creatures, and collectibles.
- **Floating Radar & Tracker HUD:** Optional compact tactical radar and collection progress HUD during gameplay.

### Smart Collector Auto-Loot (Master Looter Base)
- **Auto-Loot & Rules:** Configurable switches for ground items, carcasses, enemy bodies, plants, crops, ore/stone, wood, insects, fish, small animals, containers, dyes, furniture nodes, and wells, plus class/tag/price/per-item overrides.
- **Collector Modes:** Options to prioritize/auto-loot missing collection items (`autoLootMissing`), pinned goal ingredients (`autoLootGoals`), minimum tier overrides, and skipping Tier 1 unstackable gear.
- **Companion Mod Support:** Integrates with **Private Storage Master** and **Stack Master** when installed alongside the plugin.

### Crimson Theme & Custom UI
- **Dark-Fantasy Interface:** Custom ImGui theme (`crimson_theme`) with 6 color palettes (*Crimson & Gold*, *Azure*, *Jade*, *Amethyst*, *Brass*, *Steel*), scalable UI, custom typography, and 28+ menu languages.

---

## Building from Source

Requirements: Windows, CMake 3.20+, and MSVC (Visual Studio Build Tools with C++20).

```powershell
cd mod
.\build.bat
```

CMake fetches Dear ImGui (`v1.91.5-docking`) and MinHook automatically and builds `CrimsonQoL.asi`.

---

## Installation

1. Install an ASI Loader (such as `winmm.dll` from Ultimate ASI Loader) in your Crimson Desert `bin64` folder.
2. Place `CrimsonQoL.asi` and its data files in `bin64`.
3. Launch the game and press the menu key (default `Insert`) to open the CrimsonQoL overlay.
