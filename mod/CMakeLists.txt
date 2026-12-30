cmake_minimum_required(VERSION 3.20)
project(MasterLooter LANGUAGES CXX RC)

# Master Looter: an ASI plugin for Crimson Desert with an in-game ImGui settings menu.
# Builds CrimsonQoL.asi; an ASI loader (winmm.dll from Ultimate ASI Loader) injects it.

if(NOT WIN32)
    message(FATAL_ERROR "Master Looter targets Windows only.")
endif()

# Normalize PT-BR MSVC /showIncludes prefix so Ninja tracks headers reliably
# without requiring the English language pack (leaves EN builds untouched).
if(MSVC AND CMAKE_GENERATOR STREQUAL "Ninja")
    if(CMAKE_CL_SHOWINCLUDES_PREFIX MATCHES "^Observa.*incluindo arquivo:")
        set(CMAKE_CL_SHOWINCLUDES_PREFIX "Observação: incluindo arquivo: ")
        set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "Observação: incluindo arquivo: ")
    endif()
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # static CRT, no redist needed

include(FetchContent)
set(FETCHCONTENT_QUIET FALSE)

# Dear ImGui, same tag Trinity pins (classic DX12 backend Init signature).
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.5-docking
)
FetchContent_MakeAvailable(imgui)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    # The DX12 backend is a vendored copy with precompiled shaders (no d3dcompiler); see src/gui/imgui_impl_dx12.cpp.
    ${CMAKE_CURRENT_SOURCE_DIR}/src/gui/imgui_impl_dx12.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS=0)

# MinHook for the DX12 and XInput detours.
FetchContent_Declare(
    minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG        master
)
FetchContent_MakeAvailable(minhook)
# MinHook freezes every other thread to patch and closes thread handles
# while some are still frozen. Another mod that detours CloseHandle and
# locks inside it can then wait forever on a thread MinHook froze (issue
# #241, OptiScaler), so its closes go straight to ntdll instead.
target_compile_options(minhook PRIVATE "/FI${CMAKE_SOURCE_DIR}/src/hooks/minhook_close.h")

add_library(MasterLooter SHARED
    src/dllmain.cpp
    src/core/mod.cpp
    src/core/paths.cpp
    src/core/log.cpp
    src/core/settings.cpp
    src/core/itemdb.cpp
    src/core/itemstats.cpp
    src/core/checklist.cpp
    src/core/recipes.cpp
    src/core/craftgraph.cpp
    src/core/craftroute.cpp
    src/core/mappins.cpp
    src/core/openedchests.cpp
    src/core/radarcache.cpp
    src/core/rules.cpp
    src/core/creaturedb.cpp
    src/core/nodedb.cpp
    src/core/text.cpp
    src/core/locpack.cpp
    src/hooks/dx12_hook.cpp
    src/hooks/input.cpp
    src/hooks/xinput_hook.cpp
    src/gui/icons.cpp
    src/gui/crimson_theme.cpp
    src/gui/menu.cpp
    src/gui/stack_link.cpp
    src/gui/storage_link.cpp
    src/loot/bonds.cpp
    src/loot/bonds_tab.cpp
    src/loot/trade.cpp
    src/loot/trade_tab.cpp
    src/loot/mem.cpp
    src/loot/compat_resolve.cpp
    src/loot/offsets_cache.cpp
    src/loot/game.cpp
    src/loot/events.cpp
    src/loot/hooks.cpp
    src/loot/engine.cpp
    src/loot/farhook.cpp
    src/resources.rc
)

