/**************************************************************************/
/*  studio_editor_plugin.cpp                                              */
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

#include "studio_editor_plugin.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "editor/editor_main_screen.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_bottom_panel.h"
#include "editor/gui/editor_title_bar.h"
#include "editor/plugins/studio_dock_window.h"
#include "editor/plugins/studio_assets_page.h"
#include "editor/plugins/studio_characters_page.h"
#include "editor/plugins/studio_npc_generator.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_dialogue_editor.h"
#include "editor/plugins/studio_events_page.h"
#include "editor/plugins/studio_folder_tree.h"
#include "editor/plugins/studio_play_page.h"
#include "editor/plugins/studio_problem_checker.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_ai.h"
#include "editor/plugins/studio_scene3d_editor.h"
#include "editor/plugins/studio_search.h"
#include "editor/plugins/studio_ui_fx.h"
#include "editor/run/editor_run_bar.h"
#include "editor/settings/project_settings_editor.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/check_box.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/menu_bar.h"
#include "scene/gui/popup.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/button.h"
#include "scene/main/viewport.h"
#include "scene/gui/control.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_bar.h"
#include "scene/gui/tab_container.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"

// ---------------------------------------------------------------------------
// StudioUI: the shared Studio look.

Ref<StyleBoxFlat> StudioUI::make_frame_style() {
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_bg_color(Color(0.11, 0.12, 0.14, 0.6));
	style->set_border_color(Color(1, 1, 1, 0.16)); // Subtle contrast against the editor's dark panels.
	style->set_border_width_all(MAX(1, int(Math::round(1 * EDSCALE))));
	style->set_corner_radius_all(3 * EDSCALE);
	style->set_content_margin_all(6 * EDSCALE);
	return style;
}

PanelContainer *StudioUI::frame(Control *p_content) {
	PanelContainer *panel = memnew(PanelContainer);
	panel->add_theme_style_override(SceneStringName(panel), make_frame_style());
	panel->set_h_size_flags(p_content->get_h_size_flags());
	panel->set_v_size_flags(p_content->get_v_size_flags());
	panel->set_stretch_ratio(p_content->get_stretch_ratio());
	p_content->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_content->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	panel->add_child(p_content);
	return panel;
}

HSplitContainer *StudioUI::make_columns() {
	HSplitContainer *split = memnew(HSplitContainer);
	split->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	split->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	return split;
}

void StudioUI::style_delete_button(Button *p_button) {
	const Color red = Color(1.0, 0.42, 0.42);
	p_button->add_theme_color_override(SceneStringName(font_color), red);
	p_button->add_theme_color_override(SNAME("font_hover_color"), red.lightened(0.2));
	p_button->add_theme_color_override(SNAME("font_pressed_color"), red.darkened(0.15));
	p_button->add_theme_color_override(SNAME("font_focus_color"), red);
}

// ---------------------------------------------------------------------------
// StudioDoors: universal doors across every scene and map.

static constexpr const char *DOOR_AREA_DIRS[] = { "res://scenes", "res://maps" };
static constexpr const char *DOOR_AREA_KINDS[] = { "scene", "map" };

static Dictionary _read_area_file(const String &p_path) {
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return json->get_data();
}

static Dictionary _make_area_entry(const String &p_kind, const String &p_path, const Dictionary &p_data) {
	Dictionary entry;
	entry["kind"] = p_kind;
	entry["path"] = p_path;
	const String id = p_data.get("id", p_path.get_file().get_basename());
	entry["id"] = id;
	entry["title"] = p_data.get("title", id);
	PackedStringArray doors;
	const Variant exits = p_data.get("exits", Array());
	if (exits.get_type() == Variant::ARRAY) {
		const Array list = exits;
		for (int i = 0; i < list.size(); i++) {
			if (list[i].get_type() == Variant::DICTIONARY) {
				const String door_id = Dictionary(list[i]).get("id", String());
				if (!door_id.is_empty()) {
					doors.push_back(door_id);
				}
			}
		}
	}
	// Milestone 3 Part 2: 3D scenes and maps keep their doors on exit trigger volumes (door_id).
	const Variant objects = p_data.get("objects", Variant());
	if (String(p_data.get("world", "")) == "3d" && objects.get_type() == Variant::ARRAY) {
		const Array list = objects;
		for (int i = 0; i < list.size(); i++) {
			if (list[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary object = list[i];
			const String door_id = object.get("door_id", String());
			if (String(object.get("kind", "")) == "trigger_3d" && String(object.get("trigger_type", "")) == "exit" && !door_id.is_empty() && !doors.has(door_id)) {
				doors.push_back(door_id);
			}
		}
	}
	entry["doors"] = doors;
	// Older files keep their spawns; the one named "start" (else the first) is the start point.
	Dictionary start;
	const Variant start_value = p_data.get("start", Variant());
	if (start_value.get_type() == Variant::DICTIONARY) {
		start = start_value;
	} else if (p_data.get("spawns", Variant()).get_type() == Variant::ARRAY) {
		const Array spawns = p_data["spawns"];
		for (int i = 0; i < spawns.size(); i++) {
			if (spawns[i].get_type() == Variant::DICTIONARY && (start.is_empty() || String(Dictionary(spawns[i]).get("id", "")) == "start")) {
				start = spawns[i];
			}
		}
	}
	entry["start"] = start;
	return entry;
}

Array StudioDoors::list_areas(const String &p_open_path, const String &p_open_kind, const Dictionary &p_open_data) {
	Array areas;
	bool open_listed = false;
	for (int k = 0; k < int(std_size(DOOR_AREA_DIRS)); k++) {
		if (!DirAccess::dir_exists_absolute(DOOR_AREA_DIRS[k])) {
			continue;
		}
		PackedStringArray files = DirAccess::get_files_at(DOOR_AREA_DIRS[k]);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() != "json") {
				continue;
			}
			const String path = String(DOOR_AREA_DIRS[k]).path_join(file);
			const bool is_open = !p_open_path.is_empty() && path == p_open_path;
			open_listed = open_listed || is_open;
			areas.push_back(_make_area_entry(DOOR_AREA_KINDS[k], path, is_open ? p_open_data : _read_area_file(path)));
		}
	}
	if (!open_listed && !p_open_kind.is_empty() && !p_open_data.is_empty()) {
		areas.push_back(_make_area_entry(p_open_kind, p_open_path, p_open_data)); // A new area that isn't saved yet.
	}
	return areas;
}

int StudioDoors::find_area_of_door(const Array &p_areas, const String &p_door_id) {
	if (p_door_id.is_empty()) {
		return -1;
	}
	for (int i = 0; i < p_areas.size(); i++) {
		if (PackedStringArray(Dictionary(p_areas[i])["doors"]).has(p_door_id)) {
			return i;
		}
	}
	return -1;
}

// ---------------------------------------------------------------------------
// StudioAreas: Rename, Duplicate, Delete and folders for scene and map files.

static constexpr const char *TEST_PRESETS_PATH = "res://data/test_presets.json";

static bool _is_lower_identifier(const String &p_id) {
	return p_id.is_valid_ascii_identifier() && p_id == p_id.to_lower();
}

// Every area file path, scenes first.
static PackedStringArray _list_area_paths() {
	PackedStringArray paths;
	for (const char *dir : DOOR_AREA_DIRS) {
		if (!DirAccess::dir_exists_absolute(dir)) {
			continue;
		}
		PackedStringArray files = DirAccess::get_files_at(dir);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() == "json") {
				paths.push_back(String(dir).path_join(file));
			}
		}
	}
	return paths;
}

static Array _area_list(const Dictionary &p_data, const String &p_key) {
	const Variant value = p_data.get(p_key, Array());
	return value.get_type() == Variant::ARRAY ? Array(value) : Array();
}

static String _area_entry_id(const Variant &p_entry) {
	if (p_entry.get_type() != Variant::DICTIONARY) {
		return String();
	}
	const Variant id = Dictionary(p_entry).get("id", String());
	return id.get_type() == Variant::STRING ? String(id) : String();
}

// An area's doors: a 3D area's exit trigger volumes (their ID is "door_id"), or a 2D area's "exits"
// entries ("id"). The Dictionaries are shared with p_data, so editing them edits it.
static Array _area_doors(const Dictionary &p_data, String &r_id_key) {
	if (String(p_data.get("world", "")) != "3d") {
		r_id_key = "id";
		return _area_list(p_data, "exits");
	}
	r_id_key = "door_id";
	const Array objects = _area_list(p_data, "objects");
	Array doors;
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() == Variant::DICTIONARY) {
			const Dictionary object = objects[i];
			if (String(object.get("kind", "")) == "trigger_3d" && String(object.get("trigger_type", "")) == "exit") {
				doors.push_back(object);
			}
		}
	}
	return doors;
}

