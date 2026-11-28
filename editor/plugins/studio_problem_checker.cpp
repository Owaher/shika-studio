/**************************************************************************/
/*  studio_problem_checker.cpp                                            */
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

#include "studio_problem_checker.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_dialogue_editor.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioDoors.
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/tree.h"

// Dialogue tags that aren't [Expression] changes (see STUDIO_SPEC.md, "Dialogue format decisions").
static constexpr const char *CONTROL_TAGS[] = { "UNSKIPPABLE", "AUTO", "THOUGHT", "FADE_OUT", "FADE_IN" };
static constexpr const char *CONTROL_PREFIXES[] = { "WAIT", "TEXT_SPEED", "SFX:", "MUSIC:", "CAMERA:" };

static String _pc_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static Array _pc_array(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Array());
	return value.get_type() == Variant::ARRAY ? Array(value) : Array();
}

static Dictionary _pc_dict(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Dictionary());
	return value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
}

// False (with r_error set) when the file exists but isn't a readable JSON object.
static bool _pc_read(const String &p_path, Dictionary &r_data, String &r_error) {
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK) {
		r_error = vformat("line %d: %s", json->get_error_line(), json->get_error_message());
		return false;
	}
	if (json->get_data().get_type() != Variant::DICTIONARY) {
		r_error = "not a JSON object";
		return false;
	}
	r_data = json->get_data();
	return true;
}

static PackedStringArray _pc_files(const String &p_dir, const String &p_extension) {
	PackedStringArray paths;
	if (!DirAccess::dir_exists_absolute(p_dir)) {
		return paths;
	}
	PackedStringArray files = DirAccess::get_files_at(p_dir);
	files.sort();
	for (const String &file : files) {
		if (file.get_extension().to_lower() == p_extension) {
			paths.push_back(p_dir.path_join(file));
		}
	}
	return paths;
}

static bool _pc_missing(const String &p_path) {
	return !p_path.is_empty() && !FileAccess::exists(p_path) && !ResourceLoader::exists(p_path);
}

static void _pc_add(Array &r_problems, bool p_error, const String &p_message, const String &p_tab, const String &p_path, const Dictionary &p_where = Dictionary()) {
	Dictionary problem = p_where.duplicate();
	problem["severity"] = p_error ? "error" : "warning";
	problem["message"] = p_message;
	problem["tab"] = p_tab;
	problem["path"] = p_path;
	r_problems.push_back(problem);
}

static Dictionary _pc_entity(const String &p_kind_key, const String &p_id) {
	Dictionary where;
	where["kind_key"] = p_kind_key;
	where["entity_id"] = p_id;
	return where;
}

static Dictionary _pc_at(const String &p_key, int p_value) {
	Dictionary where;
	where[p_key] = p_value;
	return where;
}

// ---------------------------------------------------------------------------

