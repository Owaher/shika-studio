/**************************************************************************/
/*  studio_database_page.cpp                                              */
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

#include "studio_database_page.h"

#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_cutscenes_page.h"
#include "editor/plugins/studio_dialogue_boxes.h"
#include "editor/plugins/studio_folder_tree.h"
#include "editor/plugins/studio_prop_library.h"
#include "editor/plugins/studio_raw_assets_page.h"
#include "editor/plugins/studio_rm_systems.h" // rm-studio only.
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/themes/editor_scale.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/tree.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/texture_rect.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_stream.h"

static constexpr const char *DATA_DIR = "res://data";
static constexpr const char *DB_FILE_PATHS[] = { "res://data/flags.json", "res://data/items.json", "res://data/quests.json", "res://data/mood_presets.json", "res://data/music.json", "res://data/sfx.json", "res://data/shaders.json", "res://data/prop_library.json", "res://data/balloons.json", "res://data/dialogue_boxes.json" };
static constexpr const char *DB_LIST_KEYS[] = { "", "items", "quests", "presets", "tracks", "sounds", "shaders", "props", "balloons", "boxes" }; // flags.json uses "flags" and "counters".
static constexpr int DB_SCHEMA_VERSION = 1;
static constexpr int COUNTER_LIMIT = 999999;

// RPG Maker MZ names: flags are Switches and counters are Variables (flags.json keeps its keys).
static constexpr const char *REGISTRY_TITLES[] = { TTRC("Switches"), TTRC("Variables"), TTRC("Items"), TTRC("Quests"), TTRC("Mood Presets"), TTRC("Music"), TTRC("SFX"), TTRC("Custom Shaders"), TTRC("Prop Presets (2D)"), TTRC("Balloons"), TTRC("Dialogue Boxes") };
static constexpr const char *REGISTRY_ID_KINDS[] = { "switch", "variable", "item", "quest", "mood", "music", "sfx", "shader", "prop", "balloon", "dialogue_box" };

// Stage 4D Part 2: the fields of the generic list registries, in inspector order. Every row is written
// into the entry under `key`; a new entry starts with `def`.
enum DbFieldType {
	DBF_TEXT,
	DBF_MULTILINE,
	DBF_PATH, // A res:// file with Browse...; `hint` is the filter, `folder` the Browse folder.
	DBF_FLOAT,
	DBF_BOOL,
	DBF_INT,
	DBF_ENUM, // `hint` holds the values ("a|b").
	DBF_COLOR, // A ColorPickerButton; stored as "#rrggbb" ("#rrggbbaa" when see-through).
};

struct DbFieldSpec {
	int registry;
	const char *key;
	const char *label;
	DbFieldType type;
	const char *def;
	double min;
	double max;
	const char *hint;
	const char *folder;
};

static const DbFieldSpec DB_FIELDS[] = {
	{ StudioDatabasePage::REG_MUSIC, "name", TTRC("Name"), DBF_TEXT, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_MUSIC, "path", TTRC("File"), DBF_PATH, "", 0, 0, "*.ogg, *.mp3, *.wav", "res://music" },
	{ StudioDatabasePage::REG_MUSIC, "volume", TTRC("Volume"), DBF_FLOAT, "1", 0, 1, "", "" },
	{ StudioDatabasePage::REG_MUSIC, "loop", TTRC("Loop"), DBF_BOOL, "true", 0, 0, "", "" },
	{ StudioDatabasePage::REG_MUSIC, "loop_start", TTRC("Loop Start (s)"), DBF_FLOAT, "0", 0, 3600, "", "" },
	{ StudioDatabasePage::REG_MUSIC, "loop_end", TTRC("Loop End (s, 0: track end)"), DBF_FLOAT, "0", 0, 3600, "", "" },
	{ StudioDatabasePage::REG_MUSIC, "description", TTRC("Notes"), DBF_MULTILINE, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_SFX, "name", TTRC("Name"), DBF_TEXT, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_SFX, "path", TTRC("File"), DBF_PATH, "", 0, 0, "*.ogg, *.mp3, *.wav", "res://sfx" },
	{ StudioDatabasePage::REG_SFX, "volume", TTRC("Volume"), DBF_FLOAT, "1", 0, 1, "", "" },
	{ StudioDatabasePage::REG_SFX, "description", TTRC("Notes"), DBF_MULTILINE, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_SHADERS, "name", TTRC("Name"), DBF_TEXT, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_SHADERS, "path", TTRC("Shader"), DBF_PATH, "", 0, 0, "*.gdshader", "res://shaders" },
	{ StudioDatabasePage::REG_SHADERS, "params", TTRC("Parameters (name = value, one per line)"), DBF_MULTILINE, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_SHADERS, "description", TTRC("Notes"), DBF_MULTILINE, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_PROPS, "name", TTRC("Name"), DBF_TEXT, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_PROPS, "texture", TTRC("Texture"), DBF_PATH, "", 0, 0, "*.png", "res://props" },
	{ StudioDatabasePage::REG_PROPS, "display_name", TTRC("Display Name"), DBF_TEXT, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_PROPS, "npc_preset", TTRC("NPC Preset (optional)"), DBF_TEXT, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_PROPS, "scale", TTRC("Scale (scenes)"), DBF_FLOAT, "1", 0.1, 8, "", "" },
	{ StudioDatabasePage::REG_PROPS, "passable", TTRC("Passable"), DBF_BOOL, "false", 0, 0, "", "" },
	{ StudioDatabasePage::REG_PROPS, "description", TTRC("Notes"), DBF_MULTILINE, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_BALLOONS, "name", TTRC("Name"), DBF_TEXT, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_BALLOONS, "texture_path", TTRC("Texture"), DBF_PATH, "", 0, 0, "*.png, *.webp, *.svg", "res://balloons" },
	{ StudioDatabasePage::REG_BALLOONS, "mode", TTRC("Mode"), DBF_ENUM, "animated", 0, 0, "animated|static", "" },
	{ StudioDatabasePage::REG_BALLOONS, "hframes", TTRC("Columns (hframes)"), DBF_INT, "1", 1, 256, "", "" },
	{ StudioDatabasePage::REG_BALLOONS, "vframes", TTRC("Rows (vframes)"), DBF_INT, "1", 1, 256, "", "" },
	{ StudioDatabasePage::REG_BALLOONS, "frame_count", TTRC("Frame Count"), DBF_INT, "1", 1, 1024, "", "" },
	{ StudioDatabasePage::REG_BALLOONS, "fps", TTRC("Frames per Second"), DBF_FLOAT, "8", 0.1, 60, "", "" },
	{ StudioDatabasePage::REG_BALLOONS, "offset_y", TTRC("Height Above Head (m)"), DBF_FLOAT, "0.2", -5, 5, "", "" },
	{ StudioDatabasePage::REG_BALLOONS, "scale", TTRC("Scale"), DBF_FLOAT, "1", 0.1, 16, "", "" },
	{ StudioDatabasePage::REG_BALLOONS, "duration", TTRC("Duration (seconds)"), DBF_FLOAT, "1", 0.05, 60, "", "" },
	{ StudioDatabasePage::REG_BALLOONS, "description", TTRC("Notes"), DBF_MULTILINE, "", 0, 0, "", "" },
	// Dialogue boxes: an MZ-style square frame drawn 9-slice. No image: the code-drawn box.
	{ StudioDatabasePage::REG_DIALOGUE_BOXES, "name", TTRC("Name"), DBF_TEXT, "", 0, 0, "", "" },
	{ StudioDatabasePage::REG_DIALOGUE_BOXES, "image", TTRC("Frame Image"), DBF_PATH, "", 0, 0, "*.png, *.webp, *.svg", "res://dialogue_boxes" },
	{ StudioDatabasePage::REG_DIALOGUE_BOXES, "slice_top", TTRC("Slice Top (px)"), DBF_INT, "16", 0, 1024, "", "" },
	{ StudioDatabasePage::REG_DIALOGUE_BOXES, "slice_right", TTRC("Slice Right (px)"), DBF_INT, "16", 0, 1024, "", "" },
	{ StudioDatabasePage::REG_DIALOGUE_BOXES, "slice_bottom", TTRC("Slice Bottom (px)"), DBF_INT, "16", 0, 1024, "", "" },
	{ StudioDatabasePage::REG_DIALOGUE_BOXES, "slice_left", TTRC("Slice Left (px)"), DBF_INT, "16", 0, 1024, "", "" },
	{ StudioDatabasePage::REG_DIALOGUE_BOXES, "margin_top", TTRC("Padding Top (px)"), DBF_INT, "12", 0, 512, "", "" },
	{ StudioDatabasePage::REG_DIALOGUE_BOXES, "margin_right", TTRC("Padding Right (px)"), DBF_INT, "12", 0, 512, "", "" },
	{ StudioDatabasePage::REG_DIALOGUE_BOXES, "margin_bottom", TTRC("Padding Bottom (px)"), DBF_INT, "12", 0, 512, "", "" },
	{ StudioDatabasePage::REG_DIALOGUE_BOXES, "margin_left", TTRC("Padding Left (px)"), DBF_INT, "12", 0, 512, "", "" },
	{ StudioDatabasePage::REG_DIALOGUE_BOXES, "tint", TTRC("Tint"), DBF_COLOR, "#ffffff", 0, 0, "", "" },
};

static bool _db_is_generic(int p_registry) {
	return p_registry >= StudioDatabasePage::REG_MUSIC && p_registry < StudioDatabasePage::REG_MAX;
}

static Variant _db_field_default(const DbFieldSpec &p_spec) {
	switch (p_spec.type) {
		case DBF_FLOAT:
			return String(p_spec.def).to_float();
		case DBF_INT:
			return String(p_spec.def).to_int();
		case DBF_BOOL:
			return String(p_spec.def) == "true";
		default:
			return String(p_spec.def);
	}
}

static constexpr const char *DB_MOOD_EFFECTS[] = { "vignette", "fog", "dust", "rain", "color_grade", "glow" };
static constexpr const char *DB_MOOD_EFFECT_LABELS[] = { TTRC("Vignette"), TTRC("Fog"), TTRC("Dust"), TTRC("Rain"), TTRC("Color Grade"), TTRC("Glow") };

// Studio's built-in presets (the same values the Story tab started with). An amount of 0 is off.
struct DbBuiltinPreset {
	const char *id;
	float amounts[StudioDatabasePage::MOOD_EFFECT_COUNT];
};
static const DbBuiltinPreset DB_BUILTIN_PRESETS[] = {
	{ "neutral", { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f } },
	{ "warm_evening", { 0.35f, 0.0f, 0.3f, 0.0f, 0.6f, 0.4f } },
	{ "sterile_white", { 0.15f, 0.2f, 0.0f, 0.0f, 0.5f, 0.6f } },
	{ "cold_blizzard", { 0.5f, 0.6f, 0.5f, 0.0f, 0.7f, 0.2f } },
};

static String _db_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static bool _db_is_valid_id(const String &p_id) {
	return p_id.is_valid_ascii_identifier() && p_id == p_id.to_lower();
}