static String _door_id(const Variant &p_door, const String &p_id_key) {
	return p_door.get_type() == Variant::DICTIONARY ? String(Dictionary(p_door).get(p_id_key, String())) : String();
}

Dictionary StudioAreas::read(const String &p_path) {
	return _read_area_file(p_path);
}

String StudioAreas::set_folder(const String &p_path, const String &p_folder) {
	Dictionary data = _read_area_file(p_path);
	if (data.is_empty()) {
		return vformat(TTR("%s can't be read."), p_path);
	}
	if (p_folder.is_empty()) {
		data.erase("folder");
	} else {
		data["folder"] = p_folder;
	}
	const Error err = write(p_path, data);
	return err == OK ? String() : vformat(TTR("Couldn't write %s (error %d)."), p_path, err);
}

String StudioAreas::rename(const String &p_path, const String &p_new_id, String &r_new_path, String &r_report) {
	Dictionary data = _read_area_file(p_path);
	if (data.is_empty()) {
		return vformat(TTR("%s can't be read."), p_path);
	}
	const String old_id = data.get("id", p_path.get_file().get_basename());
	const String new_path = p_path.get_base_dir().path_join(p_new_id + ".json");
	if (!_is_lower_identifier(p_new_id)) {
		return vformat(TTR("\"%s\" isn't a valid ID. Use lowercase letters, digits and _, and don't start with a digit."), p_new_id);
	}
	if (new_path != p_path && FileAccess::exists(new_path)) {
		return vformat(TTR("%s already exists."), new_path);
	}
	data["id"] = p_new_id;
	const bool was_start = get_start() == p_path;
	Error err = write(new_path, data);
	if (err != OK) {
		return vformat(TTR("Couldn't write %s (error %d)."), new_path, err);
	}
	if (new_path != p_path) {
		DirAccess::remove_absolute(p_path); // Only after the new file is written.
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->update_file(p_path);
		}
	}
	r_new_path = new_path;

	// Door links (target_door) name Door IDs, which don't change, so they keep working. Older exits name
	// the area itself (target_scene / target_id), and test presets name it as area_id.
	int exits_updated = 0;
	for (const String &path : _list_area_paths()) {
		Dictionary area = _read_area_file(path);
		String id_key;
		Array exits = _area_doors(area, id_key);
		bool changed = false;
		for (int i = 0; i < exits.size(); i++) {
			if (exits[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			Dictionary exit = exits[i];
			for (const char *key : { "target_scene", "target_id" }) {
				if (exit.has(key) && String(exit[key]) == old_id) {
					exit[key] = p_new_id;
					changed = true;
					exits_updated++;
				}
			}
		}
		if (changed) {
			write(path, area);
		}
	}
	int presets_updated = 0;
	if (FileAccess::exists(TEST_PRESETS_PATH)) {
		Ref<JSON> json;
		json.instantiate();
		if (json->parse(FileAccess::get_file_as_string(TEST_PRESETS_PATH)) == OK && json->get_data().get_type() == Variant::DICTIONARY) {
			Dictionary presets_file = json->get_data();
			Array presets = _area_list(presets_file, "presets");
			for (int i = 0; i < presets.size(); i++) {
				if (presets[i].get_type() == Variant::DICTIONARY && String(Dictionary(presets[i]).get("area_id", String())) == old_id) {
					Dictionary preset = presets[i]; // Shared, so this edits presets_file.
					preset["area_id"] = p_new_id;
					presets_updated++;
				}
			}
			if (presets_updated > 0) {
				Ref<FileAccess> file = FileAccess::open(TEST_PRESETS_PATH, FileAccess::WRITE);
				if (file.is_valid()) {
					file->store_string(JSON::stringify(presets_file, "\t", false) + "\n");
					file->close();
				}
			}
		}
	}
	r_report = vformat(TTR("Renamed %s to %s."), p_path, new_path);
	if (exits_updated > 0 || presets_updated > 0) {
		r_report += "\n" + vformat(TTR("Updated %d older exit target(s) and %d test preset(s) that named %s."), exits_updated, presets_updated, old_id);
	}
	if (was_start) {
		const String error = set_start(new_path, true);
		r_report += "\n" + (error.is_empty() ? TTR("It is still the starting spawn.") : error);
	}
	return String();
}

String StudioAreas::duplicate(const String &p_path, String &r_new_path, String &r_report) {
	Dictionary data = _read_area_file(p_path);
	if (data.is_empty()) {
		return vformat(TTR("%s can't be read."), p_path);
	}
	const String old_id = data.get("id", p_path.get_file().get_basename());
	const String dir = p_path.get_base_dir();
	String new_id = old_id + "_copy";
	for (int n = 2; FileAccess::exists(dir.path_join(new_id + ".json")); n++) {
		new_id = old_id + "_copy_" + itos(n);
	}

	// Every Door ID and Trigger ID in use, so the copy's new ones collide with nothing.
	HashSet<String> used_doors;
	HashSet<String> used_triggers;
	for (const String &path : _list_area_paths()) {
		const Dictionary area = _read_area_file(path);
		String id_key;
		const Array exits = _area_doors(area, id_key);
		for (int i = 0; i < exits.size(); i++) {
			used_doors.insert(_door_id(exits[i], id_key));
		}
		const Array triggers = _area_list(area, "triggers");
		for (int i = 0; i < triggers.size(); i++) {
			used_triggers.insert(_area_entry_id(triggers[i]));
		}
	}

	Dictionary copy = data.duplicate(true);
	copy["id"] = new_id;
	const String title = copy.get("title", String());
	if (!title.is_empty()) {
		copy["title"] = vformat(TTR("%s (Copy)"), title);
	}
	copy["created"] = StudioFolders::now();

	HashMap<String, String> door_map; // Old Door ID -> new Door ID.
	String id_key;
	Array exits = _area_doors(copy, id_key);
	for (int i = 0; i < exits.size(); i++) {
		if (exits[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary exit = exits[i];
		const String old_door = _door_id(exit, id_key);
		if (old_door.is_empty() && id_key == "door_id") {
			continue; // A 3D exit without a Door ID isn't a door.
		}
		const String base = (old_door.is_empty() ? String("door") : old_door) + "_copy";
		String fresh = base;
		for (int n = 2; used_doors.has(fresh); n++) {
			fresh = base + "_" + itos(n);
		}
		used_doors.insert(fresh);
		exit[id_key] = fresh;
		if (!old_door.is_empty()) {
			door_map[old_door] = fresh;
		}
	}
	// Links between the copy's own doors follow them; links to other areas stay as they were.
	for (int i = 0; i < exits.size(); i++) {
		if (exits[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary exit = exits[i];
		const String target = exit.get("target_door", String());
		if (door_map.has(target)) {
			exit["target_door"] = door_map[target];
		}
	}
	Array triggers = _area_list(copy, "triggers");
	for (int i = 0; i < triggers.size(); i++) {
		if (triggers[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary trigger = triggers[i];
		const String old_trigger = _area_entry_id(trigger);
		const String base = (old_trigger.is_empty() ? String("trigger") : old_trigger) + "_copy";
		String fresh = base;
		for (int n = 2; used_triggers.has(fresh); n++) {
			fresh = base + "_" + itos(n);
		}
		used_triggers.insert(fresh);
		trigger["id"] = fresh;
	}

	const String new_path = dir.path_join(new_id + ".json");
	const Error err = write(new_path, copy);
	if (err != OK) {
		return vformat(TTR("Couldn't write %s (error %d)."), new_path, err);
	}
	r_new_path = new_path;
	r_report = vformat(TTR("Duplicated %s as %s, with %d new Door ID(s) and %d new Trigger ID(s)."), old_id, new_id, exits.size(), triggers.size());
	return String();
}

String StudioAreas::remove(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return vformat(TTR("%s doesn't exist."), p_path);
	}
	Error err = OS::get_singleton()->move_to_trash(ProjectSettings::get_singleton()->globalize_path(p_path));
	if (err != OK) {
		err = DirAccess::remove_absolute(p_path);
	}
	if (err != OK) {
		return vformat(TTR("Couldn't delete %s (error %d)."), p_path, err);
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
	return String();
}

int StudioAreas::count_incoming_links(const PackedStringArray &p_paths) {
	HashSet<String> doors;
	for (const String &path : p_paths) {
		const Dictionary area = _read_area_file(path);
		String id_key;
		const Array exits = _area_doors(area, id_key);
		for (int i = 0; i < exits.size(); i++) {
			const String door = _door_id(exits[i], id_key);
			if (!door.is_empty()) {
				doors.insert(door);
			}
		}
	}
	int count = 0;
	for (const String &path : _list_area_paths()) {
		if (p_paths.has(path)) {
			continue;
		}
		const Dictionary area = _read_area_file(path);
		String id_key;
		const Array exits = _area_doors(area, id_key);
		for (int i = 0; i < exits.size(); i++) {
			if (exits[i].get_type() == Variant::DICTIONARY) {
				const String target = Dictionary(exits[i]).get("target_door", String());
				count += (!target.is_empty() && doors.has(target)) ? 1 : 0;
			}
		}
	}
	return count;
}

// ---------------------------------------------------------------------------
// StudioAreaActions: the Rename dialog, Duplicate and the Delete confirmation.

void StudioAreaActions::setup(const String &p_noun, const Callable &p_unsaved, const Callable &p_done) {
	noun = p_noun;
	unsaved_callback = p_unsaved;
	done_callback = p_done;
}

void StudioAreaActions::request_rename(const String &p_path) {
	if (unsaved_callback.is_valid() && bool(unsaved_callback.call(p_path))) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s has unsaved edits. Save All (Ctrl+S) first, then rename it."), p_path), TTR("Rename"));
		return;
	}
	rename_path = p_path;
	const Dictionary data = StudioAreas::read(p_path);
	rename_dialog->set_title(vformat(TTR("Rename %s"), noun));
	rename_edit->set_text(data.get("id", p_path.get_file().get_basename()));
	_rename_text_changed(rename_edit->get_text());
	rename_dialog->popup_centered(Size2(420, 0) * EDSCALE);
	rename_edit->grab_focus();
	rename_edit->select_all();
}

String StudioAreaActions::_check_new_id(const String &p_id) const {
	if (!_is_lower_identifier(p_id)) {
		return TTR("Use lowercase letters, digits and _, and don't start with a digit.");
	}
	const String new_path = rename_path.get_base_dir().path_join(p_id + ".json");
	if (new_path != rename_path && FileAccess::exists(new_path)) {
		return vformat(TTR("%s already exists."), new_path);
	}
	return String();
}

void StudioAreaActions::_rename_text_changed(const String &p_text) {
	const String problem = _check_new_id(p_text.strip_edges());
	rename_error->set_text(problem);
	rename_error->set_visible(!problem.is_empty());
	rename_dialog->get_ok_button()->set_disabled(!problem.is_empty());
}

void StudioAreaActions::_rename_confirmed() {
	const String new_id = rename_edit->get_text().strip_edges();
	if (!_check_new_id(new_id).is_empty() || rename_path.get_file().get_basename() == new_id) {
		return;
	}
	String new_path;
	String report;
	const String error = StudioAreas::rename(rename_path, new_id, new_path, report);
	if (!error.is_empty()) {
		EditorNode::get_singleton()->show_warning(error, TTR("Rename"));
		return;
	}
	if (done_callback.is_valid()) {
		done_callback.call(rename_path, new_path, report);
	}
}

void StudioAreaActions::duplicate(const String &p_path) {
	String new_path;
	String report;
	const String error = StudioAreas::duplicate(p_path, new_path, report);
	if (!error.is_empty()) {
		EditorNode::get_singleton()->show_warning(error, TTR("Duplicate"));
		return;
	}
	if (unsaved_callback.is_valid() && bool(unsaved_callback.call(p_path))) {
		report += "\n" + TTR("The copy is the last saved version; unsaved edits weren't copied.");
	}
	if (done_callback.is_valid()) {
		done_callback.call(String(), new_path, report);
	}
	StudioUiFx::show_toast(Object::cast_to<Control>(get_parent()), vformat(TTR("Duplicated as %s."), new_path.get_file()), StudioUiFx::TOAST_SUCCESS);
}

void StudioAreaActions::request_delete(const PackedStringArray &p_paths) {
	if (p_paths.is_empty()) {
		return;
	}
	delete_paths = p_paths;
	String text = p_paths.size() == 1 ? vformat(TTR("Delete %s?"), p_paths[0]) : vformat(TTR("Delete these %d %ss?\n%s"), p_paths.size(), noun, String("\n").join(p_paths));
	const int links = StudioAreas::count_incoming_links(p_paths);
	if (links > 0) {
		text += "\n\n" + vformat(TTR("%d door(s) in other areas lead here and will show as broken in the Problem Checker."), links);
	}
	bool unsaved = false;
	for (const String &path : p_paths) {
		unsaved = unsaved || (unsaved_callback.is_valid() && bool(unsaved_callback.call(path)));
	}
	if (unsaved) {
		text += "\n\n" + TTR("Unsaved edits to it are lost.");
	}
	text += "\n\n" + TTR("The file goes to the system trash when possible.");
	delete_dialog->set_text(text);
	delete_dialog->popup_centered();
}

void StudioAreaActions::_delete_confirmed() {
	PackedStringArray messages;
	for (const String &path : delete_paths) {
		const String error = StudioAreas::remove(path);
		messages.push_back(error.is_empty() ? vformat(TTR("Deleted %s."), path) : error);
		if (error.is_empty() && done_callback.is_valid()) {
			done_callback.call(path, String(), String("\n").join(messages));
		}
	}
	delete_paths.clear();
	if (done_callback.is_valid()) {
		done_callback.call(String(), String(), String("\n").join(messages)); // Refresh once with the full summary.
	}
}

StudioAreaActions::StudioAreaActions() {
	rename_dialog = memnew(ConfirmationDialog);
	rename_dialog->set_ok_button_text(TTRC("Rename"));
	VBoxContainer *rename_box = memnew(VBoxContainer);
	rename_dialog->add_child(rename_box);
	Label *rename_hint = memnew(Label);
	rename_hint->set_text(TTRC("New ID (the file is renamed to match):"));
	rename_box->add_child(rename_hint);
	rename_edit = memnew(LineEdit);
	rename_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioAreaActions::_rename_text_changed));
	rename_box->add_child(rename_edit);
	rename_dialog->register_text_enter(rename_edit);
	rename_error = memnew(Label);
	rename_error->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.42, 0.42));
	rename_box->add_child(rename_error);
	rename_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioAreaActions::_rename_confirmed));
	add_child(rename_dialog);

	delete_dialog = memnew(ConfirmationDialog);
	delete_dialog->set_title(TTRC("Delete"));
	delete_dialog->set_ok_button_text(TTRC("Delete"));
	StudioUI::style_delete_button(delete_dialog->get_ok_button());
	delete_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioAreaActions::_delete_confirmed));
	add_child(delete_dialog);
}

