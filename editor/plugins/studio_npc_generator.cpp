/**************************************************************************/
/*  studio_npc_generator.cpp                                              */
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

#include "studio_npc_generator.h"

#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/templates/hash_map.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/plugins/studio_folder_tree.h"
#include "editor/plugins/studio_scene3d_builder.h" // load_characters().
#include "editor/plugins/studio_theme.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/center_container.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/timer.h"
#include "scene/scene_string_names.h"

static constexpr int NPC_SCHEMA_VERSION = 1;
static constexpr int MAX_GRID = 64;
static constexpr int DEFAULT_STORY_COLUMNS = 8; // Frames across (the "Rows" label).
static constexpr int DEFAULT_STORY_ROWS = 2; // Strips down (the "Columns" label): idle, then walk.
static constexpr int DEFAULT_RPG_COLUMNS = 3; // MZ: three frames per direction.
static constexpr int DEFAULT_RPG_ROWS = 4; // MZ: down, left, right, up.
static constexpr int DEFAULT_STORY_FPS = 8;
static constexpr int DEFAULT_RPG_FPS = 6;
static constexpr int MAX_TINTS = 8;
static constexpr const char *RPG_DIRECTIONS[] = { "down", "left", "right", "up" };
static constexpr const char *SUGGESTED_STORY_ANIMATIONS[] = { "idle", "walk" };
static constexpr const char *SUGGESTED_RPG_ANIMATIONS[] = { "walk_down", "walk_left", "walk_right", "walk_up", "idle_down", "idle_left", "idle_right", "idle_up", "idle", "walk" };

static int _npc_int(const Dictionary &p_dict, const String &p_key, int p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? int(value) : p_default;
}

static double _npc_float(const Dictionary &p_dict, const String &p_key, double p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : p_default;
}

static String _npc_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static bool _is_valid_tag(const String &p_text) {
	return p_text.is_valid_ascii_identifier() && p_text == p_text.to_lower();
}

// A file name made into an ID part: lowercase letters, digits and _.
static String _sanitize(const String &p_text) {
	String result;
	const String lower = p_text.to_lower();
	for (int i = 0; i < lower.length(); i++) {
		const char32_t c = lower[i];
		const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
		result += ok ? String::chr(c) : String("_");
	}
	while (result.contains("__")) {
		result = result.replace("__", "_");
	}
	result = result.trim_prefix("_").trim_suffix("_");
	if (result.is_empty()) {
		return "npc";
	}
	return (result[0] >= '0' && result[0] <= '9') ? "n" + result : result;
}

static Dictionary _make_animation(const String &p_name, int p_fps, int p_row, int p_count, const Array &p_frames) {
	Dictionary animation;
	animation["name"] = p_name;
	animation["row"] = p_row;
	animation["start_frame"] = 0;
	animation["frame_count"] = MAX(1, p_count);
	animation["fps"] = p_fps;
	animation["loop"] = true;
	animation["frames"] = p_frames;
	return animation;
}

