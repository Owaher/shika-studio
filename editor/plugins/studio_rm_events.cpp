/**************************************************************************/
/*  studio_rm_events.cpp                                                  */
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

// rm-studio branch only (Reality's Mirage). Never port this file to main, which stays game-agnostic.

#include "studio_rm_events.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/string/translation.h"

static constexpr const char *RM_EV_SURVIVAL_PATH = "res://data/rm_survival_config.json";
static constexpr const char *RM_EV_EXPEDITIONS_PATH = "res://data/rm_expeditions.json";
static constexpr const char *RM_EV_ACTIONS_PATH = "res://data/rm_actions.json";
static constexpr const char *RM_EV_TRIO_PATH = "res://data/rm_trio_config.json";
static constexpr const char *RM_EV_CRAFTING_PATH = "res://data/rm_crafting_config.json";
static constexpr const char *RM_EV_NIGHT_ENTRIES_PATH = "res://data/rm_night_entries.json";
// Kept in step with rm_survival_state.gd (MINIGAME_KINDS, run_command(), run_cabin_command() and friends).
static constexpr const char *RM_EV_MINIGAME_KINDS = "firecraft|forage|spearfish|hunt";
static constexpr const char *RM_EV_FORAGE_KINDS = "berries|mushrooms|deadwood|fruit";
static constexpr const char *RM_EV_PREFIXES = "rm_minigame:|rm_cabin:|rm_explore:|rm_trio:|rm_cargo:|rm_craft:";
static constexpr const char *RM_EV_GEAR_USES = "accelerant|balm|light";

// The choices of the enum parameters (kept in step with studio_events_page.cpp's PARAMS rows and
// game_runner.gd's _exec_rm_command()).
static constexpr const char *RM_EV_CAMPFIRE_MODES = "ignite|extinguish|tend";
static constexpr const char *RM_EV_TRIO_ACTIONS = "cart_hitch|cart_park|cart_unblock|sora_carry|sora_board_cart|sora_place|spot_set|spot_clear";
static constexpr const char *RM_EV_METRICS = "ap|warmth|stamina|discovery_pct|sora_in_range|carrying_sora|cart_hitched|last_ok";
static constexpr const char *RM_EV_OPS = "==|!=|>=|<=|>|<";
static constexpr const char *RM_EV_WHO = "nova|sora";

static Dictionary _rm_ev_read(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return Dictionary();
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(p_path));
	return parsed.get_type() == Variant::DICTIONARY ? Dictionary(parsed) : Dictionary();
}

static String _rm_ev_str(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Variant());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static void _rm_ev_append_keys(const Dictionary &p_data, const String &p_key, PackedStringArray &r_ids) {
	const Variant table = p_data.get(p_key, Variant());
	if (table.get_type() != Variant::DICTIONARY) {
		return;
	}
	const Array keys = Dictionary(table).keys(); // File order.
	for (int i = 0; i < keys.size(); i++) {
		const String id = keys[i];
		if (!id.is_empty() && !r_ids.has(id)) {
			r_ids.push_back(id);
		}
	}
}

static bool _rm_ev_in(const char *p_choices, const String &p_value) {
	return String(p_choices).split("|").has(p_value);
}

static bool _rm_ev_area_exists(const String &p_id) {
	return FileAccess::exists(String("res://scenes").path_join(p_id + ".json")) || FileAccess::exists(String("res://maps").path_join(p_id + ".json"));
}

static void _rm_ev_add(Array &r_problems, bool p_error, const String &p_message, const String &p_path) {
	Dictionary problem;
	problem["severity"] = p_error ? "error" : "warning";
	problem["message"] = p_message;
	problem["tab"] = "database";
	problem["path"] = p_path;
	r_problems.push_back(problem);
}