static constexpr const char *STUDIO_PROJECT_PATH = "res://data/studio_project.json";
static constexpr int STUDIO_SCHEMA_VERSION = 1;

// Created by "Initialize Installment" and listed on the Assets page.
static constexpr const char *INSTALLMENT_FOLDERS[] = {
	"res://backgrounds",
	"res://characters",
	"res://dialogue",
	"res://events",
	"res://music",
	"res://sfx", // Stage 4D Part 2: Assets import presets and the Database's SFX, Shaders and Prop Library.
	"res://props",
	"res://shaders",
	"res://cutscenes",
	"res://scenes",
	"res://maps",
	"res://tilesets", // 3D tile atlases (res://data/tilesets.json).
	"res://data",
};

PackedStringArray StudioInstallment::get_folders() {
	PackedStringArray folders;
	for (const char *folder : INSTALLMENT_FOLDERS) {
		folders.push_back(folder);
	}
	return folders;
}

// Installment IDs are short lowercase identifiers such as "rm". They prefix readable IDs like rm_ch01_scene_dorm_room.
static bool _is_valid_installment_id(const String &p_id) {
	return p_id.is_valid_ascii_identifier() && p_id == p_id.to_lower();
}

// Writes p_data as tab-indented JSON in insertion order. Never overwrites an existing file.
static Error _write_json_if_missing(const String &p_path, const Dictionary &p_data) {
	if (FileAccess::exists(p_path)) {
		return OK;
	}
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return err != OK ? err : ERR_CANT_CREATE;
	}
	if (!file->store_string(JSON::stringify(p_data, "\t", false) + "\n")) {
		return ERR_FILE_CANT_WRITE;
	}
	return OK;
}

