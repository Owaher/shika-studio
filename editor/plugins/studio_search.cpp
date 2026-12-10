/**************************************************************************/
/*  studio_search.cpp                                                     */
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

#include "studio_search.h"

#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_dialogue_editor.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/tree.h"
#include "scene/main/viewport.h"
#include "scene/scene_string_names.h"

static constexpr const char *SEARCH_AREA_DIRS[] = { "res://scenes", "res://maps" };
static constexpr const char *SEARCH_AREA_TABS[] = { "story", "maps" };
static constexpr const char *EVENTS_DIR = "res://events";
static constexpr const char *CHARACTERS_PATH = "res://data/characters.json";
static constexpr const char *FLAGS_PATH = "res://data/flags.json";
static constexpr int DISPLAY_LIMIT = 90; // Characters of a result's text before it's trimmed.

static Dictionary _search_read(const String &p_path) {
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return json->get_data();
}

static String _search_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static Array _search_array(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Array());
	return value.get_type() == Variant::ARRAY ? Array(value) : Array();
}

static PackedStringArray _search_json_files(const String &p_dir) {
	PackedStringArray paths;
	if (!DirAccess::dir_exists_absolute(p_dir)) {
		return paths;
	}
	PackedStringArray files = DirAccess::get_files_at(p_dir);
	files.sort();
	for (const String &file : files) {
		if (file.get_extension().to_lower() == "json") {
			paths.push_back(p_dir.path_join(file));
		}
	}
	return paths;
}

static String _trim_display(const String &p_text) {
	const String text = p_text.replace("\n", " ").replace("\t", " ").strip_edges();
	return text.length() > DISPLAY_LIMIT ? text.substr(0, DISPLAY_LIMIT - 3) + "..." : text;
}

// ---------------------------------------------------------------------------
// The index: every searchable thing, rebuilt from the files each time the search box gets focus.

void StudioSearch::_add_row(const String &p_kind, const String &p_text, const String &p_detail, const String &p_haystack, const Dictionary &p_target) {
	Dictionary row;
	row["kind"] = p_kind;
	row["text"] = _trim_display(p_text);
	row["detail"] = p_detail;
	row["haystack"] = (p_kind + " " + p_haystack).to_lower();
	row["target"] = p_target;
	index.push_back(row);
}

void StudioSearch::_index_areas() {
	for (int k = 0; k < int(std_size(SEARCH_AREA_DIRS)); k++) {
		const bool is_scene = k == 0;
		for (const String &path : _search_json_files(SEARCH_AREA_DIRS[k])) {
			const Dictionary data = _search_read(path);
			const String id = data.has("id") ? _search_string(data, "id") : path.get_file().get_basename();
			const String title = _search_string(data, "title");
			Dictionary target;
			target["tab"] = SEARCH_AREA_TABS[k];
			target["path"] = path;
			String kind = is_scene ? TTR("Scene") : TTR("Map");
			if (_search_string(data, "world") != "3d") {
				kind += " " + TTR("(2D, no editor)"); // It still plays.
			}
			_add_row(kind, title.is_empty() ? id : vformat("%s  (%s)", title, id), path, id + " " + title + " " + _search_string(data, "folder"), target);

			// Doors, triggers, props, lights and god rays open their popup; cast members just open the area.
			const char *kind_keys[] = { "exits", "triggers", "props", "lights", "god_rays" };
			const String kind_labels[] = { TTR("Door"), TTR("Trigger"), TTR("Prop"), TTR("Light"), TTR("God Ray") };
			for (int e = 0; e < int(std_size(kind_keys)); e++) {
				const Array entities = _search_array(data, kind_keys[e]);
				for (int i = 0; i < entities.size(); i++) {
					if (entities[i].get_type() != Variant::DICTIONARY) {
						continue;
					}
					const Dictionary entity = entities[i];
					const String entity_id = _search_string(entity, "id");
					String extra;
					if (e == 0) {
						const String door_target = _search_string(entity, "target_door");
						extra = door_target.is_empty() ? String() : " -> " + door_target;
					} else if (e == 1) {
						const String event_id = _search_string(entity, "event_id");
						const String type = _search_string(entity, "type");
						extra = (type == "auto" ? String(" [autorun]") : String()) + (event_id.is_empty() ? String() : " -> " + event_id);
					} else if (e == 2) {
						const String library = _search_string(entity, "library_id");
						extra = " " + _search_string(entity, "texture").get_file() + (library.is_empty() ? String() : " [library " + library + "]");
					} else {
						extra = " " + _search_string(entity, "color");
					}
					// Stage 4D Part 2: Display Names and Switch conditions are searchable too.
					const String display_name = _search_string(entity, "display_name");
					if (!display_name.is_empty()) {
						extra += " \"" + display_name + "\"";
					}
					const String condition = _search_string(entity, "condition_switch");
					if (!condition.is_empty()) {
						extra += vformat(" [%s %s]", condition, _search_string(entity, "condition_state") == "off" ? "OFF" : "ON");
					}
					Dictionary entity_target = target.duplicate();
					entity_target["kind_key"] = kind_keys[e];
					entity_target["entity_id"] = entity_id;
					_add_row(kind_labels[e], entity_id + extra, id, entity_id + extra + " " + _search_string(entity, "locked_message"), entity_target);
				}
			}
			const Array cast = _search_array(data, "characters");
			for (int i = 0; i < cast.size(); i++) {
				if (cast[i].get_type() == Variant::DICTIONARY) {
					const String character_id = _search_string(cast[i], "character_id");
					_add_row(TTR("Cast"), character_id, id, character_id, target);
				}
			}
		}
	}
}

