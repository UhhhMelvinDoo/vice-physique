// Host: owns DllMain, the script fiber that drives the addon, and the keyboard handler.
// See host.h for the layout. The addon's own DllMain is renamed at compile time
// (/DDllMain=vicePhysique_DllMain) and called from here, so its save-hook ATTACH
// and cleanUp DETACH still happen, unchanged.
#include "host.h"
#include "kero_api.h"
#include "kero_menu.h"
#include "main.h"
#include <cstdio>
#include <cstring>

static HMODULE g_self = nullptr;
static bool g_inited = false;
static double g_lastNow = 0.0;
static bool g_firstFrame = true;
static bool g_menuOpenPrev = false;  // mod_state edge detection (Vice Hub)

// Vice Hub (Vice Smoke rev 9+): the hub page asks physique to open through the ViceHook event
// bus. The handler runs on the script thread (SDK) — menu::setOpen is safe from here.
static void onHubRequest(const char* /*name*/, const char* json, void* /*ctx*/) {
    if (json != nullptr && strstr(json, "vice_physique") != nullptr) menu::setOpen(true);
}
// XInput button bits (xinput.h's, kept local to avoid the dependency): the shoulders. LB/RB switch
// tabs while the menu is open, and LB is half of the open chord; both are held from the game while
// the menu is open (the d-pad is already blocked by VH_BLOCK_PAD_NAV), so neither the chord nor the
// tab keys leak into the game. The hold lapses with the menu: a shoulder still down then reaches
// the game with its next press.
static constexpr uint32_t kPadShoulders = 0x0100 | 0x0200;  // XINPUT_GAMEPAD_LEFT_SHOULDER | RIGHT_SHOULDER

static void onKeyHook(DWORD key, WORD /*repeats*/, BYTE /*scanCode*/, BOOL /*isExtended*/,
                      BOOL /*isWithAlt*/, BOOL /*wasDownBefore*/, BOOL isUpNow) {
    menu::onKey(key, !isUpNow);
}

static void scriptMain() {
    // First frame: the game is up and natives work. Init the shim, then the addon (it builds its
    // menu through the shim and registers its tick), then the keyboard handler.
    if (!g_inited) {
        g_inited = true;
        shim::init(g_self);
        KeroseneAddonInfoV1 info{};
        info.size = sizeof info;
        const int32_t ir = kerosene_addon_info(&info);
        char banner[320];
        if (ir == KEROSENE_OK)
            snprintf(banner, sizeof banner, "[Vice Physique host] hosting \"%s\" %s (Kerosene API slice on ViceHook, no Kerosene)",
                     info.name, info.version);
        else
            snprintf(banner, sizeof banner, "[Vice Physique host] addon info failed (%d)", int(ir));
        logLine(banner);
        if (kerosene_addon_init(&shim::api) != KEROSENE_OK)
            logLine("[Vice Physique host] addon init FAILED - the mod will not run");
        keyboardHandlerRegister(onKeyHook);
        const int sub = eventSubscribe(g_self, "vice_hub.mod_request", onHubRequest, nullptr);
        logLine(sub > 0 ? "[Vice Physique host] vice_hub.mod_request subscription ok - the Vice Hub can open the menu"
                        : "[Vice Physique host] vice_hub.mod_request subscription FAILED - the hub cannot open the menu");
    }
    for (;;) {
        const double t = shim::now();
        const double dt = g_firstFrame ? 0.0 : t - g_lastNow;
        g_lastNow = t;
        g_firstFrame = false;
        menu::process();
        shim::processDeferred();  // saved-value restores fire here, "on the next tick, not inside init"
        // Vice Hub: report the menu's open/close so Vice Smoke's chord/F6 yield while this menu
        // owns input (the hub scans the plugins dir for the file; this is the running truth).
        const bool menuOpenNow = menu::isOpen();
        if (menuOpenNow != g_menuOpenPrev) {
            g_menuOpenPrev = menuOpenNow;
            eventEmit("vice_hub.mod_state",
                      menuOpenNow ? "{\"mod\":\"vice_physique\",\"open\":true}"
                                  : "{\"mod\":\"vice_physique\",\"open\":false}");
        }
        if (menuOpenNow) {
            blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
            holdGamePad(g_self, "Vice Physique", kPadShoulders);
        }
        if (shim::g.tick) shim::g.tick(shim::g.tickUser, dt);
        menu::draw();
        scriptWait(0);
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        g_self = module;
        vicePhysique_DllMain(module, reason, reserved);  // upstream: hookSaves() so "Continue" is seen
        scriptRegister(module, scriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        // ViceHook ends every script at its last WAIT before this runs (docs: wiki/hot-reload.md),
        // so the fiber is gone and the addon's cleanUp here is safe.
        if (g_inited) {
            g_inited = false;
            keyboardHandlerUnregister(onKeyHook);
        }
        vicePhysique_DllMain(module, reason, reserved);  // upstream: g_api=null, cleanUp, unhookSaves (!exiting)
        scriptUnregister(module);
    }
    return TRUE;
}