// Same shape and rules as the Cast sub-tab's animations.
static Array _normalize_animations(const Variant &p_value, int p_default_fps) {
	const Array in = p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array();
	Array animations;
	for (int i = 0; i < in.size(); i++) {
		if (in[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary animation = in[i];
		animation["name"] = _npc_string(animation, "name");
		animation["row"] = MAX(0, _npc_int(animation, "row", 0));
		animation["start_frame"] = MAX(0, _npc_int(animation, "start_frame", 0));
		animation["frame_count"] = MAX(1, _npc_int(animation, "frame_count", 1));
		animation["fps"] = CLAMP(_npc_int(animation, "fps", p_default_fps), 1, 60);
		const Variant loop = animation.get("loop", true);
		animation["loop"] = loop.get_type() == Variant::BOOL ? bool(loop) : true;
		const Variant frames_value = animation.get("frames", Array());
		const Array frames_in = frames_value.get_type() == Variant::ARRAY ? Array(frames_value) : Array();
		Array frames;
		for (int j = 0; j < frames_in.size(); j++) {
			const Variant cell = frames_in[j];
			if ((cell.get_type() == Variant::INT || cell.get_type() == Variant::FLOAT) && int(cell) >= 0) {
				frames.push_back(int(cell));
			}
		}
		animation["frames"] = frames;
		animations.push_back(animation);
	}
	return animations;
}

static String _animation_label(const Dictionary &p_animation) {
	const String name = p_animation.get("name", String());
	const Array frames = p_animation.get("frames", Array());
	const String loop = bool(p_animation.get("loop", true)) ? String() : String(" ") + TTR("(once)");
	if (!frames.is_empty()) {
		return vformat(TTR("%s - %d picked frames"), name, frames.size()) + loop;
	}
	return vformat(TTR("%s - column %d, %d frames"), name, int(p_animation.get("row", 0)), int(p_animation.get("frame_count", 1))) + loop;
}

// ---------------------------------------------------------------------------
// StudioNpc.

Array StudioNpc::make_default_animations(const Dictionary &p_preset, bool p_rpg) {
	Array animations;
	if (!p_rpg) {
		const int columns = _npc_int(p_preset, "story_columns", DEFAULT_STORY_COLUMNS);
		const int rows = _npc_int(p_preset, "story_rows", DEFAULT_STORY_ROWS);
		Array idle_frames;
		idle_frames.push_back(0);
		animations.push_back(_make_animation("idle", DEFAULT_STORY_FPS, 0, 1, idle_frames));
		animations.push_back(_make_animation("walk", DEFAULT_STORY_FPS, rows > 1 ? 1 : 0, columns, Array()));
		return animations;
	}
	const int columns = _npc_int(p_preset, "rpg_columns", DEFAULT_RPG_COLUMNS);
	const int rows = _npc_int(p_preset, "rpg_rows", DEFAULT_RPG_ROWS);
	if (rows < 4) {
		Array idle_frames;
		idle_frames.push_back(0);
		animations.push_back(_make_animation("idle", DEFAULT_RPG_FPS, 0, 1, idle_frames));
		animations.push_back(_make_animation("walk", DEFAULT_RPG_FPS, 0, columns, Array()));
		return animations;
	}
	for (int d = 0; d < 4; d++) {
		const int first = d * columns;
		Array walk;
		if (columns >= 3) {
			walk.push_back(first);
			walk.push_back(first + 1);
			walk.push_back(first + 2);
			walk.push_back(first + 1);
		} else {
			for (int c = 0; c < columns; c++) {
				walk.push_back(first + c);
			}
		}
		Array idle;
		idle.push_back(first + (columns >= 3 ? 1 : 0));
		animations.push_back(_make_animation(vformat("walk_%s", RPG_DIRECTIONS[d]), DEFAULT_RPG_FPS, d, walk.size(), walk));
		animations.push_back(_make_animation(vformat("idle_%s", RPG_DIRECTIONS[d]), DEFAULT_RPG_FPS, d, 1, idle));
	}
	return animations;
}

void StudioNpc::normalize_preset(Dictionary &r_preset) {
	r_preset["id"] = _npc_string(r_preset, "id");
	r_preset["pool"] = _npc_string(r_preset, "pool");
	r_preset["story_sheet"] = _npc_string(r_preset, "story_sheet");
	r_preset["story_columns"] = CLAMP(_npc_int(r_preset, "story_columns", DEFAULT_STORY_COLUMNS), 1, MAX_GRID);
	r_preset["story_rows"] = CLAMP(_npc_int(r_preset, "story_rows", DEFAULT_STORY_ROWS), 1, MAX_GRID);
	r_preset["rpg_sheet"] = _npc_string(r_preset, "rpg_sheet");
	r_preset["rpg_columns"] = CLAMP(_npc_int(r_preset, "rpg_columns", DEFAULT_RPG_COLUMNS), 1, MAX_GRID);
	r_preset["rpg_rows"] = CLAMP(_npc_int(r_preset, "rpg_rows", DEFAULT_RPG_ROWS), 1, MAX_GRID);

	// Stage 4C.5 Part 1 presets had one walk strip and FPS; they become the default animations.
	if (!r_preset.has("story_animations")) {
		Array animations = make_default_animations(r_preset, false);
		if (r_preset.has("story_walk_row") || r_preset.has("fps")) {
			Dictionary walk = animations[1];
			walk["row"] = CLAMP(_npc_int(r_preset, "story_walk_row", 1), 0, int(r_preset["story_rows"]) - 1);
			walk["fps"] = CLAMP(_npc_int(r_preset, "fps", DEFAULT_STORY_FPS), 1, 60);
		}
		r_preset["story_animations"] = animations;
	}
	if (!r_preset.has("rpg_animations")) {
		r_preset["rpg_animations"] = make_default_animations(r_preset, true);
	}
	r_preset.erase("story_walk_row");
	r_preset.erase("fps");
	r_preset["story_animations"] = _normalize_animations(r_preset["story_animations"], DEFAULT_STORY_FPS);
	r_preset["rpg_animations"] = _normalize_animations(r_preset["rpg_animations"], DEFAULT_RPG_FPS);

	const double scale_min = CLAMP(_npc_float(r_preset, "scale_min", 1.0), 0.25, 4.0);
	r_preset["scale_min"] = scale_min;
	r_preset["scale_max"] = CLAMP(_npc_float(r_preset, "scale_max", scale_min), scale_min, 4.0);
	Array tints;
	const Variant list = r_preset.get("tints", Array());
	if (list.get_type() == Variant::ARRAY) {
		const Array source = list;
		for (int i = 0; i < source.size() && tints.size() < MAX_TINTS; i++) {
			if (source[i].get_type() == Variant::STRING && Color::html_is_valid(source[i])) {
				tints.push_back(Color::html(source[i]).to_html(false));
			}
		}
	}
	r_preset["tints"] = tints;
	const Variant folder = r_preset.get("folder", String());
	if (folder.get_type() != Variant::STRING || String(folder).is_empty()) {
		r_preset.erase("folder");
	}
}

Array StudioNpc::load_presets() {
	Array result;
	if (!FileAccess::exists(PRESETS_PATH)) {
		return result;
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(PRESETS_PATH)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return result;
	}
	const Variant list = Dictionary(json->get_data()).get("presets", Array());
	if (list.get_type() != Variant::ARRAY) {
		return result;
	}
	const Array source = list;
	for (int i = 0; i < source.size(); i++) {
		if (source[i].get_type() == Variant::DICTIONARY) {
			Dictionary preset = Dictionary(source[i]).duplicate(true);
			normalize_preset(preset);
			result.push_back(preset);
		}
	}
	return result;
}

Dictionary StudioNpc::find_preset(const Array &p_presets, const String &p_id) {
	if (p_id.is_empty()) {
		return Dictionary();
	}
	for (int i = 0; i < p_presets.size(); i++) {
		if (p_presets[i].get_type() == Variant::DICTIONARY && _npc_string(p_presets[i], "id") == p_id) {
			return p_presets[i];
		}
	}
	return Dictionary();
}

PackedStringArray StudioNpc::list_ids() {
	PackedStringArray ids;
	const Array presets = load_presets();
	for (int i = 0; i < presets.size(); i++) {
		const String id = _npc_string(presets[i], "id");
		if (!id.is_empty() && !ids.has(id)) {
			ids.push_back(id);
		}
	}
	ids.sort();
	return ids;
}

PackedStringArray StudioNpc::list_pools() {
	PackedStringArray pools;
	const Array presets = load_presets();
	for (int i = 0; i < presets.size(); i++) {
		const String pool = _npc_string(presets[i], "pool");
		if (!pool.is_empty() && !pools.has(pool)) {
			pools.push_back(pool);
		}
	}
	pools.sort();
	return pools;
}

Ref<Texture2D> StudioNpc::load_sheet(const String &p_path) {
	if (p_path.is_empty() || !ResourceLoader::exists(p_path, "Texture2D")) {
		return Ref<Texture2D>();
	}
	return ResourceLoader::load(p_path, "Texture2D");
}

Rect2 StudioNpc::get_cell_rect(const Size2 &p_size, int p_columns, int p_rows, int p_column, int p_row) {
	const int columns = MAX(1, p_columns);
	const int rows = MAX(1, p_rows);
	const int frame_w = MAX(1, int(p_size.x) / columns); // Integer frames, like the Cast sub-tab.
	const int frame_h = MAX(1, int(p_size.y) / rows);
	return Rect2(CLAMP(p_column, 0, columns - 1) * frame_w, CLAMP(p_row, 0, rows - 1) * frame_h, frame_w, frame_h);
}

Vector<int> StudioNpc::get_animation_cells(const Dictionary &p_animation, int p_columns) {
	Vector<int> cells;
	if (p_animation.is_empty()) {
		return cells;
	}
	const Array frames = p_animation.get("frames", Array());
	if (!frames.is_empty()) {
		for (int i = 0; i < frames.size(); i++) {
			cells.push_back(frames[i]);
		}
		return cells;
	}
	const int first = int(p_animation.get("row", 0)) * MAX(1, p_columns) + int(p_animation.get("start_frame", 0));
	const int count = p_animation.get("frame_count", 1);
	for (int i = 0; i < count; i++) {
		cells.push_back(first + i);
	}
	return cells;
}

Dictionary StudioNpc::find_animation(const Dictionary &p_preset, bool p_rpg, const String &p_kind, const String &p_facing) {
	const Array animations = p_preset.get(p_rpg ? "rpg_animations" : "story_animations", Array());
	const String directed = p_kind + "_" + p_facing;
	Dictionary fallback;
	for (int i = 0; i < animations.size(); i++) {
		if (animations[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const String name = _npc_string(animations[i], "name");
		if (p_rpg && name == directed) {
			return animations[i];
		}
		if (name == p_kind && fallback.is_empty()) {
			fallback = animations[i];
		}
	}
	return fallback;
}

static Rect2 _cell_index_rect(const Dictionary &p_preset, bool p_rpg, const Size2 &p_size, int p_cell) {
	const int columns = MAX(1, _npc_int(p_preset, p_rpg ? "rpg_columns" : "story_columns", 1));
	const int rows = MAX(1, _npc_int(p_preset, p_rpg ? "rpg_rows" : "story_rows", 1));
	const int cell = CLAMP(p_cell, 0, columns * rows - 1); // A cell outside the sheet shows the last one.
	return StudioNpc::get_cell_rect(p_size, columns, rows, cell % columns, cell / columns);
}

Rect2 StudioNpc::get_idle_rect(const Dictionary &p_preset, bool p_rpg, const String &p_facing, const Size2 &p_size) {
	const Dictionary idle = find_animation(p_preset, p_rpg, "idle", p_facing);
	const Vector<int> cells = get_animation_cells(idle, _npc_int(p_preset, p_rpg ? "rpg_columns" : "story_columns", 1));
	return _cell_index_rect(p_preset, p_rpg, p_size, cells.is_empty() ? 0 : cells[0]);
}

Rect2 StudioNpc::get_walk_rect(const Dictionary &p_preset, bool p_rpg, const String &p_facing, const Size2 &p_size, int p_step) {
	const Dictionary walk = find_animation(p_preset, p_rpg, "walk", p_facing);
	const Vector<int> cells = get_animation_cells(walk, _npc_int(p_preset, p_rpg ? "rpg_columns" : "story_columns", 1));
	if (cells.is_empty()) {
		return get_idle_rect(p_preset, p_rpg, p_facing, p_size);
	}
	return _cell_index_rect(p_preset, p_rpg, p_size, cells[Math::abs(p_step) % cells.size()]);
}

int StudioNpc::get_walk_fps(const Dictionary &p_preset, bool p_rpg, const String &p_facing) {
	const Dictionary walk = find_animation(p_preset, p_rpg, "walk", p_facing);
	return walk.is_empty() ? DEFAULT_STORY_FPS : CLAMP(_npc_int(walk, "fps", DEFAULT_STORY_FPS), 1, 60);
}

Ref<Texture2D> StudioNpc::make_idle_texture(const Dictionary &p_preset, bool p_rpg, const String &p_facing) {
	const Ref<Texture2D> sheet = load_sheet(_npc_string(p_preset, p_rpg ? "rpg_sheet" : "story_sheet"));
	if (sheet.is_null()) {
		return Ref<Texture2D>();
	}
	Ref<AtlasTexture> atlas;
	atlas.instantiate();
	atlas->set_atlas(sheet);
	atlas->set_region(get_idle_rect(p_preset, p_rpg, p_facing, sheet->get_size()));
	return atlas;
}

Vector<Color> StudioNpc::get_tints(const Dictionary &p_preset) {
	Vector<Color> tints;
	const Variant list = p_preset.get("tints", Array());
	if (list.get_type() == Variant::ARRAY) {
		const Array source = list;
		for (int i = 0; i < source.size(); i++) {
			if (source[i].get_type() == Variant::STRING && Color::html_is_valid(source[i])) {
				tints.push_back(Color::html(source[i]));
			}
		}
	}
	if (tints.is_empty()) {
		tints.push_back(Color(1, 1, 1));
	}
	return tints;
}

// ---------------------------------------------------------------------------
// Helpers.

const char *StudioNpcGenerator::_sheet_key(int p_sheet, const char *p_field) {
	// "sheet", "columns", "rows" and "animations", prefixed story_ or rpg_.
	static const char *story_keys[] = { "story_sheet", "story_columns", "story_rows", "story_animations" };
	static const char *rpg_keys[] = { "rpg_sheet", "rpg_columns", "rpg_rows", "rpg_animations" };
	static const char *fields[] = { "sheet", "columns", "rows", "animations" };
	for (int i = 0; i < 4; i++) {
		if (String(p_field) == fields[i]) {
			return p_sheet == SHEET_RPG ? rpg_keys[i] : story_keys[i];
		}
	}
	return "";
}

Dictionary StudioNpcGenerator::_get_current() const {
	if (current_preset < 0 || current_preset >= presets.size() || presets[current_preset].get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return presets[current_preset];
}

Array StudioNpcGenerator::_get_animations(int p_sheet) const {
	const Dictionary preset = _get_current();
	const Variant animations = preset.get(_sheet_key(p_sheet, "animations"), Variant());
	return animations.get_type() == Variant::ARRAY ? Array(animations) : Array();
}

Dictionary StudioNpcGenerator::_get_animation(int p_sheet) const {
	const Array animations = _get_animations(p_sheet);
	const int index = sheets[p_sheet].current_animation;
	return (index >= 0 && index < animations.size()) ? Dictionary(animations[index]) : Dictionary();
}

int StudioNpcGenerator::_get_grid(int p_sheet, bool p_columns) const {
	return MAX(1, _npc_int(_get_current(), _sheet_key(p_sheet, p_columns ? "columns" : "rows"), 1));
}

void StudioNpcGenerator::_set_dirty(bool p_dirty) {
	dirty = p_dirty;
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioNpcGenerator::set_dirty_callback(const Callable &p_callback) {
	dirty_callback = p_callback;
}

void StudioNpcGenerator::_set_status(const String &p_text) {
	status_label->set_text(p_text);
}

String StudioNpcGenerator::_make_unique_id(const String &p_base) const {
	String id = p_base;
	for (int n = 2; !StudioNpc::find_preset(presets, id).is_empty(); n++) {
		id = p_base + "_" + itos(n);
	}
	return id;
}

// Key order here is the order written to npc_presets.json.
Dictionary StudioNpcGenerator::_make_preset(const String &p_id, const String &p_pool) const {
	Dictionary preset;
	preset["id"] = p_id;
	preset["pool"] = p_pool;
	preset["story_sheet"] = "";
	preset["story_columns"] = DEFAULT_STORY_COLUMNS;
	preset["story_rows"] = DEFAULT_STORY_ROWS;
	preset["story_animations"] = StudioNpc::make_default_animations(preset, false);
	preset["rpg_sheet"] = "";
	preset["rpg_columns"] = DEFAULT_RPG_COLUMNS;
	preset["rpg_rows"] = DEFAULT_RPG_ROWS;
	preset["rpg_animations"] = StudioNpc::make_default_animations(preset, true);
	preset["scale_min"] = 1.0;
	preset["scale_max"] = 1.0;
	preset["tints"] = Array();
	preset["created"] = StudioFolders::now();
	return preset;
}

String StudioNpcGenerator::_preset_label(const Dictionary &p_preset) const {
	const String id = _npc_string(p_preset, "id");
	const String pool = _npc_string(p_preset, "pool");
	return pool.is_empty() ? id : vformat("%s  [%s]", id, pool);
}

// ---------------------------------------------------------------------------
// Loading and saving.

void StudioNpcGenerator::_load_from_disk() {
	const String keep_id = _npc_string(_get_current(), "id");
	data_loaded = false;
	file_data = Dictionary();
	presets = Array();
	current_preset = -1;
	_set_dirty(false);

	if (!FileAccess::exists(StudioNpc::PRESETS_PATH)) {
		// No file yet: start empty, and the first save creates it.
		file_data["schema_version"] = NPC_SCHEMA_VERSION;
		file_data["presets"] = presets;
		data_loaded = true;
		_set_status(TTR("No NPC presets yet. Add one, or batch-import sheets; Save All creates res://data/npc_presets.json."));
	} else {
		Ref<JSON> json;
		json.instantiate();
		const Error err = json->parse(FileAccess::get_file_as_string(StudioNpc::PRESETS_PATH));
		const Variant data = err == OK ? json->get_data() : Variant();
		const Variant list = data.get_type() == Variant::DICTIONARY ? Dictionary(data).get("presets", Array()) : Variant();
		bool valid = list.get_type() == Variant::ARRAY;
		if (valid) {
			const Array entries = list;
			for (int i = 0; i < entries.size(); i++) {
				valid = valid && entries[i].get_type() == Variant::DICTIONARY;
			}
		}
		if (err != OK) {
			_set_status(vformat(TTR("npc_presets.json can't be read (line %d: %s). Fix it, then reopen this tab."), json->get_error_line(), json->get_error_message()));
		} else if (!valid) {
			_set_status(TTR("npc_presets.json needs a \"presets\" list of objects. Fix it, then reopen this tab."));
		} else {
			// Never overwrite a file that couldn't be read: only a valid file becomes editable.
			file_data = data;
			presets = list;
			file_data["presets"] = presets;
			for (int i = 0; i < presets.size(); i++) {
				Dictionary preset = presets[i];
				StudioNpc::normalize_preset(preset);
			}
			data_loaded = true;
			_set_status(vformat(TTR("Loaded %d NPC presets from %s."), presets.size(), StudioNpc::PRESETS_PATH));
		}
	}

	new_button->set_disabled(!data_loaded);
	batch_button->set_disabled(!data_loaded);
	_rebuild_list();
	int select = presets.is_empty() ? -1 : 0;
	for (int i = 0; i < presets.size(); i++) {
		if (!keep_id.is_empty() && _npc_string(presets[i], "id") == keep_id) {
			select = i;
		}
	}
	_select_preset(select);
}

bool StudioNpcGenerator::_save_presets() {
	if (!data_loaded) {
		return false;
	}
	PackedStringArray problems;
	for (int i = 0; i < presets.size(); i++) {
		const Dictionary preset = presets[i];
		const String id = _npc_string(preset, "id");
		const String pool = _npc_string(preset, "pool");
		if (!_is_valid_tag(id)) {
			problems.push_back(vformat(TTR("Preset %d: \"%s\" isn't a valid ID. Use lowercase letters, digits and _, and don't start with a digit."), i + 1, id));
		} else {
			for (int j = 0; j < i; j++) {
				if (_npc_string(presets[j], "id") == id) {
					problems.push_back(vformat(TTR("Preset %d: the ID \"%s\" is used more than once."), i + 1, id));
					break;
				}
			}
		}
		if (!pool.is_empty() && !_is_valid_tag(pool)) {
			problems.push_back(vformat(TTR("Preset %s: the pool \"%s\" isn't a valid tag. Use lowercase letters, digits and _."), id, pool));
		}
	}
	if (!problems.is_empty()) {
		EditorNode::get_singleton()->show_warning(String("\n").join(problems), TTR("NPC Presets Not Saved"));
		return false;
	}
	file_data["schema_version"] = file_data.get("schema_version", NPC_SCHEMA_VERSION);
	file_data["presets"] = presets;
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(StudioNpc::PRESETS_PATH, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(file_data, "\t", false) + "\n")) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), StudioNpc::PRESETS_PATH, file.is_null() ? err : ERR_FILE_CANT_WRITE));
		return false;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(StudioNpc::PRESETS_PATH);
	}
	_set_dirty(false);
	_set_status(vformat(TTR("Saved %d NPC presets to %s."), presets.size(), StudioNpc::PRESETS_PATH));
	return true;
}

bool StudioNpcGenerator::save_if_dirty(String &r_summary) {
	if (!dirty) {
		return true;
	}
	if (!_save_presets()) {
		return false;
	}
	r_summary = status_label->get_text();
	return true;
}

// ---------------------------------------------------------------------------
// The preset list.

void StudioNpcGenerator::_rebuild_list() {
	Array list;
	for (int i = 0; i < presets.size(); i++) {
		const Dictionary preset = presets[i];
		const String pool = _npc_string(preset, "pool");
		Dictionary entry;
		entry["label"] = _preset_label(preset);
		entry["key"] = vformat("%d:%s", i, _npc_string(preset, "id")); // Row and ID: a stale menu target matches nothing.
		entry["folder"] = _npc_string(preset, "folder");
		entry["created"] = StudioFolders::get_created(preset, i);
		entry["tooltip"] = pool.is_empty() ? TTR("No pool: this preset can still be used by a prop NPC.") : vformat(TTR("Pool: %s"), pool);
		list.push_back(entry);
	}
	preset_tree->set_entries(list);
}

void StudioNpcGenerator::_duplicate_presets(const PackedInt32Array &p_indices) {
	int last = -1;
	for (int index : p_indices) {
		if (index < 0 || index >= presets.size()) {
			continue;
		}
		Dictionary copy = Dictionary(presets[index]).duplicate(true);
		copy["id"] = _make_unique_id(_npc_string(copy, "id") + "_copy");
		copy["created"] = StudioFolders::now();
		presets.push_back(copy);
		last = presets.size() - 1;
	}
	if (last < 0) {
		return;
	}
	_rebuild_list();
	_select_preset(last);
	_set_dirty(true);
}

void StudioNpcGenerator::_delete_presets(const PackedInt32Array &p_indices) {
	PackedInt32Array sorted = p_indices;
	sorted.sort();
	int first = presets.size();
	int removed = 0;
	for (int i = sorted.size() - 1; i >= 0; i--) {
		const int index = sorted[i];
		if (index >= 0 && index < presets.size()) {
			presets.remove_at(index);
			first = MIN(first, index);
			removed++;
		}
	}
	if (removed == 0) {
		return;
	}
	_rebuild_list();
	_select_preset(presets.is_empty() ? -1 : CLAMP(first, 0, presets.size() - 1));
	_set_dirty(true);
}

void StudioNpcGenerator::_move_presets(const PackedInt32Array &p_indices, const String &p_folder) {
	int moved = 0;
	for (int index : p_indices) {
		if (index < 0 || index >= presets.size()) {
			continue;
		}
		Dictionary preset = presets[index];
		if (p_folder.is_empty()) {
			preset.erase("folder");
		} else {
			preset["folder"] = p_folder;
		}
		moved++;
	}
	if (moved > 0) {
		_rebuild_list();
		preset_tree->select_index(current_preset);
		_set_dirty(true);
	}
}

void StudioNpcGenerator::_select_preset(int p_index) {
	current_preset = (p_index >= 0 && p_index < presets.size()) ? p_index : -1;
	preset_tree->select_index(current_preset);
	const bool open = current_preset >= 0;
	center->set_visible(open);
	right->set_visible(open);
	delete_button->set_disabled(!open);
	if (!open) {
		preview_timer->stop();
		for (SheetEditor &sheet : sheets) {
			sheet.texture.unref();
			sheet.current_animation = -1;
		}
		return;
	}
	const Dictionary preset = _get_current();
	updating_fields = true;
	id_edit->set_text(_npc_string(preset, "id"));
	pool_edit->set_text(_npc_string(preset, "pool"));
	scale_min_spin->set_value_no_signal(preset["scale_min"]);
	scale_max_spin->set_value_no_signal(preset["scale_max"]);
	updating_fields = false;
	_fill_character_option();
	_rebuild_pool_option();
	_rebuild_tints();
	for (int s = 0; s < SHEET_MAX; s++) {
		_fill_sheet(s);
	}
	_show_active_sheet();
}

void StudioNpcGenerator::_preset_selected(int p_index) {
	_select_preset(p_index);
}

void StudioNpcGenerator::_new_preset() {
	if (!data_loaded) {
		return;
	}
	const String base = (installment_id.is_empty() ? String("npc") : installment_id + "_npc") + "_new";
	const String pool = _npc_string(_get_current(), "pool"); // New presets join the open preset's pool.
	presets.push_back(_make_preset(_make_unique_id(base), pool));
	_rebuild_list();
	_select_preset(presets.size() - 1);
	_set_dirty(true);
	id_edit->grab_focus();
	id_edit->select_all();
}

void StudioNpcGenerator::_delete_pressed() {
	const Dictionary preset = _get_current();
	if (preset.is_empty()) {
		return;
	}
	delete_animation_sheet = -1;
	delete_dialog->set_text(vformat(TTR("Delete the NPC preset \"%s\"? Props that use it keep its ID as text, and ambience crowds stop picking it."), _npc_string(preset, "id")));
	delete_dialog->popup_centered();
}

void StudioNpcGenerator::_delete_confirmed() {
	if (delete_animation_sheet >= 0) {
		const int sheet = delete_animation_sheet;
		delete_animation_sheet = -1;
		Array animations = _get_animations(sheet);
		const int index = sheets[sheet].current_animation;
		if (index < 0 || index >= animations.size()) {
			return;
		}
		animations.remove_at(index);
		_rebuild_animation_list(sheet);
		_select_animation(sheet, MIN(index, animations.size() - 1));
		_set_dirty(true);
		return;
	}
	if (current_preset < 0 || current_preset >= presets.size()) {
		return;
	}
	const int index = current_preset;
	presets.remove_at(index);
	_rebuild_list();
	_select_preset(MIN(index, presets.size() - 1));
	_set_dirty(true);
}

// ---------------------------------------------------------------------------
// Identity and Variety.

void StudioNpcGenerator::_rebuild_pool_option() {
	PackedStringArray pools;
	for (int i = 0; i < presets.size(); i++) {
		const String pool = _npc_string(presets[i], "pool");
		if (!pool.is_empty() && !pools.has(pool)) {
			pools.push_back(pool);
		}
	}
	pools.sort();
	pool_option->clear();
	pool_option->add_item(TTR("Existing Pools..."));
	pool_option->set_item_disabled(-1, true);
	for (const String &pool : pools) {
		pool_option->add_item(pool);
	}
	pool_option->select(0);
	pool_option->set_disabled(pools.is_empty());
}

void StudioNpcGenerator::_rebuild_tints() {
	while (tint_box->get_child_count() > 0) {
		Node *child = tint_box->get_child(0);
		tint_box->remove_child(child);
		child->queue_free();
	}
	const Array tints = _get_current().get("tints", Array());
	for (int i = 0; i < tints.size(); i++) {
		HBoxContainer *row = memnew(HBoxContainer);
		tint_box->add_child(row);
		ColorPickerButton *picker = memnew(ColorPickerButton);
		picker->set_pick_color(Color::html(tints[i]));
		picker->set_edit_alpha(false);
		picker->set_h_size_flags(SIZE_EXPAND_FILL);
		picker->set_custom_minimum_size(Size2(0, 24) * EDSCALE);
		picker->connect("color_changed", callable_mp(this, &StudioNpcGenerator::_tint_changed).bind(i));
		row->add_child(picker);
		Button *remove = memnew(Button);
		remove->set_text(TTR("Remove"));
		StudioUI::style_delete_button(remove);
		remove->connect(SceneStringName(pressed), callable_mp(this, &StudioNpcGenerator::_remove_tint).bind(i));
		row->add_child(remove);
	}
	Button *add = memnew(Button);
	add->set_text(TTR("+ Tint"));
	add->set_tooltip_text(TTR("Each NPC spawned from this preset picks one tint at random (multiplied over the sheet). No tints: drawn as-is."));
	add->set_disabled(tints.size() >= MAX_TINTS);
	add->connect(SceneStringName(pressed), callable_mp(this, &StudioNpcGenerator::_add_tint));
	tint_box->add_child(add);

	// The preview's tint dropdown follows the list.
	const int keep = preview_tint_option->get_selected();
	preview_tint_option->clear();
	preview_tint_option->add_item(TTR("No Tint"));
	for (int i = 0; i < tints.size(); i++) {
		preview_tint_option->add_item(vformat(TTR("Tint %d (%s)"), i + 1, String(tints[i])));
	}
	preview_tint_option->select(CLAMP(keep, 0, preview_tint_option->get_item_count() - 1));
	_show_preview_frame();
}

void StudioNpcGenerator::_id_changed(const String &p_text) {
	Dictionary preset = _get_current();
	if (updating_fields || preset.is_empty()) {
		return;
	}
	preset["id"] = p_text.strip_edges();
	preset_tree->set_entry_label(current_preset, _preset_label(preset));
	_set_dirty(true);
}

void StudioNpcGenerator::_pool_changed(const String &p_text) {
	Dictionary preset = _get_current();
	if (updating_fields || preset.is_empty()) {
		return;
	}
	preset["pool"] = p_text.strip_edges().to_lower();
	preset_tree->set_entry_label(current_preset, _preset_label(preset));
	_set_dirty(true);
}

void StudioNpcGenerator::_pool_picked(int p_index) {
	if (p_index <= 0) {
		return;
	}
	const String pool = pool_option->get_item_text(p_index);
	pool_edit->set_text(pool);
	_pool_changed(pool);
	_rebuild_pool_option();
}

// Phase 2: the character this preset stands in for, if any. 3D crowd zones skip it while that character's
// NPC is in the area.
void StudioNpcGenerator::_fill_character_option() {
	const String current = _npc_string(_get_current(), "character_id");
	const Array keys = StudioScene3D::load_characters().keys();
	character_option->clear();
	character_option->add_item(TTR("(none: anonymous)"));
	character_option->set_item_metadata(-1, String());
	bool found = current.is_empty();
	for (int i = 0; i < keys.size(); i++) {
		const String id = keys[i];
		character_option->add_item(id);
		character_option->set_item_metadata(-1, id);
		found = found || id == current;
	}
	if (!found) {
		character_option->add_item(vformat(TTR("%s (missing)"), current));
		character_option->set_item_metadata(-1, current);
	}
	for (int i = 0; i < character_option->get_item_count(); i++) {
		if (String(character_option->get_item_metadata(i)) == current) {
			character_option->select(i);
			break;
		}
	}
}

void StudioNpcGenerator::_character_picked(int p_index) {
	Dictionary preset = _get_current();
	if (updating_fields || preset.is_empty() || p_index < 0 || p_index >= character_option->get_item_count()) {
		return;
	}
	const String id = character_option->get_item_metadata(p_index);
	if (id.is_empty()) {
		preset.erase("character_id");
	} else {
		preset["character_id"] = id;
	}
	_set_dirty(true);
}

void StudioNpcGenerator::_scale_changed(double p_value, bool p_max) {
	Dictionary preset = _get_current();
	if (updating_fields || preset.is_empty()) {
		return;
	}
	preset[p_max ? "scale_max" : "scale_min"] = p_value;
	// Keep min <= max: moving one past the other moves both.
	if (double(preset["scale_min"]) > double(preset["scale_max"])) {
		preset[p_max ? "scale_min" : "scale_max"] = p_value;
		updating_fields = true;
		(p_max ? scale_min_spin : scale_max_spin)->set_value_no_signal(p_value);
		updating_fields = false;
	}
	_set_dirty(true);
}

void StudioNpcGenerator::_add_tint() {
	Dictionary preset = _get_current();
	if (preset.is_empty()) {
		return;
	}
	Array tints = preset.get("tints", Array());
	if (tints.size() >= MAX_TINTS) {
		return;
	}
	tints.push_back(Color(1, 1, 1).to_html(false));
	preset["tints"] = tints;
	_set_dirty(true);
	_rebuild_tints();
	preview_tint_option->select(tints.size());
	_show_preview_frame();
}

void StudioNpcGenerator::_tint_changed(const Color &p_color, int p_index) {
	Array tints = _get_current().get("tints", Array());
	if (p_index < 0 || p_index >= tints.size()) {
		return;
	}
	tints[p_index] = p_color.to_html(false);
	_set_dirty(true);
	preview_tint_option->set_item_text(p_index + 1, vformat(TTR("Tint %d (%s)"), p_index + 1, p_color.to_html(false)));
	preview_tint_option->select(p_index + 1);
	_show_preview_frame();
}

void StudioNpcGenerator::_remove_tint(int p_index) {
	Array tints = _get_current().get("tints", Array());
	if (p_index < 0 || p_index >= tints.size()) {
		return;
	}
	tints.remove_at(p_index);
	_set_dirty(true);
	// Rebuilt after this button's signal returns, since the rebuild frees the button.
	callable_mp(this, &StudioNpcGenerator::_rebuild_tints).call_deferred();
}

void StudioNpcGenerator::_tab_changed(int p_tab) {
	if (p_tab == TAB_STORY || p_tab == TAB_RPG) {
		active_sheet = p_tab == TAB_RPG ? SHEET_RPG : SHEET_STORY;
		_show_active_sheet();
	}
}

// ---------------------------------------------------------------------------
// Sheet tabs.

void StudioNpcGenerator::_fill_sheet(int p_sheet) {
	SheetEditor &sheet = sheets[p_sheet];
	const Dictionary preset = _get_current();
	updating_fields = true;
	sheet.sheet_edit->set_text(_npc_string(preset, _sheet_key(p_sheet, "sheet")));
	sheet.columns_spin->set_value_no_signal(_get_grid(p_sheet, true));
	sheet.rows_spin->set_value_no_signal(_get_grid(p_sheet, false));
	updating_fields = false;
	sheet.texture = StudioNpc::load_sheet(_npc_string(preset, _sheet_key(p_sheet, "sheet")));
	_update_frame_size_label(p_sheet);
	_rebuild_animation_list(p_sheet);
	_select_animation(p_sheet, _get_animations(p_sheet).is_empty() ? -1 : 0);
}

void StudioNpcGenerator::_update_frame_size_label(int p_sheet) {
	const SheetEditor &sheet = sheets[p_sheet];
	const String path = _npc_string(_get_current(), _sheet_key(p_sheet, "sheet"));
	if (sheet.texture.is_null()) {
		sheet.frame_size_label->set_text(path.is_empty() ? (p_sheet == SHEET_RPG ? TTR("Optional: a top-down sheet for maps. Without one, this preset doesn't appear on maps.") : TTR("Optional: a sidescroller sheet. Without one, this preset doesn't appear in scenes.")) : vformat(TTR("Can't load %s. Check that the file exists and has been imported."), path));
		return;
	}
	const int rows = _get_grid(p_sheet, false);
	const int columns = _get_grid(p_sheet, true);
	const int width = sheet.texture->get_width();
	const int height = sheet.texture->get_height();
	String text = vformat(TTR("Frame size: %d x %d px (sheet %d x %d, %d rows across x %d columns down)"), width / columns, height / rows, width, height, columns, rows);
	if (width % columns != 0 || height % rows != 0) {
		text += "\n" + TTR("The sheet doesn't divide evenly by this grid, so check Rows and Columns.");
	}
	sheet.frame_size_label->set_text(text);
}

void StudioNpcGenerator::_sheet_path_changed(const String &p_text, int p_sheet) {
	Dictionary preset = _get_current();
	if (updating_fields || preset.is_empty()) {
		return;
	}
	preset[_sheet_key(p_sheet, "sheet")] = p_text.strip_edges();
	sheets[p_sheet].texture = StudioNpc::load_sheet(p_text.strip_edges());
	_update_frame_size_label(p_sheet);
	if (p_sheet == active_sheet) {
		_show_active_sheet();
	}
	_set_dirty(true);
}

void StudioNpcGenerator::_grid_changed(double p_value, int p_sheet) {
	Dictionary preset = _get_current();
	if (updating_fields || preset.is_empty()) {
		return;
	}
	const SheetEditor &sheet = sheets[p_sheet];
	preset[_sheet_key(p_sheet, "columns")] = int(sheet.columns_spin->get_value());
	preset[_sheet_key(p_sheet, "rows")] = int(sheet.rows_spin->get_value());
	_update_frame_size_label(p_sheet);
	if (p_sheet == active_sheet) {
		_show_active_sheet();
	}
	_set_dirty(true);
}

void StudioNpcGenerator::_rebuild_animation_list(int p_sheet) {
	ItemList *list = sheets[p_sheet].animation_list;
	list->clear();
	const Array animations = _get_animations(p_sheet);
	for (int i = 0; i < animations.size(); i++) {
		list->add_item(_animation_label(animations[i]));
	}
}

void StudioNpcGenerator::_select_animation(int p_sheet, int p_index) {
	SheetEditor &sheet = sheets[p_sheet];
	const int count = _get_animations(p_sheet).size();
	sheet.current_animation = (p_index >= 0 && p_index < count) ? p_index : -1;
	if (sheet.current_animation >= 0) {
		sheet.animation_list->select(sheet.current_animation);
		sheet.animation_list->ensure_current_is_visible();
	} else {
		sheet.animation_list->deselect_all();
	}
	sheet.animation_fields->set_visible(sheet.current_animation >= 0);
	sheet.remove_animation_button->set_disabled(sheet.current_animation < 0);
	const Dictionary animation = _get_animation(p_sheet);
	if (!animation.is_empty()) {
		updating_fields = true;
		sheet.anim_name_edit->set_text(animation["name"]);
		sheet.anim_fps_spin->set_value_no_signal(animation["fps"]);
		sheet.anim_loop_check->set_pressed_no_signal(animation["loop"]);
		sheet.anim_row_spin->set_value_no_signal(animation["row"]);
		sheet.anim_start_spin->set_value_no_signal(animation["start_frame"]);
		sheet.anim_count_spin->set_value_no_signal(animation["frame_count"]);
		updating_fields = false;
	}
	_update_frame_mode_ui(p_sheet);
	if (p_sheet == active_sheet) {
		_restart_preview();
	}
}

void StudioNpcGenerator::_animation_selected(int p_index, int p_sheet) {
	_select_animation(p_sheet, p_index);
}

void StudioNpcGenerator::_add_animation(int p_sheet) {
	Dictionary preset = _get_current();
	if (preset.is_empty()) {
		return;
	}
	Array animations = _get_animations(p_sheet);
	preset[_sheet_key(p_sheet, "animations")] = animations;
	String name;
	const char *const *suggested = p_sheet == SHEET_RPG ? SUGGESTED_RPG_ANIMATIONS : SUGGESTED_STORY_ANIMATIONS;
	const int suggested_count = p_sheet == SHEET_RPG ? int(std_size(SUGGESTED_RPG_ANIMATIONS)) : int(std_size(SUGGESTED_STORY_ANIMATIONS));
	for (int i = 0; i < suggested_count && name.is_empty(); i++) {
		bool used = false;
		for (int a = 0; a < animations.size(); a++) {
			used = used || _npc_string(animations[a], "name") == suggested[i];
		}
		if (!used) {
			name = suggested[i];
		}
	}
	if (name.is_empty()) {
		name = "animation_" + itos(animations.size() + 1);
	}
	animations.push_back(_make_animation(name, p_sheet == SHEET_RPG ? DEFAULT_RPG_FPS : DEFAULT_STORY_FPS, 0, _get_grid(p_sheet, true), Array()));
	_rebuild_animation_list(p_sheet);
	_select_animation(p_sheet, animations.size() - 1);
	_set_dirty(true);
	sheets[p_sheet].anim_name_edit->grab_focus();
	sheets[p_sheet].anim_name_edit->select_all();
}

void StudioNpcGenerator::_remove_animation(int p_sheet) {
	const Dictionary animation = _get_animation(p_sheet);
	if (animation.is_empty()) {
		return;
	}
	delete_animation_sheet = p_sheet;
	delete_dialog->set_text(vformat(TTR("Remove the animation \"%s\"?"), String(animation["name"])));
	delete_dialog->popup_centered();
}

void StudioNpcGenerator::_anim_name_changed(const String &p_text, int p_sheet) {
	Dictionary animation = _get_animation(p_sheet);
	if (updating_fields || animation.is_empty()) {
		return;
	}
	animation["name"] = p_text.strip_edges();
	sheets[p_sheet].animation_list->set_item_text(sheets[p_sheet].current_animation, _animation_label(animation));
	_set_dirty(true);
}

void StudioNpcGenerator::_anim_value_changed(double p_value, int p_sheet) {
	Dictionary animation = _get_animation(p_sheet);
	if (updating_fields || animation.is_empty()) {
		return;
	}
	const SheetEditor &sheet = sheets[p_sheet];
	animation["fps"] = int(sheet.anim_fps_spin->get_value());
	animation["row"] = int(sheet.anim_row_spin->get_value());
	animation["start_frame"] = int(sheet.anim_start_spin->get_value());
	animation["frame_count"] = int(sheet.anim_count_spin->get_value());
	sheet.animation_list->set_item_text(sheet.current_animation, _animation_label(animation));
	if (p_sheet == active_sheet) {
		_restart_preview();
	}
	_set_dirty(true);
}

void StudioNpcGenerator::_anim_loop_toggled(bool p_pressed, int p_sheet) {
	Dictionary animation = _get_animation(p_sheet);
	if (updating_fields || animation.is_empty()) {
		return;
	}
	animation["loop"] = p_pressed;
	sheets[p_sheet].animation_list->set_item_text(sheets[p_sheet].current_animation, _animation_label(animation));
	if (p_sheet == active_sheet) {
		_restart_preview();
	}
	_set_dirty(true);
}

void StudioNpcGenerator::_manual_pick_toggled(bool p_pressed, int p_sheet) {
	if (p_sheet == active_sheet) {
		sheet_overlay->set_default_cursor_shape(p_pressed ? Control::CURSOR_POINTING_HAND : Control::CURSOR_ARROW);
	}
}

void StudioNpcGenerator::_clear_frames(int p_sheet) {
	Dictionary animation = _get_animation(p_sheet);
	if (animation.is_empty()) {
		return;
	}
	Array frames = animation["frames"];
	if (frames.is_empty()) {
		return;
	}
	frames.clear();
	_frames_changed(p_sheet);
}

void StudioNpcGenerator::_frames_changed(int p_sheet) {
	sheets[p_sheet].animation_list->set_item_text(sheets[p_sheet].current_animation, _animation_label(_get_animation(p_sheet)));
	_update_frame_mode_ui(p_sheet);
	if (p_sheet == active_sheet) {
		_restart_preview();
	}
	_set_dirty(true);
}

void StudioNpcGenerator::_update_frame_mode_ui(int p_sheet) {
	const SheetEditor &sheet = sheets[p_sheet];
	const Dictionary animation = _get_animation(p_sheet);
	const Array frames = animation.get("frames", Array());
	const bool picked = !frames.is_empty();
	// Picked frames replace Column / Start Frame / Frame Count until Clear Frames.
	sheet.anim_row_spin->set_editable(!picked);
	sheet.anim_start_spin->set_editable(!picked);
	sheet.anim_count_spin->set_editable(!picked);
	sheet.clear_frames_button->set_disabled(!picked);
	sheet.manual_pick_check->set_disabled(animation.is_empty());
	if (animation.is_empty()) {
		sheet.frames_label->set_text(String());
	} else if (!picked) {
		sheet.frames_label->set_text(TTR("Frames: none picked, so Column, Start Frame and Frame Count are used."));
	} else {
		PackedStringArray parts;
		for (int i = 0; i < frames.size(); i++) {
			parts.push_back(itos(int(frames[i])));
		}
		sheet.frames_label->set_text(vformat(TTR("Frames: [%s]"), String(", ").join(parts)));
	}
}

// Story: idle (cell 0) and walk (the second Column). RPG: Auto-Fill 4-Dir Walk, as on the Cast sub-tab.
// Animations with the generated names are replaced; others stay.
void StudioNpcGenerator::_reset_animations(int p_sheet) {
	Dictionary preset = _get_current();
	if (preset.is_empty()) {
		return;
	}
	if (p_sheet == SHEET_RPG && _get_grid(SHEET_RPG, false) < 4) {
		_set_status(TTR("Auto-Fill needs an RPG sheet with at least 4 Columns (down, left, right, up). Added idle and walk instead."));
	}
	const Array generated = StudioNpc::make_default_animations(preset, p_sheet == SHEET_RPG);
	PackedStringArray names;
	for (int i = 0; i < generated.size(); i++) {
		names.push_back(_npc_string(generated[i], "name"));
	}
	Array animations = _get_animations(p_sheet);
	preset[_sheet_key(p_sheet, "animations")] = animations;
	for (int i = animations.size() - 1; i >= 0; i--) {
		if (names.has(_npc_string(animations[i], "name"))) {
			animations.remove_at(i);
		}
	}
	for (int i = 0; i < generated.size(); i++) {
		animations.push_back(generated[i]);
	}
	_rebuild_animation_list(p_sheet);
	_select_animation(p_sheet, animations.size() - generated.size());
	_set_dirty(true);
}

// ---------------------------------------------------------------------------
// Files and batch import.

void StudioNpcGenerator::_browse(int p_sheet) {
	browse_sheet = p_sheet;
	const String current = sheets[p_sheet].sheet_edit->get_text().strip_edges();
	file_dialog->set_title(p_sheet == SHEET_RPG ? TTR("Choose an RPG Sheet") : TTR("Choose a Story Sheet"));
	file_dialog->set_current_dir(current.is_empty() ? String("res://characters") : current.get_base_dir());
	if (!current.is_empty()) {
		file_dialog->set_current_path(current);
	}
	file_dialog->popup_file_dialog();
}

void StudioNpcGenerator::_file_selected(const String &p_path) {
	sheets[browse_sheet].sheet_edit->set_text(p_path);
	_sheet_path_changed(p_path, browse_sheet);
}

void StudioNpcGenerator::_batch_pressed() {
	if (!data_loaded) {
		return;
	}
	batch_file_dialog->set_current_dir("res://characters");
	batch_file_dialog->popup_file_dialog();
}

void StudioNpcGenerator::_batch_files_selected(const PackedStringArray &p_paths) {
	batch_files = p_paths;
	if (batch_files.is_empty()) {
		return;
	}
	batch_files_label->set_text(vformat(TTR("%d sheets selected:\n%s"), batch_files.size(), String("\n").join(batch_files.slice(0, 8)) + (batch_files.size() > 8 ? String("\n...") : String())));
	if (batch_pool_edit->get_text().strip_edges().is_empty()) {
		batch_pool_edit->set_text(_npc_string(_get_current(), "pool"));
	}
	batch_dialog->popup_centered(Size2(460, 0) * EDSCALE);
}

// One preset per sheet name. In Auto mode "<name>_rpg.png" fills the RPG sheet of the same preset as
// "<name>.png" (or "<name>_sprites.png"), so story / RPG pairs become one preset. Each preset gets the
// default animations for the chosen grids.
void StudioNpcGenerator::_batch_confirmed() {
	const String pool = batch_pool_edit->get_text().strip_edges().to_lower();
	if (!pool.is_empty() && !_is_valid_tag(pool)) {
		EditorNode::get_singleton()->show_warning(TTR("A pool tag uses lowercase letters, digits and _ (for example facility_students)."), TTR("Batch Import"));
		return;
	}
	const BatchMode mode = BatchMode(batch_mode_option->get_selected());
	const String prefix = (installment_id.is_empty() ? String("npc") : installment_id + "_npc") + "_";

	HashMap<String, int> by_name; // Sheet name -> preset index created in this import.
	int created = 0;
	int paired = 0;
	for (const String &path : batch_files) {
		String name = path.get_file().get_basename();
		bool rpg = mode == BATCH_RPG;
		if (mode == BATCH_AUTO) {
			if (name.to_lower().ends_with("_rpg")) {
				rpg = true;
				name = name.substr(0, name.length() - 4);
			} else if (name.to_lower().ends_with("_sprites")) {
				name = name.substr(0, name.length() - 8);
			}
		}
		const String key = _sanitize(name);
		Dictionary preset;
		if (by_name.has(key)) {
			preset = presets[by_name[key]];
			paired++;
		} else {
			preset = _make_preset(_make_unique_id(prefix + key), pool);
			preset["story_columns"] = int(batch_story_columns_spin->get_value());
			preset["story_rows"] = int(batch_story_rows_spin->get_value());
			preset["rpg_columns"] = int(batch_rpg_columns_spin->get_value());
			preset["rpg_rows"] = int(batch_rpg_rows_spin->get_value());
			preset["story_animations"] = StudioNpc::make_default_animations(preset, false);
			preset["rpg_animations"] = StudioNpc::make_default_animations(preset, true);
			presets.push_back(preset);
			by_name[key] = presets.size() - 1;
			created++;
		}
		preset[rpg ? "rpg_sheet" : "story_sheet"] = path;
	}
	batch_files.clear();
	if (created == 0) {
		return;
	}
	_rebuild_list();
	_select_preset(presets.size() - 1);
	_set_dirty(true);
	String status = vformat(TTR("Created %d presets%s. Save All writes them."), created, pool.is_empty() ? String() : vformat(TTR(" in pool %s"), pool));
	if (paired > 0) {
		status += "\n" + vformat(TTR("%d RPG / story sheets were paired into the same preset by name."), paired);
	}
	_set_status(status);
}

// ---------------------------------------------------------------------------
// Preview and sheet (the active sheet tab's).

void StudioNpcGenerator::_show_active_sheet() {
	const SheetEditor &sheet = sheets[active_sheet];
	preview_heading->set_text(active_sheet == SHEET_RPG ? TTR("RPG Sheet Preview") : TTR("Story Sheet Preview"));
	preview_atlas->set_atlas(sheet.texture);
	sheet_rect->set_texture(sheet.texture);
	sheet_overlay->set_default_cursor_shape(sheet.manual_pick_check->is_pressed() ? Control::CURSOR_POINTING_HAND : Control::CURSOR_ARROW);
	_restart_preview();
}

void StudioNpcGenerator::_restart_preview() {
	preview_frame = 0;
	_show_preview_frame();
	_update_preview_timer();
}

void StudioNpcGenerator::_update_preview_timer() {
	const Dictionary animation = _get_animation(active_sheet);
	const bool run = preview_playing && is_visible_in_tree() && sheets[active_sheet].texture.is_valid() && StudioNpc::get_animation_cells(animation, _get_grid(active_sheet, true)).size() > 1;
	if (run) {
		preview_timer->set_wait_time(1.0 / MAX(1, int(animation["fps"])));
		preview_timer->start();
	} else {
		preview_timer->stop();
	}
	play_pause_button->set_text(preview_playing ? TTR("Pause") : TTR("Play"));
}

void StudioNpcGenerator::_preview_tick() {
	const Dictionary animation = _get_animation(active_sheet);
	const int count = StudioNpc::get_animation_cells(animation, _get_grid(active_sheet, true)).size();
	if (animation.is_empty() || count <= 0) {
		preview_timer->stop();
		return;
	}
	if (!bool(animation.get("loop", true)) && preview_frame >= count - 1) {
		preview_playing = false; // A one-shot animation stops on its last frame.
		_update_preview_timer();
		return;
	}
	preview_frame = (preview_frame + 1) % count;
	_show_preview_frame();
}

void StudioNpcGenerator::_show_preview_frame() {
	sheet_overlay->queue_redraw();
	const Dictionary preset = _get_current();
	const Array tints = preset.get("tints", Array());
	const int tint_index = preview_tint_option->get_selected() - 1;
	preview_rect->set_self_modulate((tint_index >= 0 && tint_index < tints.size()) ? Color::html(tints[tint_index]) : Color(1, 1, 1));

	const SheetEditor &sheet = sheets[active_sheet];
	const Dictionary animation = _get_animation(active_sheet);
	const int rows = _get_grid(active_sheet, false);
	const int columns = _get_grid(active_sheet, true);
	String problem;
	if (preset.is_empty()) {
		problem = String(" ");
	} else if (sheet.texture.is_null()) {
		problem = active_sheet == SHEET_RPG ? TTR("No RPG sheet loaded.") : TTR("No story sheet loaded.");
	} else if (animation.is_empty()) {
		problem = TTR("Add or select an animation to preview it. Without \"idle\", the game shows cell 0.");
	}
	const int frame_w = problem.is_empty() ? sheet.texture->get_width() / columns : 0;
	const int frame_h = problem.is_empty() ? sheet.texture->get_height() / rows : 0;
	if (problem.is_empty() && (frame_w <= 0 || frame_h <= 0)) {
		problem = TTR("Rows or Columns are larger than the sheet has pixels.");
	}
	const Vector<int> cells = StudioNpc::get_animation_cells(animation, columns);
	const int index = cells.is_empty() ? 0 : cells[preview_frame % cells.size()];
	if (problem.is_empty() && index >= columns * rows) {
		problem = vformat(TTR("Frame %d of \"%s\" is outside the sheet (%d rows across x %d columns down)."), preview_frame + 1, String(animation["name"]), columns, rows);
	}
	if (!problem.is_empty()) {
		preview_rect->set_texture(Ref<Texture2D>());
		preview_label->set_text(problem.strip_edges());
		return;
	}
	preview_atlas->set_region(Rect2((index % columns) * frame_w, (index / columns) * frame_h, frame_w, frame_h));
	preview_rect->set_texture(preview_atlas);
	preview_rect->set_custom_minimum_size(Size2(frame_w, frame_h) * 2);
	preview_label->set_text(vformat(TTR("%s: frame %d of %d at %d fps"), String(animation["name"]), preview_frame + 1, cells.size(), int(animation["fps"])));
}

void StudioNpcGenerator::_play_pause_pressed() {
	preview_playing = !preview_playing;
	const Dictionary animation = _get_animation(active_sheet);
	const int count = StudioNpc::get_animation_cells(animation, _get_grid(active_sheet, true)).size();
	if (preview_playing && !bool(animation.get("loop", true)) && preview_frame >= count - 1) {
		preview_frame = 0; // Replay a one-shot animation from the start.
		_show_preview_frame();
	}
	_update_preview_timer();
}

bool StudioNpcGenerator::_get_sheet_layout(Rect2 &r_cell_area, Size2 &r_cell_size, int &r_columns, int &r_rows) const {
	const Ref<Texture2D> &texture = sheets[active_sheet].texture;
	if (_get_current().is_empty() || texture.is_null()) {
		return false;
	}
	const int tex_w = texture->get_width();
	const int tex_h = texture->get_height();
	r_columns = _get_grid(active_sheet, true);
	r_rows = _get_grid(active_sheet, false);
	const int frame_w = tex_w / r_columns; // Same integer frame size the preview cuts with.
	const int frame_h = tex_h / r_rows;
	if (tex_w <= 0 || tex_h <= 0 || frame_w <= 0 || frame_h <= 0) {
		return false;
	}
	// Same math as TextureRect::STRETCH_KEEP_ASPECT_CENTERED, so the grid lines up with the drawn sheet.
	const Size2 size = sheet_overlay->get_size();
	int drawn_w = tex_w * size.height / tex_h;
	int drawn_h = size.height;
	if (drawn_w > size.width) {
		drawn_w = size.width;
		drawn_h = tex_h * drawn_w / tex_w;
	}
	if (drawn_w <= 0 || drawn_h <= 0) {
		return false;
	}
	const Size2 scale(real_t(drawn_w) / tex_w, real_t(drawn_h) / tex_h);
	r_cell_size = Size2(frame_w, frame_h) * scale;
	r_cell_area = Rect2(Point2((size.width - drawn_w) / 2, (size.height - drawn_h) / 2), r_cell_size * Size2(r_columns, r_rows));
	return true;
}

// Blue on the cells the selected animation uses, the grid, and a yellow outline on the playing cell.
void StudioNpcGenerator::_sheet_overlay_draw() {
	Rect2 area;
	Size2 cell;
	int columns = 0;
	int rows = 0;
	if (!_get_sheet_layout(area, cell, columns, rows)) {
		return;
	}
	const auto cell_rect = [&](int p_index) {
		return Rect2(area.position + Vector2(p_index % columns, p_index / columns) * cell, cell);
	};
	const Vector<int> cells = StudioNpc::get_animation_cells(_get_animation(active_sheet), columns);
	Vector<int> filled;
	for (int index : cells) {
		if (index >= 0 && index < columns * rows && !filled.has(index)) {
			sheet_overlay->draw_rect(cell_rect(index), Color(0.3, 0.6, 1.0, 0.35));
			filled.push_back(index);
		}
	}
	const Color grid_color(1, 1, 1, 0.3);
	for (int c = 0; c <= columns; c++) {
		const real_t x = area.position.x + c * cell.x;
		sheet_overlay->draw_line(Vector2(x, area.position.y), Vector2(x, area.get_end().y), grid_color);
	}
	for (int r = 0; r <= rows; r++) {
		const real_t y = area.position.y + r * cell.y;
		sheet_overlay->draw_line(Vector2(area.position.x, y), Vector2(area.get_end().x, y), grid_color);
	}
	if (!cells.is_empty()) {
		const int playing = cells[preview_frame % cells.size()];
		if (playing >= 0 && playing < columns * rows) {
			sheet_overlay->draw_rect(cell_rect(playing), Color(1.0, 0.85, 0.2), false, 2 * EDSCALE);
		}
	}
}

// With Manual Frame Pick on: left-click adds the cell to the selected animation, right-click removes the last.
void StudioNpcGenerator::_sheet_overlay_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_null() || !mb->is_pressed() || !sheets[active_sheet].manual_pick_check->is_pressed()) {
		return;
	}
	Dictionary animation = _get_animation(active_sheet);
	Rect2 area;
	Size2 cell;
	int columns = 0;
	int rows = 0;
	if (animation.is_empty() || !_get_sheet_layout(area, cell, columns, rows)) {
		return;
	}
	Array frames = animation["frames"];
	if (mb->get_button_index() == MouseButton::LEFT) {
		const Vector2 local = (mb->get_position() - area.position) / cell;
		const int col = Math::floor(local.x);
		const int row = Math::floor(local.y);
		if (col < 0 || col >= columns || row < 0 || row >= rows) {
			return; // Outside the grid.
		}
		frames.push_back(row * columns + col);
	} else if (mb->get_button_index() == MouseButton::RIGHT) {
		if (frames.is_empty()) {
			return;
		}
		frames.pop_back();
	} else {
		return;
	}
	sheet_overlay->accept_event();
	_frames_changed(active_sheet);
}