static bool _db_is_builtin(const String &p_id) {
	for (const DbBuiltinPreset &preset : DB_BUILTIN_PRESETS) {
		if (p_id == preset.id) {
			return true;
		}
	}
	return false;
}

// One preset row: {id, builtin, <effect>: {enabled, amount}}, from p_source where it has values.
static Dictionary _db_make_preset(const String &p_id, const Dictionary &p_source, const float *p_defaults) {
	Dictionary preset = p_source.duplicate(true);
	preset["id"] = p_id;
	preset["builtin"] = _db_is_builtin(p_id);
	for (int i = 0; i < StudioDatabasePage::MOOD_EFFECT_COUNT; i++) {
		const Variant value = p_source.get(DB_MOOD_EFFECTS[i], Variant());
		const Dictionary in = value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
		const float fallback = p_defaults ? p_defaults[i] : 0.0f;
		Dictionary effect;
		const Variant amount = in.get("amount", fallback);
		effect["amount"] = CLAMP((amount.get_type() == Variant::INT || amount.get_type() == Variant::FLOAT) ? double(amount) : double(fallback), 0.0, 1.0);
		const Variant enabled = in.get("enabled", fallback > 0.0f);
		effect["enabled"] = enabled.get_type() == Variant::BOOL ? bool(enabled) : fallback > 0.0f;
		preset[DB_MOOD_EFFECTS[i]] = effect;
	}
	return preset;
}

// ---------------------------------------------------------------------------
// Shared readers.

StudioDatabasePage::DataFile StudioDatabasePage::_file_of(int p_registry) {
	switch (p_registry) {
		case REG_FLAGS:
		case REG_COUNTERS:
			return FILE_FLAGS;
		case REG_ITEMS:
			return FILE_ITEMS;
		case REG_QUESTS:
			return FILE_QUESTS;
		case REG_MUSIC:
			return FILE_MUSIC;
		case REG_SFX:
			return FILE_SFX;
		case REG_SHADERS:
			return FILE_SHADERS;
		case REG_PROPS:
			return FILE_PROPS;
		case REG_BALLOONS:
			return FILE_BALLOONS;
		case REG_DIALOGUE_BOXES:
			return FILE_DIALOGUE_BOXES;
		default:
			return FILE_MOODS;
	}
}

int StudioDatabasePage::_registry_of_file(int p_file) {
	switch (p_file) {
		case FILE_ITEMS:
			return REG_ITEMS;
		case FILE_QUESTS:
			return REG_QUESTS;
		case FILE_MUSIC:
			return REG_MUSIC;
		case FILE_SFX:
			return REG_SFX;
		case FILE_SHADERS:
			return REG_SHADERS;
		case FILE_PROPS:
			return REG_PROPS;
		case FILE_BALLOONS:
			return REG_BALLOONS;
		case FILE_DIALOGUE_BOXES:
			return REG_DIALOGUE_BOXES;
		default:
			return -1;
	}
}