// Problems: scans every installment file and lists what's broken; the count goes on the button.
void StudioEditorPlugin::_show_problems() {
	const int count = problem_checker->rescan();
	const int errors = problem_checker->get_error_count();
	problems_button->set_text(count == 0 ? TTR("Problems") : vformat(TTR("Problems (%d)"), count));
	problems_button->add_theme_color_override(SceneStringName(font_color), errors > 0 ? Color(1.0, 0.45, 0.45) : (count > 0 ? Color(1.0, 0.85, 0.35) : Color(0.6, 0.9, 0.6)));
	problem_checker->popup_centered_clamped(Size2(880, 520) * EDSCALE, 0.8);
}

// Double-clicking a problem: switch to its tab and show the file and item.
void StudioEditorPlugin::_reveal_problem(const Dictionary &p_problem) {
	const String tab = p_problem.get("tab", String());
	const String path = p_problem.get("path", String());
	const String file_id = path.get_file().get_basename();
	if (tab == "story") {
		nav_tabs->set_current_tab(PAGE_STORY);
		scene_editor->reveal(path, p_problem.get("kind_key", String()), p_problem.get("entity_id", String()));
	} else if (tab == "maps") {
		nav_tabs->set_current_tab(PAGE_MAPS);
		map_editor->reveal(path, p_problem.get("kind_key", String()), p_problem.get("entity_id", String()));
	} else if (tab == "events") {
		nav_tabs->set_current_tab(PAGE_EVENTS);
		events_page->reveal(file_id, p_problem.get("command", -1));
	} else if (tab == "dialogue") {
		nav_tabs->set_current_tab(PAGE_DIALOGUE);
		dialogue_page->reveal(file_id, p_problem.get("line", -1)); // A file name is a valid key.
	} else if (tab == "characters") {
		nav_tabs->set_current_tab(PAGE_CHARACTERS);
		characters_tabs->set_current_tab(0); // Cast.
		characters_page->reveal(p_problem.get("character_id", String()));
	} else if (tab == "database") {
		nav_tabs->set_current_tab(PAGE_DATABASE);
		if (p_problem.has("registry")) {
			database_page->reveal(p_problem["registry"], p_problem.get("entry_id", String()));
		}
	} else if (tab == "cutscenes") {
		nav_tabs->set_current_tab(PAGE_DATABASE); // Milestone 3: Cutscene Videos is a Database sub-tab.
		database_page->reveal_cutscenes();
	}
}

// " *" on every top tab that has unsaved edits. Each saving page calls this when its state changes.
bool StudioEditorPlugin::_is_page_unsaved(int p_page) const {
	switch (p_page) {
		case PAGE_STORY:
			return scene_editor && scene_editor->has_unsaved_changes();
		case PAGE_MAPS:
			return map_editor && map_editor->has_unsaved_changes();
		case PAGE_EVENTS:
			return events_page && events_page->has_unsaved_changes();
		case PAGE_DIALOGUE:
			return dialogue_page && dialogue_page->has_unsaved_changes();
		case PAGE_DATABASE:
			return database_page && database_page->has_unsaved_changes();
		case PAGE_CHARACTERS:
			return (characters_page && characters_page->has_unsaved_changes()) || (npc_generator && npc_generator->has_unsaved_changes());
		case PAGE_ASSETS:
			return assets_page && assets_page->has_unsaved_changes();
		case PAGE_PLAY:
			return play_page && play_page->has_unsaved_changes(); // Test presets.
		default:
			return false;
	}
}

void StudioEditorPlugin::_refresh_tab_titles() {
	if (!nav_tabs) {
		return;
	}
	bool any = false;
	for (int i = 0; i < page_titles.size() && i < nav_tabs->get_tab_count(); i++) {
		const bool unsaved = _is_page_unsaved(i);
		any = any || unsaved;
		nav_tabs->set_tab_title(i, unsaved ? page_titles[i] + " *" : page_titles[i]);
	}
	save_all_button->set_text(any ? TTR("Save All *") : TTR("Save All"));
}

// Save All (Ctrl+S): saves every tab with unsaved edits, in tab order. A tab that refuses (a duplicate
// Door ID, an empty Title, ...) has already shown why; Save All stops there and switches to that tab.
void StudioEditorPlugin::_save_all() {
	const int order[] = { PAGE_STORY, PAGE_MAPS, PAGE_EVENTS, PAGE_DIALOGUE, PAGE_DATABASE, PAGE_CHARACTERS, PAGE_ASSETS, PAGE_PLAY };
	PackedStringArray saved;
	bool refused = false;
	for (const int page : order) {
		if (!_is_page_unsaved(page)) {
			continue;
		}
		String summary;
		bool ok = true;
		if (page == PAGE_STORY) {
			ok = scene_editor->save_if_dirty(summary);
		} else if (page == PAGE_MAPS) {
			ok = map_editor->save_if_dirty(summary);
		} else if (page == PAGE_EVENTS) {
			ok = events_page->save_if_dirty(summary);
		} else if (page == PAGE_DIALOGUE) {
			ok = dialogue_page->save_if_dirty(summary);
		} else if (page == PAGE_DATABASE) {
			ok = database_page->save_if_dirty(summary);
		} else if (page == PAGE_ASSETS) {
			ok = assets_page->save_if_dirty(summary);
		} else if (page == PAGE_PLAY) {
			ok = play_page->save_if_dirty(summary);
		} else {
			// Cast, then NPC Generator; the summary shows whichever saved.
			String cast_summary;
			String npc_summary;
			ok = characters_page->save_if_dirty(cast_summary);
			if (ok) {
				ok = npc_generator->save_if_dirty(npc_summary);
				if (!ok) {
					characters_tabs->set_current_tab(1); // Show the sub-tab whose save was refused.
				}
			} else {
				characters_tabs->set_current_tab(0);
			}
			summary = cast_summary.is_empty() ? npc_summary : (npc_summary.is_empty() ? cast_summary : cast_summary.get_slicec('\n', 0) + " " + npc_summary.get_slicec('\n', 0));
		}
		if (!ok) {
			nav_tabs->set_current_tab(page); // Show the tab whose save was refused.
			saved.push_back(vformat(TTR("%s: not saved; fix the problem shown, then press Save All again."), page_titles[page]));
			refused = true;
			break;
		}
		saved.push_back(vformat("%s: %s", page_titles[page], summary.get_slicec('\n', 0)));
	}
	if (saved.is_empty()) {
		save_status_label->set_text(TTR("Nothing to save."));
		save_status_label->set_tooltip_text(String());
		StudioUiFx::show_toast(main_vbox, TTR("Nothing to save."), StudioUiFx::TOAST_INFO);
		return;
	}
	const String full = String("\n").join(saved);
	save_status_label->set_text(saved.size() == 1 ? saved[0] : vformat(TTR("%d results (hover for details)"), saved.size()));
	save_status_label->set_tooltip_text(full);
	_refresh_tab_titles();
	// A refused save keeps its warning popup; the toast only says how it went.
	if (refused) {
		StudioUiFx::show_toast(main_vbox, saved[saved.size() - 1], StudioUiFx::TOAST_WARNING);
	} else {
		StudioUiFx::show_toast(main_vbox, saved.size() == 1 ? saved[0] : vformat(TTR("Saved %d tabs."), saved.size()), StudioUiFx::TOAST_SUCCESS);
		StudioUiFx::play_sfx(StudioUiFx::SFX_SAVE_SUCCESS);
	}
}

// Ctrl+S anywhere inside the Studio (key events bubble up from the focused control) runs Save All
// before the editor's own Save Scene shortcut sees it.
void StudioEditorPlugin::_main_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->is_command_or_control_pressed() && !key->is_shift_pressed() && !key->is_alt_pressed() && key->get_keycode() == Key::S) {
		_save_all();
		main_vbox->accept_event();
	} else if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->is_command_or_control_pressed() && !key->is_shift_pressed() && !key->is_alt_pressed() && key->get_keycode() == Key::F) {
		search->focus_search();
		main_vbox->accept_event();
	}
}

// The editor's own run bar is hidden while the Studio has the screen, and hidden buttons don't get their
// shortcuts. F5 runs the project (its Title Menu), F6 the current scene, as the run bar would. Handled here
// rather than in _main_gui_input() so it works whatever has focus, or when nothing does.
void StudioEditorPlugin::shortcut_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo() || !studio_active || (pin_bars_check && pin_bars_check->is_pressed())) {
		return;
	}
	if (key->is_command_or_control_pressed() || key->is_shift_pressed() || key->is_alt_pressed() || key->is_meta_pressed() || (key->get_keycode() != Key::F5 && key->get_keycode() != Key::F6)) {
		return;
	}
	EditorRunBar *run_bar = EditorRunBar::get_singleton();
	if (!run_bar) {
		return;
	}
	get_viewport()->set_input_as_handled();
	if (key->get_keycode() == Key::F5) {
		run_bar->play_main_scene();
	} else {
		run_bar->play_current_scene();
	}
}