static void _scan_areas(Array &r_problems) {
	const Array areas = StudioDoors::list_areas();
	// Door ID -> how many areas have it.
	Dictionary door_count;
	for (int a = 0; a < areas.size(); a++) {
		for (const String &door : PackedStringArray(Dictionary(areas[a])["doors"])) {
			door_count[door] = int(door_count.get(door, 0)) + 1;
		}
	}
	const char *dirs[] = { "res://scenes", "res://maps" };
	for (int k = 0; k < 2; k++) {
		const String tab = k == 0 ? "story" : "maps";
		for (const String &path : _pc_files(dirs[k], "json")) {
			Dictionary data;
			String error;
			if (!_pc_read(path, data, error)) {
				_pc_add(r_problems, true, vformat(TTR("%s can't be read (%s)."), path.get_file(), error), tab, path);
				continue;
			}
			const String area = path.get_file().get_basename();
			// Doors.
			const Array exits = _pc_array(data, "exits");
			for (int i = 0; i < exits.size(); i++) {
				const Dictionary exit = exits[i].get_type() == Variant::DICTIONARY ? Dictionary(exits[i]) : Dictionary();
				const String id = _pc_string(exit, "id");
				const String target = _pc_string(exit, "target_door");
				if (int(door_count.get(id, 0)) > 1) {
					_pc_add(r_problems, true, vformat(TTR("%s: Door ID %s is used in more than one area."), area, id), tab, path, _pc_entity("exits", id));
				}
				if (!target.is_empty() && StudioDoors::find_area_of_door(areas, target) < 0) {
					_pc_add(r_problems, true, vformat(TTR("%s: door %s leads to %s, which no scene or map has."), area, id, target), tab, path, _pc_entity("exits", id));
				} else if (target.is_empty() && (!_pc_string(exit, "target_scene").is_empty() || !_pc_string(exit, "target_id").is_empty())) {
					_pc_add(r_problems, false, vformat(TTR("%s: door %s still uses an older target; pick a Target Door."), area, id), tab, path, _pc_entity("exits", id));
				}
				if (_pc_string(exit, "transition") == "video" && _pc_missing(_pc_string(exit, "transition_video"))) {
					_pc_add(r_problems, true, vformat(TTR("%s: door %s's transition video %s is missing."), area, id, _pc_string(exit, "transition_video")), tab, path, _pc_entity("exits", id));
				}
			}
			// Triggers.
			const Array triggers = _pc_array(data, "triggers");
			for (int i = 0; i < triggers.size(); i++) {
				const Dictionary trigger = triggers[i].get_type() == Variant::DICTIONARY ? Dictionary(triggers[i]) : Dictionary();
				const String id = _pc_string(trigger, "id");
				const String event_id = _pc_string(trigger, "event_id");
				const String dialogue_id = _pc_string(trigger, "dialogue_id");
				if (!event_id.is_empty() && !FileAccess::exists(String("res://events").path_join(event_id + ".json"))) {
					_pc_add(r_problems, true, vformat(TTR("%s: trigger %s runs event %s, which doesn't exist."), area, id, event_id), tab, path, _pc_entity("triggers", id));
				} else if (event_id.is_empty() && dialogue_id.is_empty()) {
					_pc_add(r_problems, false, vformat(TTR("%s: trigger %s has no event."), area, id), tab, path, _pc_entity("triggers", id));
				} else if (event_id.is_empty() && StudioDialogueEditor::find_dialogue_path(dialogue_id).is_empty()) {
					_pc_add(r_problems, true, vformat(TTR("%s: trigger %s plays dialogue %s, which doesn't exist."), area, id, dialogue_id), tab, path, _pc_entity("triggers", id));
				}
			}
			// Files: layer, prop, tileset and music paths.
			const Array layers = _pc_array(data, "layers");
			for (int i = 0; i < layers.size() && k == 0; i++) {
				const String texture = layers[i].get_type() == Variant::DICTIONARY ? _pc_string(layers[i], "texture") : String();
				if (_pc_missing(texture)) {
					_pc_add(r_problems, true, vformat(TTR("%s: layer image %s is missing."), area, texture), tab, path);
				}
			}
			const Array props = _pc_array(data, "props");
			for (int i = 0; i < props.size(); i++) {
				const String texture = props[i].get_type() == Variant::DICTIONARY ? _pc_string(props[i], "texture") : String();
				if (_pc_missing(texture)) {
					_pc_add(r_problems, true, vformat(TTR("%s: prop image %s is missing."), area, texture), tab, path, _pc_entity("props", _pc_string(props[i], "id")));
				}
			}
			for (const char *key : { "tileset", "music" }) {
				if (_pc_missing(_pc_string(data, key))) {
					_pc_add(r_problems, true, vformat(TTR("%s: %s %s is missing."), area, key, _pc_string(data, key)), tab, path);
				}
			}
		}
	}
}

