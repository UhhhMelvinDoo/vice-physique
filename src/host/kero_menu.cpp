// Overlay renderer + navigator for the shim's menu model, on ViceHook's drawRect/drawText.
// Coordinates are 0..1 of the game window, origin top left; text size is a fraction of the
// window height. Everything runs on the host's script fiber except onKey (ViceHook's keyboard
// handler, which only records). F6 opens and closes the menu; on a pad, LB + D-pad down opens
// it (the host keeps LB from the game while the menu is open).
#include "kero_menu.h"
#include "kero_api.h"
#include "main.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

namespace menu {

bool g_captureInput = false;
float g_seeThrough = 0.f;  // VP-SEE: the panel's see-through, percent — Vice Physique's Menu See-Through slider sets it

static const DWORD kOpenKey = VK_F6;
static const DWORD kChordKey = 0x10000;  // LB + D-pad down completed: open only (no real VK, so it can't collide)
static const DWORD kTabPrev = 0x10001;   // pad: LB — the tab before (no real VK)
static const DWORD kTabNext = 0x10002;   // pad: RB — the tab after

// Hub yield (Vice Hub, Vice Smoke rev 9+): when Vice Smoke is loaded it owns the open chord and
// F6 while the menu is closed — its hub page is the entry point, and physique opens through the
// hub's event (vice_hub.mod_request, host.cpp). Standalone (no Vice Smoke loaded), physique keeps
// its own open keys, exactly as before.
static bool hubOwnsOpenKeys() {
    return GetModuleHandleA("ViceSmoke.asi") != nullptr;
}

struct Row {
    uint32_t id = 0;
    shim::Item* it = nullptr;
    bool selectable = false;  // headers and info rows are read-only
};

struct Nav {
    std::vector<uint32_t> stack;      // page ids, root first
    int sel = 0;
    int scroll = 0;
    bool open = false;
    int tab = 0;                      // HW-MENU: the tab in view (its root page is the stack's base)
    std::vector<DWORD> queue;         // queued key-down transitions (the fiber consumes them)
    std::unordered_set<DWORD> down;   // keys held now (repeat, Shift multiplier)
    DWORD repeatKey = 0;              // move key held for repeat
    double repeatAt = 0;              // when the next repeat fires
    double repeatSince = 0;           // when the held key went down (adjust keys' steps grow with it)
    bool hubOpen = false;             // the shared hub page (Vice Smoke / Vice Physique)
    int hubSel = 0;
    bool hubPrev = false;             // we dropped into the page from the hub: B returns there
} nav;

// The shared hub's install state for Vice Smoke: its file in the plugins dir.
static bool hubSmokeInstalled() {
    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    char* sep = strrchr(exe, '\\');
    if (sep != nullptr) *sep = '\0';
    char path[MAX_PATH];
    sprintf_s(path, sizeof path, "%s\\plugins\\ViceSmoke.asi", exe);
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

// ---- tabs (HW-MENU): each area of the menu is a tab, keyed to a page by its title -------------
// Q/E cycles, 1-4 jumps. Switching is a stack reset: the tab's root page, selection at the top;
// sub-pages (the editors, the test pages) are reached by links inside their tab and keep it. A
// title that is not there (an upstream rename, say) skips its tab, said once in the log.
struct Tab { const char* label; const char* title; };
const Tab kTabs[] = {{"Status", "Vice Physique"}, {"Stages", "Vice Physique Stages"},
                     {"Body", "Vice Physique Body"}, {"Presets", "Vice Physique Presets"},  // VP-PRESET: the custom bodies
                     {"Clothes", "Vice Physique Clothes"}};  // HW-MENU: the Bounce tab dissolved into the editors
constexpr int kNTabs = int(sizeof kTabs / sizeof kTabs[0]);

static uint32_t pageIdByTitle(const char* title) {
    for (size_t i = 0; i < shim::g.pages.size(); ++i)
        if (shim::g.pages[i].title == title) return uint32_t(i) + 1;  // KeroMenu = page index + 1
    return 0;
}

static void switchTab(int t) {
    if (t < 0 || t >= kNTabs) return;
    static bool said[kNTabs] = {};
    const uint32_t root = pageIdByTitle(kTabs[t].title);
    if (!root) {
        if (!said[t])
            said[t] = true, logLine(("menu: no page titled \"" + std::string(kTabs[t].title) + "\" for the " + kTabs[t].label + " tab").c_str());
        return;
    }
    nav.tab = t;
    nav.stack.clear();
    nav.stack.push_back(root);
    nav.sel = 0;
    nav.scroll = 0;
    nav.repeatKey = 0;
}

static bool isMoveKey(DWORD vk) {
    return vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT ||
           vk == 'W' || vk == 'S' || vk == 'A' || vk == 'D' ||  // letter keys are their ASCII codes
           vk == VK_GAMEPAD_DPAD_UP || vk == VK_GAMEPAD_DPAD_DOWN ||
           vk == VK_GAMEPAD_DPAD_LEFT || vk == VK_GAMEPAD_DPAD_RIGHT;
}

static bool isActionKey(DWORD vk) {
    return vk == VK_RETURN || vk == VK_GAMEPAD_A || vk == VK_BACK ||
           vk == VK_ESCAPE || vk == VK_GAMEPAD_B;
}

// The keys that change a value: held, their steps grow (see process), so a 0-200 slider crosses
// in a few seconds instead of a hundred taps. Taps stay one step, for fine work.
static bool isAdjustKey(DWORD vk) {
    return vk == VK_LEFT || vk == VK_RIGHT || vk == 'A' || vk == 'D' ||
           vk == VK_GAMEPAD_DPAD_LEFT || vk == VK_GAMEPAD_DPAD_RIGHT;
}

static shim::Page* curPage() {
    if (nav.stack.empty() || nav.stack.back() < 1 || nav.stack.back() > shim::g.pages.size()) return nullptr;
    return &shim::g.pages[nav.stack.back() - 1];
}

static std::vector<Row> buildRows(const shim::Page& p) {
    std::vector<Row> rows;
    for (const uint32_t id : p.items) {
        auto found = shim::g.items.find(id);
        if (found == shim::g.items.end()) continue;  // menu_clear dropped it
        shim::Item& it = found->second;
        if (!it.visible) continue;
        const bool sel = it.kind != shim::K_HEADER && it.kind != shim::K_INFO;
        rows.push_back(Row{ it.id, &it, sel });
    }
    return rows;
}

static std::string valueText(const shim::Item& it) {
    char b[160];
    switch (it.kind) {
        case shim::K_TOGGLE: return it.ival ? "On" : "Off";
        case shim::K_INT: snprintf(b, sizeof b, it.fmt.empty() ? "%d" : it.fmt.c_str(), int(it.ival)); return b;
        case shim::K_FLOAT: snprintf(b, sizeof b, it.fmt.empty() ? "%.2f" : it.fmt.c_str(), double(it.fval)); return b;
        case shim::K_LIST:
            return (it.ival >= 0 && it.ival < int(it.options.size())) ? it.options[size_t(it.ival)] : "?";
        case shim::K_LINK: case shim::K_ACTION: return ">";
        default: return "";
    }
}

// ---- open / close ---------------------------------------------------------------

bool isOpen() { return nav.open; }

void setOpen(bool open) {
    if (nav.open == open) return;
    nav.open = open;
    g_captureInput = open;
    shim::g.menuOpen = open;  // get_state answers with it
    nav.queue.clear();
    nav.down.clear();
    nav.repeatKey = 0;
    if (open) {
        nav.stack.clear();
        if (!shim::g.pages.empty()) nav.stack.push_back(1);
        nav.sel = 0;
        nav.scroll = 0;
        nav.tab = 0;  // HW-MENU: Status
    }
    shim::fireEvent(open ? KEROSENE_EVENT_MENU_OPENED : KEROSENE_EVENT_MENU_CLOSED);
}

// The shared hub page: opening it lists Vice Smoke and Vice Physique with their
// install states; A asks Vice Smoke through the event bus or drops into Physique's
// own page. This is Physique's side of the same hub Vice Smoke draws.
static void openHub() {
    if (nav.open) return;
    nav.open = true;
    nav.hubOpen = true;
    nav.hubSel = 0;
    g_captureInput = true;
    shim::g.menuOpen = true;
    nav.queue.clear();
    nav.down.clear();
    nav.repeatKey = 0;
    shim::fireEvent(KEROSENE_EVENT_MENU_OPENED);
}

static void hubActivate() {
    if (nav.hubSel == 0) {
        eventEmit("vice_hub.mod_request", "{\"mod\":\"vice_smoke\"}");
        setOpen(false);
        return;
    }
    nav.hubOpen = false;  // drop into Physique's own page
    nav.hubPrev = true;   // B from here returns to the hub
    nav.stack.clear();
    if (!shim::g.pages.empty()) nav.stack.push_back(1);
    nav.sel = 0;
    nav.scroll = 0;
    nav.tab = 0;
}

// ---- key recording (ViceHook's keyboard handler thread; no natives here) ---------

void onKey(DWORD vk, bool downState) {
    if (downState) {
        const bool fresh = nav.down.insert(vk).second;
        if (!fresh) return;  // an auto-repeat transition: the own repeat timer handles moves
        // LB + D-pad down opens the menu on a pad, in either press order. Open only: while the
        // menu is open these keys do their usual thing (down moves). The press that completes
        // the chord is swallowed, so the menu's own down-move doesn't fire with the opening.
        // (Yield: with Vice Smoke loaded, the hub owns the chord.)
        if (!nav.open && !hubOwnsOpenKeys()) {
            if (vk == VK_GAMEPAD_DPAD_DOWN && nav.down.count(VK_GAMEPAD_LEFT_SHOULDER)) {
                nav.queue.push_back(kChordKey);
                return;
            }
            if (vk == VK_GAMEPAD_LEFT_SHOULDER && nav.down.count(VK_GAMEPAD_DPAD_DOWN)) {
                nav.queue.push_back(kChordKey);
                return;
            }
        }
        if (vk == kOpenKey) {
            // Yield: closed + Vice Smoke loaded -> the hub owns F6 (physique opens through the
            // hub's event). Open, F6 always closes, hub or not.
            if (nav.open || !hubOwnsOpenKeys()) nav.queue.push_back(vk);
        } else if (nav.open && (isMoveKey(vk) || isActionKey(vk))) {
            nav.queue.push_back(vk);
            if (isMoveKey(vk) && nav.repeatKey == 0) {
                nav.repeatKey = vk;
                nav.repeatAt = shim::now() + 0.40;
                nav.repeatSince = shim::now();
            }
        } else if (nav.open && (vk == 'Q' || vk == 'E' || (vk >= '1' && vk < '1' + kNTabs))) {
            nav.queue.push_back(vk);  // HW-MENU: the tabs
        } else if (nav.open && vk == VK_GAMEPAD_LEFT_SHOULDER) {
            nav.queue.push_back(kTabPrev);  // HW-MENU: pad tabs — the game keeps LB/RB once the menu closes
        } else if (nav.open && vk == VK_GAMEPAD_RIGHT_SHOULDER) {
            nav.queue.push_back(kTabNext);
        }
    } else {
        nav.down.erase(vk);
        if (nav.repeatKey == vk) nav.repeatKey = 0;
    }
}

// ---- navigation (fiber thread) --------------------------------------------------

static void move(const std::vector<Row>& rows, int dir) {
    if (rows.empty()) return;
    const int n = int(rows.size());
    int cur = nav.sel;
    if (cur < 0 || cur >= n) cur = dir > 0 ? 0 : n - 1;
    for (int i = 0; i < n; ++i) {
        cur = (cur + dir + n) % n;
        if (rows[size_t(cur)].selectable) break;
    }
    nav.sel = cur;
}

static void adjust(const std::vector<Row>& rows, int dir, int holdM = 1) {
    if (nav.sel < 0 || nav.sel >= int(rows.size())) return;
    shim::Item& it = *rows[size_t(nav.sel)].it;
    const bool big = nav.down.count(VK_SHIFT) != 0;
    switch (it.kind) {
        case shim::K_TOGGLE: {
            const int32_t v = dir > 0 ? 1 : 0;
            if (v == it.ival) return;
            it.ival = v;
            if (it.toggle) it.toggle(it.user, v);
            shim::persistSaved(it);
            return;
        }
        case shim::K_INT: {
            const int32_t step = it.istep * (big ? 10 : holdM);
            int32_t v = it.ival + dir * step;
            if (v < it.imin) v = it.imin;
            if (v > it.imax) v = it.imax;
            if (v == it.ival) return;
            it.ival = v;
            if (it.intf) it.intf(it.user, v);
            shim::persistSaved(it);
            return;
        }
        case shim::K_FLOAT: {
            const float step = it.fstep * (big ? 10.f : float(holdM));
            float v = it.fval + dir * step;
            if (v < it.fmin) v = it.fmin;
            if (v > it.fmax) v = it.fmax;
            if (v == it.fval) return;
            it.fval = v;
            if (it.floatf) it.floatf(it.user, v);
            shim::persistSaved(it);
            return;
        }
        case shim::K_LIST: {
            const int n = int(it.options.size());
            if (n < 2) return;
            int v = (it.ival + dir) % n;
            if (v < 0) v += n;
            if (v == it.ival) return;
            it.ival = v;
            if (it.intf) it.intf(it.user, v);
            shim::persistSaved(it);
            return;
        }
        default: break;
    }
}

static void activate(const std::vector<Row>& rows) {
    if (nav.sel < 0 || nav.sel >= int(rows.size())) return;
    shim::Item& it = *rows[size_t(nav.sel)].it;
    switch (it.kind) {
        case shim::K_ACTION:
            if (it.action) it.action(it.user);
            return;
        case shim::K_LINK:
            if (it.link >= 1 && it.link <= uint32_t(shim::g.pages.size())) {
                nav.stack.push_back(it.link);
                nav.sel = 0;
                nav.scroll = 0;
            }
            return;
        case shim::K_TOGGLE: {
            const int32_t v = it.ival ? 0 : 1;
            it.ival = v;
            if (it.toggle) it.toggle(it.user, v);
            shim::persistSaved(it);
            return;
        }
        default: break;
    }
}

static void back() {
    if (nav.stack.size() <= 1) {
        // we dropped into the page from our own hub: B returns to the hub
        if (nav.hubPrev) {
            nav.hubPrev = false;
            nav.hubOpen = true;
            return;
        }
        // Vice Hub (Vice Smoke rev 9c): at the root page B returns to the shared hub
        // instead of the game — when the hub exists (Vice Smoke loaded). The ask goes
        // out and the menu closes here; the hub's handler opens its page on its side
        // (the mod_state false report follows a tick later). Standalone, B stays the
        // way out to the game, exactly as before.
        if (hubOwnsOpenKeys()) {
            eventEmit("vice_hub.open_request", "{}");
            setOpen(false);
            return;
        }
        setOpen(false);
        return;
    }
    nav.stack.pop_back();
    nav.sel = 0;
    nav.scroll = 0;
}

static void handleKey(DWORD vk, int mult = 1) {
    if (!nav.open) return;
    if (nav.hubOpen) {
        switch (vk) {
            case VK_UP: case 'W': case VK_GAMEPAD_DPAD_UP:
            case VK_DOWN: case 'S': case VK_GAMEPAD_DPAD_DOWN:
                nav.hubSel = (nav.hubSel + 1) % 2;
                break;
            case VK_RETURN: case VK_GAMEPAD_A: hubActivate(); break;
            case VK_BACK: case VK_ESCAPE: case VK_GAMEPAD_B: setOpen(false); break;
            default: break;
        }
        return;
    }
    shim::Page* p = curPage();
    if (!p) { setOpen(false); return; }
    const std::vector<Row> rows = buildRows(*p);
    if (rows.empty()) return;
    if (nav.sel < 0 || nav.sel >= int(rows.size())) nav.sel = 0;
    switch (vk) {
        case VK_UP: case 'W': case VK_GAMEPAD_DPAD_UP: move(rows, -1); break;
        case VK_DOWN: case 'S': case VK_GAMEPAD_DPAD_DOWN: move(rows, 1); break;
        case VK_LEFT: case 'A': case VK_GAMEPAD_DPAD_LEFT: adjust(rows, -1, mult); break;
        case VK_RIGHT: case 'D': case VK_GAMEPAD_DPAD_RIGHT: adjust(rows, 1, mult); break;
        case VK_RETURN: case VK_GAMEPAD_A: activate(rows); break;
        case VK_BACK: case VK_ESCAPE: case VK_GAMEPAD_B: back(); break;
        default: break;
    }
}

void process() {
    int guard = 0;
    while (!nav.queue.empty() && guard++ < 8) {
        const DWORD vk = nav.queue.front();
        nav.queue.erase(nav.queue.begin());
        if (vk == kOpenKey) { if (nav.open) setOpen(false); else openHub(); }
        else if (vk == kChordKey) { if (!nav.open) openHub(); }
        else if (vk == 'Q' || vk == kTabPrev) switchTab((nav.tab + kNTabs - 1) % kNTabs);  // HW-MENU: the tabs
        else if (vk == 'E' || vk == kTabNext) switchTab((nav.tab + 1) % kNTabs);
        else if (vk >= '1' && vk < '1' + kNTabs) switchTab(vk - '1');
        else if (nav.open) handleKey(vk);
    }
    if (!nav.open) return;
    if (nav.repeatKey != 0) {
        if (nav.down.count(nav.repeatKey) == 0) {
            nav.repeatKey = 0;
        } else if (shim::now() >= nav.repeatAt) {
            // Held adjust keys jump further the longer they are held: 5 from the first repeat,
            // 10 after a second, 20 after two (Shift keeps its flat ten, on top of nothing).
            int mult = 1;
            if (isAdjustKey(nav.repeatKey)) {
                const double held = shim::now() - nav.repeatSince;
                mult = held < 1.0 ? 5 : held < 2.0 ? 10 : 20;
            }
            handleKey(nav.repeatKey, mult);
            nav.repeatAt = shim::now() + 0.10;
        }
    }
}
// ---- drawing (fiber thread) ------------------------------------------------------

static const float kX = 0.015f;       // panel left
static const float kW = 0.36f;        // panel width
static const float kY0 = 0.02f;       // panel top (and bottom margin)
static const float kRowH = 0.030f;    // row height
static const float kHeadH = 0.052f;   // title bar
static const float kFootH = 0.105f;   // description + hints

static void wrapLines(const std::string& s, size_t perLine, std::vector<std::string>& out) {
    out.clear();
    size_t i = 0;
    while (i < s.size()) {
        size_t n = std::min(perLine, s.size() - i);
        if (i + n < s.size()) {  // break at the last space inside the line, if any
            const size_t sp = s.find_last_of(' ', i + n);
            if (sp != std::string::npos && sp > i) n = sp - i;
        }
        out.push_back(s.substr(i, n));
        i += n;
        while (i < s.size() && s[i] == ' ') ++i;
    }
}

void draw() {
    if (!nav.open) return;
    if (nav.hubOpen) {
        // the shared hub: two rows with their install states, the same glass chrome.
        const float seeA = 1.f - 0.85f * std::min(1.f, std::max(0.f, g_seeThrough * 0.01f));
        auto a = [seeA](uint32_t c) { return seeA >= 1.f ? c : (c & 0xFFFFFF00u) | uint32_t(float(c & 0xFF) * seeA); };
        const float panelH = 1.0f - 2.0f * kY0;
        const uint32_t kAccent = 0xE8A33DFFu;
        const float kRadius = 0.011f;
        drawBlur(kX, kY0, kW, panelH, 0.25f, a(0x00000000u));
        drawGradient(kX, kY0, kW, panelH, a(0x1E2A3CD8u), a(0x090D14F0u), 0, kRadius, 0.0f);
        drawGradient(kX, kY0, kW, panelH, a(0x4A5C7490u), a(0x2A3648B0u), 0, kRadius, 0.0016f);
        drawLine(kX + 0.004f, kY0 + 0.0022f, kX + kW - 0.004f, kY0 + 0.0022f, 0.0012f, a(0x3E5068FFu));
        drawRect(kX, kY0 + kHeadH - 0.005f, kW, 0.005f, a(kAccent));
        drawText("Vice Hub", kX + kW * 0.5f, kY0 + 0.013f, 0.019f, 0xFFFFFFFFu, 1);
        const char* names[2] = { "Vice Smoke", "Vice Physique" };
        const char* states[2] = { hubSmokeInstalled() ? "installed" : "not installed", "installed" };
        for (int i = 0; i < 2; ++i) {
            const float y = kY0 + kHeadH + float(i) * kRowH;
            const bool sel = i == nav.hubSel;
            if (sel) {
                drawRect(kX + 0.0015f, y - 0.0015f, kW - 0.003f, kRowH - 0.001f,
                         (kAccent & 0x00FFFFFFu) | (0x14u << 24));
                drawRect(kX + 0.003f, y, kW - 0.006f, kRowH - 0.004f, 0x2A5A8FB0u);
                drawRect(kX + 0.003f, y, 0.004f, kRowH - 0.004f, kAccent);
            }
            drawText(names[i], kX + 0.009f, y + 0.005f, 0.0145f, sel ? 0xFFFFFFFFu : 0xB9C6D4FFu, 0);
            drawText(states[i], kX + kW - 0.009f, y + 0.005f, 0.0145f,
                     i == 0 ? (hubSmokeInstalled() ? 0x7CE08AFFu : 0x6B7684FFu) : 0x7CE08AFFu, 2);
        }
        const float footY = 1.0f - kY0 - kFootH;
        drawLine(kX + 0.004f, footY, kX + kW - 0.004f, footY, 0.0016f, a(0x3A4A60C0u));
        drawText("Up/Down move   A open   B back   F6 or LB+Down open",
                 kX + kW * 0.5f, 1.0f - kY0 - 0.017f, 0.0105f, 0x8494A6FFu, 1);
        return;
    }
    shim::Page* p = curPage();
    if (!p) { setOpen(false); return; }
    const std::vector<Row> rows = buildRows(*p);
    if (nav.sel >= int(rows.size())) nav.sel = rows.empty() ? 0 : int(rows.size()) - 1;

    const float bodyY = kY0 + kHeadH;
    const int visible = int((1.0f - 2.0f * kY0 - kHeadH - kFootH) / kRowH);
    if (nav.sel < nav.scroll) nav.scroll = nav.sel;
    if (nav.sel >= nav.scroll + visible) nav.scroll = nav.sel - visible + 1;
    const int maxScroll = rows.empty() ? 0 : int(rows.size()) - visible;
    if (nav.scroll > maxScroll) nav.scroll = std::max(0, maxScroll);
    if (nav.scroll < 0) nav.scroll = 0;

    // VP-SEE: as the slider asks, the panel's, title bar's and footer's alpha scale down (to 15% at 100%) and the
    // character shows through; the text and rows stay as they are.
    const float seeA = 1.f - 0.85f * std::min(1.f, std::max(0.f, g_seeThrough * 0.01f));
    auto a = [seeA](uint32_t c) { return seeA >= 1.f ? c : (c & 0xFFFFFF00u) | uint32_t(float(c & 0xFF) * seeA); };
    // the shared glass chrome (same family as Vice Smoke's menu): blur behind, a
    // translucent rounded gradient over it, a faint rounded outline; the header is
    // the glass's lighter top closed by the accent underline with a glow above it.
    const float panelH = 1.0f - 2.0f * kY0;
    const uint32_t kAccent = 0xE8A33DFFu;  // Vice Physique's amber
    const float kRadius = 0.011f;
    auto tint = [](uint32_t c, uint8_t al) { return (c & 0x00FFFFFFu) | (uint32_t(al) << 24); };
    drawBlur(kX, kY0, kW, panelH, 0.25f, a(0x00000000u));
    drawGradient(kX, kY0, kW, panelH, a(0x1E2A3CD8u), a(0x090D14F0u), 0, kRadius, 0.0f);
    drawGradient(kX, kY0, kW, panelH, a(0x4A5C7490u), a(0x2A3648B0u), 0, kRadius, 0.0016f);
    drawLine(kX + 0.004f, kY0 + 0.0022f, kX + kW - 0.004f, kY0 + 0.0022f, 0.0012f, a(0x3E5068FFu));
    drawRect(kX, kY0 + kHeadH - 0.005f, kW, 0.005f, a(kAccent));
    drawLine(kX + 0.004f, kY0 + kHeadH - 0.008f, kX + kW - 0.004f, kY0 + kHeadH - 0.008f, 0.0012f,
             a(tint(kAccent, 0x50)));
    drawText(p->title.c_str(), kX + kW * 0.5f, kY0 + 0.013f, 0.019f, 0xFFFFFFFFu, 1);
    // HW-MENU: the tab strip, in place of the old breadcrumb: the tabs are the context now.
    const float tabW = kW / float(kNTabs);
    for (int t = 0; t < kNTabs; ++t) {
        const float x = kX + tabW * float(t);
        const bool on = t == nav.tab;
        if (on) drawRect(x, kY0 + kHeadH - 0.0165f, tabW, 0.016f, 0x2A4A6BFFu);
        drawText(kTabs[t].label, x + tabW * 0.5f, kY0 + kHeadH - 0.0155f, 0.0105f, on ? 0xFFFFFFFFu : 0x8494A6FFu, 1);
    }

    const int first = nav.scroll;
    const int last = std::min(int(rows.size()), nav.scroll + visible);
    for (int i = first; i < last; ++i) {
        const Row& r = rows[size_t(i)];
        shim::Item& it = *r.it;
        const float y = bodyY + float(i - first) * kRowH;
        const bool selRow = r.selectable && i == nav.sel;
        if (selRow) {
            drawRect(kX + 0.0015f, y - 0.0015f, kW - 0.003f, kRowH - 0.001f, tint(kAccent, 0x14));
            drawRect(kX + 0.003f, y, kW - 0.006f, kRowH - 0.004f, 0x2A5A8FB0u);
            drawRect(kX + 0.003f, y, 0.004f, kRowH - 0.004f, kAccent);
        }
        const uint32_t col = r.selectable ? (selRow ? 0xFFFFFFFFu : 0xB9C6D4FFu)
                                          : (it.kind == shim::K_HEADER ? 0x7FA8C9FFu : 0x8B98A8FFu);
        drawText(it.label.c_str(), kX + 0.009f, y + 0.005f, 0.0145f, col, 0);
        std::string v;
        if (it.kind == shim::K_INFO) {
            char buf[256] = "";
            if (it.textf) it.textf(it.user, buf, uint32_t(sizeof buf));
            v = buf;
        } else {
            v = valueText(it);
        }
        if (!v.empty())
            drawText(v.c_str(), kX + kW - 0.009f, y + 0.005f, 0.0145f, selRow ? 0xFFFFFFFFu : 0xA9B8C8FFu, 2);
    }

    const float footY = 1.0f - kY0 - kFootH;
    drawLine(kX + 0.004f, footY, kX + kW - 0.004f, footY, 0.0016f, a(0x3A4A60C0u));
    std::vector<std::string> lines;
    if (nav.sel >= 0 && nav.sel < int(rows.size())) {
        wrapLines(rows[size_t(nav.sel)].it->description, 95, lines);
        if (lines.size() > 4) lines.resize(4);
    }
    float ty = footY + 0.006f;
    for (const std::string& s : lines) {
        drawText(s.c_str(), kX + 0.008f, ty, 0.0115f, 0xC6D2DEF0u, 0);
        ty += 0.0155f;
    }
    drawText("Enter activate   Left/Right adjust (hold: faster)   Q/E or LB/RB tabs   Esc back   F6/LB+Down open",
             kX + kW * 0.5f, 1.0f - kY0 - 0.017f, 0.0105f, 0x8494A6FFu, 1);
}

}  // namespace menu