void StudioEditorPlugin::_nav_tab_changed(int p_tab) {
	for (int i = 0; i < pages.size(); i++) {
		pages[i]->set_visible(i == p_tab);
	}
	if (main_vbox->is_visible_in_tree()) {
		StudioUiFx::play_sfx(StudioUiFx::SFX_TAB_SWITCH); // Not while the Studio is being built or opened.
	}
}

void StudioEditorPlugin::_sfx_toggled(bool p_pressed) {
	StudioUiFx::set_sfx_enabled(p_pressed);
	StudioUiFx::play_sfx(StudioUiFx::SFX_BUTTON_CLICK); // Heard only when turning sounds on.
}

StudioEditorPlugin::~StudioEditorPlugin() {
	singleton = nullptr;
	StudioUiFx::shutdown(); // Frees the synthesised sounds before the engine shuts down.
	// The same for the prop builder's caches, which hold scenes and dictionaries.
	StudioPropBuilder::clear_prop_cache();
	StudioPropBuilder::clear_model_cache();
}

void StudioEditorPlugin::_apply_studio_docks() {
	if (!studio_active) {
		return;
	}
	// The Studio keeps the whole screen: Godot's side docks (distraction-free mode, so the editor's own
	// toggle and shortcut stay in sync), its menu bar, workspace switcher, run toolbar and bottom dock strip are
	// hidden. "Godot Advanced" reaches all of them; "Pin Native Bars" brings them back.
	const bool pinned = pin_bars_check && pin_bars_check->is_pressed();
	EditorNode::get_singleton()->set_distraction_free_mode(!pinned);
	_set_native_bars_hidden(!pinned);
}

void StudioEditorPlugin::_set_native_bars_hidden(bool p_hidden) {
	EditorTitleBar *title_bar = EditorNode::get_title_bar();
	if (title_bar) {
		if (p_hidden && hidden_native.is_empty()) {
			for (int i = 0; i < title_bar->get_child_count(); i++) {
				Control *child = Object::cast_to<Control>(title_bar->get_child(i));
				// Plain Controls are the bar's spacers; the menus, workspace buttons, run bar and renderer hide.
				if (child && child->is_visible() && child->get_class() != "Control") {
					child->hide();
					hidden_native.push_back(child->get_instance_id());
				}
			}
		} else if (!p_hidden) {
			for (const ObjectID &id : hidden_native) {
				Control *child = Object::cast_to<Control>(ObjectDB::get_instance(id));
				if (child) {
					child->show();
				}
			}
			hidden_native.clear();
		}
	}
	EditorBottomPanel *bottom = EditorNode::get_bottom_panel();
	if (bottom) {
		if (p_hidden) {
			bottom->set_current_tab(-1);
			bottom->set_tabs_visible(false);
			bottom->set_visible(false);
			bottom_panel_hidden = true;
		} else if (bottom_panel_hidden) {
			bottom->set_tabs_visible(true);
			bottom->set_visible(true);
			bottom_panel_hidden = false;
		}
	}
}

PopupMenu *StudioEditorPlugin::_find_native_menu(const String &p_title) const {
	EditorTitleBar *title_bar = EditorNode::get_title_bar();
	if (!title_bar) {
		return nullptr;
	}
	for (int i = 0; i < title_bar->get_child_count(); i++) {
		MenuBar *bar = Object::cast_to<MenuBar>(title_bar->get_child(i));
		if (!bar) {
			continue;
		}
		for (int m = 0; m < bar->get_menu_count(); m++) {
			if (bar->get_menu_title(m).nocasecmp_to(p_title) == 0 || bar->get_menu_title(m).nocasecmp_to(TTR(p_title)) == 0) {
				return bar->get_menu_popup(m);
			}
		}
	}
	return nullptr;
}

int StudioEditorPlugin::_find_bottom_tab(const String &p_name) const {
	EditorBottomPanel *bottom = EditorNode::get_bottom_panel();
	if (!bottom) {
		return -1;
	}
	for (int i = 0; i < bottom->get_tab_count(); i++) {
		if (bottom->get_tab_title(i).strip_edges().begins_with(p_name) || bottom->get_tab_title(i).strip_edges().begins_with(TTR(p_name))) {
			return i;
		}
	}
	return -1;
}

void StudioEditorPlugin::_refresh_advanced_popup() {
	EditorMainScreen *main_screen = EditorNode::get_editor_main_screen();
	EditorPlugin *selected = main_screen ? main_screen->get_selected_plugin() : nullptr;
	const String selected_name = selected ? selected->get_plugin_name() : String();
	// The workspace buttons the editor really has (a build may lack Game or Asset Store).
	HashSet<String> available;
	EditorTitleBar *title_bar = EditorNode::get_title_bar();
	if (title_bar) {
		for (int i = 0; i < title_bar->get_child_count(); i++) {
			if (title_bar->get_child(i)->get_name() == "EditorMainScreenButtons") {
				for (int b = 0; b < title_bar->get_child(i)->get_child_count(); b++) {
					Button *button = Object::cast_to<Button>(title_bar->get_child(i)->get_child(b));
					if (button) {
						available.insert(button->get_text());
					}
				}
			}
		}
	}
	for (Button *button : workspace_buttons) {
		const String name = button->get_meta("target");
		button->set_disabled(name != "Studio" && !available.has(name) && !available.has(TTR(name)));
		button->set_pressed_no_signal(name == selected_name);
	}
	for (Button *button : menu_buttons) {
		button->set_disabled(_find_native_menu(button->get_meta("target")) == nullptr);
	}
	EditorBottomPanel *bottom = EditorNode::get_bottom_panel();
	for (Button *button : bottom_dock_buttons) {
		const int tab = _find_bottom_tab(button->get_meta("target"));
		button->set_disabled(tab < 0);
		button->set_pressed_no_signal(tab >= 0 && bottom && bottom->is_visible() && bottom->get_current_tab() == tab);
	}
}

void StudioEditorPlugin::_advanced_pressed() {
	_refresh_advanced_popup();
	advanced_popup->reset_size();
	const Rect2 button_rect = advanced_button->get_screen_rect();
	const Size2i size = Size2i(advanced_popup->get_contents_minimum_size());
	advanced_popup->popup(Rect2i(Point2i(MAX(0, int(button_rect.get_end().x) - size.x), int(button_rect.get_end().y)), size));
}

void StudioEditorPlugin::_pin_bars_toggled(bool p_pressed) {
	_apply_studio_docks();
}

void StudioEditorPlugin::_reset_layout_pressed() {
	reset_layout_dialog->popup_centered(Size2(420, 0) * EDSCALE); // Nothing changes until it is confirmed.
}

void StudioEditorPlugin::_reset_layout_confirmed() {
	StudioDockCanvas::reset_visible_layouts();
}

void StudioEditorPlugin::_open_native_menu(const String &p_title) {
	advanced_popup->hide();
	callable_mp(this, &StudioEditorPlugin::_show_native_menu).call_deferred(p_title);
}

void StudioEditorPlugin::_show_native_menu(const String &p_title) {
	PopupMenu *menu = _find_native_menu(p_title);
	if (!menu) {
		return;
	}
	const Rect2 button_rect = advanced_button->get_screen_rect();
	menu->set_position(Point2i(button_rect.position.x, button_rect.get_end().y));
	menu->reset_size();
	menu->popup();
}

void StudioEditorPlugin::_select_workspace(const String &p_name) {
	advanced_popup->hide();
	EditorMainScreen *main_screen = EditorNode::get_editor_main_screen();
	if (main_screen) {
		main_screen->select_by_name(p_name);
	}
}

void StudioEditorPlugin::_toggle_bottom_dock(const String &p_name) {
	EditorBottomPanel *bottom = EditorNode::get_bottom_panel();
	const int tab = _find_bottom_tab(p_name);
	if (!bottom || tab < 0) {
		return;
	}
	const bool pinned = pin_bars_check->is_pressed();
	if (bottom->is_visible() && bottom->get_current_tab() == tab) {
		bottom->set_current_tab(-1);
		if (!pinned) { // Closed: the native strip goes away again.
			bottom->set_tabs_visible(false);
			bottom->set_visible(false);
			bottom_panel_hidden = true;
		}
	} else {
		bottom->set_tabs_visible(true);
		bottom->set_visible(true);
		bottom->set_current_tab(tab);
		bottom_panel_hidden = !pinned;
	}
	_refresh_advanced_popup();
}