static void _scan_events(Array &r_problems, const PackedStringArray &p_switches) {
	const Array areas = StudioDoors::list_areas();
	for (const String &path : _pc_files("res://events", "json")) {
		Dictionary data;
		String error;
		const String id = path.get_file().get_basename();
		if (!_pc_read(path, data, error)) {
			_pc_add(r_problems, true, vformat(TTR("Event %s can't be read (%s)."), id, error), "events", path);
			continue;
		}
		const Array commands = _pc_array(data, "commands");
		Vector<String> open; // Block heads still waiting for their end.
		for (int i = 0; i < commands.size(); i++) {
			const Dictionary command = commands[i].get_type() == Variant::DICTIONARY ? Dictionary(commands[i]) : Dictionary();
			const String cmd = _pc_string(command, "cmd");
			const Dictionary at = _pc_at("command", i);
			// Block structure: else only in an if, when only in a choice, end closes the innermost block.
			if (cmd == "if" || cmd == "choice") {
				open.push_back(cmd);
			} else if (cmd == "else" || cmd == "when" || cmd == "end") {
				const bool fits = !open.is_empty() && (cmd == "end" || (cmd == "else" && open[open.size() - 1] == "if") || (cmd == "when" && open[open.size() - 1] == "choice"));
				if (!fits) {
					_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: %s is out of place."), id, i + 1, cmd), "events", path, at);
				} else if (cmd == "end") {
					open.resize(open.size() - 1);
				}
			}
			// References.
			if (cmd == "dialogue" && StudioDialogueEditor::find_dialogue_path(_pc_string(command, "title")).is_empty()) {
				_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: no dialogue has the Title \"%s\"."), id, i + 1, _pc_string(command, "title")), "events", path, at);
			} else if (cmd == "set_flag" && !p_switches.has(_pc_string(command, "flag"))) {
				_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: switch %s isn't in the Database."), id, i + 1, _pc_string(command, "flag")), "events", path, at);
			} else if (cmd == "if" && _pc_string(command, "kind") == "flag" && !p_switches.has(_pc_string(command, "key"))) {
				_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: switch %s isn't in the Database."), id, i + 1, _pc_string(command, "key")), "events", path, at);
			} else if (cmd == "common_event" && !FileAccess::exists(String("res://events").path_join(_pc_string(command, "event_id") + ".json"))) {
				_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: common event %s doesn't exist."), id, i + 1, _pc_string(command, "event_id")), "events", path, at);
			} else if (cmd == "change_area" && StudioDoors::find_area_of_door(areas, _pc_string(command, "door_id")) < 0) {
				_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: no scene or map has door %s."), id, i + 1, _pc_string(command, "door_id")), "events", path, at);
			} else if ((cmd == "sfx" || cmd == "cutscene" || (cmd == "music" && _pc_string(command, "action") != "fade_out")) && (_pc_string(command, "path").is_empty() || _pc_missing(_pc_string(command, "path")))) {
				_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: %s file %s is missing."), id, i + 1, cmd, _pc_string(command, "path")), "events", path, at);
			}
		}
		if (!open.is_empty()) {
			_pc_add(r_problems, true, vformat(TTR("Event %s: %d block(s) have no end."), id, open.size()), "events", path);
		}
	}
}

// The characters.json record a speaker name matches (ID, display name, or <name> in <inst>_char_<name>).
static Dictionary _pc_find_character(const Array &p_characters, const String &p_name) {
	const String wanted = p_name.strip_edges().to_lower();
	for (int i = 0; i < p_characters.size() && !wanted.is_empty(); i++) {
		const Dictionary character = p_characters[i].get_type() == Variant::DICTIONARY ? Dictionary(p_characters[i]) : Dictionary();
		const String id = _pc_string(character, "id").to_lower();
		if (id == wanted || _pc_string(character, "display_name").to_lower() == wanted || id.ends_with("_char_" + wanted)) {
			return character;
		}
	}
	return Dictionary();
}

static bool _pc_has_key(const Dictionary &p_map, const String &p_key) {
	const Array keys = p_map.keys();
	for (int i = 0; i < keys.size(); i++) {
		if (String(keys[i]).to_lower() == p_key.to_lower()) {
			return true;
		}
	}
	return false;
}