// ---------------------------------------------------------------------------

void StudioNpcGenerator::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED) {
		if (!is_visible_in_tree()) {
			preview_timer->stop();
		} else if (!dirty) {
			_load_from_disk(); // Pick up edits made outside Studio. Unsaved edits are kept.
		} else {
			_update_preview_timer();
		}
	}
}

void StudioNpcGenerator::set_installment_id(const String &p_installment_id) {
	installment_id = p_installment_id;
}

static StudioDragNumber *_npc_spin(double p_min, double p_max, double p_step) {
	StudioDragNumber *spin = memnew(StudioDragNumber);
	spin->set_min(p_min);
	spin->set_max(p_max);
	spin->set_step(p_step);
	return spin;
}

static void _npc_row(GridContainer *p_grid, const String &p_label, Control *p_widget, const String &p_tooltip = String()) {
	Label *label = memnew(Label);
	label->set_text(p_label);
	label->set_tooltip_text(p_tooltip);
	label->set_mouse_filter(Control::MOUSE_FILTER_PASS);
	p_grid->add_child(label);
	p_widget->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	if (!p_tooltip.is_empty()) {
		p_widget->set_tooltip_text(p_tooltip);
	}
	p_grid->add_child(p_widget);
}

static GridContainer *_npc_grid(Control *p_parent) {
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	p_parent->add_child(grid);
	return grid;
}