void StudioEditorPlugin::_open_project_settings() {
	advanced_popup->hide();
	EditorNode::get_singleton()->get_project_settings()->popup_project_settings();
}

void StudioEditorPlugin::_open_editor_settings() {
	advanced_popup->hide();
	EditorNode::get_singleton()->trigger_menu_option(EditorNode::EDITOR_OPEN_SETTINGS, true);
}

void StudioEditorPlugin::_reload_project() {
	advanced_popup->hide();
	EditorNode::get_singleton()->trigger_menu_option(EditorNode::PROJECT_RELOAD_CURRENT_PROJECT, false);
}

// The plugin is built inside EditorNode's constructor, before EditorNode is in ClassDB, so its signals
// can only be connected once the plugin enters the tree.
void StudioEditorPlugin::_notification(int p_what) {
	EditorNode *editor = EditorNode::get_singleton();
	if (!editor) {
		return;
	}
	const Callable callback = callable_mp(this, &StudioEditorPlugin::_distraction_free_mode_changed);
	if (p_what == NOTIFICATION_ENTER_TREE) {
		if (!editor->is_connected(SNAME("distraction_free_mode_changed"), callback)) {
			editor->connect(SNAME("distraction_free_mode_changed"), callback);
		}
	} else if (p_what == NOTIFICATION_EXIT_TREE) {
		if (editor->is_connected(SNAME("distraction_free_mode_changed"), callback)) {
			editor->disconnect(SNAME("distraction_free_mode_changed"), callback);
		}
	}
}

void StudioEditorPlugin::_distraction_free_mode_changed(bool p_enabled) {
	// Keep the button in sync if distraction-free mode is toggled another way while in Studio.
	if (studio_active) {
		pin_bars_check->set_pressed_no_signal(!p_enabled);
	}
}

void StudioEditorPlugin::_refresh_installment_view() {
	// Status bar: show the active installment, or the initialize form if there is none.
	bool show_form = false;
	String active_installment_id;
	if (!FileAccess::exists(STUDIO_PROJECT_PATH)) {
		installment_label->set_text(TTR("No installment in this project."));
		show_form = true;
	} else {
		Ref<JSON> json;
		json.instantiate();
		Variant data;
		if (json->parse(FileAccess::get_file_as_string(STUDIO_PROJECT_PATH)) == OK) {
			data = json->get_data();
		}
		const Dictionary project = data.get_type() == Variant::DICTIONARY ? Dictionary(data) : Dictionary();
		const Variant id = project.get("installment_id", Variant());
		if (id.get_type() == Variant::STRING && _is_valid_installment_id(id)) {
			active_installment_id = id;
			const String title = project.get("title", String());
			const int chapter = project.get("current_chapter", 1);
			installment_label->set_text(vformat(TTR("Installment: %s | %s | Chapter %d"), String(id), title, chapter));
		} else {
			installment_label->set_text(vformat(TTR("%s can't be read. Fix or delete it, then reopen the Studio tab."), STUDIO_PROJECT_PATH));
		}
	}
	installment_id_edit->set_visible(show_form);
	initialize_button->set_visible(show_form);
	if (characters_page) {
		characters_page->set_installment_id(active_installment_id); // Prefix for new character IDs.
		npc_generator->set_installment_id(active_installment_id); // Prefix for new preset IDs.
	}
	if (scene_editor) {
		scene_editor->set_installment_id(active_installment_id); // Prefix for new scene IDs.
	}
	if (map_editor) {
		map_editor->set_installment_id(active_installment_id); // Prefix for new map IDs.
	}
	if (events_page) {
		events_page->set_installment_id(active_installment_id); // Prefix for new event IDs.
	}
	if (dialogue_page) {
		dialogue_page->set_installment_id(active_installment_id);
	}
	if (play_page) {
		play_page->set_installment_id(active_installment_id); // Save slots go under user://saves/<installment>.
	}
	if (database_page) {
		database_page->set_installment_id(active_installment_id); // Prefix for new registry IDs.
	}
}

void StudioEditorPlugin::_initialize_installment() {
	const String installment_id = installment_id_edit->get_text().strip_edges();
	if (!_is_valid_installment_id(installment_id)) {
		EditorNode::get_singleton()->show_warning(TTR("The installment ID must use lowercase letters, digits, or underscores, and can't start with a digit (for example \"rm\")."));
		return;
	}
	if (FileAccess::exists(STUDIO_PROJECT_PATH)) {
		_refresh_installment_view(); // Already initialized; never overwrite.
		return;
	}

	for (const char *folder : INSTALLMENT_FOLDERS) {
		const Error err = DirAccess::make_dir_recursive_absolute(folder);
		if (err != OK && err != ERR_ALREADY_EXISTS) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't create the folder %s (error %d)."), folder, err));
			_refresh_installment_view();
			return;
		}
	}

	// Matches the record written by Studio > Characters (see STUDIO_SPEC.md, "Character data decisions").
	Dictionary idle_example;
	idle_example["name"] = "idle";
	idle_example["row"] = 0;
	idle_example["start_frame"] = 0;
	idle_example["frame_count"] = 4;
	idle_example["fps"] = 8;
	idle_example["loop"] = true;
	idle_example["frames"] = Array();
	Array animation_examples;
	animation_examples.push_back(idle_example);

	Dictionary expression_examples;
	expression_examples["neutral"] = 0;
	expression_examples["happy"] = 1;
	expression_examples["sad"] = 2;
	expression_examples["confused"] = 3;

	Dictionary character_example;
	character_example["id"] = installment_id + "_char_nova";
	character_example["display_name"] = "Nova";
	character_example["sprite_sheet"] = "res://characters/nova_sprites.png";
	character_example["rows"] = 4;
	character_example["columns"] = 13;
	character_example["fps"] = 8;
	character_example["animations"] = animation_examples;
	character_example["rpg_sprite_sheet"] = "";
	character_example["rpg_rows"] = 4;
	character_example["rpg_columns"] = 3;
	character_example["rpg_fps"] = 6;
	character_example["rpg_animations"] = Array();
	character_example["portrait_sheet"] = "res://characters/nova_portraits.png";
	character_example["portrait_rows"] = 2;
	character_example["portrait_columns"] = 4;
	character_example["expressions"] = expression_examples;
	character_example["voices"] = Dictionary();
	character_example["notes"] = "";

	Dictionary characters;
	characters["schema_version"] = STUDIO_SCHEMA_VERSION;
	characters["_comment"] = "Character registry. Add one entry per character to \"characters\". \"_example\" shows the fields and is ignored by Studio.";
	characters["_example"] = character_example;
	characters["characters"] = Array();

	Dictionary flag_example;
	flag_example[installment_id + "_ch01_met_nova"] = false;

	Dictionary flags;
	flags["schema_version"] = STUDIO_SCHEMA_VERSION;
	flags["_comment"] = "Named story switches. Each key is a readable flag ID; the value is its starting state (true or false).";
	flags["_example"] = flag_example;
	flags["flags"] = Dictionary();

	Dictionary project;
	project["installment_id"] = installment_id;
	project["title"] = installment_id.to_upper();
	project["current_chapter"] = 1;
	project["schema_version"] = STUDIO_SCHEMA_VERSION;

	// studio_project.json goes last: it marks the installment as initialized only after everything else exists.
	const String paths[] = { "res://data/characters.json", "res://data/flags.json", STUDIO_PROJECT_PATH };
	const Dictionary contents[] = { characters, flags, project };
	for (int i = 0; i < 3; i++) {
		const Error err = _write_json_if_missing(paths[i], contents[i]);
		if (err != OK) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), paths[i], err));
			_refresh_installment_view();
			return;
		}
	}

	EditorFileSystem *efs = EditorFileSystem::get_singleton();
	if (efs && !efs->is_scanning()) {
		efs->scan(); // Show the new folders and files in the FileSystem dock.
	}
	_refresh_installment_view();
}

void StudioEditorPlugin::_installment_id_submitted(const String &p_text) {
	_initialize_installment();
}

// Database > Prop Library > Open in Prop Maker.
void StudioEditorPlugin::_open_prop_in_maker(const String &p_path) {
	nav_tabs->set_current_tab(PAGE_ASSETS);
	assets_page->request_open(p_path);
}

