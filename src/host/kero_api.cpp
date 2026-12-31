// The Kerosene addon API slice Vice Physique (a fork of Heavy Weight 1.3.4) uses, implemented on ViceHook.
// See PLAN.md for the semantics decisions (item_set_* does not fire callbacks; saved values
// restore through the deferred queue "on the next tick, not inside init"; EFFECTS_OFF never fires).
#include "kero_api.h"
#include "main.h"  // ViceHook SDK: logLine, showNotification, getGameVersion
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

namespace shim {

State g;
KeroseneApiV1 api = {};

double now() {
    static const auto t0 = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

// ---- helpers ---------------------------------------------------------------

static std::string cut(const char* s, size_t max) {
    if (!s) return {};
    std::string t(s);
    if (t.size() > max) t.resize(max);
    return t;
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

static bool hasPage(uint32_t menu) { return menu >= 1 && menu <= g.pages.size(); }

static Item* find(uint32_t item) {
    auto it = g.items.find(item);
    return it == g.items.end() ? nullptr : &it->second;
}

static void limitLog() {
    if (!g.limitLogged) {
        g.limitLogged = true;
        char buf[160];
        snprintf(buf, sizeof buf, "[Vice Physique host] shim: a menu limit was hit (%u pages / %d items per page)", kMaxMenus, int(KEROSENE_MAX_ITEMS_PER_MENU));
        logLine(buf);
    }
}

static Item* newItem(KeroMenu menu, Kind kind, const char* label, const char* description) {
    if (!hasPage(menu)) return nullptr;
    Page& p = g.pages[menu - 1];
    if (p.items.size() >= KEROSENE_MAX_ITEMS_PER_MENU) { limitLog(); return nullptr; }
    const uint32_t id = g.nextItem++;
    Item& it = g.items.emplace(id, Item()).first->second;
    it.id = id;
    it.kind = kind;
    it.page = menu;
    it.label = cut(label, KEROSENE_MAX_LABEL);
    it.description = cut(description, KEROSENE_MAX_DESCRIPTION);
    p.items.push_back(id);
    return &it;
}

// ---- saved values (values.ini in the data dir) ------------------------------

static std::string valuesPath() { return g.dataDir + "values.ini"; }

static void loadSaved() {
    g.saved.clear();
    std::ifstream f(valuesPath());
    std::string line;
    while (std::getline(f, line)) {
        const std::string s = trim(line);
        if (s.empty() || s[0] == '#' || s[0] == ';') continue;
        const size_t q = s.find('=');
        if (q == std::string::npos) continue;
        g.saved[trim(s.substr(0, q))] = trim(s.substr(q + 1));
    }
}

static void saveSaved() {
    std::ofstream f(valuesPath(), std::ios::trunc);
    f << "# Vice Physique host shim: saved menu values (\"<page title>/<label>\"=value)\n";
    for (const auto& kv : g.saved) f << kv.first << "=" << kv.second << "\n";
}

std::string pageKeyOf(const Item& it) {
    std::string title = hasPage(it.page) ? g.pages[it.page - 1].title : std::string("?");
    return title + "/" + it.label;
}

static std::string valueText(const Item& it) {
    char b[64];
    switch (it.kind) {
        case K_TOGGLE: case K_INT: case K_LIST: snprintf(b, sizeof b, "%d", it.ival); break;
        case K_FLOAT: snprintf(b, sizeof b, "%g", double(it.fval)); break;
        default: return {};
    }
    return b;
}

static bool parseValue(const Item& it, const std::string& text, int32_t* ival, float* fval) {
    switch (it.kind) {
        case K_TOGGLE: case K_INT: case K_LIST: *ival = int(strtol(text.c_str(), nullptr, 10)); return true;
        case K_FLOAT: *fval = float(strtof(text.c_str(), nullptr)); return true;
        default: return false;
    }
}

void persistSaved(const Item& it) {
    if (!it.saved) return;
    const std::string t = valueText(it);
    if (t.empty()) return;
    const std::string k = pageKeyOf(it);
    if (g.saved.count(k) && g.saved[k] == t) return;
    g.saved[k] = t;
    saveSaved();
}

// ---- the API implementations -------------------------------------------------

static int32_t KEROSENE_CALL hk_register_tick(void*, KeroTickFn fn, void* user) {
    g.tick = fn;
    g.tickUser = user;
    return KEROSENE_OK;
}

static KeroMenu KEROSENE_CALL hk_menu_create(void*, const char* title) {
    if (g.pages.size() >= kMaxMenus) { limitLog(); return 0; }
    g.pages.push_back(Page{ cut(title, KEROSENE_MAX_LABEL), {} });
    return uint32_t(g.pages.size());
}

static int32_t KEROSENE_CALL hk_menu_clear(void*, KeroMenu menu) {
    if (!hasPage(menu)) return KEROSENE_BAD_HANDLE;
    Page& p = g.pages[menu - 1];
    for (const uint32_t id : p.items) g.items.erase(id);  // their handles stop working, per the API docs
    p.items.clear();
    return KEROSENE_OK;
}

static KeroItem KEROSENE_CALL hk_add_action(void*, KeroMenu menu, const char* label, const char* description,
                                            KeroActionFn fn, void* user) {
    Item* it = newItem(menu, K_ACTION, label, description);
    if (!it) return 0;
    it->action = fn;
    it->user = user;
    return it->id;
}

static KeroItem KEROSENE_CALL hk_add_toggle(void*, KeroMenu menu, const char* label, const char* description,
                                            int32_t initial, KeroToggleFn fn, void* user) {
    Item* it = newItem(menu, K_TOGGLE, label, description);
    if (!it) return 0;
    it->ival = initial ? 1 : 0;
    it->toggle = fn;
    it->user = user;
    return it->id;
}

static KeroItem KEROSENE_CALL hk_add_int(void*, KeroMenu menu, const char* label, const char* description,
                                         int32_t initial, int32_t min, int32_t max, int32_t step,
                                         const char* fmt, KeroIntFn fn, void* user) {
    Item* it = newItem(menu, K_INT, label, description);
    if (!it) return 0;
    it->imin = min;
    it->imax = max < min ? min : max;
    it->istep = step > 0 ? step : 1;
    it->ival = std::min(it->imax, std::max(it->imin, initial));
    it->fmt = fmt && *fmt ? fmt : "%d";
    it->intf = fn;
    it->user = user;
    return it->id;
}

static KeroItem KEROSENE_CALL hk_add_float(void*, KeroMenu menu, const char* label, const char* description,
                                           float initial, float min, float max, float step,
                                           const char* fmt, KeroFloatFn fn, void* user) {
    Item* it = newItem(menu, K_FLOAT, label, description);
    if (!it) return 0;
    it->fmin = min;
    it->fmax = max < min ? min : max;
    it->fstep = step > 0.f ? step : 0.01f;
    it->fval = std::min(it->fmax, std::max(it->fmin, initial));
    it->fmt = fmt && *fmt ? fmt : "%.2f";
    it->floatf = fn;
    it->user = user;
    return it->id;
}

static KeroItem KEROSENE_CALL hk_add_list(void*, KeroMenu menu, const char* label, const char* description,
                                          const char* const* options, uint32_t option_count,
                                          int32_t initial, KeroIntFn fn, void* user) {
    Item* it = newItem(menu, K_LIST, label, description);
    if (!it) return 0;
    for (uint32_t i = 0; i < option_count && it->options.size() < KEROSENE_MAX_OPTIONS; ++i)
        it->options.push_back(cut(options && options[i] ? options[i] : "", KEROSENE_MAX_OPTION));
    if (it->options.empty()) it->options.push_back("?");
    it->ival = (initial >= 0 && initial < int(it->options.size())) ? initial : 0;
    it->intf = fn;
    it->user = user;
    return it->id;
}

static KeroItem KEROSENE_CALL hk_add_link(void*, KeroMenu menu, const char* label, const char* description,
                                          KeroMenu target) {
    Item* it = newItem(menu, K_LINK, label, description);
    if (!it) return 0;
    it->link = target;
    return it->id;
}

static KeroItem KEROSENE_CALL hk_add_info(void*, KeroMenu menu, const char* label, const char* description,
                                          KeroTextFn fn, void* user) {
    Item* it = newItem(menu, K_INFO, label, description);
    if (!it) return 0;
    it->textf = fn;
    it->user = user;
    return it->id;
}

static KeroItem KEROSENE_CALL hk_add_header(void*, KeroMenu menu, const char* label) {
    Item* it = newItem(menu, K_HEADER, label, "");
    return it ? it->id : 0;
}

static int32_t KEROSENE_CALL hk_item_set_int(void*, KeroItem item, int32_t value) {
    Item* it = find(item);
    if (!it) return KEROSENE_BAD_HANDLE;
    it->ival = value;  // programmatic update: no callback (see PLAN.md)
    return KEROSENE_OK;
}

static int32_t KEROSENE_CALL hk_item_set_float(void*, KeroItem item, float value) {
    Item* it = find(item);
    if (!it) return KEROSENE_BAD_HANDLE;
    if (it->fmax > it->fmin) value = std::min(it->fmax, std::max(it->fmin, value));  // stops at the end
    it->fval = value;
    return KEROSENE_OK;
}

static int32_t KEROSENE_CALL hk_item_set_list(void*, KeroItem item, int32_t index) {
    Item* it = find(item);
    if (!it) return KEROSENE_BAD_HANDLE;
    if (index < 0) index = 0;
    if (index >= int(it->options.size())) index = int(it->options.size()) - 1;
    it->ival = index;
    return KEROSENE_OK;
}

static int32_t KEROSENE_CALL hk_item_set_visible(void*, KeroItem item, int32_t visible) {
    Item* it = find(item);
    if (!it) return KEROSENE_BAD_HANDLE;
    it->visible = visible != 0;
    return KEROSENE_OK;
}

static int32_t KEROSENE_CALL hk_item_set_saved(void*, KeroItem item, int32_t saved) {
    Item* it = find(item);
    if (!it) return KEROSENE_BAD_HANDLE;
    it->saved = saved != 0;
    if (!it->saved) {
        g.saved.erase(pageKeyOf(*it));
        saveSaved();
        return KEROSENE_OK;
    }
    const auto found = g.saved.find(pageKeyOf(*it));
    if (found == g.saved.end()) return KEROSENE_OK;
    int32_t iv = 0;
    float fv = 0.f;
    if (!parseValue(*it, found->second, &iv, &fv)) return KEROSENE_OK;
    bool differs = false;
    switch (it->kind) {
        case K_TOGGLE: case K_INT: case K_LIST: differs = (iv != it->ival); break;
        case K_FLOAT: differs = (fv != it->fval); break;
        default: return KEROSENE_OK;
    }
    if (!differs) return KEROSENE_OK;
    // The API docs: the saved value replaces the created one and the callback is called with it
    // "on the next tick (not inside init)" — the deferred queue is drained by the host loop.
    if (it->kind == K_FLOAT) it->fval = fv; else it->ival = iv;
    g.deferred.push_back(Deferred{ it->id, iv, fv });
    return KEROSENE_OK;
}

static int32_t KEROSENE_CALL hk_subscribe(void*, uint32_t event_type, KeroEventFn fn, void* user) {
    if (!fn || g.subs.size() >= KEROSENE_MAX_SUBSCRIPTIONS) return 0;
    g.subs.push_back(Subscription{ event_type, fn, user });
    return int32_t(g.subs.size());  // a handle above 0
}

static int32_t KEROSENE_CALL hk_get_data_dir(void*, char* out, uint32_t capacity) {
    if (!out || !capacity) return KEROSENE_BAD_ARG;
    if (g.dataDir.size() + 1 > capacity) return KEROSENE_LIMIT;
    memcpy(out, g.dataDir.c_str(), g.dataDir.size() + 1);
    return KEROSENE_OK;
}

static uint32_t KEROSENE_CALL hk_get_state(void*) {
    return g.menuOpen ? KEROSENE_STATE_MENU_OPEN : 0u;
}

static void KEROSENE_CALL hk_notify(void*, const char* utf8) {
    if (utf8 && *utf8) showNotification(utf8);
}

static void KEROSENE_CALL hk_log(void*, int32_t level, const char* utf8) {
    std::string s = "[Vice Physique] ";
    if (level == KEROSENE_LOG_WARNING) s += "(warning) ";
    else if (level == KEROSENE_LOG_ERROR) s += "(error) ";
    if (utf8) s += utf8;
    logLine(s.c_str());
}

// ---- public ------------------------------------------------------------------

void fireEvent(uint32_t type) {
    KeroEventV1 ev{};
    ev.size = sizeof(KeroEventV1);
    ev.type = type;
    ev.time = now();
    ev.data = nullptr;
    ev.data_size = 0;
    for (const Subscription& s : g.subs)
        if (s.type == type && s.fn) s.fn(s.user, &ev);
}

void processDeferred() {
    if (g.deferred.empty()) return;
    for (const Deferred& d : g.deferred) {
        Item* it = find(d.item);  // re-found each time: a callback may have rebuilt the menu
        if (!it) continue;
        switch (it->kind) {
            case K_TOGGLE: if (it->toggle) it->toggle(it->user, d.ival); break;
            case K_INT: case K_LIST: if (it->intf) it->intf(it->user, d.ival); break;
            case K_FLOAT: if (it->floatf) it->floatf(it->user, d.fval); break;
            default: break;
        }
    }
    g.deferred.clear();
}

void init(HMODULE module) {
    // Data dir: <module dir>\vice-physique\ (created if missing), UTF-8 with a closing backslash.
    wchar_t path[MAX_PATH * 4] = {};
    const DWORD n = GetModuleFileNameW(module, path, DWORD(std::size(path)) - 1);
    std::wstring dir;
    if (n && n < DWORD(std::size(path)) - 1) {
        dir = path;
        const size_t k = dir.find_last_of(L"\\/");
        dir = (k == std::wstring::npos) ? std::wstring() : dir.substr(0, k + 1);
    }
    dir += L"vice-physique\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    const int wc = WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), int(dir.size()), nullptr, 0, nullptr, nullptr);
    g.dataDir.assign(size_t(wc > 0 ? wc : 0), '\0');
    if (wc > 0) WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), int(dir.size()), &g.dataDir[0], wc, nullptr, nullptr);
    loadSaved();

    memset(&api, 0, sizeof api);
    api.size = sizeof(KeroseneApiV1);
    api.abi_major = KEROSENE_ADDON_ABI_MAJOR;
    api.abi_minor = KEROSENE_ADDON_ABI_MINOR;
    api.init_reason = KEROSENE_INIT_FIRST_START;
    api.game_build = getGameVersion();
    api.kerosene_version = "ViceHook host shim (Kerosene API 1.4 slice, no Kerosene)";
    api.context = &g;

    api.register_tick = hk_register_tick;
    api.menu_create = hk_menu_create;
    api.menu_clear = hk_menu_clear;
    api.add_action = hk_add_action;
    api.add_toggle = hk_add_toggle;
    api.add_int = hk_add_int;
    api.add_float = hk_add_float;
    api.add_list = hk_add_list;
    api.add_link = hk_add_link;
    api.add_info = hk_add_info;
    api.add_header = hk_add_header;
    api.item_set_int = hk_item_set_int;
    api.item_set_float = hk_item_set_float;
    api.item_set_list = hk_item_set_list;
    api.item_set_visible = hk_item_set_visible;
    api.item_set_saved = hk_item_set_saved;
    api.subscribe = hk_subscribe;
    api.get_data_dir = hk_get_data_dir;
    api.get_state = hk_get_state;
    api.notify = hk_notify;
    api.log = hk_log;
    // Everything the addon does not use stays null: unregister_addon, post_job, menu_set_visible,
    // item_set_label/badge/description/toggle/text, item_remove, unsubscribe, add_data,
    // add_location, add_text_input, spawn_*, hud_*, event bus, services...
}

}  // namespace shim