# The data tables and every translation are compiled into the plugin
# (resources.rc, which still names each translation); rebuild when any changes.
file(GLOB ML_LANG_FILES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.*.txt")
set_source_files_properties(src/resources.rc PROPERTIES OBJECT_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/resource.h;${CMAKE_SOURCE_DIR}/src/version.h;${CMAKE_SOURCE_DIR}/assets/card_obsidian_bg.png;${CMAKE_SOURCE_DIR}/assets/card_obsidian_bg_wide.png;${CMAKE_SOURCE_DIR}/assets/card_filigree_frame.png;${CMAKE_SOURCE_DIR}/assets/card_shattered_glass.png;${CMAKE_SOURCE_DIR}/assets/sigil_weapon.png;${CMAKE_SOURCE_DIR}/assets/sigil_armor.png;${CMAKE_SOURCE_DIR}/assets/sigil_accessory.png;${CMAKE_SOURCE_DIR}/assets/sigil_lore.png;${CMAKE_SOURCE_DIR}/assets/sigil_mounts_pets.png;${CMAKE_SOURCE_DIR}/assets/sigil_housing.png;${CMAKE_SOURCE_DIR}/assets/sigil_cooking.png;${CMAKE_SOURCE_DIR}/assets/sigil_materials.png;${CMAKE_SOURCE_DIR}/assets/wide_banner_filigree.png;${CMAKE_SOURCE_DIR}/assets/medallion_gold.png;${CMAKE_SOURCE_DIR}/assets/thumb_frame_gold.png;${CMAKE_SOURCE_DIR}/assets/top_diamond_emblem.png;${CMAKE_SOURCE_DIR}/assets/win_baroque_corner.png;${CMAKE_SOURCE_DIR}/assets/btn_obsidian_rect.png;${CMAKE_SOURCE_DIR}/assets/btn_emerald_rect.png;${CMAKE_SOURCE_DIR}/assets/btn_square_obsidian.png;${CMAKE_SOURCE_DIR}/assets/header_stone_tile.png;${CMAKE_SOURCE_DIR}/assets/header_crimsonqol_glyphs.png;${CMAKE_SOURCE_DIR}/assets/btn_ruby_rect.png;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.items.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.creatures.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.nodes.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemicons.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemsources.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemptbr.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.questptbr.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemcoords.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemsets.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.mounts.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.pets.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.abyss_locations.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bonds.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bondsynergies.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bondskills.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bondrewards.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.trade.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemstats.tsv;${CMAKE_SOURCE_DIR}/data/fonts/adelon.ttf;${CMAKE_SOURCE_DIR}/data/fonts/notosans_regular.ttf;${CMAKE_SOURCE_DIR}/data/fonts/notoserif.ttf;${CMAKE_SOURCE_DIR}/data/fonts/spectral-medium.ttf;${CMAKE_SOURCE_DIR}/dist/loc/CrimsonQoL.loc.eng.tsv;${CMAKE_SOURCE_DIR}/dist/loc/CrimsonQoL.loc.por-br.tsv;${CMAKE_SOURCE_DIR}/data/CrimsonQoL.inimeta;${ML_LANG_FILES}")

target_include_directories(MasterLooter PRIVATE src ${minhook_SOURCE_DIR}/src/hde)
target_link_libraries(MasterLooter PRIVATE imgui minhook d3d12 dxgi dwmapi imm32 comdlg32 xinput9_1_0 ntdll ole32 windowscodecs bcrypt)
target_compile_definitions(MasterLooter PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

# Test switch, off for every real build. Forces the swapchain wrapper off no
# matter what the ini says, so the one experiment that isolates the wrapper
# does not depend on somebody editing a file on the machine under test.
#   cmake -DML_FORCE_NO_WRAP=ON ...
option(ML_FORCE_NO_WRAP "Force the swapchain wrapper off (test builds only)" OFF)
set(ML_BUILD_TAG "" CACHE STRING "Suffix the plugin reports itself with, e.g. -equipcheck (test builds only)")
if(NOT ML_BUILD_TAG STREQUAL "")
    if(NOT ML_BUILD_TAG MATCHES "^-[A-Za-z0-9][A-Za-z0-9._-]*$")
        message(FATAL_ERROR "ML_BUILD_TAG is \"${ML_BUILD_TAG}\". It has to read -name, with letters, digits, dot, dash or underscore after the leading dash.")
    endif()
    target_compile_definitions(MasterLooter PRIVATE ML_BUILD_TAG="${ML_BUILD_TAG}")
    message(WARNING "ML_BUILD_TAG is \"${ML_BUILD_TAG}\": this build reports itself as a test build, not as the release.")
endif()
option(ML_NO_DRAW "Wrap as normal but never draw (test builds only)" OFF)
option(ML_YIELD_PROBE "Log what the game's ore-count function is given (test builds only)" OFF)
if(ML_YIELD_PROBE)
    target_compile_definitions(MasterLooter PRIVATE ML_YIELD_PROBE)
    message(WARNING "ML_YIELD_PROBE is on: this build hooks the game's yield function to log it.")
endif()
if(ML_NO_DRAW)
    target_compile_definitions(MasterLooter PRIVATE ML_NO_DRAW)
    message(WARNING "ML_NO_DRAW is on: this build wraps the swapchain but never draws.")
endif()
if(ML_FORCE_NO_WRAP)
    target_compile_definitions(MasterLooter PRIVATE ML_FORCE_NO_WRAP)
    message(WARNING "ML_FORCE_NO_WRAP is on: this build ignores WrapSwapChain and never wraps.")
endif()
target_compile_options(MasterLooter PRIVATE /utf-8 /W3)

set_target_properties(MasterLooter PROPERTIES PREFIX "" SUFFIX ".asi" OUTPUT_NAME "CrimsonQoL")

if(MSVC)
    target_compile_options(MasterLooter PRIVATE /guard:cf $<$<CONFIG:Release>:/GL> $<$<CONFIG:Release>:/Z7>)
    target_link_options(MasterLooter PRIVATE /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /guard:cf $<$<CONFIG:Release>:/LTCG> $<$<CONFIG:Release>:/DEBUG> $<$<CONFIG:Release>:/Brepro> $<$<CONFIG:Release>:/PDBALTPATH:%_PDB%>)
endif()

# Stage a ready-to-copy folder: CrimsonQoL.asi, the data tables it also carries inside
# (a copy next to the plugin overrides the built-in one), and the documents.
add_custom_command(TARGET MasterLooter POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_SOURCE_DIR}/dist"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:MasterLooter>" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.items.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.creatures.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.nodes.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemicons.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemsources.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemptbr.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.questptbr.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemcoords.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemsets.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.mounts.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.pets.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.abyss_locations.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bonds.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bondsynergies.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bondskills.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bondrewards.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.trade.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemstats.tsv" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy ${ML_LANG_FILES} "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_SOURCE_DIR}/dist/fonts"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/data/fonts" "${CMAKE_SOURCE_DIR}/dist/fonts"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/data/loc" "${CMAKE_BINARY_DIR}/loc"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/../README.md" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" "${CMAKE_SOURCE_DIR}/dist/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/../LICENSE" "${CMAKE_SOURCE_DIR}/dist/"
    COMMENT "Staging dist/"
    VERBATIM
)

# Checks that need no game: ninja -C build ml_tests, then build\ml_tests.exe.
# Left out of the default build, so build.bat makes only the plugin.
add_executable(ml_tests EXCLUDE_FROM_ALL
    tests/ml_tests.cpp
    src/core/paths.cpp
    src/core/log.cpp
    src/core/settings.cpp
    src/core/itemdb.cpp
    src/core/itemstats.cpp
    src/core/checklist.cpp
    src/core/recipes.cpp
    src/core/craftgraph.cpp
    src/core/mappins.cpp
    src/core/openedchests.cpp
    src/core/radarcache.cpp
    src/core/creaturedb.cpp
    src/core/rules.cpp
    src/core/text.cpp
    src/core/locpack.cpp
    src/loot/bonds.cpp
    src/loot/trade.cpp
    src/loot/compat_resolve.cpp
)
target_include_directories(ml_tests PRIVATE src)
target_compile_definitions(ml_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(ml_tests PRIVATE /utf-8 /W3)
add_custom_command(TARGET ml_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.items.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.creatures.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemsources.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemptbr.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.questptbr.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemcoords.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemsets.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.mounts.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.pets.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.abyss_locations.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bonds.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bondsynergies.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bondskills.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.bondrewards.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.trade.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.itemstats.tsv" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/data/CrimsonQoL.pt-br.txt" "$<TARGET_FILE_DIR:ml_tests>/"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/data/loc" "$<TARGET_FILE_DIR:ml_tests>/loc"
    VERBATIM
)