// Shows the Dialogue tab with the dialogue p_key names (a Title, or an older dialogue ID), or a new
// unsaved one with p_key as its Title. Used by the Event Manager's "Open in Dialogue Editor".
void StudioEditorPlugin::_open_dialogue(const String &p_key) {
	nav_tabs->set_current_tab(PAGE_DIALOGUE); // Emits tab_changed, which shows the Dialogue page.
	dialogue_page->open_or_prepare(p_key);
}

// A Side Scroll or Maps trigger's "Edit Event": shows the Events tab with res://events/<p_event_id>.json, or a
// new unsaved event with that ID. p_legacy_dialogue is an older trigger's dialogue_id; a new event made
// for it starts with one Dialogues & Text command for that dialogue.
void StudioEditorPlugin::_edit_event_from_trigger(const String &p_event_id, const String &p_legacy_dialogue) {
	nav_tabs->set_current_tab(PAGE_EVENTS); // Emits tab_changed, which shows the Events page.
	events_page->open_or_prepare(p_event_id, p_legacy_dialogue);
}

void StudioEditorPlugin::make_visible(bool p_visible) {
	main_vbox->set_visible(p_visible);

	if (p_visible) {
		_refresh_installment_view();
		studio_active = true;
		distraction_free_before_studio = EditorNode::get_singleton()->is_distraction_free_mode_enabled();
		// Deferred: EditorMainScreen::select() calls update_distraction_free_mode() after this.
		callable_mp(this, &StudioEditorPlugin::_apply_studio_docks).call_deferred();
	} else if (studio_active) {
		studio_active = false;
		_set_native_bars_hidden(false);
		EditorNode::get_singleton()->set_distraction_free_mode(distraction_free_before_studio);
	}
}

StudioEditorPlugin::StudioEditorPlugin() {
	singleton = this;
	main_vbox = memnew(VBoxContainer);
	main_vbox->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	EditorNode::get_singleton()->get_editor_main_screen()->get_control()->add_child(main_vbox);
	main_vbox->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	main_vbox->hide();
	StudioUiFx::init(main_vbox); // Settings, and the synthesised UI sounds.

	// Top navigation bar: sub-tabs on the left, "Godot Advanced" toggle on the right.
	HBoxContainer *nav_bar = memnew(HBoxContainer);
	main_vbox->add_child(nav_bar);

	nav_tabs = memnew(TabBar);
	nav_tabs->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	nav_bar->add_child(nav_tabs);

	// Studio-wide search (Ctrl+F); results open through the same reveal path as the Problem Checker.
	search = memnew(StudioSearch);
	search->set_reveal_callback(callable_mp(this, &StudioEditorPlugin::_reveal_problem));
	nav_bar->add_child(search);

	// Save All: one button (and Ctrl+S) for every tab; tabs with unsaved edits show " *".
	save_status_label = memnew(Label);
	save_status_label->set_mouse_filter(Control::MOUSE_FILTER_PASS); // So its tooltip shows.
	save_status_label->set_max_lines_visible(1);
	save_status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	save_status_label->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	nav_bar->add_child(save_status_label);
	problems_button = memnew(Button);
	problems_button->set_text(TTRC("Problems"));
	problems_button->set_tooltip_text(TTRC("Check every scene, map, event, dialogue and data file for broken links and missing files."));
	problems_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEditorPlugin::_show_problems));
	nav_bar->add_child(problems_button);
	problem_checker = memnew(StudioProblemChecker);
	problem_checker->set_reveal_callback(callable_mp(this, &StudioEditorPlugin::_reveal_problem));
	main_vbox->add_child(problem_checker);

	save_all_button = memnew(Button);
	save_all_button->set_text(TTRC("Save All"));
	save_all_button->set_tooltip_text(TTRC("Save every Studio tab with unsaved edits (Ctrl+S). Tabs marked * have unsaved edits."));
	save_all_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEditorPlugin::_save_all));
	nav_bar->add_child(save_all_button);
	main_vbox->connect(SceneStringName(gui_input), callable_mp(this, &StudioEditorPlugin::_main_gui_input));
	set_process_shortcut_input(true);

	reset_layout_button = memnew(Button);
	reset_layout_button->set_text(TTRC("Reset Layout"));
	reset_layout_button->set_tooltip_text(TTRC("Put this tab's sub-windows back to their default positions and sizes."));
	reset_layout_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEditorPlugin::_reset_layout_pressed));
	nav_bar->add_child(reset_layout_button);
	reset_layout_dialog = memnew(ConfirmationDialog);
	reset_layout_dialog->set_title(TTRC("Reset Layout"));
	reset_layout_dialog->set_text(TTRC("Reset this tab's sub-windows to their default positions and sizes?\nYour custom dock arrangement will be lost."));
	reset_layout_dialog->set_ok_button_text(TTRC("Reset Layout"));
	reset_layout_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioEditorPlugin::_reset_layout_confirmed));
	main_vbox->add_child(reset_layout_dialog);

	// "Godot Advanced": one popup for Godot's own menus, workspaces, bottom docks and settings.
	advanced_button = memnew(Button);
	advanced_button->set_text(String(TTR("Godot Advanced")) + U" \u25BE");
	advanced_button->set_tooltip_text(TTRC("Godot's menus (Scene, Project, Debug, Editor, Help), workspaces (2D, 3D, Script, Game, Asset Store), bottom docks and settings. They are hidden in the Studio to keep the whole screen."));
	advanced_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEditorPlugin::_advanced_pressed));
	nav_bar->add_child(advanced_button);

	advanced_popup = memnew(PopupPanel);
	main_vbox->add_child(advanced_popup);
	{
		VBoxContainer *box = memnew(VBoxContainer);
		box->add_theme_constant_override("separation", 6 * EDSCALE);
		advanced_popup->add_child(box);
		const auto add_section = [&](const String &p_title, const char *const *p_names, int p_count, Vector<Button *> &r_buttons, bool p_toggle, const Callable &p_callback) {
			Label *heading = memnew(Label);
			heading->set_text(p_title);
			heading->add_theme_color_override(SceneStringName(font_color), Color(0.55, 0.75, 1.0));
			box->add_child(heading);
			HFlowContainer *row = memnew(HFlowContainer);
			row->set_custom_minimum_size(Size2(380, 0) * EDSCALE);
			box->add_child(row);
			for (int i = 0; i < p_count; i++) {
				Button *button = memnew(Button);
				button->set_text(TTRGET(p_names[i]));
				button->set_meta("target", String(p_names[i]));
				button->set_toggle_mode(p_toggle);
				button->connect(SceneStringName(pressed), p_callback.bind(String(p_names[i])));
				row->add_child(button);
				r_buttons.push_back(button);
			}
		};
		static const char *const menu_names[] = { "Scene", "Project", "Debug", "Editor", "Help" };
		static const char *const workspace_names[] = { "2D", "3D", "Script", "Game", "Asset Store", "Studio" };
		static const char *const dock_names[] = { "Output", "Debugger", "Audio", "Animation", "Shader Editor" };
		add_section(TTR("Godot Menus"), menu_names, 5, menu_buttons, false, callable_mp(this, &StudioEditorPlugin::_open_native_menu));
		add_section(TTR("Workspaces"), workspace_names, 6, workspace_buttons, true, callable_mp(this, &StudioEditorPlugin::_select_workspace));
		add_section(TTR("Bottom Docks"), dock_names, 5, bottom_dock_buttons, true, callable_mp(this, &StudioEditorPlugin::_toggle_bottom_dock));
		Label *utilities = memnew(Label);
		utilities->set_text(TTR("Utilities"));
		utilities->add_theme_color_override(SceneStringName(font_color), Color(0.55, 0.75, 1.0));
		box->add_child(utilities);
		HFlowContainer *utility_row = memnew(HFlowContainer);
		utility_row->set_custom_minimum_size(Size2(380, 0) * EDSCALE);
		box->add_child(utility_row);
		const auto add_utility = [&](const String &p_text, const Callable &p_callback) {
			Button *button = memnew(Button);
			button->set_text(p_text);
			button->connect(SceneStringName(pressed), p_callback);
			utility_row->add_child(button);
		};
		add_utility(TTR("Project Settings"), callable_mp(this, &StudioEditorPlugin::_open_project_settings));
		add_utility(TTR("Editor Settings"), callable_mp(this, &StudioEditorPlugin::_open_editor_settings));
		add_utility(TTR("Reload Project"), callable_mp(this, &StudioEditorPlugin::_reload_project));
		pin_bars_check = memnew(CheckBox);
		pin_bars_check->set_text(TTR("Pin Native Bars"));
		pin_bars_check->set_tooltip_text(TTR("Keep Godot's side docks, menu bar, workspace switcher and bottom dock strip visible in the Studio."));
		pin_bars_check->connect(SceneStringName(toggled), callable_mp(this, &StudioEditorPlugin::_pin_bars_toggled));
		utility_row->add_child(pin_bars_check);
	}

	sfx_button = memnew(Button);
	sfx_button->set_text(TTRC("SFX"));
	sfx_button->set_toggle_mode(true);
	sfx_button->set_pressed_no_signal(StudioUiFx::sfx_enabled());
	sfx_button->set_tooltip_text(TTRC("Studio UI sounds (tab switch, popups, save, play). The volume and popup / panel animations are in Editor Settings > Studio > UI Fx."));
	sfx_button->connect(SceneStringName(toggled), callable_mp(this, &StudioEditorPlugin::_sfx_toggled));
	nav_bar->add_child(sfx_button);

	// Installment status bar: active installment, or an ID box and "Initialize Installment".
	HBoxContainer *installment_bar = memnew(HBoxContainer);
	main_vbox->add_child(installment_bar);

	installment_label = memnew(Label);
	installment_bar->add_child(installment_label);

	installment_id_edit = memnew(LineEdit);
	installment_id_edit->set_text("rm");
	installment_id_edit->set_placeholder(TTRC("Installment ID"));
	installment_id_edit->set_custom_minimum_size(Size2(120, 0) * EDSCALE);
	installment_id_edit->connect("text_submitted", callable_mp(this, &StudioEditorPlugin::_installment_id_submitted));
	installment_bar->add_child(installment_id_edit);

	initialize_button = memnew(Button);
	initialize_button->set_text(TTRC("Initialize Installment"));
	initialize_button->set_tooltip_text(TTRC("Create the installment folders and starter data files in res://. Existing files are never overwritten."));
	initialize_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEditorPlugin::_initialize_installment));
	installment_bar->add_child(initialize_button);

	// Page host: one placeholder panel per sub-tab, stacked; only the current one is visible.
	Control *page_host = memnew(Control);
	page_host->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main_vbox->add_child(page_host);

	const char *page_names[PAGE_MAX] = {
		TTRC("Side Scroll"),
		TTRC("Maps"),
		TTRC("Events"),
		TTRC("Dialogue"),
		TTRC("Database"),
		TTRC("Characters"),
		TTRC("Assets"),
		TTRC("Play"),
	};
	for (int i = 0; i < PAGE_MAX; i++) {
		nav_tabs->add_tab(page_names[i]);
		page_titles.push_back(TTRGET(page_names[i]));

		Control *page = nullptr;
		if (i == PAGE_STORY || i == PAGE_MAPS) {
			StudioScene3DEditor *editor = memnew(StudioScene3DEditor);
			editor->set_area_folder(i == PAGE_STORY ? "res://scenes" : "res://maps", i == PAGE_STORY ? "scene" : "map");
			editor->set_edit_event_callback(callable_mp(this, &StudioEditorPlugin::_edit_event_from_trigger));
			editor->set_open_prop_callback(callable_mp(this, &StudioEditorPlugin::_open_prop_in_maker));
			(i == PAGE_STORY ? scene_editor : map_editor) = editor;
			page = editor;
		} else if (i == PAGE_EVENTS) {
			events_page = memnew(StudioEventsPage);
			events_page->set_open_dialogue_callback(callable_mp(this, &StudioEditorPlugin::_open_dialogue));
			page = events_page;
		} else if (i == PAGE_DIALOGUE) {
			dialogue_page = memnew(StudioDialogueEditor);
			page = dialogue_page;
		} else if (i == PAGE_PLAY) {
			play_page = memnew(StudioPlayPage);
			page = play_page;
		} else if (i == PAGE_ASSETS) {
			assets_page = memnew(StudioAssetsPage);
			page = assets_page;
		} else if (i == PAGE_CHARACTERS) {
			characters_tabs = memnew(TabContainer);
			characters_page = memnew(StudioCharactersPage);
			characters_tabs->add_child(characters_page);
			characters_tabs->set_tab_title(0, TTRC("Cast"));
			characters_tabs->set_tab_tooltip(0, TTRC("Tier 1 main cast and Tier 2 side-quest actors (res://data/characters.json)."));
			npc_generator = memnew(StudioNpcGenerator);
			characters_tabs->add_child(npc_generator);
			characters_tabs->set_tab_title(1, TTRC("NPC Generator"));
			characters_tabs->set_tab_tooltip(1, TTRC("Tier 3 ambience and Tier 4 prop NPC presets (res://data/npc_presets.json)."));
			page = characters_tabs;
		} else if (i == PAGE_DATABASE) {
			database_page = memnew(StudioDatabasePage);
			page = database_page;
		} else {
			Label *placeholder = memnew(Label);
			placeholder->set_text(String(page_names[i]) + "\n(placeholder)");
			placeholder->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
			placeholder->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
			page = placeholder;
		}
		page_host->add_child(page);
		page->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		pages.push_back(page);
	}
	nav_tabs->connect("tab_changed", callable_mp(this, &StudioEditorPlugin::_nav_tab_changed));
	// Unsaved markers: every saving page reports changes to its unsaved state.
	const Callable refresh_titles = callable_mp(this, &StudioEditorPlugin::_refresh_tab_titles);
	scene_editor->set_dirty_callback(refresh_titles);
	map_editor->set_dirty_callback(refresh_titles);
	events_page->set_dirty_callback(refresh_titles);
	dialogue_page->set_dirty_callback(refresh_titles);
	characters_page->set_dirty_callback(refresh_titles);
	npc_generator->set_dirty_callback(refresh_titles);
	database_page->set_dirty_callback(refresh_titles);
	database_page->set_open_prop_callback(callable_mp(this, &StudioEditorPlugin::_open_prop_in_maker));
	assets_page->set_dirty_callback(refresh_titles);
	play_page->set_dirty_callback(refresh_titles);
	_refresh_tab_titles();
	// Show only page 0 (Story) at launch, matching the TabBar's initial current tab.
	_nav_tab_changed(nav_tabs->get_current_tab());
}