static void _scan_dialogue(Array &r_problems, const Array &p_characters, const PackedStringArray &p_switches) {
	for (const String &path : _pc_files("res://dialogue", "json")) {
		Dictionary data;
		String error;
		const String file = path.get_file();
		if (!_pc_read(path, data, error)) {
			_pc_add(r_problems, true, vformat(TTR("Dialogue %s can't be read (%s)."), file, error), "dialogue", path);
			continue;
		}
		const String title = _pc_string(data, "title");
		if (title.is_empty()) {
			_pc_add(r_problems, true, vformat(TTR("Dialogue %s has no Title."), file), "dialogue", path);
		}
		const String name = title.is_empty() ? file.get_basename() : title;
		const Array script = _pc_array(data, "script");
		for (int n = 0; n < script.size(); n++) {
			const String line = script[n].get_type() == Variant::STRING ? String(script[n]).strip_edges() : String();
			const Dictionary at = _pc_at("line", n);
			if (line.is_empty() || line.begins_with("#") || line.begins_with("@ ") || line.begins_with("@choice") || line == "@endif") {
				continue;
			}
			if (line.begins_with("@set ") || line.begins_with("@if ")) {
				const String body = line.substr(line.begins_with("@set ") ? 5 : 4);
				const String flag = body.get_slicec('=', 0).strip_edges();
				if (!flag.is_empty() && !p_switches.has(flag)) {
					_pc_add(r_problems, false, vformat(TTR("%s line %d: switch %s isn't in the Database."), name, n + 1, flag), "dialogue", path, at);
				}
				continue;
			}
			// Speaker [Expression]: text. Only speakers who are known characters are checked.
			const int colon = line.find(":");
			if (colon <= 0) {
				continue;
			}
			String prefix = line.substr(0, colon).strip_edges();
			String text = line.substr(colon + 1);
			String expression;
			const int open = prefix.find("[");
			if (open >= 0 && prefix.find("]", open) > open) {
				expression = prefix.substr(open + 1, prefix.find("]", open) - open - 1).strip_edges();
				prefix = prefix.substr(0, open).strip_edges();
			}
			const Dictionary character = _pc_find_character(p_characters, prefix);
			if (character.is_empty()) {
				continue;
			}
			const Dictionary expressions = _pc_dict(character, "expressions");
			const Dictionary voices = _pc_dict(character, "voices");
			PackedStringArray tags;
			if (!expression.is_empty()) {
				tags.push_back(expression);
			}
			for (int i = 0; i < text.length(); i++) {
				if (text[i] == '[') {
					const int close = text.find("]", i + 1);
					if (close < 0) {
						break;
					}
					tags.push_back(text.substr(i + 1, close - i - 1).strip_edges());
					i = close;
				} else if (text[i] == ':') {
					const int end = text.find(":", i + 1);
					const String tag = end > i + 1 ? text.substr(i + 1, end - i - 1) : String();
					if (tag.is_valid_ascii_identifier()) {
						if (!_pc_has_key(voices, tag)) {
							_pc_add(r_problems, false, vformat(TTR("%s line %d: %s has no voice :%s:."), name, n + 1, prefix, tag), "dialogue", path, at);
						}
						i = end;
					}
				}
			}
			for (const String &tag : tags) {
				const String upper = tag.to_upper();
				bool control = false;
				for (const char *name_tag : CONTROL_TAGS) {
					control = control || upper == name_tag;
				}
				for (const char *start : CONTROL_PREFIXES) {
					control = control || upper.begins_with(start);
				}
				if (!control && !_pc_has_key(expressions, tag)) {
					_pc_add(r_problems, false, vformat(TTR("%s line %d: %s has no [%s] expression."), name, n + 1, prefix, tag), "dialogue", path, at);
				}
			}
		}
	}
}

static void _scan_data(Array &r_problems, const Array &p_characters) {
	const String characters_path = "res://data/characters.json";
	for (int i = 0; i < p_characters.size(); i++) {
		const Dictionary character = p_characters[i].get_type() == Variant::DICTIONARY ? Dictionary(p_characters[i]) : Dictionary();
		const String id = _pc_string(character, "id");
		Dictionary where;
		where["character_id"] = id;
		for (const char *key : { "sprite_sheet", "rpg_sprite_sheet", "portrait_sheet" }) {
			if (_pc_missing(_pc_string(character, key))) {
				_pc_add(r_problems, true, vformat(TTR("Character %s: %s %s is missing."), id, key, _pc_string(character, key)), "characters", characters_path, where);
			}
		}
		const Dictionary voices = _pc_dict(character, "voices");
		const Array tags = voices.keys();
		for (int v = 0; v < tags.size(); v++) {
			const String file = voices[tags[v]].get_type() == Variant::STRING ? String(voices[tags[v]]) : String();
			if (file.is_empty() || _pc_missing(file)) {
				_pc_add(r_problems, true, vformat(TTR("Character %s: voice :%s: file %s is missing."), id, String(tags[v]), file), "characters", characters_path, where);
			}
		}
	}
	Dictionary items;
	String error;
	if (FileAccess::exists("res://data/items.json") && _pc_read("res://data/items.json", items, error)) {
		const Array rows = _pc_array(items, "items");
		for (int i = 0; i < rows.size(); i++) {
			const String icon = rows[i].get_type() == Variant::DICTIONARY ? _pc_string(rows[i], "icon") : String();
			if (_pc_missing(icon)) {
				_pc_add(r_problems, true, vformat(TTR("Item %s: icon %s is missing."), _pc_string(rows[i], "id"), icon), "database", "res://data/items.json");
			}
		}
	}
	Dictionary cutscenes;
	if (FileAccess::exists("res://data/cutscenes.json") && _pc_read("res://data/cutscenes.json", cutscenes, error)) {
		const Array rows = _pc_array(cutscenes, "cutscenes");
		for (int i = 0; i < rows.size(); i++) {
			const String video = rows[i].get_type() == Variant::DICTIONARY ? _pc_string(rows[i], "path") : String();
			if (_pc_missing(video)) {
				_pc_add(r_problems, false, vformat(TTR("Cutscene settings for %s, which is missing."), video), "cutscenes", "res://data/cutscenes.json");
			}
		}
	}
	// Files in res://data that can't be read at all.
	for (const String &path : _pc_files("res://data", "json")) {
		Dictionary data;
		if (!_pc_read(path, data, error)) {
			_pc_add(r_problems, true, vformat(TTR("%s can't be read (%s)."), path.get_file(), error), path.get_file() == "characters.json" ? "characters" : "database", path);
		}
	}
}

