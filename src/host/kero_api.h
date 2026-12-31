#pragma once
// The slice of the Kerosene addon API Vice Physique (a fork of Heavy Weight 1.3.4) uses, implemented on ViceHook.
// The addon gets a real KeroseneApiV1 table; the menu model built through it is rendered and
// navigated by kero_menu.cpp on ViceHook's overlay.
#include "kerosene_addon.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#include <vector>
#include <unordered_map>

namespace shim {

double now();  // seconds since host start (steady clock)

// Vice Physique runs on ViceHook, not on the real Kerosene, so it is not bound by Kerosene's
// internal page limit: the shim keeps pages in a growable vector the renderer handles at any
// size. This is the host's own page cap (Kerosene's KEROSENE_MAX_MENUS is 32). The menu uses
// 39 pages: 27 for the tabs, the three editors and the testing pages, plus the 12 body slots.
constexpr uint32_t kMaxMenus = 48;

enum Kind : int {
    K_ACTION = 0, K_TOGGLE = 1, K_INT = 2, K_FLOAT = 3,
    K_LIST = 4, K_LINK = 5, K_INFO = 6, K_HEADER = 7
};

struct Item {
    uint32_t id = 0;                    // stable handle (the KeroItem value)
    Kind kind = K_ACTION;
    std::string label, description, fmt;
    int32_t ival = 0;                    // toggle 0/1, int value, list index
    float fval = 0.f;                    // float value
    int32_t imin = 0, imax = 0, istep = 1;
    float fmin = 0.f, fmax = 0.f, fstep = 0.f;
    std::vector<std::string> options;    // K_LIST
    uint32_t link = 0;                   // K_LINK: target page (KeroMenu)
    KeroActionFn action = nullptr;       // K_ACTION
    KeroToggleFn toggle = nullptr;       // K_TOGGLE
    KeroIntFn intf = nullptr;            // K_INT, K_LIST
    KeroFloatFn floatf = nullptr;        // K_FLOAT
    KeroTextFn textf = nullptr;          // K_INFO: fills the right-hand text each draw (keep fast)
    void* user = nullptr;
    bool visible = true;
    bool saved = false;                  // item_set_saved: persisted in values.ini
    uint32_t page = 0;                   // owning page id
};

struct Page {
    std::string title;
    std::vector<uint32_t> items;         // item ids, insertion order
};

struct Subscription { uint32_t type = 0; KeroEventFn fn = nullptr; void* user = nullptr; };

struct Deferred { uint32_t item = 0; int32_t ival = 0; float fval = 0.f; };

struct State {
    std::vector<Page> pages;
    std::unordered_map<uint32_t, Item> items;
    std::vector<Subscription> subs;
    std::vector<Deferred> deferred;
    std::unordered_map<std::string, std::string> saved;  // "<page title>/<label>" -> value text
    uint32_t nextItem = 1;
    KeroTickFn tick = nullptr;
    void* tickUser = nullptr;
    std::string dataDir;                 // UTF-8, closing backslash
    bool menuOpen = false;
    bool limitLogged = false;
};

extern State g;
extern KeroseneApiV1 api;  // the table handed to the addon

void init(HMODULE module);   // resolve data dir, load values.ini, fill the API table
void processDeferred();      // run queued callbacks (saved-value restores) — from the fiber loop
void fireEvent(uint32_t type);  // MENU_OPENED / MENU_CLOSED to subscribers (fiber thread)
std::string pageKeyOf(const Item& it);
void persistSaved(const Item& it);  // store the item's current value (values.ini)

}  // namespace shim