Dictionary StudioEditorPlugin::ai_reload(const Dictionary &p_args) {
	const String path = String(p_args.get("path", String())).simplify_path();
	const String mode = p_args.get("mode", "safe");
	const bool dry_run = p_args.get("dry_run", false);
	StudioScene3DEditor *editor = nullptr;
	if (path.is_empty()) {
		const int page = nav_tabs->get_current_tab();
		editor = page == PAGE_MAPS ? map_editor : (page == PAGE_STORY ? scene_editor : nullptr);
	} else if (path.begins_with("res://scenes/")) {
		editor = scene_editor;
	} else if (path.begins_with("res://maps/")) {
		editor = map_editor;
	}

	Dictionary result;
	result["ok"] = true;
	if (!path.is_empty() && !editor) {
		// A prop or an asset: drop what is cached about it and rebuild the open views. Nothing is reloaded over
		// unsaved work, since neither editor owns the file.
		PackedStringArray changed;
		changed.push_back(path);
		StudioAI::invalidate_paths(changed);
		scene_editor->refresh_world();
		map_editor->refresh_world();
		result["status"] = "refreshed";
		result["note"] = "Caches and 3D views were refreshed. A prop already open in the Prop Maker is not reloaded.";
		return result;
	}
	if (!editor) {
		result["status"] = "not_open";
		return result;
	}

	// Only for the editor tests, which can't click.
	const bool testing = OS::get_singleton()->has_environment("STUDIO_AI_TEST");
	if (!path.is_empty() && editor->get_loaded_path() != path) {
		if (!bool(p_args.get("open", false))) {
			result["status"] = "not_open";
			return result;
		}
		if (editor->has_unsaved_changes()) {
			return StudioAI::fail("CONFLICT", vformat("%s has unsaved edits; save or close it before opening %s.", editor->get_loaded_path(), path));
		}
		editor->open_scene(path);
		result["status"] = editor->get_loaded_path() == path ? "opened" : "not_open";
		return result;
	}
	if (testing && bool(p_args.get("test_edit", false))) {
		editor->ai_test_edit();
	}
	if (testing && bool(p_args.get("test_save", false))) {
		String summary;
		result["saved"] = editor->save_if_dirty(summary);
		result["status"] = "tested";
		return result;
	}
	return editor->reload_live(mode, dry_run);
}