Array StudioProblemChecker::scan() {
	Array result;
	Array characters;
	Dictionary data;
	String error;
	if (FileAccess::exists("res://data/characters.json") && _pc_read("res://data/characters.json", data, error)) {
		characters = _pc_array(data, "characters");
	}
	const PackedStringArray switches = StudioDatabasePage::list_ids(StudioDatabasePage::REG_FLAGS);
	_scan_areas(result);
	_scan_events(result, switches);
	_scan_dialogue(result, characters, switches);
	_scan_data(result, characters);
	return result;
}

// ---------------------------------------------------------------------------

int StudioProblemChecker::rescan() {
	problems = scan();
	_rebuild_tree();
	return problems.size();
}

int StudioProblemChecker::get_error_count() const {
	int count = 0;
	for (int i = 0; i < problems.size(); i++) {
		count += String(Dictionary(problems[i])["severity"]) == "error" ? 1 : 0;
	}
	return count;
}

void StudioProblemChecker::set_reveal_callback(const Callable &p_callback) {
	reveal_callback = p_callback;
}

// Errors first, then warnings.
void StudioProblemChecker::_rebuild_tree() {
	problem_tree->clear();
	TreeItem *root = problem_tree->create_item();
	const int errors = get_error_count();
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < problems.size(); i++) {
			const Dictionary problem = problems[i];
			const bool error = String(problem["severity"]) == "error";
			if (error != (pass == 0)) {
				continue;
			}
			TreeItem *item = problem_tree->create_item(root);
			item->set_text(0, error ? TTR("Error") : TTR("Warning"));
			item->set_custom_color(0, error ? Color(1.0, 0.4, 0.4) : Color(1.0, 0.85, 0.35));
			item->set_text(1, problem["message"]);
			item->set_text(2, String(problem["path"]).get_file());
			item->set_tooltip_text(1, TTR("Double-click to show it."));
			item->set_metadata(0, i);
		}
	}
	summary_label->set_text(problems.is_empty() ? TTR("No problems found.") : vformat(TTR("%d errors, %d warnings. Double-click one to show it."), errors, problems.size() - errors));
}

void StudioProblemChecker::_item_activated() {
	TreeItem *item = problem_tree->get_selected();
	if (!item || !reveal_callback.is_valid()) {
		return;
	}
	if (item->get_metadata(0).get_type() != Variant::INT) {
		return;
	}
	callable_mp(this, &StudioProblemChecker::_reveal_index).call_deferred(int(item->get_metadata(0)));
}

void StudioProblemChecker::_reveal_index(int p_index) {
	if (reveal_callback.is_valid() && p_index >= 0 && p_index < problems.size()) {
		reveal_callback.call(problems[p_index]);
	}
}

void StudioProblemChecker::_custom_action(const StringName &p_action) {
	if (p_action == SNAME("rescan")) {
		rescan();
	}
}

StudioProblemChecker::StudioProblemChecker() {
	set_title(TTRC("Problems"));
	set_ok_button_text(TTRC("Close"));
	set_exclusive(false); // The tabs stay usable while fixing problems.
	add_button(TTRC("Rescan"), true, "rescan");
	connect("custom_action", callable_mp(this, &StudioProblemChecker::_custom_action));

	VBoxContainer *body = memnew(VBoxContainer);
	add_child(body);
	summary_label = memnew(Label);
	body->add_child(summary_label);
	problem_tree = memnew(Tree);
	problem_tree->set_columns(3);
	problem_tree->set_hide_root(true);
	problem_tree->set_select_mode(Tree::SELECT_ROW);
	problem_tree->set_column_expand(0, false);
	problem_tree->set_column_custom_minimum_width(0, 80 * EDSCALE);
	problem_tree->set_column_expand(1, true);
	problem_tree->set_column_expand(2, false);
	problem_tree->set_column_custom_minimum_width(2, 180 * EDSCALE);
	problem_tree->set_custom_minimum_size(Size2(820, 420) * EDSCALE);
	problem_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	problem_tree->connect("item_activated", callable_mp(this, &StudioProblemChecker::_item_activated));
	body->add_child(problem_tree);
}