PackedStringArray StudioRmEvents::list_ids(const String &p_list) {
	PackedStringArray ids;
	if (p_list == "zones") {
		_rm_ev_append_keys(_rm_ev_read(RM_EV_SURVIVAL_PATH), "zones", ids);
	} else if (p_list == "actions") {
		const Dictionary data = _rm_ev_read(RM_EV_ACTIONS_PATH);
		_rm_ev_append_keys(data, "actions", ids);
		_rm_ev_append_keys(data, "rests", ids);
	} else if (p_list == "safe_spots") {
		_rm_ev_append_keys(_rm_ev_read(RM_EV_TRIO_PATH), "safe_spots", ids);
	} else if (p_list == "minigame_kinds") {
		ids = String(RM_EV_MINIGAME_KINDS).split("|");
	} else if (p_list == "forage_kinds") {
		// The game's defaults, plus any the file adds (its kinds merge into the defaults).
		ids = String(RM_EV_FORAGE_KINDS).split("|");
		const Variant minigames = _rm_ev_read(RM_EV_CRAFTING_PATH).get("minigames", Variant());
		const Variant forage = minigames.get_type() == Variant::DICTIONARY ? Dictionary(minigames).get("forage", Variant()) : Variant();
		if (forage.get_type() == Variant::DICTIONARY) {
			_rm_ev_append_keys(forage, "kinds", ids);
		}
	} else if (p_list == "cabin_slots" || p_list == "cabin_upgrades") {
		const Variant cabin = _rm_ev_read(RM_EV_CRAFTING_PATH).get("cabin", Variant());
		if (cabin.get_type() == Variant::DICTIONARY) {
			_rm_ev_append_keys(cabin, p_list == "cabin_slots" ? "slots" : "upgrades", ids);
		}
	} else if (p_list == "items" || p_list == "recipes") {
		_rm_ev_append_keys(_rm_ev_read(RM_EV_CRAFTING_PATH), p_list, ids);
	} else if (p_list == "sora_tasks") {
		_rm_ev_append_keys(_rm_ev_read(RM_EV_TRIO_PATH), "sora_tasks", ids);
	} else if (p_list == "expeditions") {
		_rm_ev_append_keys(_rm_ev_read(RM_EV_EXPEDITIONS_PATH), "expeditions", ids);
	} else if (p_list == "night_entries") {
		// Like rm_survival_state.gd's _reload_night_entries(): rm_night_entries.json (its "night_entries" or
		// the whole file) wins over rm_expeditions.json's "night_entries".
		Dictionary source = _rm_ev_read(RM_EV_EXPEDITIONS_PATH);
		if (FileAccess::exists(RM_EV_NIGHT_ENTRIES_PATH)) {
			const Dictionary own = _rm_ev_read(RM_EV_NIGHT_ENTRIES_PATH);
			if (own.has("night_entries")) {
				source = own;
			} else {
				source = Dictionary();
				source["night_entries"] = own;
			}
		}
		_rm_ev_append_keys(source, "night_entries", ids);
	}
	return ids;
}

PackedStringArray StudioRmEvents::cabin_slot_upgrades(const String &p_slot) {
	PackedStringArray ids;
	const Variant cabin = _rm_ev_read(RM_EV_CRAFTING_PATH).get("cabin", Variant());
	const Variant slots = cabin.get_type() == Variant::DICTIONARY ? Dictionary(cabin).get("slots", Variant()) : Variant();
	const Variant slot = slots.get_type() == Variant::DICTIONARY ? Dictionary(slots).get(p_slot, Variant()) : Variant();
	const Variant upgrades = slot.get_type() == Variant::DICTIONARY ? Dictionary(slot).get("upgrades", Variant()) : Variant();
	if (upgrades.get_type() == Variant::ARRAY) {
		const Array list = upgrades;
		for (int i = 0; i < list.size(); i++) {
			ids.push_back(String(list[i]));
		}
	}
	return ids;
}

bool StudioRmEvents::is_rm_command_string(const String &p_command) {
	const String command = p_command.strip_edges();
	for (const String &prefix : String(RM_EV_PREFIXES).split("|")) {
		if (command.begins_with(prefix)) {
			return true;
		}
	}
	return false;
}

// The item's gear.type in rm_crafting_config.json ("" when it has none).
static String _rm_ev_gear_type(const String &p_item) {
	const Variant items = _rm_ev_read(RM_EV_CRAFTING_PATH).get("items", Variant());
	const Variant item = items.get_type() == Variant::DICTIONARY ? Dictionary(items).get(p_item, Variant()) : Variant();
	const Variant gear = item.get_type() == Variant::DICTIONARY ? Dictionary(item).get("gear", Variant()) : Variant();
	return gear.get_type() == Variant::DICTIONARY ? _rm_ev_str(gear, "type") : String();
}