Dictionary StudioDatabasePage::_read_file(int p_file) {
	const String path = DB_FILE_PATHS[p_file];
	if (!FileAccess::exists(path)) {
		return Dictionary();
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return json->get_data();
}

PackedStringArray StudioDatabasePage::list_ids(Registry p_registry) {
	PackedStringArray ids;
	if (p_registry == REG_MOODS) {
		const Array presets = list_mood_presets();
		for (int i = 0; i < presets.size(); i++) {
			ids.push_back(_db_string(presets[i], "id"));
		}
		return ids;
	}
	const Dictionary data = _read_file(_file_of(p_registry));
	if (p_registry == REG_FLAGS || p_registry == REG_COUNTERS) {
		const Variant map = data.get(p_registry == REG_FLAGS ? "flags" : "counters", Variant());
		if (map.get_type() == Variant::DICTIONARY) {
			const Array keys = Dictionary(map).keys();
			for (int i = 0; i < keys.size(); i++) {
				ids.push_back(keys[i]);
			}
		}
		return ids;
	}
	const Variant list = data.get(DB_LIST_KEYS[_file_of(p_registry)], Variant());
	if (list.get_type() == Variant::ARRAY) {
		const Array rows = list;
		for (int i = 0; i < rows.size(); i++) {
			const String id = rows[i].get_type() == Variant::DICTIONARY ? _db_string(rows[i], "id") : String();
			if (!id.is_empty()) {
				ids.push_back(id);
			}
		}
	}
	return ids;
}

PackedStringArray StudioDatabasePage::list_quest_steps(const String &p_quest_id) {
	PackedStringArray steps;
	const Variant list = _read_file(FILE_QUESTS).get("quests", Variant());
	if (list.get_type() != Variant::ARRAY) {
		return steps;
	}
	const Array quests = list;
	for (int i = 0; i < quests.size(); i++) {
		if (quests[i].get_type() != Variant::DICTIONARY || _db_string(quests[i], "id") != p_quest_id) {
			continue;
		}
		const Variant step_list = Dictionary(quests[i]).get("steps", Variant());
		if (step_list.get_type() == Variant::ARRAY) {
			const Array rows = step_list;
			for (int s = 0; s < rows.size(); s++) {
				const String id = rows[s].get_type() == Variant::DICTIONARY ? _db_string(rows[s], "id") : String();
				if (!id.is_empty()) {
					steps.push_back(id);
				}
			}
		}
	}
	return steps;
}

Array StudioDatabasePage::list_mood_presets() {
	Array result;
	Dictionary from_file; // ID -> file row.
	Array custom;
	const Variant list = _read_file(FILE_MOODS).get("presets", Variant());
	if (list.get_type() == Variant::ARRAY) {
		const Array rows = list;
		for (int i = 0; i < rows.size(); i++) {
			const String id = rows[i].get_type() == Variant::DICTIONARY ? _db_string(rows[i], "id") : String();
			if (id.is_empty() || from_file.has(id)) {
				continue;
			}
			from_file[id] = rows[i];
			if (!_db_is_builtin(id)) {
				custom.push_back(id);
			}
		}
	}
	for (const DbBuiltinPreset &preset : DB_BUILTIN_PRESETS) {
		result.push_back(_db_make_preset(preset.id, from_file.get(preset.id, Dictionary()), preset.amounts));
	}
	for (int i = 0; i < custom.size(); i++) {
		result.push_back(_db_make_preset(custom[i], from_file[custom[i]], nullptr));
	}
	return result;
}

Array StudioDatabasePage::list_entries(Registry p_registry) {
	Array result;
	if (p_registry == REG_FLAGS || p_registry == REG_COUNTERS || p_registry == REG_MOODS) {
		return result;
	}
	const Variant list = _read_file(_file_of(p_registry)).get(DB_LIST_KEYS[_file_of(p_registry)], Variant());
	if (list.get_type() != Variant::ARRAY) {
		return result;
	}
	const Array rows = list;
	for (int i = 0; i < rows.size(); i++) {
		if (rows[i].get_type() == Variant::DICTIONARY && !_db_string(rows[i], "id").is_empty()) {
			result.push_back(rows[i]);
		}
	}
	return result;
}

Dictionary StudioDatabasePage::find_entry(Registry p_registry, const String &p_key, const String &p_value) {
	const Array rows = list_entries(p_registry);
	for (int i = 0; i < rows.size(); i++) {
		if (_db_string(rows[i], p_key) == p_value) {
			return rows[i];
		}
	}
	return Dictionary();
}

PackedStringArray StudioDatabasePage::list_referenced_paths() {
	PackedStringArray paths;
	const auto add = [&](Registry p_registry, const char *p_key) {
		const Array rows = list_entries(p_registry);
		for (int i = 0; i < rows.size(); i++) {
			const String path = _db_string(rows[i], p_key).strip_edges();
			if (!path.is_empty() && !paths.has(path)) {
				paths.push_back(path);
			}
		}
	};
	add(REG_ITEMS, "icon");
	add(REG_MUSIC, "path");
	add(REG_SFX, "path");
	add(REG_SHADERS, "path");
	add(REG_PROPS, "texture");
	add(REG_BALLOONS, "texture_path");
	add(REG_DIALOGUE_BOXES, "image");
	return paths;
}

Dictionary StudioDatabasePage::find_mood_preset(const String &p_id) {
	const Array presets = list_mood_presets();
	for (int i = 0; i < presets.size(); i++) {
		if (_db_string(presets[i], "id") == p_id) {
			return presets[i];
		}
	}
	return Dictionary();
}

// ---------------------------------------------------------------------------
// Helpers.

void StudioDatabasePage::_mark_edited(int p_registry) {
	file_dirty[_file_of(p_registry)] = true;
	_set_dirty(true);
}

void StudioDatabasePage::_set_dirty(bool p_dirty) {
	dirty = p_dirty;
	if (!dirty) {
		for (bool &file : file_dirty) {
			file = false;
		}
	}
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioDatabasePage::set_dirty_callback(const Callable &p_callback) {
	dirty_callback = p_callback;
	cutscenes_page->set_dirty_callback(p_callback);
	rm_systems->set_dirty_callback(p_callback);
}

bool StudioDatabasePage::has_unsaved_changes() const {
	return dirty || (cutscenes_page && cutscenes_page->has_unsaved_changes()) || (rm_systems && rm_systems->has_unsaved_changes());
}

void StudioDatabasePage::reveal_cutscenes() {
	sub_tabs->set_current_tab(sub_tabs->get_tab_idx_from_control(cutscenes_page));
}

void StudioDatabasePage::reveal_rm_systems() {
	const int index = sub_tabs->get_tab_idx_from_control(rm_systems);
	sub_tabs->set_tab_hidden(index, false);
	sub_tabs->set_current_tab(index);
}

// rm-studio only: RM Systems is listed when the project has RM data (or it holds unsaved edits).
void StudioDatabasePage::_update_rm_systems_tab() {
	const int index = sub_tabs->get_tab_idx_from_control(rm_systems);
	const bool show = StudioRmSystems::is_available() || rm_systems->has_unsaved_changes();
	if (!show && sub_tabs->get_current_tab() == index) {
		sub_tabs->set_current_tab(0); // Registries.
	}
	sub_tabs->set_tab_hidden(index, !show);
}

void StudioDatabasePage::set_open_prop_callback(const Callable &p_callback) {
	prop_library->set_open_callback(p_callback);
}

bool StudioDatabasePage::save_if_dirty(String &r_summary) {
	if (dirty) {
		if (!_save_database()) {
			sub_tabs->set_current_tab(0); // Registries.
			return false;
		}
		r_summary = status_label->get_text();
	}
	if (cutscenes_page->has_unsaved_changes()) {
		String video_summary;
		if (!cutscenes_page->save_if_dirty(video_summary)) {
			reveal_cutscenes();
			return false;
		}
		r_summary = r_summary.is_empty() ? video_summary : r_summary.get_slicec('\n', 0) + " " + video_summary.get_slicec('\n', 0);
	}
	if (rm_systems->has_unsaved_changes()) {
		String rm_summary;
		if (!rm_systems->save_if_dirty(rm_summary)) {
			reveal_rm_systems();
			return false;
		}
		r_summary = r_summary.is_empty() ? rm_summary : r_summary.get_slicec('\n', 0) + " " + rm_summary.get_slicec('\n', 0);
	}
	return true;
}

void StudioDatabasePage::_set_status(const String &p_text) {
	status_label->set_text(p_text);
}

Dictionary StudioDatabasePage::_get_entry() const {
	const Array &rows = entries[current_registry];
	return (current_entry >= 0 && current_entry < rows.size()) ? Dictionary(rows[current_entry]) : Dictionary();
}

Dictionary StudioDatabasePage::_get_step() const {
	const Array steps = _get_entry().get("steps", Array());
	return (current_step >= 0 && current_step < steps.size()) ? Dictionary(steps[current_step]) : Dictionary();
}

String StudioDatabasePage::_entry_label(int p_registry, const Dictionary &p_entry) const {
	const String id = _db_string(p_entry, "id");
	switch (p_registry) {
		case REG_FLAGS:
			return vformat("%s = %s", id, bool(p_entry.get("default", false)) ? "true" : "false");
		case REG_COUNTERS:
			return vformat("%s = %d", id, int(p_entry.get("default", 0)));
		case REG_ITEMS: {
			const String name = _db_string(p_entry, "name");
			return (name.is_empty() ? id : vformat("%s (%s)", id, name)) + (bool(p_entry.get("key_item", false)) ? String(" ") + TTR("[key item]") : String());
		}
		case REG_QUESTS:
			return vformat(TTR("%s: %s (%d steps)"), id, _db_string(p_entry, "title"), Array(p_entry.get("steps", Array())).size());
		case REG_MUSIC:
		case REG_SFX:
		case REG_SHADERS:
		case REG_PROPS:
		case REG_BALLOONS: {
			const String name = _db_string(p_entry, "name");
			const String file = _db_string(p_entry, p_registry == REG_PROPS ? "texture" : (p_registry == REG_BALLOONS ? "texture_path" : "path")).get_file();
			String label = name.is_empty() ? id : vformat("%s (%s)", id, name);
			if (!file.is_empty()) {
				label += "  - " + file;
			}
			if (p_registry == REG_MUSIC && bool(p_entry.get("loop", true)) && double(p_entry.get("loop_end", 0.0)) > 0) {
				label += " " + TTR("[loop points]");
			}
			return label;
		}
		case REG_DIALOGUE_BOXES: {
			const String name = _db_string(p_entry, "name");
			const String file = _db_string(p_entry, "image").strip_edges().get_file();
			String label = name.is_empty() ? id : vformat("%s (%s)", id, name);
			label += "  - " + (file.is_empty() ? TTR("code-drawn") : file);
			return _is_protected(p_registry, p_entry) ? label + " " + TTR("[built-in]") : label;
		}
		default:
			return bool(p_entry.get("builtin", false)) ? vformat(TTR("%s (built-in)"), id) : id;
	}
}

// <installment>_ch01_<kind>_<NN> (mood presets: <installment>_mood_<NN>), unused in that registry.
bool StudioDatabasePage::_is_protected(int p_registry, const Dictionary &p_entry) {
	if (p_registry == REG_MOODS) {
		return bool(p_entry.get("builtin", false));
	}
	return p_registry == REG_DIALOGUE_BOXES && _db_string(p_entry, "id").to_upper() == StudioDialogueBoxes::DEFAULT_ID;
}

// <installment>_ch01_<kind>_<NN> (mood presets: <installment>_mood_<NN>; dialogue boxes: BOX_<NN>), unused
// in that registry.
String StudioDatabasePage::_next_free_id(int p_registry) const {
	const String installment = installment_id.is_empty() ? String("story") : installment_id;
	const String prefix = p_registry == REG_DIALOGUE_BOXES ? String("BOX_") : ((p_registry == REG_MOODS || _db_is_generic(p_registry)) ? vformat("%s_%s_", installment, REGISTRY_ID_KINDS[p_registry]) : vformat("%s_ch01_%s_", installment, REGISTRY_ID_KINDS[p_registry]));
	for (int n = 1;; n++) {
		const String id = prefix + String::num_int64(n).pad_zeros(2);
		bool used = false;
		for (int i = 0; i < entries[p_registry].size() && !used; i++) {
			used = _db_string(entries[p_registry][i], "id") == id;
		}
		if (!used) {
			return id;
		}
	}
}

// ---------------------------------------------------------------------------
// Loading and saving.

void StudioDatabasePage::_load_all() {
	for (int f = 0; f < FILE_MAX; f++) {
		files[f] = _read_file(f);
	}
	PackedStringArray unreadable;
	for (int f = 0; f < FILE_MAX; f++) {
		if (FileAccess::exists(DB_FILE_PATHS[f]) && files[f].is_empty()) {
			unreadable.push_back(DB_FILE_PATHS[f]);
		}
	}

	// Flags and counters: id -> default maps, with descriptions and folders beside them.
	const Dictionary descriptions = files[FILE_FLAGS].get("descriptions", Dictionary());
	const Variant folders_value = files[FILE_FLAGS].get("folders", Dictionary());
	const Dictionary folders = folders_value.get_type() == Variant::DICTIONARY ? Dictionary(folders_value) : Dictionary();
	for (int r = REG_FLAGS; r <= REG_COUNTERS; r++) {
		entries[r] = Array();
		const char *key = r == REG_FLAGS ? "flags" : "counters";
		const Variant map_value = files[FILE_FLAGS].get(key, Dictionary());
		const Dictionary map = map_value.get_type() == Variant::DICTIONARY ? Dictionary(map_value) : Dictionary();
		const Variant notes_value = descriptions.get(key, Dictionary());
		const Dictionary notes = notes_value.get_type() == Variant::DICTIONARY ? Dictionary(notes_value) : Dictionary();
		const Variant folder_map_value = folders.get(key, Dictionary());
		const Dictionary folder_map = folder_map_value.get_type() == Variant::DICTIONARY ? Dictionary(folder_map_value) : Dictionary();
		const Array keys = map.keys();
		for (int i = 0; i < keys.size(); i++) {
			Dictionary row;
			row["id"] = String(keys[i]);
			const Variant value = map[keys[i]];
			if (r == REG_FLAGS) {
				row["default"] = value.get_type() == Variant::BOOL ? bool(value) : false;
			} else {
				row["default"] = (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? int(value) : 0;
			}
			row["description"] = _db_string(notes, keys[i]);
			const String folder = _db_string(folder_map, keys[i]);
			if (!folder.is_empty()) {
				row["folder"] = folder;
			}
			entries[r].push_back(row);
		}
	}

	// Items and quests: their file rows, with missing fields filled in. Unknown keys stay.
	for (int r = REG_ITEMS; r <= REG_QUESTS; r++) {
		entries[r] = Array();
		const Variant list = files[_file_of(r)].get(DB_LIST_KEYS[_file_of(r)], Array());
		const Array rows = list.get_type() == Variant::ARRAY ? Array(list) : Array();
		for (int i = 0; i < rows.size(); i++) {
			if (rows[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			Dictionary row = Dictionary(rows[i]).duplicate(true);
			row["id"] = _db_string(row, "id");
			row["description"] = _db_string(row, "description");
			if (r == REG_ITEMS) {
				row["name"] = _db_string(row, "name");
				row["icon"] = _db_string(row, "icon");
				row["key_item"] = row.get("key_item", false).get_type() == Variant::BOOL ? bool(row["key_item"]) : false;
			} else {
				row["title"] = _db_string(row, "title");
				Array steps;
				const Variant steps_in = row.get("steps", Array());
				const Array step_rows = steps_in.get_type() == Variant::ARRAY ? Array(steps_in) : Array();
				for (int s = 0; s < step_rows.size(); s++) {
					if (step_rows[s].get_type() == Variant::DICTIONARY) {
						Dictionary step = step_rows[s];
						step["id"] = _db_string(step, "id");
						step["text"] = _db_string(step, "text");
						steps.push_back(step);
					}
				}
				row["steps"] = steps;
			}
			entries[r].push_back(row);
		}
	}
	entries[REG_MOODS] = list_mood_presets();

	// Stage 4D Part 2: Music, SFX, Shaders and the Prop Library, with missing fields at their defaults.
	for (int r = REG_MUSIC; r < REG_MAX; r++) {
		entries[r] = Array();
		const Variant list = files[_file_of(r)].get(DB_LIST_KEYS[_file_of(r)], Array());
		const Array rows = list.get_type() == Variant::ARRAY ? Array(list) : Array();
		for (int i = 0; i < rows.size(); i++) {
			if (rows[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			Dictionary row = Dictionary(rows[i]).duplicate(true);
			row["id"] = _db_string(row, "id");
			for (const DbFieldSpec &spec : DB_FIELDS) {
				if (spec.registry == r && !row.has(spec.key)) {
					row[spec.key] = _db_field_default(spec);
				}
			}
			entries[r].push_back(row);
		}
	}
	// The built-in DEFAULT dialogue box is always listed first, even before dialogue_boxes.json exists.
	{
		Array &boxes = entries[REG_DIALOGUE_BOXES];
		int default_index = -1;
		for (int i = 0; i < boxes.size() && default_index < 0; i++) {
			if (_is_protected(REG_DIALOGUE_BOXES, boxes[i])) {
				default_index = i;
			}
		}
		if (default_index < 0) {
			boxes.insert(0, StudioDialogueBoxes::make_default_row());
		} else if (default_index > 0) {
			const Variant row = boxes[default_index];
			boxes.remove_at(default_index);
			boxes.insert(0, row);
		}
	}

	loaded = true;
	_set_dirty(false);
	_rebuild_entry_list();
	_select_entry(entries[current_registry].is_empty() ? -1 : 0);
	_set_status(unreadable.is_empty() ? TTR("Loaded the Database from res://data.") : vformat(TTR("Can't read %s. Fix the file, or saving here replaces it."), String(", ").join(unreadable)));
}

bool StudioDatabasePage::_write_file(int p_file, const Dictionary &p_data) {
	if (!DirAccess::dir_exists_absolute(DATA_DIR)) {
		DirAccess::make_dir_recursive_absolute(DATA_DIR);
	}
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(DB_FILE_PATHS[p_file], FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(p_data, "\t", false) + "\n")) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), DB_FILE_PATHS[p_file], file.is_null() ? err : ERR_FILE_CANT_WRITE));
		return false;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(DB_FILE_PATHS[p_file]);
	}
	return true;
}

bool StudioDatabasePage::_save_database() {
	if (!loaded) {
		return false;
	}
	// Validate every registry that's about to be written.
	PackedStringArray problems;
	for (int r = 0; r < REG_MAX; r++) {
		if (!file_dirty[_file_of(r)]) {
			continue;
		}
		PackedStringArray seen;
		for (int i = 0; i < entries[r].size(); i++) {
			const Dictionary row = entries[r][i];
			const String id = _db_string(row, "id");
			if (r == REG_DIALOGUE_BOXES) {
				if (!StudioDialogueBoxes::is_valid_id(id)) {
					problems.push_back(vformat(TTR("%s %d: \"%s\" isn't a valid box ID. Use UPPERCASE letters, digits and _, and don't start with a digit."), TTRGET(REGISTRY_TITLES[r]), i + 1, id));
				} else if (seen.has(id)) {
					problems.push_back(vformat(TTR("%s %d: the ID \"%s\" is used more than once."), TTRGET(REGISTRY_TITLES[r]), i + 1, id));
				}
				seen.push_back(id);
				continue;
			}
			if (!_db_is_valid_id(id)) {
				problems.push_back(vformat(TTR("%s %d: \"%s\" isn't a valid ID. Use lowercase letters, digits and _, and don't start with a digit."), TTRGET(REGISTRY_TITLES[r]), i + 1, id));
			} else if (seen.has(id)) {
				problems.push_back(vformat(TTR("%s %d: the ID \"%s\" is used more than once."), TTRGET(REGISTRY_TITLES[r]), i + 1, id));
			}
			seen.push_back(id);
			if (r == REG_QUESTS) {
				PackedStringArray step_ids;
				const Array steps = row.get("steps", Array());
				for (int s = 0; s < steps.size(); s++) {
					const String step_id = _db_string(steps[s], "id");
					if (!_db_is_valid_id(step_id)) {
						problems.push_back(vformat(TTR("Quest %s, step %d: \"%s\" isn't a valid step ID."), id, s + 1, step_id));
					} else if (step_ids.has(step_id)) {
						problems.push_back(vformat(TTR("Quest %s: the step ID \"%s\" is used more than once."), id, step_id));
					}
					step_ids.push_back(step_id);
				}
			}
		}
	}
	if (!problems.is_empty()) {
		EditorNode::get_singleton()->show_warning(String("\n").join(problems), TTR("Database Not Saved"));
		return false;
	}

	PackedStringArray saved;
	for (int f = 0; f < FILE_MAX; f++) {
		if (!file_dirty[f]) {
			continue;
		}
		Dictionary data = files[f].duplicate(true);
		data["schema_version"] = int(data.get("schema_version", DB_SCHEMA_VERSION));
		if (f == FILE_FLAGS) {
			Dictionary descriptions = data.get("descriptions", Dictionary());
			Dictionary folders;
			bool any_folder = false;
			for (int r = REG_FLAGS; r <= REG_COUNTERS; r++) {
				Dictionary map;
				Dictionary notes;
				Dictionary folder_map;
				for (int i = 0; i < entries[r].size(); i++) {
					const Dictionary row = entries[r][i];
					map[row["id"]] = row["default"];
					if (!_db_string(row, "description").is_empty()) {
						notes[row["id"]] = row["description"];
					}
					if (!_db_string(row, "folder").is_empty()) {
						folder_map[row["id"]] = row["folder"];
						any_folder = true;
					}
				}
				data[r == REG_FLAGS ? "flags" : "counters"] = map;
				descriptions[r == REG_FLAGS ? "flags" : "counters"] = notes;
				folders[r == REG_FLAGS ? "flags" : "counters"] = folder_map;
			}
			data["descriptions"] = descriptions;
			// Folders sit beside descriptions: {"flags": {id: folder}, "counters": {id: folder}}.
			if (any_folder) {
				data["folders"] = folders;
			} else {
				data.erase("folders");
			}
		} else if (f == FILE_MOODS) {
			Array presets;
			for (int i = 0; i < entries[REG_MOODS].size(); i++) {
				Dictionary preset = Dictionary(entries[REG_MOODS][i]).duplicate(true);
				preset["builtin"] = _db_is_builtin(_db_string(preset, "id"));
				presets.push_back(preset);
			}
			data["presets"] = presets;
		} else {
			data[DB_LIST_KEYS[f]] = entries[_registry_of_file(f)].duplicate(true);
		}
		if (!_write_file(f, data)) {
			return false;
		}
		files[f] = data;
		file_dirty[f] = false;
		saved.push_back(DB_FILE_PATHS[f]);
	}
	_set_dirty(false);
	_set_status(vformat(TTR("Saved %s."), String(", ").join(saved)));
	return true;
}

// ---------------------------------------------------------------------------
// Lists.

void StudioDatabasePage::_registry_selected(int p_index) {
	current_registry = CLAMP(p_index, 0, REG_MAX - 1);
	entries_heading->set_text(TTRGET(REGISTRY_TITLES[current_registry]));
	entry_tree->set_list_key(String("database_") + REGISTRY_ID_KINDS[current_registry]);
	_rebuild_entry_list();
	_select_entry(entries[current_registry].is_empty() ? -1 : 0);
}

void StudioDatabasePage::_rebuild_entry_list() {
	Array list;
	for (int i = 0; i < entries[current_registry].size(); i++) {
		const Dictionary row = entries[current_registry][i];
		Dictionary entry;
		entry["label"] = _entry_label(current_registry, row);
		entry["key"] = vformat("%d:%s", i, _db_string(row, "id")); // Row and ID: a stale menu target matches nothing.
		entry["folder"] = _db_string(row, "folder");
		entry["created"] = StudioFolders::get_created(row, i); // File order when a row has no "created".
		list.push_back(entry);
	}
	entry_tree->set_entries(list);
}

// Moving sets each row's "folder" (saved with Save All).
static bool _db_has_id(const Array &p_rows, const String &p_id) {
	for (int i = 0; i < p_rows.size(); i++) {
		if (p_rows[i].get_type() == Variant::DICTIONARY && _db_string(p_rows[i], "id") == p_id) {
			return true;
		}
	}
	return false;
}

// Copies each entry to <id>_copy (_copy_2, ...) at the end of the list. A copied mood preset is never
// built in. Saved with Save All.
void StudioDatabasePage::_duplicate_entries(const PackedInt32Array &p_indices) {
	Array &rows = entries[current_registry];
	int last = -1;
	for (int index : p_indices) {
		if (index < 0 || index >= rows.size() || rows[index].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary copy = Dictionary(rows[index]).duplicate(true);
		const String base = _db_string(copy, "id") + (current_registry == REG_DIALOGUE_BOXES ? "_COPY" : "_copy");
		String id = base;
		for (int n = 2; _db_has_id(rows, id); n++) {
			id = base + "_" + itos(n);
		}
		copy["id"] = id;
		copy.erase("builtin");
		if (current_registry != REG_FLAGS && current_registry != REG_COUNTERS) {
			copy["created"] = StudioFolders::now(); // Switches and Variables sort by list order instead.
		}
		rows.push_back(copy);
		last = rows.size() - 1;
	}
	if (last < 0) {
		return;
	}
	_rebuild_entry_list();
	_select_entry(last);
	_mark_edited(current_registry);
}

// Removes the entries (built-in mood presets stay). Saved with Save All.
void StudioDatabasePage::_delete_entries(const PackedInt32Array &p_indices) {
	Array &rows = entries[current_registry];
	PackedInt32Array sorted = p_indices;
	sorted.sort();
	int removed = 0;
	int kept = 0;
	int first = rows.size();
	for (int i = sorted.size() - 1; i >= 0; i--) {
		const int index = sorted[i];
		if (index < 0 || index >= rows.size()) {
			continue;
		}
		if (rows[index].get_type() == Variant::DICTIONARY && _is_protected(current_registry, rows[index])) {
			kept++;
			continue;
		}
		rows.remove_at(index);
		removed++;
		first = MIN(first, index);
	}
	if (removed == 0 && kept == 0) {
		return;
	}
	_rebuild_entry_list();
	_select_entry(rows.is_empty() ? -1 : CLAMP(first, 0, rows.size() - 1));
	if (removed > 0) {
		_mark_edited(current_registry);
	}
	if (kept > 0) {
		_set_status(current_registry == REG_DIALOGUE_BOXES ? TTR("The built-in DEFAULT box can't be deleted and was kept. Use Reset to Code-Drawn Default instead.") : vformat(TTR("%d built-in mood preset(s) can't be deleted and were kept. Adjust their effects instead."), kept));
	}
}

void StudioDatabasePage::_move_entries(const PackedInt32Array &p_indices, const String &p_folder) {
	int moved = 0;
	for (int index : p_indices) {
		if (index < 0 || index >= entries[current_registry].size()) {
			continue;
		}
		Dictionary row = entries[current_registry][index];
		if (p_folder.is_empty()) {
			row.erase("folder");
		} else {
			row["folder"] = p_folder;
		}
		moved++;
	}
	if (moved == 0) {
		return;
	}
	_mark_edited(current_registry);
	_rebuild_entry_list();
	entry_tree->select_index(current_entry);
	_set_status(p_folder.is_empty() ? vformat(TTR("Moved %d entries out of their folder. Save All (Ctrl+S) keeps it."), moved) : vformat(TTR("Moved %d entries to %s. Save All (Ctrl+S) keeps it."), moved, p_folder));
}

void StudioDatabasePage::_select_entry(int p_index) {
	current_entry = (p_index >= 0 && p_index < entries[current_registry].size()) ? p_index : -1;
	entry_tree->select_index(current_entry);
	current_step = -1;
	_fill_fields();
}

void StudioDatabasePage::_entry_selected(int p_index) {
	_select_entry(p_index);
}

void StudioDatabasePage::_fill_fields() {
	const Dictionary entry = _get_entry();
	for (int r = 0; r < REG_MAX; r++) {
		field_boxes[r]->set_visible(r == current_registry && !entry.is_empty());
	}
	if (preview_player && (current_registry != REG_MUSIC && current_registry != REG_SFX)) {
		_preview_stop();
	}
	const bool builtin = _is_protected(current_registry, entry);
	delete_button->set_disabled(entry.is_empty() || builtin);
	insert_button->set_disabled(!loaded);
	if (entry.is_empty()) {
		return;
	}
	updating = true;
	id_edits[current_registry]->set_text(entry.get("id", String()));
	id_edits[current_registry]->set_editable(!builtin); // Built-in presets can't be renamed.
	switch (current_registry) {
		case REG_FLAGS:
			flag_default_check->set_pressed_no_signal(entry.get("default", false));
			flag_description_edit->set_text(entry.get("description", String()));
			break;
		case REG_COUNTERS:
			counter_default_spin->set_value_no_signal(entry.get("default", 0));
			counter_description_edit->set_text(entry.get("description", String()));
			break;
		case REG_ITEMS:
			item_name_edit->set_text(entry.get("name", String()));
			item_icon_edit->set_text(entry.get("icon", String()));
			item_description_edit->set_text(entry.get("description", String()));
			item_key_check->set_pressed_no_signal(entry.get("key_item", false));
			_update_icon_preview();
			break;
		case REG_QUESTS:
			quest_title_edit->set_text(entry.get("title", String()));
			quest_description_edit->set_text(entry.get("description", String()));
			_rebuild_step_list();
			_select_step(current_step);
			break;
		case REG_MOODS:
			mood_builtin_label->set_visible(builtin);
			for (int i = 0; i < MOOD_EFFECT_COUNT; i++) {
				const Dictionary effect = entry.get(DB_MOOD_EFFECTS[i], Dictionary());
				mood_checks[i]->set_pressed_no_signal(effect.get("enabled", false));
				mood_spins[i]->set_value_no_signal(effect.get("amount", 0.0));
			}
			break;
		default:
			for (int f = 0; f < generic_fields.size(); f++) {
				const DbFieldSpec &spec = DB_FIELDS[f];
				Control *widget = generic_fields[f];
				if (spec.registry != current_registry || !widget) {
					continue;
				}
				const Variant value = entry.get(spec.key, _db_field_default(spec));
				if (LineEdit *edit = Object::cast_to<LineEdit>(widget)) {
					edit->set_text(value.get_type() == Variant::STRING ? String(value) : String());
				} else if (ColorPickerButton *picker = Object::cast_to<ColorPickerButton>(widget)) {
					const String html = value.get_type() == Variant::STRING ? String(value) : String(spec.def);
					picker->set_pick_color(Color::html_is_valid(html) ? Color::html(html) : Color::html(spec.def));
				} else if (OptionButton *option = Object::cast_to<OptionButton>(widget)) {
					// Before CheckBox: an OptionButton is a Button too.
					const PackedStringArray choices = String(spec.hint).split("|");
					option->select(MAX(0, choices.find(value.get_type() == Variant::STRING ? String(value) : String(spec.def))));
				} else if (TextEdit *text = Object::cast_to<TextEdit>(widget)) {
					text->set_text(value.get_type() == Variant::STRING ? String(value) : String());
				} else if (SpinBox *spin = Object::cast_to<SpinBox>(widget)) {
					spin->set_value_no_signal((value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : String(spec.def).to_float());
				} else if (CheckBox *check = Object::cast_to<CheckBox>(widget)) {
					check->set_pressed_no_signal(value.get_type() == Variant::BOOL ? bool(value) : String(spec.def) == "true");
				}
			}
			if (current_registry == REG_DIALOGUE_BOXES) {
				_update_box_preview();
			}
			break;
	}
	updating = false;
}

void StudioDatabasePage::_insert_pressed() {
	if (!loaded) {
		return;
	}
	Dictionary row;
	row["id"] = _next_free_id(current_registry);
	row["description"] = "";
	const int64_t created = StudioFolders::now(); // For the Most Recent sort; Switches and Variables use file order.
	switch (current_registry) {
		case REG_FLAGS:
			row["default"] = false;
			break;
		case REG_COUNTERS:
			row["default"] = 0;
			break;
		case REG_ITEMS:
			row["name"] = "";
			row["icon"] = "";
			row["key_item"] = false;
			break;
		case REG_QUESTS:
			row["title"] = TTR("New Quest");
			row["steps"] = Array();
			break;
		case REG_MOODS:
			row.erase("description");
			row = _db_make_preset(row["id"], Dictionary(), nullptr);
			break;
		default:
			for (const DbFieldSpec &spec : DB_FIELDS) {
				if (spec.registry == current_registry) {
					row[spec.key] = _db_field_default(spec);
				}
			}
			break;
	}
	if (current_registry >= REG_ITEMS) {
		row["created"] = created;
	}
	entries[current_registry].push_back(row);
	_rebuild_entry_list();
	_select_entry(entries[current_registry].size() - 1);
	_mark_edited(current_registry);
	id_edits[current_registry]->grab_focus();
	id_edits[current_registry]->select_all();
}

void StudioDatabasePage::_delete_pressed() {
	const Dictionary entry = _get_entry();
	if (entry.is_empty()) {
		return;
	}
	if (_is_protected(current_registry, entry)) {
		_set_status(current_registry == REG_DIALOGUE_BOXES ? TTR("The built-in DEFAULT box can't be deleted. Use Reset to Code-Drawn Default instead.") : TTR("Built-in mood presets can't be deleted. Adjust their effects instead."));
		return;
	}
	delete_target = DELETE_ENTRY;
	delete_dialog->set_text(vformat(TTR("Delete %s \"%s\"? Events and scenes that use it keep its ID as text."), TTRGET(REGISTRY_TITLES[current_registry]), _db_string(entry, "id")));
	delete_dialog->popup_centered();
}

void StudioDatabasePage::_delete_confirmed() {
	if (delete_target == DELETE_STEP) {
		Array steps = _get_entry().get("steps", Array());
		if (current_step >= 0 && current_step < steps.size()) {
			steps.remove_at(current_step);
			_rebuild_step_list();
			_select_step(MIN(current_step, steps.size() - 1));
			entry_tree->set_entry_label(current_entry, _entry_label(current_registry, _get_entry()));
			_mark_edited(current_registry);
		}
		return;
	}
	if (current_entry < 0 || current_entry >= entries[current_registry].size()) {
		return;
	}
	const int index = current_entry;
	entries[current_registry].remove_at(index);
	_rebuild_entry_list();
	_select_entry(MIN(index, entries[current_registry].size() - 1));
	_mark_edited(current_registry);
}

// Delete asks before removing the selected entry.
void StudioDatabasePage::_entry_list_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->get_keycode() == Key::KEY_DELETE && current_entry >= 0) {
		_delete_pressed();
		entry_tree->get_tree_control()->accept_event();
	}
}

// ---------------------------------------------------------------------------
// Fields. Every change writes straight into the selected row.

void StudioDatabasePage::_id_changed(const String &p_text) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty() || _is_protected(current_registry, entry)) {
		return;
	}
	// Dialogue box IDs are uppercase (`& THOUGHT`); a typed "thought" is stored as THOUGHT.
	const String id = current_registry == REG_DIALOGUE_BOXES ? p_text.strip_edges().to_upper() : p_text.strip_edges();
	if (current_registry == REG_DIALOGUE_BOXES && id == StudioDialogueBoxes::DEFAULT_ID) {
		_set_status(TTR("DEFAULT is the built-in box's ID. Pick another one."));
		return;
	}
	entry["id"] = id;
	entry_tree->set_entry_label(current_entry, _entry_label(current_registry, entry));
	_mark_edited(current_registry);
}

