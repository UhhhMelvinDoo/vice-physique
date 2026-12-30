#pragma once
// Host glue for running Vice Physique (a fork of Heavy Weight 1.3.4) as a plain ViceHook plugin (no Kerosene).
//
// The addon (src\upstream\vice_physique.cpp, a fork of the 1.3.4 tag with the marked HW- blocks) exports the
// Kerosene addon API: kerosene_addon_info / kerosene_addon_init / kerosene_addon_shutdown.
// This host:
//   - owns the real DllMain (upstream's is renamed to vicePhysique_DllMain via /DDllMain when its
//     translation unit is compiled),
//   - registers a script fiber that drives the addon's tick every frame,
//   - implements the slice of KeroseneApiV1 the addon uses (kero_api.cpp),
//   - renders the addon's menu on ViceHook's overlay (kero_menu.cpp). F6 opens/closes it.
#include <windows.h>
#include "kerosene_addon.h"

// Addon exports and the renamed upstream DllMain (defined in upstream\vice_physique.cpp inside its
// extern "C" block; KEROSENE_EXPORT is dllexport, same module). vicePhysique_DllMain: on ATTACH it
// hooks the layer's CreateFileW imports early (so "Continue" is seen); on DETACH (plugin unload)
// it cleans up and unhooks. It uses no Kerosene API.
extern "C" {
BOOL APIENTRY vicePhysique_DllMain(HMODULE module, DWORD reason, LPVOID reserved);
int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out);
int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api);
void    KEROSENE_CALL kerosene_addon_shutdown(void);
}