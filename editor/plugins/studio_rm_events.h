/**************************************************************************/
/*  studio_rm_events.h                                                    */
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

#include "core/variant/variant.h"

// Reality's Mirage event commands (see STUDIO_SPEC.md, "RM event commands"): rm_set_zone, rm_run_action,
// rm_campfire, rm_trio_action and the block head rm_if_condition. The Events tab lists them under
// "7. Reality's Mirage"; the game runs them against /root/RMSurvival. Shared Studio files call these
// helpers from a few lines marked "rm-studio only".
class StudioRmEvents {
public:
	// Lists for PARAM_RM_LIST dropdowns, read from res://data/rm_*.json each call.
	// "zones": rm_survival_config.zones; "actions": rm_actions.actions then rests;
	// "safe_spots": rm_trio_config.safe_spots. Batch 3: "minigame_kinds" (firecraft, forage, spearfish, hunt),
	// "forage_kinds" (rm_crafting_config.minigames.forage.kinds, else berries, mushrooms, deadwood, fruit),
	// "cabin_slots", "cabin_upgrades", "items", "recipes" (rm_crafting_config), "sora_tasks"
	// (rm_trio_config), "expeditions" and "night_entries" (rm_expeditions, or rm_night_entries.json).
	static PackedStringArray list_ids(const String &p_list);
	// The upgrades a Cabin slot takes (rm_crafting_config.cabin.slots.<slot>.upgrades).
	static PackedStringArray cabin_slot_upgrades(const String &p_slot);

	// A command string the game runs through RMSurvival (rm_minigame:, rm_cabin:, rm_explore:, rm_trio:,
	// rm_cargo:, rm_craft:).
	static bool is_rm_command_string(const String &p_command);
	// Problem Checker for such a string: empty when the game accepts its shape and ids, else why not.
	static String check_command_string(const String &p_command, bool &r_error);

	static bool is_rm_command(const String &p_cmd); // One of the five rm_* commands.
	static bool is_if_head(const String &p_cmd); // "if" or "rm_if_condition": block heads with an optional else.

	// The Event Contents row text after the command's row label (": ...").
	static String describe(const Dictionary &p_command);

	// Problem Checker, per command. Empty when fine; r_error says error (true) or warning.
	static String check_command(const Dictionary &p_command, bool &r_error);
	// Problem Checker, data: expedition area bindings and Trio character IDs. Appends problems shaped like
	// StudioProblemChecker::scan()'s ({severity, message, tab, path}).
	// p_characters: characters.json's "characters" rows.
	static void scan_data(Array &r_problems, const Array &p_characters);
};