String StudioRmEvents::check_command_string(const String &p_command, bool &r_error) {
	r_error = true;
	const String command = p_command.strip_edges();
	const Vector<String> parts = command.split(":");
	const String head = parts[0];
	const String verb = parts.size() > 1 ? parts[1].strip_edges() : String();
	const String arg = parts.size() > 2 ? parts[2].strip_edges() : String();
	const String arg2 = parts.size() > 3 ? parts[3].strip_edges() : String();
	const auto need = [&](const String &p_list, const String &p_id, const String &p_what) -> String {
		if (p_id.is_empty()) {
			return vformat(TTR("%s has no %s."), command, p_what);
		}
		return list_ids(p_list).has(p_id) ? String() : vformat(TTR("%s: %s %s isn't in the RM data."), command, p_what, p_id);
	};
	if (head == "rm_minigame") {
		if (!_rm_ev_in(RM_EV_MINIGAME_KINDS, verb)) {
			return vformat(TTR("%s: minigame \"%s\" isn't firecraft, forage, spearfish or hunt."), command, verb);
		}
		if (verb == "forage" && !arg.is_empty() && !list_ids("forage_kinds").has(arg)) {
			return vformat(TTR("%s: forage subtype \"%s\" isn't %s."), command, arg, String(", ").join(list_ids("forage_kinds")));
		}
		return String();
	}
	if (head == "rm_cabin") {
		if (verb == "open") {
			return String();
		}
		if (verb != "install" && verb != "remove" && verb != "toggle_light") {
			return vformat(TTR("%s: \"%s\" isn't open, install, remove or toggle_light."), command, verb);
		}
		const String slot_problem = need("cabin_slots", arg, TTR("Cabin slot"));
		if (!slot_problem.is_empty() || verb != "install") {
			return slot_problem;
		}
		if (!cabin_slot_upgrades(arg).has(arg2)) {
			return vformat(TTR("%s: upgrade \"%s\" doesn't fit Cabin slot %s."), command, arg2, arg);
		}
		return String();
	}
	if (head == "rm_explore") {
		if (verb == "end" || verb == "logbook" || verb == "advance_day") {
			return String();
		}
		if (verb == "start") {
			return need("expeditions", arg, TTR("expedition"));
		}
		if (verb == "action" || verb == "rest") {
			return need("actions", arg, TTR("action or rest"));
		}
		if (verb == "zone") {
			return need("zones", arg, TTR("zone"));
		}
		if (verb == "campfire") {
			return _rm_ev_in(RM_EV_CAMPFIRE_MODES, arg) ? String() : vformat(TTR("%s: campfire \"%s\" isn't ignite, extinguish or tend."), command, arg);
		}
		if (verb == "discover") {
			return arg.is_empty() ? vformat(TTR("%s has no landmark."), command) : String();
		}
		if (verb == "storm") {
			if (arg == "clear") {
				return String();
			}
			if (arg != "start" || (!arg2.is_empty() && !arg2.is_valid_int())) {
				return vformat(TTR("%s: use storm:start[:<severity>] or storm:clear."), command);
			}
			return String();
		}
		if (verb == "night_entry") {
			return need("night_entries", arg, TTR("night entry"));
		}
		if (verb == "choice") {
			const String value = parts.size() > 3 ? String(":").join(parts.slice(3)).strip_edges() : String();
			if (arg.is_empty() || !arg.is_valid_ascii_identifier() || arg != arg.to_lower()) {
				return vformat(TTR("%s: the choice key must be lowercase a-z, 0-9 and _."), command);
			}
			return value.is_empty() ? vformat(TTR("%s: the choice has no value."), command) : String();
		}
		if (verb == "use") {
			const String problem = need("items", arg, TTR("item"));
			if (!problem.is_empty()) {
				return problem;
			}
			return _rm_ev_in(RM_EV_GEAR_USES, _rm_ev_gear_type(arg)) ? String() : vformat(TTR("%s: %s isn't gear that can be used (sanitizer, lip balm, snaplight)."), command, arg);
		}
		return vformat(TTR("%s: \"%s\" isn't an rm_explore command."), command, verb);
	}
	if (head == "rm_trio") {
		if (verb == "sora" && arg == "task") {
			if (arg2 == "cancel" || arg2 == "collect") {
				return String();
			}
			return need("sora_tasks", arg2, TTR("Sora task"));
		}
		if (verb == "spot" && arg == "set") {
			r_error = false;
			return need("safe_spots", arg2, TTR("safe spot"));
		}
		return String(); // The other Trio verbs are checked by the game.
	}
	if (head == "rm_cargo") {
		if (verb == "open" || verb == "deposit_all") {
			return String();
		}
		if (verb == "transfer") {
			const PackedStringArray stores = String("pack|cart|cabin").split("|");
			if (!stores.has(arg) || !stores.has(arg2) || arg == arg2) {
				return vformat(TTR("%s: transfer goes between two of pack, cart and cabin."), command);
			}
			return need("items", parts.size() > 4 ? parts[4].strip_edges() : String(), TTR("item"));
		}
		if (verb == "give" || verb == "take" || verb == "withdraw" || verb == "use") {
			return need("items", arg, TTR("item"));
		}
		return vformat(TTR("%s: \"%s\" isn't an rm_cargo command."), command, verb);
	}
	if (head == "rm_craft") {
		if (verb == "open") {
			return String();
		}
		if (verb == "make" || verb == "delegate") {
			return need("recipes", arg, TTR("recipe"));
		}
		return vformat(TTR("%s: \"%s\" isn't open, make or delegate."), command, verb);
	}
	return String();
}

