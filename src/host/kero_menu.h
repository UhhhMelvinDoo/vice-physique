#pragma once
// Overlay renderer + navigator for the shim's menu model (kero_api.h).
// All functions run on the host's script fiber except onKey (ViceHook's keyboard handler,
// which only queues). F6 (VK_F6) opens/closes the menu; Q/E or 1-4 switch tabs.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace menu {

extern bool g_captureInput;  // host: blockGameInput(KEYBOARD|PAD_NAV) every frame while true

void onKey(DWORD vk, bool down);  // key transition from the keyboard handler (down: press)
void process();                   // per frame: queued keys, held-repeat, navigation
void draw();                      // per frame: draw the overlay when open (list is cleared each frame)
bool isOpen();
void setOpen(bool open);          // root page when opening; fires MENU_OPENED/CLOSED; sets capture

}  // namespace menu