void StudioDatabasePage::_text_changed(const String &p_text, const String &p_key) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty()) {
		return;
	}
	entry[p_key] = p_key == "icon" ? p_text.strip_edges() : p_text;
	entry_tree->set_entry_label(current_entry, _entry_label(current_registry, entry));
	if (p_key == "icon") {
		_update_icon_preview();
	}
	_mark_edited(current_registry);
}

void StudioDatabasePage::_text_edit_changed(TextEdit *p_edit, const String &p_key) {
	_text_changed(p_edit->get_text(), p_key);
}

void StudioDatabasePage::_toggled(bool p_pressed, const String &p_key) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty()) {
		return;
	}
	entry[p_key] = p_pressed;
	entry_tree->set_entry_label(current_entry, _entry_label(current_registry, entry));
	_mark_edited(current_registry);
}

void StudioDatabasePage::_value_changed(double p_value, const String &p_key) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty()) {
		return;
	}
	entry[p_key] = int(p_value);
	entry_tree->set_entry_label(current_entry, _entry_label(current_registry, entry));
	_mark_edited(current_registry);
}

void StudioDatabasePage::_browse_icon() {
	const String current = item_icon_edit->get_text().strip_edges();
	icon_dialog->set_current_dir(current.is_empty() ? String("res://") : current.get_base_dir());
	icon_dialog->popup_file_dialog();
}

