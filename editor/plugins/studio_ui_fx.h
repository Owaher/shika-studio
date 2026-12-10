#pragma once

#include "core/string/ustring.h"

class Control;
class Node;
class Window;

// Studio UI polish (see STUDIO_SPEC.md, "Studio UI feedback"): quick popup and panel animations, toasts and
// small procedural UI sounds, shared by every Studio tab. Editor only; the game runtime has none of it.
// Editor Settings (per user): studio/ui_fx/animations, studio/ui_fx/sfx_enabled, studio/ui_fx/sfx_volume_db.
namespace StudioUiFx {

enum ToastKind {
	TOAST_INFO,
	TOAST_SUCCESS,
	TOAST_WARNING,
};

enum StudioSfx {
	SFX_TAB_SWITCH,
	SFX_BUTTON_CLICK,
	SFX_POPUP_OPEN,
	SFX_SAVE_SUCCESS,
	SFX_PLAY_START,
	SFX_WARNING,
	SFX_MAX,
};

// Registers the Editor Settings (with their ranges) and makes the sound players under p_host, which must
// stay in the tree while the Studio is open. The sounds are synthesised here, once; there are no audio files.
void init(Node *p_host);
void shutdown();

bool animations_enabled();
bool sfx_enabled();
void set_sfx_enabled(bool p_enabled); // Saved in Editor Settings.

// A 0.10 s fade and 6 px rise as a popup opens. A Control fades and rises itself; a Window (dialogs and
// menus) rises as a whole and fades its contents.
void animate_popup(Control *p_popup);
void animate_popup(Window *p_popup);
// Animates p_popup (and plays PopupOpen) every time it opens from now on.
void watch_popup(Window *p_popup);
// Fades a drawer or inspector section in as it's shown, and out before it's hidden.
void animate_panel_reveal(Control *p_panel, bool p_visible);
// A badge sliding in at the bottom right of p_host, gone after about 2.2 s. It never takes focus or clicks.
void show_toast(Control *p_host, const String &p_message, ToastKind p_kind = TOAST_INFO);
void play_sfx(StudioSfx p_sfx);

} // namespace StudioUiFx