void StudioSearch::_index_events() {
	for (const String &path : _search_json_files(EVENTS_DIR)) {
		const Dictionary data = _search_read(path);
		const String id = path.get_file().get_basename();
		const String title = _search_string(data, "title");
		Dictionary target;
		target["tab"] = "events";
		target["path"] = path;
		_add_row(TTR("Event"), title.is_empty() ? id : vformat("%s  (%s)", title, id), path, id + " " + title + " " + _search_string(data, "notes") + " " + _search_string(data, "folder"), target);

		// Commands: their name and every parameter value, as "cmd: key=value, ...".
		const Array commands = _search_array(data, "commands");
		for (int i = 0; i < commands.size(); i++) {
			if (commands[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary command = commands[i];
			const String cmd = _search_string(command, "cmd");
			if (cmd == "end" || cmd == "else" || cmd == "when") {
				continue;
			}
			PackedStringArray parts;
			const Array keys = command.keys();
			for (int k = 0; k < keys.size(); k++) {
				if (String(keys[k]) != "cmd") {
					parts.push_back(vformat("%s=%s", keys[k], command[keys[k]].get_type() == Variant::STRING ? String(command[keys[k]]) : JSON::stringify(command[keys[k]])));
				}
			}
			const String text = parts.is_empty() ? cmd : cmd + ": " + String(", ").join(parts);
			Dictionary command_target = target.duplicate();
			command_target["command"] = i;
			_add_row(TTR("Command"), String::utf8("◆ ") + text, title.is_empty() ? id : title, text + " " + id, command_target);
		}
	}
}

void StudioSearch::_index_dialogue() {
	const Array dialogues = StudioDialogueEditor::list_dialogues();
	for (int d = 0; d < dialogues.size(); d++) {
		const Dictionary entry = dialogues[d];
		const String title = _search_string(entry, "title");
		const String path = _search_string(entry, "path");
		Dictionary target;
		target["tab"] = "dialogue";
		target["path"] = path;
		target["line"] = -1;
		_add_row(TTR("Dialogue"), title, path, title + " " + _search_string(entry, "notes") + " " + _search_string(entry, "folder"), target);

		const Array script = _search_array(entry, "script");
		for (int i = 0; i < script.size(); i++) {
			const String line = script[i].get_type() == Variant::STRING ? String(script[i]).strip_edges() : String();
			if (line.is_empty()) {
				continue;
			}
			Dictionary line_target = target.duplicate();
			line_target["line"] = i;
			_add_row(TTR("Line"), line, vformat(TTR("%s, line %d"), title, i + 1), line, line_target);
		}
	}
}

void StudioSearch::_index_characters() {
	const Array characters = _search_array(_search_read(CHARACTERS_PATH), "characters");
	for (int i = 0; i < characters.size(); i++) {
		if (characters[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary character = characters[i];
		const String id = _search_string(character, "id");
		const String name = _search_string(character, "display_name");
		Dictionary target;
		target["tab"] = "characters";
		target["character_id"] = id;
		_add_row(TTR("Character"), name.is_empty() ? id : vformat("%s  (%s)", name, id), CHARACTERS_PATH, id + " " + name + " " + _search_string(character, "folder"), target);
	}
}

void StudioSearch::_index_database() {
	const Dictionary data = _search_read(FLAGS_PATH);
	const Variant descriptions_value = data.get("descriptions", Dictionary());
	const Dictionary descriptions = descriptions_value.get_type() == Variant::DICTIONARY ? Dictionary(descriptions_value) : Dictionary();
	const char *keys[] = { "flags", "counters" };
	const String labels[] = { TTR("Switch"), TTR("Variable") };
	const int registries[] = { StudioDatabasePage::REG_FLAGS, StudioDatabasePage::REG_COUNTERS };
	for (int r = 0; r < 2; r++) {
		const Variant map_value = data.get(keys[r], Dictionary());
		if (map_value.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary map = map_value;
		const Variant notes_value = descriptions.get(keys[r], Dictionary());
		const Dictionary notes = notes_value.get_type() == Variant::DICTIONARY ? Dictionary(notes_value) : Dictionary();
		const Array ids = map.keys();
		for (int i = 0; i < ids.size(); i++) {
			const String id = ids[i];
			const String note = _search_string(notes, id);
			Dictionary target;
			target["tab"] = "database";
			target["registry"] = registries[r];
			target["entry_id"] = id;
			_add_row(labels[r], note.is_empty() ? id : vformat("%s  (%s)", id, note), FLAGS_PATH, id + " " + note, target);
		}
	}
	// Stage 4D Part 2: the list registries (Items, Quests, Music, SFX, Custom Shaders, Prop Library).
	const StudioDatabasePage::Registry lists[] = { StudioDatabasePage::REG_ITEMS, StudioDatabasePage::REG_QUESTS, StudioDatabasePage::REG_MUSIC, StudioDatabasePage::REG_SFX, StudioDatabasePage::REG_SHADERS, StudioDatabasePage::REG_PROPS, StudioDatabasePage::REG_BALLOONS, StudioDatabasePage::REG_DIALOGUE_BOXES };
	const String list_labels[] = { TTR("Item"), TTR("Quest"), TTR("Music"), TTR("SFX"), TTR("Shader"), TTR("Library Prop"), TTR("Balloon"), TTR("Dialogue Box") };
	for (int r = 0; r < int(std_size(lists)); r++) {
		const Array rows = StudioDatabasePage::list_entries(lists[r]);
		for (int i = 0; i < rows.size(); i++) {
			const Dictionary row = rows[i];
			const String id = _search_string(row, "id");
			String name = _search_string(row, "name");
			if (name.is_empty()) {
				name = _search_string(row, "title");
			}
			const String file = _search_string(row, lists[r] == StudioDatabasePage::REG_PROPS ? "texture" : (lists[r] == StudioDatabasePage::REG_ITEMS ? "icon" : (lists[r] == StudioDatabasePage::REG_BALLOONS ? "texture_path" : (lists[r] == StudioDatabasePage::REG_DIALOGUE_BOXES ? "image" : "path"))));
			Dictionary target;
			target["tab"] = "database";
			target["registry"] = int(lists[r]);
			target["entry_id"] = id;
			_add_row(list_labels[r], name.is_empty() ? id : vformat("%s  (%s)", name, id), file.is_empty() ? String("res://data") : file, id + " " + name + " " + file + " " + _search_string(row, "description"), target);
		}
	}
}

void StudioSearch::_build_index() {
	index.clear();
	_index_areas();
	_index_events();
	_index_dialogue();
	_index_characters();
	_index_database();
	index_ready = true;
}

// ---------------------------------------------------------------------------
// Results.

void StudioSearch::_update_results() {
	const String query = search_edit->get_text().strip_edges().to_lower();
	if (query.is_empty()) {
		_hide_results();
		return;
	}
	if (!index_ready) {
		_build_index();
	}
	const PackedStringArray terms = query.split(" ", false);
	results_tree->clear();
	TreeItem *root = results_tree->create_item();
	int found = 0;
	for (int i = 0; i < index.size(); i++) {
		const Dictionary row = index[i];
		const String haystack = row["haystack"];
		bool match = true;
		for (const String &term : terms) {
			if (!haystack.contains(term)) {
				match = false;
				break;
			}
		}
		if (!match) {
			continue;
		}
		found++;
		if (found > MAX_RESULTS) {
			continue; // Still counted.
		}
		TreeItem *item = results_tree->create_item(root);
		item->set_text(0, row["kind"]);
		item->set_custom_color(0, Color(0.65, 0.65, 0.7));
		item->set_text(1, row["text"]);
		item->set_tooltip_text(1, String(row["text"]) + "\n" + String(row["detail"]));
		item->set_metadata(0, row["target"]);
	}
	if (found == 0) {
		count_label->set_text(TTR("No matches."));
	} else if (found > MAX_RESULTS) {
		count_label->set_text(vformat(TTR("%d matches; showing the first %d. Type more to narrow it down."), found, MAX_RESULTS));
	} else {
		count_label->set_text(vformat(TTR("%d match(es). Enter or click opens one; Down moves into the list."), found));
	}
	if (TreeItem *first = root->get_first_child()) {
		first->select(1);
		results_tree->scroll_to_item(first);
	}
	_place_panel();
	results_panel->show();
}

void StudioSearch::_place_panel() {
	const Rect2 rect = search_edit->get_global_rect();
	const real_t width = MAX(rect.size.x, 620 * EDSCALE);
	const real_t height = 380 * EDSCALE;
	Vector2 position(rect.position.x + rect.size.x - width, rect.position.y + rect.size.y + 2 * EDSCALE);
	position.x = MAX(position.x, real_t(0));
	results_panel->set_position(position);
	results_panel->set_size(Size2(width, height));
}

void StudioSearch::_hide_results() {
	results_panel->hide();
}

void StudioSearch::_jump(TreeItem *p_item) {
	if (!p_item || p_item->get_metadata(0).get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary target = p_item->get_metadata(0); // Copied out: nothing keeps the TreeItem.
	_hide_results();
	search_edit->release_focus();
	// The reveal switches tabs and rebuilds lists; let the results Tree finish its click first.
	callable_mp(this, &StudioSearch::_reveal_target).call_deferred(target);
}

void StudioSearch::_reveal_target(const Dictionary &p_target) {
	if (reveal_callback.is_valid()) {
		reveal_callback.call(p_target);
	}
}

// ---------------------------------------------------------------------------
// Input.

void StudioSearch::_search_focus_entered() {
	_build_index(); // Fresh each time, so files saved since the last search are found.
	if (!search_edit->get_text().strip_edges().is_empty()) {
		_update_results();
	}
}

void StudioSearch::_search_text_changed(const String &p_text) {
	_update_results();
}

void StudioSearch::_search_submitted(const String &p_text) {
	_jump(results_panel->is_visible() ? results_tree->get_selected() : nullptr);
}

void StudioSearch::_search_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed()) {
		return;
	}
	if (key->get_keycode() == Key::ESCAPE) {
		_hide_results();
		search_edit->release_focus();
		search_edit->accept_event();
	} else if ((key->get_keycode() == Key::DOWN || key->get_keycode() == Key::UP) && results_panel->is_visible()) {
		// Arrow keys walk the results while typing continues in the box.
		TreeItem *root = results_tree->get_root();
		TreeItem *selected = root ? results_tree->get_selected() : nullptr;
		TreeItem *next = selected ? (key->get_keycode() == Key::DOWN ? selected->get_next() : selected->get_prev()) : (root ? root->get_first_child() : nullptr);
		if (next) {
			next->select(1);
			results_tree->scroll_to_item(next);
		}
		search_edit->accept_event();
	}
}

void StudioSearch::_results_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && key->get_keycode() == Key::ESCAPE) {
		_hide_results();
		search_edit->grab_focus();
		results_tree->accept_event();
	}
}

void StudioSearch::_result_activated() {
	_jump(results_tree->get_selected());
}

void StudioSearch::_result_mouse_selected(const Vector2 &p_position, MouseButton p_button) {
	if (p_button == MouseButton::LEFT) {
		_jump(results_tree->get_item_at_position(p_position));
	}
}

void StudioSearch::_focus_exited() {
	callable_mp(this, &StudioSearch::_check_focus).call_deferred();
}

// Hides the results once focus has left both the box and the list.
void StudioSearch::_check_focus() {
	const Control *focus = get_viewport() ? get_viewport()->gui_get_focus_owner() : nullptr;
	if (focus != search_edit && !(focus && results_panel->is_ancestor_of(focus))) {
		_hide_results();
	}
}

void StudioSearch::focus_search() {
	search_edit->grab_focus();
	search_edit->select_all();
}

void StudioSearch::set_reveal_callback(const Callable &p_callback) {
	reveal_callback = p_callback;
}

void StudioSearch::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			search_edit->set_right_icon(get_editor_theme_icon(SNAME("Search")));
			results_panel->add_theme_style_override(SceneStringName(panel), get_theme_stylebox(SceneStringName(panel), SNAME("PopupPanel")));
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (!is_visible_in_tree()) {
				_hide_results();
			}
		} break;
		case NOTIFICATION_RESIZED: {
			if (results_panel->is_visible()) {
				_place_panel();
			}
		} break;
	}
}

