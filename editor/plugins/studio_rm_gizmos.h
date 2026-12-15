/**************************************************************************/
/*  studio_rm_gizmos.h                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

// rm-studio branch only (Reality's Mirage). Never port this file to main, which stays game-agnostic.

#include "core/math/color.h"
#include "core/variant/variant.h"
#include "scene/gui/box_container.h"

class Button;
class Label;
class MeshInstance3D;
class Node3D;
class OptionButton;

// RM viewport overlays and inline RM triggers (Phase 4, see STUDIO_SPEC.md, "RM viewport overlays and
// inline RM triggers"). StudioScene3DEditor (Side Scroll and Maps) calls these from a few lines marked
// "rm-studio only".
//
// A trigger_3d may carry "rm_cmd": one rm_set_zone / rm_run_action / rm_campfire / rm_trio_action command,
// shaped exactly like that event command ({"cmd": "rm_set_zone", "zone_id": "warm"}), or (Batch 3) an
// rm_minigame ({"cmd": "rm_minigame", "minigame_id": "rm_minigame:forage:berries"}, or that id as a plain
// string) or rm_command ({"cmd": "rm_command", "command": "rm_cabin:open"}, or a plain "rm_cabin:" /
// "rm_explore:" / "rm_trio:" / "rm_cargo:" / "rm_craft:" string). The game runs it when the trigger fires,
// before the trigger's event_id (if any); Play logs it ("runs in the game only").
class StudioRmGizmos {
public:
	enum Preset {
		PRESET_ZONE, // Temperature Zone: touch, repeatable, rm_set_zone.
		PRESET_SAFE_SPOT, // Safe Spot: touch, repeatable, rm_trio_action spot_set.
		PRESET_CAMPFIRE, // Campfire / Rest: action key, repeatable, rm_campfire ignite (or the first rest).
		PRESET_RESOURCE, // Resource / Landmark: action key, once, rm_run_action (the first action).
		PRESET_MINIGAME, // RM Minigame: action key, repeatable, rm_minigame firecraft (forage takes a subtype).
		PRESET_MAX,
	};

	// The overlay mesh lives under the viewport's overlay root.
	void attach(Node3D *p_overlay_root);
	void set_enabled(bool p_enabled);
	bool is_enabled() const { return enabled; }
	// Redraws every overlay for the scene's objects (cheap: a handful of line loops).
	void update(const Dictionary &p_scene);
	void clear();

	// rm_set_zone, rm_run_action, rm_campfire, rm_trio_action, rm_minigame or rm_command (rm_if_condition is
	// a block head, not inline).
	static bool is_inline_command(const String &p_cmd);
	// The trigger's "rm_cmd" when it is a usable Dictionary (or an RM command string, returned as the
	// Dictionary game_runner.gd's _trigger_rm_command() makes of it), else empty.
	static Dictionary inline_command(const Dictionary &p_object);
	// What the trigger does for the overlays: {"role": "zone" | "spot" | "campfire" | "action" | "minigame" | "",
	// "id": ...}.
	// Reads "rm_cmd" first, then the first RM command of its event (res://events/<event_id>.json), which
	// also recognises the Gen Event stubs (minigame rm_explore:zone:<id> / rm_trio:spot:set:<tag>).
	static Dictionary classify(const Dictionary &p_object);
	// The inline command equivalent to the event's single RM command (a stub from Database > RM Systems >
	// Gen Event, or a one-command event), or empty when the event isn't one.
	static Dictionary command_from_event(const String &p_event_id);
	// The default command for a cmd, filled with the first id from the RM data.
	static Dictionary default_command(const String &p_cmd);
	// "rm_minigame:<kind>[:<param>]" (the prefix optional) split into kind and param.
	static void split_minigame(const String &p_id, String &r_kind, String &r_param);

	static String preset_label(int p_preset);
	static bool preset_available(int p_preset);
	// The keys a new trigger_3d gets for the preset (name, trigger_type, activation, once, rm_cmd).
	static Dictionary preset(int p_preset);

	static Color zone_color(const String &p_zone_id);

private:
	MeshInstance3D *mesh = nullptr;
	bool enabled = true;
};

// The inspector section under a selected trigger_3d: edits its inline "rm_cmd" in place.
class StudioRmTriggerPanel : public VBoxContainer {
	GDCLASS(StudioRmTriggerPanel, VBoxContainer);

	Label *summary = nullptr;
	Button *convert_button = nullptr;
	HBoxContainer *command_row = nullptr;
	OptionButton *command_option = nullptr;
	HBoxContainer *value_row = nullptr;
	Label *value_label = nullptr;
	OptionButton *value_option = nullptr;
	HBoxContainer *spot_row = nullptr;
	Label *spot_label = nullptr; // "Spot" (Trio spot_set) or "Forage" (the forage minigame's subtype).
	OptionButton *spot_option = nullptr;
	Button *remove_button = nullptr;

	Dictionary trigger;
	Dictionary command; // The trigger's rm_cmd as shown.
	// Called with (Dictionary rm_cmd, bool clear_event_id). An empty rm_cmd removes the key.
	Callable change_callback;

	static void _fill_option(OptionButton *p_option, const PackedStringArray &p_ids, const String &p_current);
	static String _option_id(OptionButton *p_option);
	void _emit(const Dictionary &p_command, bool p_clear_event_id);
	void _convert_pressed();
	void _remove_pressed();
	void _command_selected(int p_index);
	void _value_selected(int p_index);
	void _spot_selected(int p_index);

public:
	void set_change_callback(const Callable &p_callback) { change_callback = p_callback; }
	// Shows p_trigger's rm_cmd (or the Convert button). p_locked disables editing.
	void set_trigger(const Dictionary &p_trigger, bool p_locked);

	StudioRmTriggerPanel();
};