bool StudioRmEvents::is_rm_command(const String &p_cmd) {
	// rm_minigame and rm_command only appear as inline trigger commands (StudioRmGizmos), never as event rows.
	return p_cmd == "rm_set_zone" || p_cmd == "rm_run_action" || p_cmd == "rm_campfire" || p_cmd == "rm_trio_action" || p_cmd == "rm_if_condition";
}

bool StudioRmEvents::is_if_head(const String &p_cmd) {
	return p_cmd == "if" || p_cmd == "rm_if_condition";
}

String StudioRmEvents::describe(const Dictionary &p_command) {
	const String cmd = _rm_ev_str(p_command, "cmd");
	if (cmd == "rm_set_zone") {
		const String zone = _rm_ev_str(p_command, "zone_id");
		return ": " + (zone.is_empty() ? TTR("(no zone)") : zone);
	}
	if (cmd == "rm_run_action") {
		const String id = _rm_ev_str(p_command, "action_id");
		if (id.is_empty()) {
			return ": " + TTR("(no action)");
		}
		const Dictionary data = _rm_ev_read(RM_EV_ACTIONS_PATH);
		const bool action = Dictionary(data.get("actions", Dictionary())).has(id);
		const bool rest = !action && Dictionary(data.get("rests", Dictionary())).has(id);
		return ": " + id + "   " + (action ? TTR("[action]") : (rest ? TTR("[rest]") : TTR("(not in rm_actions.json)")));
	}
	if (cmd == "rm_campfire") {
		return ": " + _rm_ev_str(p_command, "mode");
	}
	if (cmd == "rm_trio_action") {
		const String action = _rm_ev_str(p_command, "action");
		const String spot = _rm_ev_str(p_command, "spot_tag");
		return ": " + action.replace("_", " ") + (action == "spot_set" ? " " + (spot.is_empty() ? TTR("(no spot)") : spot) : String());
	}
	if (cmd == "rm_minigame") {
		return ": " + _rm_ev_str(p_command, "minigame_id");
	}
	if (cmd == "rm_command") {
		return ": " + _rm_ev_str(p_command, "command");
	}
	if (cmd == "rm_if_condition") {
		const String metric = _rm_ev_str(p_command, "metric");
		const String who = metric == "warmth" || metric == "stamina" ? vformat(" (%s)", _rm_ev_str(p_command, "who").is_empty() ? String("nova") : _rm_ev_str(p_command, "who")) : String();
		return vformat(": %s%s %s %s", metric, who, _rm_ev_str(p_command, "op"), String(p_command.get("value", "")));
	}
	return String();
}