StudioNpcGenerator::StudioNpcGenerator() {
	HSplitContainer *columns = StudioUI::make_columns();
	add_child(columns);

	// Left: the preset list.
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	columns->add_child(StudioUI::frame(left));
	Label *heading = memnew(Label);
	heading->set_text(TTRC("NPC Presets"));
	StudioTheme::make_header(heading);
	heading->set_tooltip_text(TTRC("Tier 3 ambience walkers and Tier 4 prop NPCs. Main and side-quest cast live on the Cast sub-tab."));
	heading->set_mouse_filter(MOUSE_FILTER_PASS);
	left->add_child(heading);
	preset_tree = memnew(StudioFolderTree);
	preset_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	preset_tree->set_tooltip_text(TTRC("Ctrl+Click or Shift+Click selects several presets; drag them onto a folder. Right-click for Duplicate, Cut, Paste, Delete and Move to Folder."));
	preset_tree->connect("entry_selected", callable_mp(this, &StudioNpcGenerator::_preset_selected));
	preset_tree->connect("move_requested", callable_mp(this, &StudioNpcGenerator::_move_presets));
	preset_tree->connect("duplicate_requested", callable_mp(this, &StudioNpcGenerator::_duplicate_presets));
	preset_tree->connect("delete_requested", callable_mp(this, &StudioNpcGenerator::_delete_presets));
	preset_tree->set_delete_confirmation(true, TTRC("Props that use these presets keep their IDs as text. Nothing is written until Save All."));
	preset_tree->set_list_key("npc_presets");
	left->add_child(preset_tree);
	new_button = memnew(Button);
	new_button->set_text(TTRC("+ New Preset"));
	new_button->connect(SceneStringName(pressed), callable_mp(this, &StudioNpcGenerator::_new_preset));
	left->add_child(new_button);
	batch_button = memnew(Button);
	batch_button->set_text(TTRC("+ Batch Import Sheets..."));
	batch_button->set_tooltip_text(TTRC("Pick several PNG sheets at once; each becomes a preset in the pool and grid you choose."));
	batch_button->connect(SceneStringName(pressed), callable_mp(this, &StudioNpcGenerator::_batch_pressed));
	left->add_child(batch_button);
	delete_button = memnew(Button);
	delete_button->set_text(TTRC("Delete..."));
	StudioUI::style_delete_button(delete_button);
	delete_button->connect(SceneStringName(pressed), callable_mp(this, &StudioNpcGenerator::_delete_pressed));
	left->add_child(delete_button);
	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	// Center: identity over the Story Sheet / RPG Sheet / Variety tabs.
	VBoxContainer *center_box = memnew(VBoxContainer);
	center_box->set_h_size_flags(SIZE_EXPAND_FILL);
	center_box->set_stretch_ratio(1.4);
	columns->add_child(StudioUI::frame(center_box));
	center = center_box;
	HBoxContainer *identity = memnew(HBoxContainer);
	center_box->add_child(StudioUI::frame(identity));
	Label *id_label = memnew(Label);
	id_label->set_text(TTRC("Preset ID"));
	identity->add_child(id_label);
	id_edit = memnew(LineEdit);
	id_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	id_edit->set_placeholder("rm_npc_student_a");
	id_edit->set_tooltip_text(TTRC("Lowercase letters, digits and _; props refer to presets by this ID."));
	id_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioNpcGenerator::_id_changed));
	identity->add_child(id_edit);
	Label *pool_label = memnew(Label);
	pool_label->set_text(TTRC("Pool"));
	identity->add_child(pool_label);
	pool_edit = memnew(LineEdit);
	pool_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	pool_edit->set_placeholder("facility_students");
	pool_edit->set_tooltip_text(TTRC("A tag shared by presets that crowd together. A scene or map's Ambience Crowd picks random presets from one pool."));
	pool_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioNpcGenerator::_pool_changed));
	identity->add_child(pool_edit);
	pool_option = memnew(OptionButton);
	pool_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioNpcGenerator::_pool_picked));
	identity->add_child(pool_option);

	tabs = memnew(TabContainer);
	tabs->set_v_size_flags(SIZE_EXPAND_FILL);
	tabs->connect("tab_changed", callable_mp(this, &StudioNpcGenerator::_tab_changed));
	center_box->add_child(tabs);

	for (int s = 0; s < SHEET_MAX; s++) {
		SheetEditor &sheet = sheets[s];
		ScrollContainer *scroll = memnew(ScrollContainer);
		scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
		tabs->add_child(scroll);
		tabs->set_tab_title(s, s == SHEET_RPG ? TTRC("RPG Sheet") : TTRC("Story Sheet"));
		VBoxContainer *box = memnew(VBoxContainer);
		box->set_h_size_flags(SIZE_EXPAND_FILL);
		scroll->add_child(box);

		GridContainer *grid = _npc_grid(box);
		HBoxContainer *sheet_row = memnew(HBoxContainer);
		sheet.sheet_edit = memnew(LineEdit);
		sheet.sheet_edit->set_h_size_flags(SIZE_EXPAND_FILL);
		sheet.sheet_edit->set_placeholder(s == SHEET_RPG ? String("res://characters/student_a_rpg.png") : String("res://characters/student_a.png"));
		sheet.sheet_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioNpcGenerator::_sheet_path_changed).bind(s));
		sheet_row->add_child(sheet.sheet_edit);
		Button *browse = memnew(Button);
		browse->set_text(TTRC("Browse..."));
		browse->connect(SceneStringName(pressed), callable_mp(this, &StudioNpcGenerator::_browse).bind(s));
		sheet_row->add_child(browse);
		_npc_row(grid, TTRC("Sheet"), sheet_row);
		sheet.columns_spin = _npc_spin(1, MAX_GRID, 1);
		sheet.columns_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioNpcGenerator::_grid_changed).bind(s));
		_npc_row(grid, TTRC("Rows"), sheet.columns_spin, TTRC("Frames across the sheet, left to right (as on the Cast sub-tab)."));
		sheet.rows_spin = _npc_spin(1, MAX_GRID, 1);
		sheet.rows_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioNpcGenerator::_grid_changed).bind(s));
		_npc_row(grid, TTRC("Columns"), sheet.rows_spin, s == SHEET_RPG ? TTRC("Frame strips down the sheet; MZ sheets have 4 (down, left, right, up).") : TTRC("Frame strips down the sheet, top to bottom."));
		sheet.frame_size_label = memnew(Label);
		sheet.frame_size_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		box->add_child(sheet.frame_size_label);

		Label *hint = memnew(Label);
		hint->set_text(s == SHEET_RPG ? TTRC("Maps play walk_<direction> (or walk) while moving and idle_<direction> (or idle) while standing. Without them, cell 0 is shown.") : TTRC("Scenes play \"walk\" while moving and \"idle\" while standing (mirrored when facing left). Without them, cell 0 is shown."));
		hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		hint->add_theme_color_override(SceneStringName(font_color), Color(0.7, 0.7, 0.7));
		box->add_child(hint);
		Button *reset = memnew(Button);
		reset->set_text(s == SHEET_RPG ? TTRC("Auto-Fill 4-Dir Walk") : TTRC("Default Idle + Walk"));
		reset->set_tooltip_text(s == SHEET_RPG ? TTRC("Create walk_* and idle_* for down, left, right and up from the sheet's first four Columns, replacing animations with those names.") : TTRC("Create idle (cell 0) and walk (the second Column), replacing animations with those names."));
		reset->connect(SceneStringName(pressed), callable_mp(this, &StudioNpcGenerator::_reset_animations).bind(s));
		box->add_child(reset);

		VBoxContainer *animations_box = memnew(VBoxContainer);
		box->add_child(StudioUI::frame(animations_box));
		Label *animations_heading = memnew(Label);
		animations_heading->set_text(TTRC("Animations"));
		StudioTheme::make_header(animations_heading);
		animations_box->add_child(animations_heading);
		sheet.animation_list = memnew(ItemList);
		sheet.animation_list->set_custom_minimum_size(Size2(0, 110) * EDSCALE);
		sheet.animation_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioNpcGenerator::_animation_selected).bind(s));
		animations_box->add_child(sheet.animation_list);
		HBoxContainer *animation_buttons = memnew(HBoxContainer);
		animations_box->add_child(animation_buttons);
		Button *add_animation = memnew(Button);
		add_animation->set_text(TTRC("+ Animation"));
		add_animation->connect(SceneStringName(pressed), callable_mp(this, &StudioNpcGenerator::_add_animation).bind(s));
		animation_buttons->add_child(add_animation);
		sheet.remove_animation_button = memnew(Button);
		sheet.remove_animation_button->set_text(TTRC("Remove"));
		StudioUI::style_delete_button(sheet.remove_animation_button);
		sheet.remove_animation_button->connect(SceneStringName(pressed), callable_mp(this, &StudioNpcGenerator::_remove_animation).bind(s));
		animation_buttons->add_child(sheet.remove_animation_button);

		VBoxContainer *fields = memnew(VBoxContainer);
		animations_box->add_child(fields);
		sheet.animation_fields = fields;
		GridContainer *anim_grid = _npc_grid(fields);
		sheet.anim_name_edit = memnew(LineEdit);
		sheet.anim_name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioNpcGenerator::_anim_name_changed).bind(s));
		_npc_row(anim_grid, TTRC("Name"), sheet.anim_name_edit);
		sheet.anim_fps_spin = _npc_spin(1, 60, 1);
		sheet.anim_fps_spin->set_suffix("fps");
		sheet.anim_fps_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioNpcGenerator::_anim_value_changed).bind(s));
		_npc_row(anim_grid, TTRC("FPS"), sheet.anim_fps_spin);
		sheet.anim_loop_check = memnew(CheckBox);
		sheet.anim_loop_check->set_text(TTRC("Repeat (off: plays once and holds the last frame)"));
		sheet.anim_loop_check->connect(SceneStringName(toggled), callable_mp(this, &StudioNpcGenerator::_anim_loop_toggled).bind(s));
		_npc_row(anim_grid, TTRC("Loop"), sheet.anim_loop_check);
		sheet.anim_row_spin = _npc_spin(0, MAX_GRID - 1, 1);
		sheet.anim_row_spin->set_default_value(0);
		sheet.anim_row_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioNpcGenerator::_anim_value_changed).bind(s));
		_npc_row(anim_grid, TTRC("Column"), sheet.anim_row_spin, TTRC("Which strip of frames, counted from the top."));
		sheet.anim_start_spin = _npc_spin(0, MAX_GRID - 1, 1);
		sheet.anim_start_spin->set_default_value(0);
		sheet.anim_start_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioNpcGenerator::_anim_value_changed).bind(s));
		_npc_row(anim_grid, TTRC("Start Frame"), sheet.anim_start_spin);
		sheet.anim_count_spin = _npc_spin(1, MAX_GRID * MAX_GRID, 1);
		sheet.anim_count_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioNpcGenerator::_anim_value_changed).bind(s));
		_npc_row(anim_grid, TTRC("Frame Count"), sheet.anim_count_spin);
		HBoxContainer *pick_row = memnew(HBoxContainer);
		fields->add_child(pick_row);
		sheet.manual_pick_check = memnew(CheckBox);
		sheet.manual_pick_check->set_text(TTRC("Manual Frame Pick"));
		sheet.manual_pick_check->set_tooltip_text(TTRC("Click cells on the sheet (right column) to add them in order; right-click removes the last."));
		sheet.manual_pick_check->connect(SceneStringName(toggled), callable_mp(this, &StudioNpcGenerator::_manual_pick_toggled).bind(s));
		pick_row->add_child(sheet.manual_pick_check);
		sheet.clear_frames_button = memnew(Button);
		sheet.clear_frames_button->set_text(TTRC("Clear Frames"));
		sheet.clear_frames_button->connect(SceneStringName(pressed), callable_mp(this, &StudioNpcGenerator::_clear_frames).bind(s));
		pick_row->add_child(sheet.clear_frames_button);
		sheet.frames_label = memnew(Label);
		sheet.frames_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		fields->add_child(sheet.frames_label);
	}

	// Variety: scale range and tints.
	ScrollContainer *variety_scroll = memnew(ScrollContainer);
	variety_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	tabs->add_child(variety_scroll);
	tabs->set_tab_title(TAB_VARIETY, TTRC("Variety"));
	VBoxContainer *variety_box = memnew(VBoxContainer);
	variety_box->set_h_size_flags(SIZE_EXPAND_FILL);
	variety_scroll->add_child(variety_box);
	GridContainer *variety_grid = _npc_grid(variety_box);
	character_option = memnew(OptionButton);
	character_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioNpcGenerator::_character_picked));
	_npc_row(variety_grid, TTRC("Character"), character_option, TTRC("Set when this preset is a named character: 3D crowd zones don't spawn it while that character's NPC is in the area."));
	scale_min_spin = _npc_spin(0.25, 4.0, 0.05);
	scale_min_spin->set_default_value(1.0);
	scale_min_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioNpcGenerator::_scale_changed).bind(false));
	_npc_row(variety_grid, TTRC("Scale Min"), scale_min_spin, TTRC("Each crowd walker gets a random size between Scale Min and Scale Max."));
	scale_max_spin = _npc_spin(0.25, 4.0, 0.05);
	scale_max_spin->set_default_value(1.0);
	scale_max_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioNpcGenerator::_scale_changed).bind(true));
	_npc_row(variety_grid, TTRC("Scale Max"), scale_max_spin);
	Label *tint_heading = memnew(Label);
	tint_heading->set_text(TTRC("Tint Variants (optional)"));
	StudioTheme::make_header(tint_heading);
	variety_box->add_child(tint_heading);
	tint_box = memnew(VBoxContainer);
	variety_box->add_child(tint_box);

	// Right: the animated preview over the clickable sheet.
	VSplitContainer *right_split = memnew(VSplitContainer);
	right_split->set_h_size_flags(SIZE_EXPAND_FILL);
	columns->add_child(right_split);
	right = right_split;

	VBoxContainer *preview_box = memnew(VBoxContainer);
	right_split->add_child(StudioUI::frame(preview_box));
	preview_heading = memnew(Label);
	preview_box->add_child(preview_heading);
	HBoxContainer *transport = memnew(HBoxContainer);
	preview_box->add_child(transport);
	play_pause_button = memnew(Button);
	play_pause_button->set_custom_minimum_size(Size2(64, 0) * EDSCALE);
	play_pause_button->connect(SceneStringName(pressed), callable_mp(this, &StudioNpcGenerator::_play_pause_pressed));
	transport->add_child(play_pause_button);
	preview_tint_option = memnew(OptionButton);
	preview_tint_option->set_tooltip_text(TTRC("Preview one of the Variety tab's tints."));
	preview_tint_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioNpcGenerator::_show_preview_frame).unbind(1));
	transport->add_child(preview_tint_option);
	ScrollContainer *preview_scroll = memnew(ScrollContainer);
	preview_scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	preview_scroll->set_custom_minimum_size(Size2(0, 160) * EDSCALE);
	preview_box->add_child(preview_scroll);
	CenterContainer *preview_center = memnew(CenterContainer);
	preview_center->set_h_size_flags(SIZE_EXPAND_FILL);
	preview_center->set_v_size_flags(SIZE_EXPAND_FILL);
	preview_scroll->add_child(preview_center);
	preview_atlas.instantiate();
	preview_rect = memnew(TextureRect);
	preview_rect->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	preview_rect->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	preview_rect->set_texture_filter(TEXTURE_FILTER_NEAREST);
	preview_center->add_child(preview_rect);
	preview_label = memnew(Label);
	preview_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	preview_box->add_child(preview_label);

	VBoxContainer *sheet_box = memnew(VBoxContainer);
	sheet_box->set_v_size_flags(SIZE_EXPAND_FILL);
	right_split->add_child(StudioUI::frame(sheet_box));
	Label *sheet_heading = memnew(Label);
	sheet_heading->set_text(TTRC("Sheet (yellow: playing frame, blue: this animation's frames)"));
	StudioTheme::make_header(sheet_heading);
	sheet_heading->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	sheet_box->add_child(sheet_heading);
	sheet_rect = memnew(TextureRect);
	sheet_rect->set_v_size_flags(SIZE_EXPAND_FILL);
	sheet_rect->set_custom_minimum_size(Size2(200, 160) * EDSCALE);
	sheet_rect->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	sheet_rect->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	sheet_rect->set_texture_filter(TEXTURE_FILTER_NEAREST);
	sheet_box->add_child(sheet_rect);
	sheet_overlay = memnew(Control);
	sheet_overlay->set_mouse_filter(Control::MOUSE_FILTER_STOP);
	sheet_overlay->connect(SceneStringName(draw), callable_mp(this, &StudioNpcGenerator::_sheet_overlay_draw));
	sheet_overlay->connect(SceneStringName(gui_input), callable_mp(this, &StudioNpcGenerator::_sheet_overlay_gui_input));
	sheet_overlay->connect(SceneStringName(resized), callable_mp((CanvasItem *)sheet_overlay, &CanvasItem::queue_redraw));
	sheet_rect->add_child(sheet_overlay);
	sheet_overlay->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);

	preview_timer = memnew(Timer);
	preview_timer->connect("timeout", callable_mp(this, &StudioNpcGenerator::_preview_tick));
	add_child(preview_timer);

	center->hide();
	right->hide();

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	file_dialog->add_filter("*.png", TTRC("PNG Images"));
	file_dialog->connect("file_selected", callable_mp(this, &StudioNpcGenerator::_file_selected));
	add_child(file_dialog);

	batch_file_dialog = memnew(EditorFileDialog);
	batch_file_dialog->set_title(TTRC("Batch Import NPC Sheets"));
	batch_file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILES);
	batch_file_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	batch_file_dialog->add_filter("*.png", TTRC("PNG Images"));
	batch_file_dialog->connect("files_selected", callable_mp(this, &StudioNpcGenerator::_batch_files_selected));
	add_child(batch_file_dialog);

	batch_dialog = memnew(ConfirmationDialog);
	batch_dialog->set_title(TTRC("Batch Import NPC Sheets"));
	batch_dialog->set_ok_button_text(TTRC("Create Presets"));
	VBoxContainer *batch_body = memnew(VBoxContainer);
	batch_dialog->add_child(batch_body);
	batch_files_label = memnew(Label);
	batch_body->add_child(batch_files_label);
	GridContainer *batch_grid = _npc_grid(batch_body);
	batch_pool_edit = memnew(LineEdit);
	batch_pool_edit->set_placeholder("facility_students");
	_npc_row(batch_grid, TTRC("Pool"), batch_pool_edit, TTRC("Every new preset gets this pool tag."));
	batch_mode_option = memnew(OptionButton);
	batch_mode_option->add_item(TTRC("Auto: *_rpg.png are RPG sheets"));
	batch_mode_option->add_item(TTRC("All Story Sheets"));
	batch_mode_option->add_item(TTRC("All RPG Sheets"));
	_npc_row(batch_grid, TTRC("Sheets Are"), batch_mode_option, TTRC("Auto pairs name.png (or name_sprites.png) with name_rpg.png into one preset."));
	batch_story_columns_spin = _npc_spin(1, MAX_GRID, 1);
	batch_story_columns_spin->set_default_value(DEFAULT_STORY_COLUMNS);
	batch_story_columns_spin->set_value(DEFAULT_STORY_COLUMNS);
	_npc_row(batch_grid, TTRC("Story Rows"), batch_story_columns_spin, TTRC("Frames from left to right on the story sheets."));
	batch_story_rows_spin = _npc_spin(1, MAX_GRID, 1);
	batch_story_rows_spin->set_default_value(DEFAULT_STORY_ROWS);
	batch_story_rows_spin->set_value(DEFAULT_STORY_ROWS);
	_npc_row(batch_grid, TTRC("Story Columns"), batch_story_rows_spin, TTRC("Frame strips from top to bottom on the story sheets."));
	batch_rpg_columns_spin = _npc_spin(1, MAX_GRID, 1);
	batch_rpg_columns_spin->set_default_value(DEFAULT_RPG_COLUMNS);
	batch_rpg_columns_spin->set_value(DEFAULT_RPG_COLUMNS);
	_npc_row(batch_grid, TTRC("RPG Rows"), batch_rpg_columns_spin, TTRC("Frames per direction on the RPG sheets."));
	batch_rpg_rows_spin = _npc_spin(1, MAX_GRID, 1);
	batch_rpg_rows_spin->set_default_value(DEFAULT_RPG_ROWS);
	batch_rpg_rows_spin->set_value(DEFAULT_RPG_ROWS);
	_npc_row(batch_grid, TTRC("RPG Columns"), batch_rpg_rows_spin, TTRC("Direction strips on the RPG sheets."));
	Label *batch_hint = memnew(Label);
	batch_hint->set_text(TTRC("Each preset gets default animations: idle + walk on story sheets, 4-direction walk / idle on RPG sheets."));
	batch_hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	batch_body->add_child(batch_hint);
	batch_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioNpcGenerator::_batch_confirmed));
	add_child(batch_dialog);

	delete_dialog = memnew(ConfirmationDialog);
	delete_dialog->set_title(TTRC("Delete"));
	delete_dialog->set_ok_button_text(TTRC("Delete"));
	StudioUI::style_delete_button(delete_dialog->get_ok_button());
	delete_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioNpcGenerator::_delete_confirmed));
	add_child(delete_dialog);
}