StudioSearch::StudioSearch() {
	search_edit = memnew(LineEdit);
	search_edit->set_placeholder(TTRC("Search Studio (Ctrl+F)"));
	search_edit->set_tooltip_text(TTRC("Find scenes, maps, doors, triggers, events and their commands, dialogue lines, characters, and Switches / Variables. Every word must match."));
	search_edit->set_clear_button_enabled(true);
	search_edit->set_custom_minimum_size(Size2(240, 0) * EDSCALE);
	search_edit->connect(SceneStringName(focus_entered), callable_mp(this, &StudioSearch::_search_focus_entered));
	search_edit->connect(SceneStringName(focus_exited), callable_mp(this, &StudioSearch::_focus_exited));
	search_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioSearch::_search_text_changed));
	search_edit->connect(SceneStringName(text_submitted), callable_mp(this, &StudioSearch::_search_submitted));
	search_edit->connect(SceneStringName(gui_input), callable_mp(this, &StudioSearch::_search_gui_input));
	add_child(search_edit);

	results_panel = memnew(PanelContainer);
	results_panel->set_as_top_level(true); // Floats over the page below the box.
	results_panel->set_z_index(100);
	results_panel->hide();
	add_child(results_panel);
	VBoxContainer *results_box = memnew(VBoxContainer);
	results_panel->add_child(results_box);

	results_tree = memnew(Tree);
	results_tree->set_columns(2);
	results_tree->set_hide_root(true);
	results_tree->set_column_expand(0, false);
	results_tree->set_column_custom_minimum_width(0, 90 * EDSCALE);
	results_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	results_tree->set_select_mode(Tree::SELECT_ROW);
	results_tree->connect("item_activated", callable_mp(this, &StudioSearch::_result_activated));
	results_tree->connect("item_mouse_selected", callable_mp(this, &StudioSearch::_result_mouse_selected));
	results_tree->connect(SceneStringName(gui_input), callable_mp(this, &StudioSearch::_results_gui_input));
	results_tree->connect(SceneStringName(focus_exited), callable_mp(this, &StudioSearch::_focus_exited));
	results_box->add_child(results_tree);

	count_label = memnew(Label);
	count_label->add_theme_color_override(SceneStringName(font_color), Color(0.7, 0.7, 0.7));
	results_box->add_child(count_label);
}