void StudioDatabasePage::_icon_selected(const String &p_path) {
	item_icon_edit->set_text(p_path);
	_text_changed(p_path, "icon");
}

void StudioDatabasePage::_update_icon_preview() {
	const String path = item_icon_edit->get_text().strip_edges();
	Ref<Texture2D> texture;
	if (!path.is_empty() && ResourceLoader::exists(path, "Texture2D")) {
		texture = ResourceLoader::load(path, "Texture2D");
	}
	item_icon_preview->set_texture(texture);
}

// ---------------------------------------------------------------------------
// Quest steps, in order.

void StudioDatabasePage::_rebuild_step_list() {
	step_list->clear();
	const Array steps = _get_entry().get("steps", Array());
	for (int i = 0; i < steps.size(); i++) {
		const Dictionary step = steps[i];
		const String text = _db_string(step, "text");
		step_list->add_item(vformat("%d. %s%s", i + 1, _db_string(step, "id"), text.is_empty() ? String() : " - " + text));
	}
}

void StudioDatabasePage::_select_step(int p_index) {
	const int count = Array(_get_entry().get("steps", Array())).size();
	current_step = (p_index >= 0 && p_index < count) ? p_index : -1;
	if (current_step >= 0) {
		step_list->select(current_step);
	} else {
		step_list->deselect_all();
	}
	step_fields->set_visible(current_step >= 0);
	remove_step_button->set_disabled(current_step < 0);
	step_up_button->set_disabled(current_step <= 0);
	step_down_button->set_disabled(current_step < 0 || current_step >= count - 1);
	const Dictionary step = _get_step();
	const bool was_updating = updating;
	updating = true;
	step_id_edit->set_text(step.get("id", String()));
	step_text_edit->set_text(step.get("text", String()));
	updating = was_updating;
}

void StudioDatabasePage::_step_selected(int p_index) {
	_select_step(p_index);
}

void StudioDatabasePage::_add_step() {
	Dictionary entry = _get_entry();
	if (entry.is_empty()) {
		return;
	}
	Array steps = entry.get("steps", Array());
	Dictionary step;
	step["id"] = vformat("step_%d", steps.size() + 1);
	step["text"] = "";
	steps.push_back(step);
	entry["steps"] = steps;
	_rebuild_step_list();
	_select_step(steps.size() - 1);
	entry_tree->set_entry_label(current_entry, _entry_label(current_registry, entry));
	_mark_edited(current_registry);
}

void StudioDatabasePage::_remove_step_pressed() {
	const Dictionary step = _get_step();
	if (step.is_empty()) {
		return;
	}
	delete_target = DELETE_STEP;
	delete_dialog->set_text(vformat(TTR("Remove the step \"%s\"?"), _db_string(step, "id")));
	delete_dialog->popup_centered();
}

void StudioDatabasePage::_move_step(int p_direction) {
	Array steps = _get_entry().get("steps", Array());
	const int target = current_step + p_direction;
	if (current_step < 0 || target < 0 || target >= steps.size()) {
		return;
	}
	const Variant moved = steps[current_step];
	steps[current_step] = steps[target];
	steps[target] = moved;
	_rebuild_step_list();
	_select_step(target);
	_mark_edited(current_registry);
}

void StudioDatabasePage::_step_text_changed(const String &p_text, const String &p_key) {
	Dictionary step = _get_step();
	if (updating || step.is_empty()) {
		return;
	}
	step[p_key] = p_key == "id" ? p_text.strip_edges() : p_text;
	const String text = _db_string(step, "text");
	step_list->set_item_text(current_step, vformat("%d. %s%s", current_step + 1, _db_string(step, "id"), text.is_empty() ? String() : " - " + text));
	_mark_edited(current_registry);
}