String StudioRmEvents::check_command(const Dictionary &p_command, bool &r_error) {
	r_error = true;
	const String cmd = _rm_ev_str(p_command, "cmd");
	if (cmd == "rm_set_zone") {
		const String zone = _rm_ev_str(p_command, "zone_id");
		if (zone.is_empty()) {
			return TTR("Set Temperature Zone has no zone.");
		}
		if (!list_ids("zones").has(zone)) {
			return vformat(TTR("zone %s isn't in rm_survival_config.json."), zone);
		}
	} else if (cmd == "rm_run_action") {
		const String id = _rm_ev_str(p_command, "action_id");
		if (id.is_empty()) {
			return TTR("Run Exploration Action / Rest has no action.");
		}
		if (!list_ids("actions").has(id)) {
			return vformat(TTR("action or rest %s isn't in rm_actions.json."), id);
		}
	} else if (cmd == "rm_campfire") {
		if (!_rm_ev_in(RM_EV_CAMPFIRE_MODES, _rm_ev_str(p_command, "mode"))) {
			return vformat(TTR("Campfire Control mode \"%s\" isn't ignite, extinguish or tend."), _rm_ev_str(p_command, "mode"));
		}
	} else if (cmd == "rm_trio_action") {
		const String action = _rm_ev_str(p_command, "action");
		if (!_rm_ev_in(RM_EV_TRIO_ACTIONS, action)) {
			return vformat(TTR("Trio & Pushcart action \"%s\" isn't known."), action);
		}
		if (action == "spot_set") {
			r_error = false;
			const String spot = _rm_ev_str(p_command, "spot_tag");
			if (spot.is_empty()) {
				return TTR("Trio & Pushcart spot_set has no Spot Tag; the game refuses it.");
			}
			if (!list_ids("safe_spots").has(spot)) {
				return vformat(TTR("safe spot %s isn't in rm_trio_config.json; the game refuses it."), spot);
			}
		}
	} else if (cmd == "rm_minigame") {
		String id = _rm_ev_str(p_command, "minigame_id").strip_edges();
		if (!id.begins_with("rm_minigame:")) {
			id = "rm_minigame:" + id; // Like game_runner.gd's _exec_rm_command().
		}
		return check_command_string(id, r_error);
	} else if (cmd == "rm_command") {
		const String text = _rm_ev_str(p_command, "command");
		if (!is_rm_command_string(text) || text.strip_edges().begins_with("rm_minigame:")) {
			return vformat(TTR("\"%s\" isn't an rm_explore:, rm_trio:, rm_cargo:, rm_craft: or rm_cabin: command."), text);
		}
		return check_command_string(text, r_error);
	} else if (cmd == "rm_if_condition") {
		r_error = false;
		const String metric = _rm_ev_str(p_command, "metric");
		if (!_rm_ev_in(RM_EV_METRICS, metric)) {
			return vformat(TTR("If Survival Condition metric \"%s\" isn't known; the game takes the Else branch."), metric);
		}
		if (!_rm_ev_in(RM_EV_OPS, _rm_ev_str(p_command, "op"))) {
			return vformat(TTR("If Survival Condition compare \"%s\" isn't known; the game uses ==."), _rm_ev_str(p_command, "op"));
		}
		if ((metric == "warmth" || metric == "stamina") && !_rm_ev_str(p_command, "who").is_empty() && !_rm_ev_in(RM_EV_WHO, _rm_ev_str(p_command, "who"))) {
			return vformat(TTR("If Survival Condition character \"%s\" isn't nova or sora."), _rm_ev_str(p_command, "who"));
		}
	}
	return String();
}

void StudioRmEvents::scan_data(Array &r_problems, const Array &p_characters) {
	// Expeditions: Target Scene / Map (area_id) and Linked Rooms (linked_areas).
	const Dictionary expeditions = _rm_ev_read(RM_EV_EXPEDITIONS_PATH).get("expeditions", Dictionary());
	const Array expedition_ids = expeditions.keys();
	for (int i = 0; i < expedition_ids.size(); i++) {
		const String id = expedition_ids[i];
		if (expeditions[id].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary row = expeditions[id];
		const String area_id = _rm_ev_str(row, "area_id");
		if (!area_id.is_empty() && !_rm_ev_area_exists(area_id)) {
			_rm_ev_add(r_problems, true, vformat(TTR("RM expedition %s: Target Scene / Map %s isn't in res://scenes or res://maps."), id, area_id), RM_EV_EXPEDITIONS_PATH);
		}
		const Variant linked = row.get("linked_areas", Variant());
		if (linked.get_type() == Variant::ARRAY) {
			const Array areas = linked;
			for (int a = 0; a < areas.size(); a++) {
				const String area = areas[a].get_type() == Variant::STRING ? String(areas[a]) : String();
				if (!area.is_empty() && !_rm_ev_area_exists(area)) {
					_rm_ev_add(r_problems, true, vformat(TTR("RM expedition %s: Linked Room %s isn't in res://scenes or res://maps."), id, area), RM_EV_EXPEDITIONS_PATH);
				}
			}
		}
	}

	// Trio: the carry and ground-Sora looks are characters.json IDs.
	if (!FileAccess::exists(RM_EV_TRIO_PATH)) {
		return;
	}
	PackedStringArray character_ids;
	for (int i = 0; i < p_characters.size(); i++) {
		if (p_characters[i].get_type() == Variant::DICTIONARY) {
			character_ids.push_back(_rm_ev_str(p_characters[i], "id"));
		}
	}
	const Variant carry = _rm_ev_read(RM_EV_TRIO_PATH).get("carry", Variant());
	const Dictionary carry_row = carry.get_type() == Variant::DICTIONARY ? Dictionary(carry) : Dictionary();
	for (const char *key : { "sora_character_id", "carry_character_id" }) {
		const String character = _rm_ev_str(carry_row, key);
		if (character.is_empty()) {
			_rm_ev_add(r_problems, false, vformat(TTR("RM Trio: carry.%s is empty, so that look isn't swapped in."), key), RM_EV_TRIO_PATH);
		} else if (!character_ids.has(character)) {
			_rm_ev_add(r_problems, true, vformat(TTR("RM Trio: carry.%s %s isn't in characters.json."), key, character), RM_EV_TRIO_PATH);
		}
	}
}
