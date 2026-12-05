# Third-Party Notices

**CrimsonQoL** is an independent fork of **Master Looter** and incorporates or links against the following third-party software and components. All original copyright notices and license terms are preserved below.

---

## 1. Master Looter
- **Repository:** https://github.com/shin2344234/master-looter
- **Author:** Seth (`shin2344234`)
- **License:** MIT License
- **Notice:** `Copyright (c) 2026 Seth`
- **Usage:** Upstream base project providing the core ASI plugin architecture, auto-loot engine, signature scanning, item/creature/node databases, and storage/stack mod integrations.

---

## 2. Trinity
- **Repository:** https://github.com/XeTrinityz/Trinity
- **Author:** XeTrinityz
- **License:** MIT License
- **Notice:** `Copyright (c) 2026 XeTrinityz`
- **Usage:** DirectX 12 overlay/swapchain/HDR composite hooks, XInput hook, and signature/table resolver idioms adapted in `mod/src/hooks/` (`dx12_hook.cpp`, `dx12_hook.h`, `hdr_composite_shader.h`, `xinput_hook.cpp`, `xinput_hook.h`) and `mod/src/loot/signatures.h`.

---

## 3. Dear ImGui
- **Repository:** https://github.com/ocornut/imgui (tag `v1.91.5-docking`)
- **Author:** Omar Cornut
- **License:** MIT License
- **Notice:** `Copyright (c) 2014-2024 Omar Cornut`
- **Usage:** In-game GUI framework fetched at build time via CMake `FetchContent`, along with the Win32 backend and a vendored DirectX 12 backend (`mod/src/gui/imgui_impl_dx12.cpp`).

---

## 4. MinHook
- **Repository:** https://github.com/TsudaKageyu/minhook
- **Author:** Tsuda Kageyu
- **License:** BSD 2-Clause "Simplified" License
- **Notice:** `Copyright (c) 2009-2017 Tsuda Kageyu. All rights reserved.`
- **Usage:** Minimalistic x86/x64 API hooking library fetched at build time via CMake `FetchContent` for DX12, XInput, and game function detours.