// ---------------------------------------------------------------------------
// Mood presets.

void StudioDatabasePage::_mood_toggled(bool p_pressed, int p_effect) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty()) {
		return;
	}
	Dictionary effect = entry.get(DB_MOOD_EFFECTS[p_effect], Dictionary());
	effect["enabled"] = p_pressed;
	entry[DB_MOOD_EFFECTS[p_effect]] = effect;
	_mark_edited(current_registry);
}

void StudioDatabasePage::_mood_amount_changed(double p_value, int p_effect) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty()) {
		return;
	}
	Dictionary effect = entry.get(DB_MOOD_EFFECTS[p_effect], Dictionary());
	effect["amount"] = p_value;
	entry[DB_MOOD_EFFECTS[p_effect]] = effect;
	_mark_edited(current_registry);
}

// ---------------------------------------------------------------------------
// Generic fields (Stage 4D Part 2): Music, SFX, Custom Shaders and the Prop Library.

void StudioDatabasePage::_generic_text_changed(const String &p_text, int p_field) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty() || p_field < 0 || p_field >= int(std_size(DB_FIELDS))) {
		return;
	}
	const DbFieldSpec &spec = DB_FIELDS[p_field];
	entry[spec.key] = spec.type == DBF_PATH ? p_text.strip_edges() : p_text;
	entry_tree->set_entry_label(current_entry, _entry_label(current_registry, entry));
	_mark_edited(current_registry);
	if (current_registry == REG_DIALOGUE_BOXES) {
		_update_box_preview();
	}
}

void StudioDatabasePage::_generic_text_edit_changed(int p_field) {
	TextEdit *text = p_field >= 0 && p_field < generic_fields.size() ? Object::cast_to<TextEdit>(generic_fields[p_field]) : nullptr;
	if (text) {
		_generic_text_changed(text->get_text(), p_field);
	}
}

void StudioDatabasePage::_generic_toggled(bool p_pressed, int p_field) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty() || p_field < 0 || p_field >= int(std_size(DB_FIELDS))) {
		return;
	}
	entry[DB_FIELDS[p_field].key] = p_pressed;
	entry_tree->set_entry_label(current_entry, _entry_label(current_registry, entry));
	_mark_edited(current_registry);
}

void StudioDatabasePage::_generic_value_changed(double p_value, int p_field) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty() || p_field < 0 || p_field >= int(std_size(DB_FIELDS))) {
		return;
	}
	if (DB_FIELDS[p_field].type == DBF_INT) {
		entry[DB_FIELDS[p_field].key] = int(p_value);
	} else {
		entry[DB_FIELDS[p_field].key] = p_value;
	}
	entry_tree->set_entry_label(current_entry, _entry_label(current_registry, entry));
	_mark_edited(current_registry);
	if (current_registry == REG_DIALOGUE_BOXES) {
		_update_box_preview();
	}
}

void StudioDatabasePage::_generic_color_changed(const Color &p_color, int p_field) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty() || p_field < 0 || p_field >= int(std_size(DB_FIELDS))) {
		return;
	}
	entry[DB_FIELDS[p_field].key] = "#" + p_color.to_html(p_color.a < 1.0);
	_mark_edited(current_registry);
	if (current_registry == REG_DIALOGUE_BOXES) {
		_update_box_preview();
	}
}

void StudioDatabasePage::_generic_option_selected(int p_index, int p_field) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty() || p_field < 0 || p_field >= int(std_size(DB_FIELDS))) {
		return;
	}
	const PackedStringArray choices = String(DB_FIELDS[p_field].hint).split("|");
	if (p_index >= 0 && p_index < choices.size()) {
		entry[DB_FIELDS[p_field].key] = choices[p_index];
		_mark_edited(current_registry);
	}
}

void StudioDatabasePage::_generic_browse(int p_field) {
	if (p_field < 0 || p_field >= generic_fields.size() || !path_dialog) {
		return;
	}
	path_dialog_field = p_field;
	const DbFieldSpec &spec = DB_FIELDS[p_field];
	path_dialog->clear_filters();
	path_dialog->add_filter(spec.hint);
	LineEdit *edit = Object::cast_to<LineEdit>(generic_fields[p_field]);
	const String current = edit ? edit->get_text().strip_edges() : String();
	const String folder = DirAccess::dir_exists_absolute(spec.folder) ? String(spec.folder) : String("res://");
	path_dialog->set_current_dir(current.is_empty() ? folder : current.get_base_dir());
	path_dialog->popup_file_dialog();
}

void StudioDatabasePage::_generic_path_selected(const String &p_path) {
	if (path_dialog_field < 0 || path_dialog_field >= generic_fields.size()) {
		return;
	}
	LineEdit *edit = Object::cast_to<LineEdit>(generic_fields[path_dialog_field]);
	if (edit) {
		edit->set_text(p_path);
	}
	_generic_text_changed(p_path, path_dialog_field);
}

// Plays the selected Music or SFX entry at its volume (from the loop start when asked).
void StudioDatabasePage::_preview_play(bool p_from_loop_start) {
	const Dictionary entry = _get_entry();
	const String path = _db_string(entry, "path").strip_edges();
	if (entry.is_empty() || path.is_empty()) {
		preview_label->set_text(TTR("Pick a file first."));
		return;
	}
	Ref<AudioStream> stream;
	if (ResourceLoader::exists(path, "AudioStream")) {
		stream = ResourceLoader::load(path, "AudioStream");
	}
	if (stream.is_null()) {
		preview_label->set_text(vformat(TTR("Can't load %s."), path));
		return;
	}
	const double volume = CLAMP(double(entry.get("volume", 1.0)), 0.0, 1.0);
	preview_player->set_stream(stream);
	preview_player->set_volume_db(Math::linear_to_db(MAX(0.0001, volume)));
	const double from = p_from_loop_start ? MAX(0.0, double(entry.get("loop_start", 0.0))) : 0.0;
	preview_player->play(from);
	preview_label->set_text(vformat(TTR("Playing %s from %ss (%s long)."), path.get_file(), String::num(from, 2), String::num(stream->get_length(), 2)));
}

void StudioDatabasePage::_preview_stop() {
	if (preview_player && preview_player->is_playing()) {
		preview_player->stop();
	}
	if (preview_label) {
		preview_label->set_text(String());
	}
}

// ---------------------------------------------------------------------------
// Dialogue Boxes: the live preview stage (see STUDIO_SPEC.md, "Dialogue boxes").

// Draws the selected box as the Dialogue tab does: its 9-slice frame, or the code-drawn box without an image.
void StudioDatabasePage::_update_box_preview() {
	if (!box_preview_panel) {
		return;
	}
	const Dictionary entry = current_registry == REG_DIALOGUE_BOXES ? _get_entry() : Dictionary();
	const String image = _db_string(entry, "image").strip_edges();
	const Ref<StyleBox> style = StudioDialogueBoxes::make_style(entry, box_preview_default, EDSCALE);
	box_preview_panel->add_theme_style_override(SceneStringName(panel), style);
	if (image.is_empty()) {
		box_hint_label->set_text(TTR("No frame image: the code-drawn box is used, and Slice, Padding and Tint are ignored until an image is set."));
	} else if (style == box_preview_default) {
		box_hint_label->set_text(vformat(TTR("Can't load %s: the code-drawn box is shown instead."), image));
	} else {
		box_hint_label->set_text(TTR("Slices are image pixels: the corners keep their size and the edges stretch. Padding is game pixels between the frame and the text."));
	}
	box_reset_button->set_visible(_is_protected(REG_DIALOGUE_BOXES, entry));
}

// The built-in DEFAULT back to the code-drawn box (no image, default slices, padding and tint).
void StudioDatabasePage::_box_reset_pressed() {
	Dictionary entry = _get_entry();
	if (current_registry != REG_DIALOGUE_BOXES || !_is_protected(current_registry, entry)) {
		return;
	}
	const Dictionary defaults = StudioDialogueBoxes::make_default_row();
	const Array keys = defaults.keys();
	for (int i = 0; i < keys.size(); i++) {
		entry[keys[i]] = defaults[keys[i]];
	}
	_fill_fields();
	entry_tree->set_entry_label(current_entry, _entry_label(current_registry, entry));
	_mark_edited(current_registry);
	_set_status(TTR("DEFAULT uses the code-drawn box again. Save All (Ctrl+S) keeps it."));
}

void StudioDatabasePage::_box_width_changed(double p_width) {
	box_preview_fill = false;
	box_preview_panel->set_h_size_flags(SIZE_SHRINK_BEGIN);
	box_preview_panel->set_custom_minimum_size(Size2(real_t(p_width) * EDSCALE, 0));
}

void StudioDatabasePage::_box_width_preset(int p_width) {
	if (p_width <= 0) {
		box_preview_fill = true;
		box_preview_panel->set_h_size_flags(SIZE_EXPAND_FILL);
		box_preview_panel->set_custom_minimum_size(Size2());
		return;
	}
	box_width_slider->set_value(p_width); // Calls _box_width_changed (also when it was already there).
	_box_width_changed(p_width);
}

// ---------------------------------------------------------------------------

void StudioDatabasePage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		_update_rm_systems_tab();
	}
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree() && !dirty) {
		_load_all(); // Pick up edits made outside Studio. Unsaved edits are kept.
	}
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && !is_visible_in_tree()) {
		_preview_stop();
	}
	if (p_what == NOTIFICATION_PROCESS && preview_player && preview_player->is_playing() && current_registry == REG_MUSIC) {
		// Music preview honours the entry's loop points.
		const Dictionary entry = _get_entry();
		const double loop_end = double(entry.get("loop_end", 0.0));
		if (bool(entry.get("loop", true)) && loop_end > 0 && preview_player->get_playback_position() >= loop_end) {
			preview_player->seek(MAX(0.0, double(entry.get("loop_start", 0.0))));
		}
	}
}

void StudioDatabasePage::reveal(int p_registry, const String &p_entry_id) {
	if (!loaded) {
		_load_all();
	}
	const int registry = CLAMP(p_registry, 0, REG_MAX - 1);
	sub_tabs->set_current_tab(0); // Registries.
	registry_list->select(registry);
	_registry_selected(registry);
	for (int i = 0; i < entries[registry].size(); i++) {
		if (_db_string(entries[registry][i], "id") == p_entry_id) {
			_select_entry(i);
			return;
		}
	}
}

void StudioDatabasePage::set_installment_id(const String &p_installment_id) {
	installment_id = p_installment_id; // Prefix for new IDs, for example rm_ch01_flag_01.
}

// A numeric field as an HSlider + SpinBox pair sharing one range. Signals stay on the SpinBox.
static Control *_db_with_slider(SpinBox *p_spin) {
	HBoxContainer *row = memnew(HBoxContainer);
	HSlider *slider = memnew(HSlider);
	slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	slider->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
	slider->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	p_spin->share(slider); // The slider takes the SpinBox's range and value.
	row->add_child(slider);
	p_spin->set_custom_minimum_size(Size2(96, 0) * EDSCALE);
	row->add_child(p_spin);
	return row;
}

static void _db_add_row(GridContainer *p_grid, const String &p_label, Control *p_field) {
	Label *label = memnew(Label);
	label->set_text(p_label);
	p_grid->add_child(label);
	p_field->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(p_field);
}

StudioDatabasePage::StudioDatabasePage() {
	// Three framed columns with draggable splits: registries, entries, fields.
	// Milestone 1: sub-tabs. The registries keep their three columns inside the first one.
	sub_tabs = memnew(TabContainer);
	sub_tabs->set_h_size_flags(SIZE_EXPAND_FILL);
	sub_tabs->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(sub_tabs);

	HSplitContainer *columns = StudioUI::make_columns();
	sub_tabs->add_child(columns);
	sub_tabs->set_tab_title(0, TTRC("Registries"));

	StudioRawAssetsPage *raw_assets = memnew(StudioRawAssetsPage);
	sub_tabs->add_child(raw_assets);
	sub_tabs->set_tab_title(1, TTRC("Raw Assets"));
	sub_tabs->set_tab_tooltip(1, TTRC("Import files into the installment folders and find unused ones."));

	prop_library = memnew(StudioPropLibrary);
	sub_tabs->add_child(prop_library);
	sub_tabs->set_tab_title(2, TTRC("Prop Library"));
	sub_tabs->set_tab_tooltip(2, TTRC("The 3D props in res://props (Prop Maker .json files and .glb models), with a 360 degree preview."));

	// Milestone 3: the video list that used to be the top-level Cutscenes tab.
	cutscenes_page = memnew(StudioCutscenesPage);
	sub_tabs->add_child(cutscenes_page);
	sub_tabs->set_tab_title(3, TTRC("Cutscene Videos"));
	sub_tabs->set_tab_tooltip(3, TTRC("The .ogv videos in res://cutscenes and their settings (res://data/cutscenes.json)."));

	// rm-studio only: Reality's Mirage systems data (res://data/rm_*.json).
	rm_systems = memnew(StudioRmSystems);
	sub_tabs->add_child(rm_systems);
	sub_tabs->set_tab_title(4, TTRC("RM Systems"));
	sub_tabs->set_tab_tooltip(4, TTRC("Reality's Mirage survival, exploration, actions, Trio and crafting data (res://data/rm_*.json)."));
	_update_rm_systems_tab();

	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	columns->add_child(StudioUI::frame(left));
	Label *registries_heading = memnew(Label);
	registries_heading->set_text(TTRC("Registries"));
	left->add_child(registries_heading);
	registry_list = memnew(ItemList);
	registry_list->set_v_size_flags(SIZE_EXPAND_FILL);
	for (const char *title : REGISTRY_TITLES) {
		registry_list->add_item(TTRGET(title));
	}
	registry_list->select(0);
	registry_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioDatabasePage::_registry_selected));
	left->add_child(registry_list);
	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	VBoxContainer *center = memnew(VBoxContainer);
	center->set_custom_minimum_size(Size2(240, 0) * EDSCALE);
	columns->add_child(StudioUI::frame(center));
	entries_heading = memnew(Label);
	entries_heading->set_text(TTRGET(REGISTRY_TITLES[REG_FLAGS]));
	center->add_child(entries_heading);
	entry_tree = memnew(StudioFolderTree);
	entry_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	entry_tree->set_tooltip_text(TTRC("Select an entry to edit it. Delete removes it (after asking). Ctrl+Click or Shift+Click selects several; drag them onto a folder."));
	entry_tree->connect("entry_selected", callable_mp(this, &StudioDatabasePage::_entry_selected));
	entry_tree->connect("move_requested", callable_mp(this, &StudioDatabasePage::_move_entries));
	entry_tree->connect("duplicate_requested", callable_mp(this, &StudioDatabasePage::_duplicate_entries));
	entry_tree->connect("delete_requested", callable_mp(this, &StudioDatabasePage::_delete_entries));
	entry_tree->set_delete_confirmation(true, TTRC("Events and scenes that use these IDs keep them as text. Nothing is written until Save All."));
	entry_tree->enable_fold_controls();
	entry_tree->set_list_key(String("database_") + REGISTRY_ID_KINDS[REG_FLAGS]);
	center->add_child(entry_tree);
	insert_button = memnew(Button);
	insert_button->set_text(TTRC("Insert +"));
	insert_button->set_flat(true);
	insert_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	insert_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_insert_pressed));
	center->add_child(insert_button);
	delete_button = memnew(Button);
	delete_button->set_text(TTRC("Delete..."));
	StudioUI::style_delete_button(delete_button);
	delete_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_delete_pressed));
	center->add_child(delete_button);

	ScrollContainer *right_scroll = memnew(ScrollContainer);
	right_scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	right_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	columns->add_child(StudioUI::frame(right_scroll));
	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(SIZE_EXPAND_FILL);
	right_scroll->add_child(right);
	inspector = right;

	for (int r = 0; r < REG_MAX; r++) {
		VBoxContainer *box = memnew(VBoxContainer);
		box->hide();
		right->add_child(box);
		field_boxes[r] = box;
		GridContainer *grid = memnew(GridContainer);
		grid->set_columns(2);
		box->add_child(StudioUI::frame(grid));
		id_edits[r] = memnew(LineEdit);
		id_edits[r]->set_placeholder(r == REG_DIALOGUE_BOXES ? String("THOUGHT") : r == REG_MOODS ? String("rm_mood_dusk") : (_db_is_generic(r) ? vformat("rm_%s_example", REGISTRY_ID_KINDS[r]) : vformat("rm_ch01_%s_example", REGISTRY_ID_KINDS[r])));
		id_edits[r]->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_id_changed));
		_db_add_row(grid, TTRC("ID"), id_edits[r]);

		switch (r) {
			case REG_FLAGS: {
				flag_default_check = memnew(CheckBox);
				flag_default_check->set_text(TTRC("On when a playthrough starts"));
				flag_default_check->connect(SceneStringName(toggled), callable_mp(this, &StudioDatabasePage::_toggled).bind(String("default")));
				_db_add_row(grid, TTRC("Default"), flag_default_check);
				flag_description_edit = memnew(LineEdit);
				flag_description_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_text_changed).bind(String("description")));
				_db_add_row(grid, TTRC("Description"), flag_description_edit);
			} break;
			case REG_COUNTERS: {
				counter_default_spin = memnew(SpinBox);
				counter_default_spin->set_min(-COUNTER_LIMIT);
				counter_default_spin->set_max(COUNTER_LIMIT);
				counter_default_spin->set_step(1);
				counter_default_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioDatabasePage::_value_changed).bind(String("default")));
				_db_add_row(grid, TTRC("Default"), _db_with_slider(counter_default_spin));
				counter_description_edit = memnew(LineEdit);
				counter_description_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_text_changed).bind(String("description")));
				_db_add_row(grid, TTRC("Description"), counter_description_edit);
			} break;
			case REG_ITEMS: {
				item_name_edit = memnew(LineEdit);
				item_name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_text_changed).bind(String("name")));
				_db_add_row(grid, TTRC("Name"), item_name_edit);
				HBoxContainer *icon_row = memnew(HBoxContainer);
				item_icon_edit = memnew(LineEdit);
				item_icon_edit->set_h_size_flags(SIZE_EXPAND_FILL);
				item_icon_edit->set_placeholder(TTRC("Optional PNG"));
				item_icon_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_text_changed).bind(String("icon")));
				icon_row->add_child(item_icon_edit);
				Button *browse = memnew(Button);
				browse->set_text(TTRC("Browse..."));
				browse->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_browse_icon));
				icon_row->add_child(browse);
				_db_add_row(grid, TTRC("Icon"), icon_row);
				item_icon_preview = memnew(TextureRect);
				item_icon_preview->set_custom_minimum_size(Size2(48, 48) * EDSCALE);
				item_icon_preview->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
				item_icon_preview->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
				_db_add_row(grid, String(), item_icon_preview);
				item_key_check = memnew(CheckBox);
				item_key_check->set_text(TTRC("Key item (story item that can't be sold or dropped)"));
				item_key_check->connect(SceneStringName(toggled), callable_mp(this, &StudioDatabasePage::_toggled).bind(String("key_item")));
				_db_add_row(grid, TTRC("Key Item"), item_key_check);
				item_description_edit = memnew(TextEdit);
				item_description_edit->set_custom_minimum_size(Size2(0, 80) * EDSCALE);
				item_description_edit->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_BOUNDARY);
				item_description_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_text_edit_changed).bind(item_description_edit, String("description")));
				_db_add_row(grid, TTRC("Description"), item_description_edit);
			} break;
			case REG_QUESTS: {
				quest_title_edit = memnew(LineEdit);
				quest_title_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_text_changed).bind(String("title")));
				_db_add_row(grid, TTRC("Title"), quest_title_edit);
				quest_description_edit = memnew(TextEdit);
				quest_description_edit->set_custom_minimum_size(Size2(0, 80) * EDSCALE);
				quest_description_edit->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_BOUNDARY);
				quest_description_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_text_edit_changed).bind(quest_description_edit, String("description")));
				_db_add_row(grid, TTRC("Description"), quest_description_edit);

				// Steps, in order, in their own frame.
				VBoxContainer *steps_box = memnew(VBoxContainer);
				box->add_child(StudioUI::frame(steps_box));
				Label *steps_heading = memnew(Label);
				steps_heading->set_text(TTRC("Steps (in order)"));
				steps_box->add_child(steps_heading);
				step_list = memnew(ItemList);
				step_list->set_custom_minimum_size(Size2(0, 120) * EDSCALE);
				step_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioDatabasePage::_step_selected));
				steps_box->add_child(step_list);
				HBoxContainer *step_buttons = memnew(HBoxContainer);
				steps_box->add_child(step_buttons);
				Button *add_step = memnew(Button);
				add_step->set_text(TTRC("+ Step"));
				add_step->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_add_step));
				step_buttons->add_child(add_step);
				remove_step_button = memnew(Button);
				remove_step_button->set_text(TTRC("Remove"));
				StudioUI::style_delete_button(remove_step_button);
				remove_step_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_remove_step_pressed));
				step_buttons->add_child(remove_step_button);
				step_up_button = memnew(Button);
				step_up_button->set_text(TTRC("Up"));
				step_up_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_move_step).bind(-1));
				step_buttons->add_child(step_up_button);
				step_down_button = memnew(Button);
				step_down_button->set_text(TTRC("Down"));
				step_down_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_move_step).bind(1));
				step_buttons->add_child(step_down_button);
				GridContainer *step_grid = memnew(GridContainer);
				step_grid->set_columns(2);
				steps_box->add_child(step_grid);
				step_fields = step_grid;
				step_id_edit = memnew(LineEdit);
				step_id_edit->set_placeholder("find_the_key");
				step_id_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_step_text_changed).bind(String("id")));
				_db_add_row(step_grid, TTRC("Step ID"), step_id_edit);
				step_text_edit = memnew(LineEdit);
				step_text_edit->set_placeholder(TTRC("What the quest log shows for this step"));
				step_text_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_step_text_changed).bind(String("text")));
				_db_add_row(step_grid, TTRC("Text"), step_text_edit);
			} break;
			case REG_MOODS: {
				mood_builtin_label = memnew(Label);
				mood_builtin_label->set_text(TTRC("A built-in preset: its effects can be adjusted, but it can't be renamed or deleted."));
				mood_builtin_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
				box->add_child(mood_builtin_label);
				GridContainer *effect_grid = memnew(GridContainer);
				effect_grid->set_columns(2);
				box->add_child(StudioUI::frame(effect_grid));
				for (int i = 0; i < MOOD_EFFECT_COUNT; i++) {
					mood_checks[i] = memnew(CheckBox);
					mood_checks[i]->set_text(TTRGET(DB_MOOD_EFFECT_LABELS[i]));
					mood_checks[i]->connect(SceneStringName(toggled), callable_mp(this, &StudioDatabasePage::_mood_toggled).bind(i));
					effect_grid->add_child(mood_checks[i]);
					mood_spins[i] = memnew(SpinBox);
					mood_spins[i]->set_min(0.0);
					mood_spins[i]->set_max(1.0);
					mood_spins[i]->set_step(0.01);
					mood_spins[i]->connect(SceneStringName(value_changed), callable_mp(this, &StudioDatabasePage::_mood_amount_changed).bind(i));
					Control *pair = _db_with_slider(mood_spins[i]);
					pair->set_h_size_flags(SIZE_EXPAND_FILL);
					effect_grid->add_child(pair);
				}
			} break;
			default: {
				// Stage 4D Part 2: the generic list registries, built from DB_FIELDS.
				if (generic_fields.is_empty()) {
					generic_fields.resize(int(std_size(DB_FIELDS)));
					generic_fields.fill(nullptr);
				}
				for (int f = 0; f < int(std_size(DB_FIELDS)); f++) {
					const DbFieldSpec &spec = DB_FIELDS[f];
					if (spec.registry != r) {
						continue;
					}
					Control *widget = nullptr;
					Control *cell = nullptr;
					switch (spec.type) {
						case DBF_TEXT: {
							LineEdit *edit = memnew(LineEdit);
							edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_generic_text_changed).bind(f));
							widget = edit;
						} break;
						case DBF_MULTILINE: {
							TextEdit *text = memnew(TextEdit);
							text->set_custom_minimum_size(Size2(0, 72) * EDSCALE);
							text->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_BOUNDARY);
							text->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_generic_text_edit_changed).bind(f));
							widget = text;
						} break;
						case DBF_PATH: {
							HBoxContainer *row = memnew(HBoxContainer);
							LineEdit *edit = memnew(LineEdit);
							edit->set_h_size_flags(SIZE_EXPAND_FILL);
							edit->set_placeholder(String(spec.folder) + "/...");
							edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDatabasePage::_generic_text_changed).bind(f));
							row->add_child(edit);
							Button *browse = memnew(Button);
							browse->set_text(TTRC("Browse..."));
							browse->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_generic_browse).bind(f));
							row->add_child(browse);
							widget = edit;
							cell = row;
						} break;
						case DBF_FLOAT: {
							SpinBox *spin = memnew(SpinBox);
							spin->set_min(spec.min);
							spin->set_max(spec.max);
							spin->set_step(0.01);
							spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioDatabasePage::_generic_value_changed).bind(f));
							widget = spin;
							cell = _db_with_slider(spin);
						} break;
						case DBF_INT: {
							SpinBox *spin = memnew(SpinBox);
							spin->set_min(spec.min);
							spin->set_max(spec.max);
							spin->set_step(1);
							spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioDatabasePage::_generic_value_changed).bind(f));
							widget = spin;
						} break;
						case DBF_ENUM: {
							OptionButton *option = memnew(OptionButton);
							for (const String &choice : String(spec.hint).split("|")) {
								option->add_item(choice);
							}
							option->connect(SceneStringName(item_selected), callable_mp(this, &StudioDatabasePage::_generic_option_selected).bind(f));
							widget = option;
						} break;
						case DBF_BOOL: {
							CheckBox *check = memnew(CheckBox);
							check->connect(SceneStringName(toggled), callable_mp(this, &StudioDatabasePage::_generic_toggled).bind(f));
							widget = check;
						} break;
						case DBF_COLOR: {
							ColorPickerButton *picker = memnew(ColorPickerButton);
							picker->set_custom_minimum_size(Size2(64, 0) * EDSCALE);
							picker->connect("color_changed", callable_mp(this, &StudioDatabasePage::_generic_color_changed).bind(f));
							widget = picker;
						} break;
					}
					generic_fields.write[f] = widget;
					_db_add_row(grid, TTRGET(spec.label), cell ? cell : widget);
				}
				if (r == REG_MUSIC || r == REG_SFX) {
					HBoxContainer *preview_row = memnew(HBoxContainer);
					Button *play = memnew(Button);
					play->set_text(TTRC("Play"));
					play->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_preview_play).bind(false));
					preview_row->add_child(play);
					if (r == REG_MUSIC) {
						Button *play_loop = memnew(Button);
						play_loop->set_text(TTRC("Play from Loop Start"));
						play_loop->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_preview_play).bind(true));
						preview_row->add_child(play_loop);
					}
					Button *stop = memnew(Button);
					stop->set_text(TTRC("Stop"));
					stop->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_preview_stop));
					preview_row->add_child(stop);
					_db_add_row(grid, TTRC("Preview"), preview_row);
				} else if (r == REG_PROPS) {
					Label *hint = memnew(Label);
					hint->set_text(TTRC("Story and Maps place these with Props > Place from Library..."));
					hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
					box->add_child(hint);
				} else if (r == REG_SHADERS) {
					Label *hint = memnew(Label);
					hint->set_text(TTRC("A .gdshader preset for the Stage 5 runtime. Parameters are applied as shader uniforms."));
					hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
					box->add_child(hint);
				} else if (r == REG_DIALOGUE_BOXES) {
					// Dialogue scripts switch boxes with a standalone `& <BOX_ID>` line.
					box_reset_button = memnew(Button);
					box_reset_button->set_text(TTRC("Reset to Code-Drawn Default"));
					box_reset_button->set_tooltip_text(TTRC("DEFAULT goes back to the built-in code-drawn box: no image, default slices, padding and tint."));
					box_reset_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_box_reset_pressed));
					box->add_child(box_reset_button);
					box_hint_label = memnew(Label);
					box_hint_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
					box->add_child(box_hint_label);

					VBoxContainer *preview_box = memnew(VBoxContainer);
					box->add_child(StudioUI::frame(preview_box));
					Label *preview_heading = memnew(Label);
					preview_heading->set_text(TTRC("Preview (\"& <ID>\" in a dialogue script)"));
					preview_box->add_child(preview_heading);
					HBoxContainer *width_row = memnew(HBoxContainer);
					preview_box->add_child(width_row);
					Label *width_label = memnew(Label);
					width_label->set_text(TTRC("Width"));
					width_row->add_child(width_label);
					box_width_slider = memnew(HSlider);
					box_width_slider->set_min(160);
					box_width_slider->set_max(1200);
					box_width_slider->set_step(10);
					box_width_slider->set_value(480);
					box_width_slider->set_h_size_flags(SIZE_EXPAND_FILL);
					box_width_slider->set_v_size_flags(SIZE_SHRINK_CENTER);
					box_width_slider->connect(SceneStringName(value_changed), callable_mp(this, &StudioDatabasePage::_box_width_changed));
					width_row->add_child(box_width_slider);
					const int presets[] = { 320, 640, 960, 0 };
					for (int width : presets) {
						Button *preset = memnew(Button);
						preset->set_text(width > 0 ? itos(width) : TTR("Fill"));
						preset->connect(SceneStringName(pressed), callable_mp(this, &StudioDatabasePage::_box_width_preset).bind(width));
						width_row->add_child(preset);
					}
					// Its own horizontal scroll, so a wide test box never widens the inspector column.
					ScrollContainer *stage = memnew(ScrollContainer);
					stage->set_vertical_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
					stage->set_custom_minimum_size(Size2(0, 150) * EDSCALE);
					preview_box->add_child(stage);
					HBoxContainer *stage_row = memnew(HBoxContainer);
					stage_row->set_h_size_flags(SIZE_EXPAND_FILL);
					stage->add_child(stage_row);
					box_preview_default = StudioDialogueBoxes::make_editor_default_style();
					box_preview_panel = memnew(PanelContainer);
					box_preview_panel->add_theme_style_override(SceneStringName(panel), box_preview_default);
					box_preview_panel->set_h_size_flags(SIZE_SHRINK_BEGIN);
					box_preview_panel->set_v_size_flags(SIZE_SHRINK_BEGIN);
					box_preview_panel->set_custom_minimum_size(Size2(480, 0) * EDSCALE);
					stage_row->add_child(box_preview_panel);
					VBoxContainer *sample = memnew(VBoxContainer);
					box_preview_panel->add_child(sample);
					Label *sample_speaker = memnew(Label);
					sample_speaker->set_text(TTRC("Speaker"));
					sample_speaker->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.85, 0.4));
					sample->add_child(sample_speaker);
					Label *sample_text = memnew(Label);
					sample_text->set_text(TTRC("The frame's corners keep their size while its edges stretch to fit. Padding keeps this text clear of the border, even on a long second line."));
					sample_text->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
					sample_text->set_custom_minimum_size(Size2(120, 48) * EDSCALE);
					sample_text->set_vertical_alignment(VERTICAL_ALIGNMENT_TOP);
					sample_text->add_theme_color_override(SceneStringName(font_color), Color(1, 1, 1));
					sample->add_child(sample_text);
				}
			} break;
		}
	}

	preview_player = memnew(AudioStreamPlayer);
	add_child(preview_player);
	preview_label = memnew(Label);
	preview_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	right->add_child(preview_label);
	path_dialog = memnew(EditorFileDialog);
	path_dialog->set_title(TTRC("Choose a File"));
	path_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	path_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	path_dialog->connect("file_selected", callable_mp(this, &StudioDatabasePage::_generic_path_selected));
	add_child(path_dialog);
	set_process(true);

	delete_dialog = memnew(ConfirmationDialog);
	delete_dialog->set_title(TTRC("Delete"));
	delete_dialog->set_ok_button_text(TTRC("Delete"));
	StudioUI::style_delete_button(delete_dialog->get_ok_button());
	delete_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioDatabasePage::_delete_confirmed));
	add_child(delete_dialog);

	icon_dialog = memnew(EditorFileDialog);
	icon_dialog->set_title(TTRC("Choose an Item Icon"));
	icon_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	icon_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	icon_dialog->add_filter("*.png", TTRC("PNG Images"));
	icon_dialog->connect("file_selected", callable_mp(this, &StudioDatabasePage::_icon_selected));
	add_child(icon_dialog);

	_fill_fields();
}
