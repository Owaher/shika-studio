/**************************************************************************/
/*  studio_characters_page.cpp                                            */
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

#include "studio_characters_page.h"

#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/plugins/studio_folder_tree.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/plugins/studio_dock_window.h"
#include "editor/plugins/studio_theme.h"
#include "editor/themes/editor_scale.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/button.h"
#include "scene/gui/center_container.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/control.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/timer.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_stream.h"

static constexpr const char *CHARACTERS_PATH = "res://data/characters.json";
static constexpr int DEFAULT_COLUMNS = 13;
static constexpr int DEFAULT_ROWS = 4;
static constexpr int DEFAULT_FPS = 8;
static constexpr int DEFAULT_RPG_COLUMNS = 3;
static constexpr int DEFAULT_RPG_ROWS = 4;
static constexpr int DEFAULT_RPG_FPS = 6;
static constexpr int DEFAULT_PORTRAIT_COLUMNS = 4; // MZ face sheets: 4 x 2 cells of 144 px.
static constexpr int DEFAULT_PORTRAIT_ROWS = 2;
static constexpr int MZ_PORTRAIT_CELL = 144;
static constexpr int MAX_GRID = 64;

// Offered in order by "+ Animation" until each name is used.
static constexpr const char *SUGGESTED_STORY_ANIMATIONS[] = { "idle", "walk", "walk_up", "walk_down", "talk", "sit", "react" };
// Optional on a side sheet: played walking away from (W) and toward (S) the camera in Free movement.
static constexpr const char *VERTICAL_WALK_ANIMATIONS[] = { "walk_up", "walk_down" };
static constexpr const char *SUGGESTED_RPG_ANIMATIONS[] = { "walk_down", "walk_left", "walk_right", "walk_up", "idle" };
// Expression names given to cells 0-3 of a new character.
static constexpr const char *DEFAULT_EXPRESSIONS[] = { "neutral", "happy", "sad", "confused" };
// MZ row order of a 4-direction RPG sheet.
static constexpr const char *RPG_DIRECTIONS[] = { "down", "left", "right", "up" };

static bool _is_valid_character_id(const String &p_id) {
	return p_id.is_valid_ascii_identifier() && p_id == p_id.to_lower();
}

static bool _has_character_id(const Array &p_characters, const String &p_id, int p_skip_index) {
	for (int i = 0; i < p_characters.size(); i++) {
		if (i != p_skip_index && String(Dictionary(p_characters[i]).get("id", String())) == p_id) {
			return true;
		}
	}
	return false;
}

static Ref<Texture2D> _load_texture(const String &p_path) {
	if (p_path.is_empty() || !ResourceLoader::exists(p_path, "Texture2D")) {
		return Ref<Texture2D>();
	}
	return ResourceLoader::load(p_path, "Texture2D");
}

static int _get_int(const Dictionary &p_dict, const String &p_key, int p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? int(value) : p_default;
}

static String _get_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

// Fills an animation list's missing fields and turns JSON floats back into ints. Unknown keys stay.
static Array _normalize_animations(const Variant &p_value, int p_default_fps) {
	const Array in = p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array();
	Array animations;
	for (int i = 0; i < in.size(); i++) {
		if (in[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary animation = in[i];
		animation["name"] = _get_string(animation, "name");
		animation["row"] = MAX(0, _get_int(animation, "row", 0));
		animation["start_frame"] = MAX(0, _get_int(animation, "start_frame", 0));
		animation["frame_count"] = MAX(1, _get_int(animation, "frame_count", 1));
		animation["fps"] = CLAMP(_get_int(animation, "fps", p_default_fps), 1, 60);
		const Variant loop = animation.get("loop", true);
		animation["loop"] = loop.get_type() == Variant::BOOL ? bool(loop) : true;
		// Optional picked cells (row * columns + col). Empty means Row / Start Frame / Frame Count are used.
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

// Fills in missing fields of a character. The left-facing setting is gone (the Play tab always
// mirrors when facing left), so older records' left_mode / flip_left are dropped here.
static void _normalize_character(Dictionary &r_character) {
	r_character["id"] = _get_string(r_character, "id");
	r_character["display_name"] = _get_string(r_character, "display_name");
	r_character["sprite_sheet"] = _get_string(r_character, "sprite_sheet");
	r_character["rows"] = CLAMP(_get_int(r_character, "rows", DEFAULT_ROWS), 1, MAX_GRID);
	r_character["columns"] = CLAMP(_get_int(r_character, "columns", DEFAULT_COLUMNS), 1, MAX_GRID);
	const int fps = CLAMP(_get_int(r_character, "fps", DEFAULT_FPS), 1, 60);
	r_character["fps"] = fps;
	r_character.erase("flip_left");
	r_character.erase("left_mode");
	r_character["animations"] = _normalize_animations(r_character.get("animations", Array()), fps);

	r_character["rpg_sprite_sheet"] = _get_string(r_character, "rpg_sprite_sheet");
	r_character["rpg_rows"] = CLAMP(_get_int(r_character, "rpg_rows", DEFAULT_RPG_ROWS), 1, MAX_GRID);
	r_character["rpg_columns"] = CLAMP(_get_int(r_character, "rpg_columns", DEFAULT_RPG_COLUMNS), 1, MAX_GRID);
	const int rpg_fps = CLAMP(_get_int(r_character, "rpg_fps", DEFAULT_RPG_FPS), 1, 60);
	r_character["rpg_fps"] = rpg_fps;
	r_character["rpg_animations"] = _normalize_animations(r_character.get("rpg_animations", Array()), rpg_fps);

	r_character["portrait_sheet"] = _get_string(r_character, "portrait_sheet");
	const int portrait_rows = CLAMP(_get_int(r_character, "portrait_rows", DEFAULT_PORTRAIT_ROWS), 1, 8);
	const int portrait_columns = CLAMP(_get_int(r_character, "portrait_columns", DEFAULT_PORTRAIT_COLUMNS), 1, 8);
	r_character["portrait_rows"] = portrait_rows;
	r_character["portrait_columns"] = portrait_columns;
	const Variant expressions_value = r_character.get("expressions", Dictionary());
	const Dictionary expressions_in = expressions_value.get_type() == Variant::DICTIONARY ? Dictionary(expressions_value) : Dictionary();
	Dictionary expressions;
	const Array names = expressions_in.keys();
	for (int i = 0; i < names.size(); i++) {
		const int slot = _get_int(expressions_in, names[i], -1);
		if (names[i].get_type() == Variant::STRING && slot >= 0 && slot < MAX(8, portrait_rows * portrait_columns)) {
			expressions[names[i]] = slot;
		}
	}
	r_character["expressions"] = expressions;

	// Optional voice snippets: lowercase tag -> audio path. Older files load with {}.
	const Variant voices_value = r_character.get("voices", Dictionary());
	const Dictionary voices_in = voices_value.get_type() == Variant::DICTIONARY ? Dictionary(voices_value) : Dictionary();
	Dictionary voices;
	const Array voice_tags = voices_in.keys();
	for (int i = 0; i < voice_tags.size(); i++) {
		const String tag = voice_tags[i].get_type() == Variant::STRING ? String(voice_tags[i]).to_lower() : String();
		const Variant path = voices_in[voice_tags[i]];
		if (tag.is_valid_ascii_identifier() && path.get_type() == Variant::STRING) {
			voices[tag] = path;
		}
	}
	r_character["voices"] = voices;
	r_character["notes"] = _get_string(r_character, "notes");
}

static String _character_label(const Dictionary &p_character) {
	const String id = p_character.get("id", String());
	const String display_name = p_character.get("display_name", String());
	return display_name.is_empty() ? id : vformat("%s (%s)", display_name, id);
}

static String _voice_label(const String &p_tag, const String &p_path) {
	return vformat("%s - %s", p_tag, p_path.is_empty() ? TTR("(no file)") : p_path.get_file());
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

// Cell indices (row * columns + col) the animation plays, in order: its `frames` list if set,
// otherwise `frame_count` cells from `row` and `start_frame`.
static Vector<int> _get_animation_cells(const Dictionary &p_animation, int p_columns) {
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
	const int first = int(p_animation.get("row", 0)) * p_columns + int(p_animation.get("start_frame", 0));
	const int count = p_animation.get("frame_count", 1);
	for (int i = 0; i < count; i++) {
		cells.push_back(first + i);
	}
	return cells;
}

static Dictionary _make_animation(const String &p_name, int p_fps, const Array &p_frames) {
	Dictionary animation;
	animation["name"] = p_name;
	animation["row"] = 0;
	animation["start_frame"] = 0;
	animation["frame_count"] = MAX(1, p_frames.size());
	animation["fps"] = p_fps;
	animation["loop"] = true;
	animation["frames"] = p_frames;
	return animation;
}

static StudioDragNumber *_make_spin(int p_min, int p_max) {
	StudioDragNumber *spin = memnew(StudioDragNumber);
	spin->set_min(p_min);
	spin->set_max(p_max);
	spin->set_step(1);
	return spin;
}

// A numeric field as an HSlider + StudioDragNumber pair sharing one range. Signals stay on the StudioDragNumber.
static Control *_with_slider(StudioDragNumber *p_spin) {
	HBoxContainer *row = memnew(HBoxContainer);
	HSlider *slider = memnew(HSlider);
	slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	slider->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
	slider->set_custom_minimum_size(Size2(60, 0) * EDSCALE);
	p_spin->share(slider); // The slider takes the StudioDragNumber's range and value.
	row->add_child(slider);
	p_spin->set_custom_minimum_size(Size2(80, 0) * EDSCALE);
	row->add_child(p_spin);
	return row;
}

static void _add_field_row(GridContainer *p_grid, const String &p_label, Control *p_field) {
	Label *label = memnew(Label);
	label->set_text(p_label);
	p_grid->add_child(label);
	p_field->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(p_field);
}

static GridContainer *_make_grid(Control *p_parent) {
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	p_parent->add_child(StudioUI::frame(grid));
	return grid;
}

// ---------------------------------------------------------------------------
// Helpers.

// The record key for p_field ("sheet", "rows", "columns", "fps", "animations") of a sheet.
const char *StudioCharactersPage::_sheet_key(int p_sheet, const char *p_field) {
	const String field = p_field;
	if (field == "sheet") {
		return p_sheet == SHEET_RPG ? "rpg_sprite_sheet" : "sprite_sheet";
	} else if (field == "rows") {
		return p_sheet == SHEET_RPG ? "rpg_rows" : "rows";
	} else if (field == "columns") {
		return p_sheet == SHEET_RPG ? "rpg_columns" : "columns";
	} else if (field == "fps") {
		return p_sheet == SHEET_RPG ? "rpg_fps" : "fps";
	}
	return p_sheet == SHEET_RPG ? "rpg_animations" : "animations";
}

Dictionary StudioCharactersPage::_get_current_character() const {
	if (current_character < 0 || current_character >= characters.size()) {
		return Dictionary();
	}
	return characters[current_character];
}

Array StudioCharactersPage::_get_animations(int p_sheet) const {
	return _get_current_character().get(_sheet_key(p_sheet, "animations"), Array());
}

Dictionary StudioCharactersPage::_get_animation(int p_sheet) const {
	const Array animations = _get_animations(p_sheet);
	const int index = sheets[p_sheet].current_animation;
	return (index >= 0 && index < animations.size()) ? Dictionary(animations[index]) : Dictionary();
}

int StudioCharactersPage::_get_grid(int p_sheet, bool p_columns) const {
	return MAX(1, int(_get_current_character().get(_sheet_key(p_sheet, p_columns ? "columns" : "rows"), 1)));
}

void StudioCharactersPage::_set_dirty(bool p_dirty) {
	dirty = p_dirty;
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioCharactersPage::set_dirty_callback(const Callable &p_callback) {
	dirty_callback = p_callback;
}

bool StudioCharactersPage::save_if_dirty(String &r_summary) {
	if (!dirty) {
		return true;
	}
	if (!_save_characters()) {
		return false;
	}
	r_summary = status_label->get_text();
	return true;
}

void StudioCharactersPage::_set_status(const String &p_text) {
	status_label->set_text(p_text);
}

// ---------------------------------------------------------------------------
// Roster.

void StudioCharactersPage::_load_from_disk() {
	const String keep_id = _get_current_character().get("id", String());

	data_loaded = false;
	file_data = Dictionary();
	characters = Array();
	current_character = -1;
	_set_dirty(false);

	if (!FileAccess::exists(CHARACTERS_PATH)) {
		_set_status(TTR("There's no res://data/characters.json yet. Use \"Initialize Installment\" in the bar above."));
	} else {
		Ref<JSON> json;
		json.instantiate();
		const Error err = json->parse(FileAccess::get_file_as_string(CHARACTERS_PATH));
		const Variant data = err == OK ? json->get_data() : Variant();
		const Variant list = data.get_type() == Variant::DICTIONARY ? Dictionary(data).get("characters", Variant()) : Variant();

		bool all_entries_valid = list.get_type() == Variant::ARRAY;
		if (all_entries_valid) {
			const Array entries = list;
			for (int i = 0; i < entries.size(); i++) {
				all_entries_valid = all_entries_valid && entries[i].get_type() == Variant::DICTIONARY;
			}
		}

		if (err != OK) {
			_set_status(vformat(TTR("characters.json can't be read (line %d: %s). Fix it, then reopen this tab."), json->get_error_line(), json->get_error_message()));
		} else if (!all_entries_valid) {
			_set_status(TTR("characters.json needs a \"characters\" list of objects. Fix it, then reopen this tab."));
		} else {
			// Never overwrite a file that couldn't be read: only a valid file becomes editable.
			file_data = data;
			characters = list;
			for (int i = 0; i < characters.size(); i++) {
				Dictionary character = characters[i];
				_normalize_character(character);
			}
			data_loaded = true;
			_set_status(vformat(TTR("Loaded %d characters from %s."), characters.size(), CHARACTERS_PATH));
		}
	}

	new_character_button->set_disabled(!data_loaded);
	_rebuild_character_list();
	int select_index = characters.is_empty() ? -1 : 0;
	for (int i = 0; i < characters.size(); i++) {
		if (!keep_id.is_empty() && String(Dictionary(characters[i]).get("id", String())) == keep_id) {
			select_index = i;
		}
	}
	_select_character(select_index);
}

void StudioCharactersPage::_rebuild_character_list() {
	Array list;
	for (int i = 0; i < characters.size(); i++) {
		const Dictionary character = characters[i];
		Dictionary entry;
		entry["label"] = _character_label(character);
		entry["key"] = vformat("%d:%s", i, String(character.get("id", String()))); // Row and ID: a stale menu target matches nothing.
		const Variant folder = character.get("folder", String());
		entry["folder"] = folder.get_type() == Variant::STRING ? String(folder) : String();
		entry["created"] = StudioFolders::get_created(character, i); // File order when a record has no "created".
		list.push_back(entry);
	}
	character_tree->set_entries(list);
}

// Copies each record to <id>_copy (_copy_2, ...) with "(Copy)" after its Display Name. Saved with Save All.
void StudioCharactersPage::_duplicate_characters(const PackedInt32Array &p_indices) {
	int last = -1;
	for (int index : p_indices) {
		if (index < 0 || index >= characters.size()) {
			continue;
		}
		Dictionary copy = Dictionary(characters[index]).duplicate(true);
		const String base = String(copy.get("id", String())) + "_copy";
		String id = base;
		for (int n = 2; _has_character_id(characters, id, -1); n++) {
			id = base + "_" + itos(n);
		}
		copy["id"] = id;
		copy["display_name"] = vformat(TTR("%s (Copy)"), String(copy.get("display_name", String())));
		copy["created"] = StudioFolders::now();
		characters.push_back(copy);
		last = characters.size() - 1;
	}
	if (last < 0) {
		return;
	}
	_rebuild_character_list();
	_select_character(last);
	_set_dirty(true);
}

void StudioCharactersPage::_delete_characters(const PackedInt32Array &p_indices) {
	PackedInt32Array sorted = p_indices;
	sorted.sort();
	int first = characters.size();
	int removed = 0;
	for (int i = sorted.size() - 1; i >= 0; i--) {
		const int index = sorted[i];
		if (index >= 0 && index < characters.size()) {
			characters.remove_at(index);
			first = MIN(first, index);
			removed++;
		}
	}
	if (removed == 0) {
		return;
	}
	_rebuild_character_list();
	_select_character(characters.is_empty() ? -1 : CLAMP(first, 0, characters.size() - 1));
	_set_dirty(true);
}

// Moving sets each record's "folder" (saved with Save All).
void StudioCharactersPage::_move_characters(const PackedInt32Array &p_indices, const String &p_folder) {
	int moved = 0;
	for (int index : p_indices) {
		if (index < 0 || index >= characters.size()) {
			continue;
		}
		Dictionary character = characters[index];
		if (p_folder.is_empty()) {
			character.erase("folder");
		} else {
			character["folder"] = p_folder;
		}
		moved++;
	}
	if (moved == 0) {
		return;
	}
	_rebuild_character_list();
	character_tree->select_index(current_character);
	_set_dirty(true);
}

void StudioCharactersPage::_select_character(int p_index) {
	current_character = (p_index >= 0 && p_index < characters.size()) ? p_index : -1;
	character_tree->select_index(current_character);
	const bool open = current_character >= 0;
	center->set_visible(open);
	right->set_visible(open);
	delete_character_button->set_disabled(!open);
	voice_preview_player->stop();
	if (!open) {
		preview_timer->stop();
		for (SheetEditor &sheet : sheets) {
			sheet.texture.unref();
		}
		portrait_texture.unref();
		return;
	}
	const Dictionary character = _get_current_character();
	updating_fields = true;
	id_edit->set_text(character["id"]);
	name_edit->set_text(character["display_name"]);
	updating_fields = false;
	for (int s = 0; s < SHEET_MAX; s++) {
		_fill_sheet(s);
	}
	_fill_portraits();
	_fill_sprite3d();
	_show_active_sheet();
}

// The character's optional "sprite3d" block: how its cutouts look in 3D areas. A scene object's own key wins.
// A value left at its default is not written, so untouched records stay as they are.
struct StudioSprite3DRow {
	const char *key;
	const char *label;
	Variant::Type type; // BOOL, FLOAT, INT, STRING (options) or COLOR.
	double fallback; // BOOL and numbers.
	double min;
	double max;
	const char *options; // "value:Label,..."; the first is the default.
};

static const StudioSprite3DRow SPRITE3D_ROWS[] = {
	{ "shaded", TTRC("Shaded"), Variant::BOOL, 1, 0, 0, "" },
	{ "cast_shadow", TTRC("Cast Shadow"), Variant::BOOL, 1, 0, 0, "" },
	{ "double_sided", TTRC("Double Sided"), Variant::BOOL, 1, 0, 0, "" },
	{ "mipmaps", TTRC("Mipmaps (Nearest)"), Variant::BOOL, 0, 0, 0, "" },
	{ "alpha_cut", TTRC("Alpha Cut"), Variant::STRING, 0, 0, 0, "discard:Discard,opaque_prepass:Opaque Prepass,disabled:Disabled (Blend)" },
	{ "alpha_threshold", TTRC("Alpha Threshold"), Variant::FLOAT, 0.5, 0, 1, "" },
	{ "billboard_pivot", TTRC("Billboard Pivot"), Variant::STRING, 0, 0, 0, "center:Center,feet:Feet" },
	{ "ground_offset_px", TTRC("Ground Offset (px, + sinks)"), Variant::INT, 0, -512, 512, "" },
	{ "render_priority", TTRC("Render Priority (blended)"), Variant::INT, 0, -128, 127, "" },
	{ "sorting_offset", TTRC("Sorting Offset (blended)"), Variant::FLOAT, 0, -1000, 1000, "" },
	{ "highlight", TTRC("Outline"), Variant::STRING, 0, 0, 0, "none:None,hover:Pointer Over,interact:In Reach,always:Always" },
	{ "highlight_color", TTRC("Outline Color"), Variant::COLOR, 0, 0, 0, "" },
};

static constexpr const char *SPRITE3D_HIGHLIGHT_COLOR = "#ffe66dff";

void StudioCharactersPage::_build_sprite3d_tab() {
	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_name(TTRC("3D Sprite"));
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	tabs->add_child(scroll);
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	grid->set_h_size_flags(SIZE_EXPAND_FILL);
	scroll->add_child(grid);
	sprite3d_controls.clear();
	for (int i = 0; i < int(std::size(SPRITE3D_ROWS)); i++) {
		const StudioSprite3DRow &row = SPRITE3D_ROWS[i];
		Control *control = nullptr;
		if (row.type == Variant::BOOL) {
			CheckBox *check = memnew(CheckBox);
			check->connect(SceneStringName(toggled), callable_mp(this, &StudioCharactersPage::_sprite3d_toggled).bind(i));
			control = check;
		} else if (row.type == Variant::STRING) {
			OptionButton *option = memnew(OptionButton);
			for (const String &entry : String(row.options).split(",")) {
				option->add_item(entry.get_slicec(':', 1));
			}
			option->connect(SceneStringName(item_selected), callable_mp(this, &StudioCharactersPage::_sprite3d_picked).bind(i));
			control = option;
		} else if (row.type == Variant::COLOR) {
			ColorPickerButton *picker = memnew(ColorPickerButton);
			picker->set_custom_minimum_size(Size2(0, 24) * EDSCALE);
			picker->connect("color_changed", callable_mp(this, &StudioCharactersPage::_sprite3d_colored).bind(i));
			control = picker;
		} else {
			SpinBox *spin = memnew(SpinBox);
			spin->set_min(row.min);
			spin->set_max(row.max);
			spin->set_step(row.type == Variant::INT ? 1.0 : 0.01);
			spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_sprite3d_number).bind(i));
			control = spin;
		}
		if (String(row.key) == "ground_offset_px") {
			control->set_tooltip_text(TTRC("Texture pixels the art moves down. Positive sinks it (to close transparent padding under the feet); negative raises it."));
		}
		control->set_h_size_flags(SIZE_EXPAND_FILL);
		Label *label = memnew(Label);
		label->set_text(row.label);
		grid->add_child(label);
		grid->add_child(control);
		sprite3d_controls.push_back(control);
	}
}

void StudioCharactersPage::_fill_sprite3d() {
	const Variant stored = _get_current_character().get("sprite3d", Variant());
	const Dictionary block = stored.get_type() == Variant::DICTIONARY ? Dictionary(stored) : Dictionary();
	updating_fields = true;
	for (int i = 0; i < sprite3d_controls.size(); i++) {
		const StudioSprite3DRow &row = SPRITE3D_ROWS[i];
		if (CheckBox *check = Object::cast_to<CheckBox>(sprite3d_controls[i])) {
			check->set_pressed_no_signal(block.get(row.key, row.fallback != 0).booleanize());
		} else if (OptionButton *option = Object::cast_to<OptionButton>(sprite3d_controls[i])) {
			const PackedStringArray entries = String(row.options).split(",");
			int at = 0;
			for (int e = 0; e < entries.size(); e++) {
				if (entries[e].get_slicec(':', 0) == String(block.get(row.key, ""))) {
					at = e;
				}
			}
			option->select(at);
		} else if (ColorPickerButton *picker = Object::cast_to<ColorPickerButton>(sprite3d_controls[i])) {
			picker->set_pick_color(Color::from_string(block.get(row.key, SPRITE3D_HIGHLIGHT_COLOR), Color(1, 0.9, 0.43)));
		} else if (SpinBox *spin = Object::cast_to<SpinBox>(sprite3d_controls[i])) {
			spin->set_value_no_signal(double(block.get(row.key, row.fallback)));
		}
	}
	updating_fields = false;
}

// p_value NIL: back to the default, so the key (and an emptied block) is removed.
void StudioCharactersPage::_set_sprite3d(int p_row, const Variant &p_value) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	const Variant stored = character.get("sprite3d", Variant());
	Dictionary block = stored.get_type() == Variant::DICTIONARY ? Dictionary(stored) : Dictionary();
	if (p_value.get_type() == Variant::NIL) {
		block.erase(SPRITE3D_ROWS[p_row].key);
	} else {
		block[SPRITE3D_ROWS[p_row].key] = p_value;
	}
	if (block.is_empty()) {
		character.erase("sprite3d");
	} else {
		character["sprite3d"] = block;
	}
	_set_dirty(true);
}

void StudioCharactersPage::_sprite3d_toggled(bool p_pressed, int p_row) {
	_set_sprite3d(p_row, p_pressed == (SPRITE3D_ROWS[p_row].fallback != 0) ? Variant() : Variant(p_pressed));
}

void StudioCharactersPage::_sprite3d_number(double p_value, int p_row) {
	const StudioSprite3DRow &row = SPRITE3D_ROWS[p_row];
	const Variant value = row.type == Variant::INT ? Variant(int(p_value)) : Variant(p_value);
	_set_sprite3d(p_row, Math::is_equal_approx(p_value, row.fallback) ? Variant() : value);
}

void StudioCharactersPage::_sprite3d_picked(int p_index, int p_row) {
	const String value = String(SPRITE3D_ROWS[p_row].options).split(",")[p_index].get_slicec(':', 0);
	_set_sprite3d(p_row, p_index == 0 ? Variant() : Variant(value));
}

void StudioCharactersPage::_sprite3d_colored(const Color &p_color, int p_row) {
	const String value = "#" + p_color.to_html(true);
	_set_sprite3d(p_row, value == SPRITE3D_HIGHLIGHT_COLOR ? Variant() : Variant(value));
}

void StudioCharactersPage::_character_selected(int p_index) {
	_select_character(p_index);
}

void StudioCharactersPage::_new_character() {
	if (!data_loaded) {
		return;
	}
	const String base_id = (installment_id.is_empty() ? String("char") : installment_id + "_char") + "_new";
	String id = base_id;
	for (int n = 2; _has_character_id(characters, id, -1); n++) {
		id = base_id + itos(n);
	}
	Array idle_frames;
	for (int i = 0; i < 4; i++) {
		idle_frames.push_back(i);
	}
	Array animations;
	animations.push_back(_make_animation("idle", DEFAULT_FPS, idle_frames));
	Dictionary expressions;
	for (int slot = 0; slot < int(std_size(DEFAULT_EXPRESSIONS)); slot++) {
		expressions[DEFAULT_EXPRESSIONS[slot]] = slot;
	}

	// Key order here is the order written to characters.json.
	Dictionary character;
	character["id"] = id;
	character["display_name"] = TTR("New Character");
	character["sprite_sheet"] = "";
	character["rows"] = DEFAULT_ROWS;
	character["columns"] = DEFAULT_COLUMNS;
	character["fps"] = DEFAULT_FPS;
	character["animations"] = animations;
	character["rpg_sprite_sheet"] = "";
	character["rpg_rows"] = DEFAULT_RPG_ROWS;
	character["rpg_columns"] = DEFAULT_RPG_COLUMNS;
	character["rpg_fps"] = DEFAULT_RPG_FPS;
	character["rpg_animations"] = Array();
	character["portrait_sheet"] = "";
	character["portrait_rows"] = DEFAULT_PORTRAIT_ROWS;
	character["portrait_columns"] = DEFAULT_PORTRAIT_COLUMNS;
	character["expressions"] = expressions;
	character["voices"] = Dictionary();
	character["notes"] = "";
	character["created"] = StudioFolders::now(); // For the Most Recent sort.

	characters.push_back(character);
	_rebuild_character_list();
	_select_character(characters.size() - 1);
	_set_dirty(true);
	id_edit->grab_focus();
	id_edit->select_all();
}

void StudioCharactersPage::_delete_character_pressed() {
	const Dictionary character = _get_current_character();
	if (character.is_empty()) {
		return;
	}
	delete_target = DELETE_CHARACTER;
	delete_dialog->set_text(vformat(TTR("Delete the character \"%s\"? Scenes, maps and dialogue that use its ID keep it as text."), _character_label(character)));
	delete_dialog->popup_centered();
}

bool StudioCharactersPage::_save_characters() {
	if (!data_loaded) {
		return false;
	}
	PackedStringArray problems;
	int off_pattern = 0;
	const String id_prefix = installment_id + "_char_";
	for (int i = 0; i < characters.size(); i++) {
		const String id = Dictionary(characters[i]).get("id", String());
		if (!_is_valid_character_id(id)) {
			problems.push_back(vformat(TTR("Character %d: \"%s\" isn't a valid ID. Use lowercase letters, digits and _, and don't start with a digit."), i + 1, id));
		} else if (_has_character_id(characters, id, i)) {
			problems.push_back(vformat(TTR("Character %d: the ID \"%s\" is used more than once."), i + 1, id));
		} else if (!installment_id.is_empty() && !id.begins_with(id_prefix)) {
			off_pattern++;
		}
	}
	if (!problems.is_empty()) {
		EditorNode::get_singleton()->show_warning(String("\n").join(problems), TTR("Characters Not Saved"));
		return false;
	}

	file_data["characters"] = characters;
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(CHARACTERS_PATH, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(file_data, "\t", false) + "\n")) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), CHARACTERS_PATH, file.is_null() ? err : ERR_FILE_CANT_WRITE));
		return false;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(CHARACTERS_PATH);
	}
	_set_dirty(false);

	String status = vformat(TTR("Saved %d characters to %s."), characters.size(), CHARACTERS_PATH);
	if (off_pattern > 0) {
		// The naming rule is a convention, so it's a reminder and doesn't block saving.
		status += "\n" + vformat(TTR("%d IDs don't follow the %s<name> naming rule."), off_pattern, id_prefix);
	}
	_set_status(status);
	return true;
}

void StudioCharactersPage::_id_changed(const String &p_text) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character["id"] = p_text.strip_edges();
	character_tree->set_entry_label(current_character, _character_label(character));
	_set_dirty(true);
}

void StudioCharactersPage::_name_changed(const String &p_text) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character["display_name"] = p_text.strip_edges();
	character_tree->set_entry_label(current_character, _character_label(character));
	_set_dirty(true);
}

// The right column follows the last sprite tab opened; the Portraits tab leaves it as it is.
void StudioCharactersPage::_tab_changed(int p_tab) {
	if (p_tab == TAB_STORY || p_tab == TAB_RPG) {
		active_sheet = p_tab == TAB_RPG ? SHEET_RPG : SHEET_STORY;
		_show_active_sheet();
	}
}

// ---------------------------------------------------------------------------
// Sprite tabs.

void StudioCharactersPage::_fill_sheet(int p_sheet) {
	SheetEditor &sheet = sheets[p_sheet];
	const Dictionary character = _get_current_character();
	updating_fields = true;
	sheet.sheet_edit->set_text(character.get(_sheet_key(p_sheet, "sheet"), String()));
	sheet.rows_spin->set_value_no_signal(character.get(_sheet_key(p_sheet, "rows"), 1));
	sheet.columns_spin->set_value_no_signal(character.get(_sheet_key(p_sheet, "columns"), 1));
	sheet.fps_spin->set_value_no_signal(character.get(_sheet_key(p_sheet, "fps"), DEFAULT_FPS));
	updating_fields = false;
	sheet.texture = _load_texture(character.get(_sheet_key(p_sheet, "sheet"), String()));
	_update_frame_size_label(p_sheet);
	_rebuild_animation_list(p_sheet);
	_select_animation(p_sheet, _get_animations(p_sheet).is_empty() ? -1 : 0);
}

void StudioCharactersPage::_update_frame_size_label(int p_sheet) {
	const SheetEditor &sheet = sheets[p_sheet];
	const String path = _get_current_character().get(_sheet_key(p_sheet, "sheet"), String());
	if (sheet.texture.is_null()) {
		sheet.frame_size_label->set_text(path.is_empty() ? (p_sheet == SHEET_RPG ? TTR("Optional: a top-down sheet for maps, for example res://characters/nova_rpg.png.") : TTR("Choose a story sprite sheet.")) : vformat(TTR("Can't load %s. Check that the file exists and has been imported."), path));
		return;
	}
	const int rows = _get_grid(p_sheet, false);
	const int columns = _get_grid(p_sheet, true);
	const int width = sheet.texture->get_width();
	const int height = sheet.texture->get_height();
	// Frame width = sheet width / columns; frame height = sheet height / rows.
	// Shown as Studio names it: Rows across (the `columns` key), Columns down (the `rows` key).
	String text = vformat(TTR("Frame size: %d x %d px (sheet %d x %d, %d rows across x %d columns down)"), width / columns, height / rows, width, height, columns, rows);
	if (width % columns != 0 || height % rows != 0) {
		text += "\n" + TTR("The sheet doesn't divide evenly by this grid, so check Rows and Columns.");
	}
	sheet.frame_size_label->set_text(text);
}

void StudioCharactersPage::_sheet_path_changed(const String &p_text, int p_sheet) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character[_sheet_key(p_sheet, "sheet")] = p_text.strip_edges();
	sheets[p_sheet].texture = _load_texture(character[_sheet_key(p_sheet, "sheet")]);
	_update_frame_size_label(p_sheet);
	if (p_sheet == active_sheet) {
		_show_active_sheet();
	}
	_set_dirty(true);
}

void StudioCharactersPage::_grid_changed(double p_value, int p_sheet) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	const SheetEditor &sheet = sheets[p_sheet];
	character[_sheet_key(p_sheet, "rows")] = int(sheet.rows_spin->get_value());
	character[_sheet_key(p_sheet, "columns")] = int(sheet.columns_spin->get_value());
	character[_sheet_key(p_sheet, "fps")] = int(sheet.fps_spin->get_value()); // Default for new animations.
	_update_frame_size_label(p_sheet);
	if (p_sheet == active_sheet) {
		_show_active_sheet();
	}
	_set_dirty(true);
}

void StudioCharactersPage::_rebuild_animation_list(int p_sheet) {
	ItemList *list = sheets[p_sheet].animation_list;
	list->clear();
	const Array animations = _get_animations(p_sheet);
	for (int i = 0; i < animations.size(); i++) {
		list->add_item(_animation_label(animations[i]));
	}
}

void StudioCharactersPage::_select_animation(int p_sheet, int p_index) {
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

void StudioCharactersPage::_animation_selected(int p_index, int p_sheet) {
	_select_animation(p_sheet, p_index);
}

void StudioCharactersPage::_add_animation(int p_sheet) {
	Dictionary character = _get_current_character();
	if (character.is_empty()) {
		return;
	}
	Array animations = character[_sheet_key(p_sheet, "animations")];
	String name;
	const char *const *suggested = p_sheet == SHEET_RPG ? SUGGESTED_RPG_ANIMATIONS : SUGGESTED_STORY_ANIMATIONS;
	const int suggested_count = p_sheet == SHEET_RPG ? int(std_size(SUGGESTED_RPG_ANIMATIONS)) : int(std_size(SUGGESTED_STORY_ANIMATIONS));
	for (int i = 0; i < suggested_count && name.is_empty(); i++) {
		bool used = false;
		for (int a = 0; a < animations.size(); a++) {
			used = used || String(Dictionary(animations[a]).get("name", "")) == suggested[i];
		}
		if (!used) {
			name = suggested[i];
		}
	}
	if (name.is_empty()) {
		name = "animation_" + itos(animations.size() + 1);
	}
	Dictionary animation = _make_animation(name, character[_sheet_key(p_sheet, "fps")], Array());
	animation["frame_count"] = _get_grid(p_sheet, true);
	animations.push_back(animation);
	_rebuild_animation_list(p_sheet);
	_select_animation(p_sheet, animations.size() - 1);
	_set_dirty(true);
	sheets[p_sheet].anim_name_edit->grab_focus();
	sheets[p_sheet].anim_name_edit->select_all();
}

// Adds whichever of walk_up and walk_down the sheet doesn't have yet; pick their Row afterwards.
void StudioCharactersPage::_add_vertical_walks(int p_sheet) {
	Dictionary character = _get_current_character();
	if (character.is_empty()) {
		return;
	}
	Array animations = character[_sheet_key(p_sheet, "animations")];
	int first_added = -1;
	for (const char *name : VERTICAL_WALK_ANIMATIONS) {
		bool used = false;
		for (int a = 0; a < animations.size(); a++) {
			used = used || String(Dictionary(animations[a]).get("name", "")) == name;
		}
		if (used) {
			continue;
		}
		Dictionary animation = _make_animation(name, character[_sheet_key(p_sheet, "fps")], Array());
		animation["frame_count"] = _get_grid(p_sheet, true);
		animations.push_back(animation);
		first_added = first_added < 0 ? animations.size() - 1 : first_added;
	}
	if (first_added < 0) {
		return;
	}
	_rebuild_animation_list(p_sheet);
	_select_animation(p_sheet, first_added);
	_set_dirty(true);
}

void StudioCharactersPage::_remove_animation_pressed(int p_sheet) {
	const Dictionary animation = _get_animation(p_sheet);
	if (animation.is_empty()) {
		return;
	}
	delete_target = DELETE_ANIMATION;
	delete_sheet = p_sheet;
	delete_dialog->set_text(vformat(TTR("Remove the animation \"%s\"?"), String(animation["name"])));
	delete_dialog->popup_centered();
}

void StudioCharactersPage::_anim_name_changed(const String &p_text, int p_sheet) {
	Dictionary animation = _get_animation(p_sheet);
	if (updating_fields || animation.is_empty()) {
		return;
	}
	animation["name"] = p_text.strip_edges();
	sheets[p_sheet].animation_list->set_item_text(sheets[p_sheet].current_animation, _animation_label(animation));
	_set_dirty(true);
}

void StudioCharactersPage::_anim_value_changed(double p_value, int p_sheet) {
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

void StudioCharactersPage::_anim_loop_toggled(bool p_pressed, int p_sheet) {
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

void StudioCharactersPage::_manual_pick_toggled(bool p_pressed, int p_sheet) {
	if (p_sheet == active_sheet) {
		sheet_overlay->set_default_cursor_shape(p_pressed ? Control::CURSOR_POINTING_HAND : Control::CURSOR_ARROW);
	}
}

void StudioCharactersPage::_clear_frames(int p_sheet) {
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

void StudioCharactersPage::_frames_changed(int p_sheet) {
	sheets[p_sheet].animation_list->set_item_text(sheets[p_sheet].current_animation, _animation_label(_get_animation(p_sheet)));
	_update_frame_mode_ui(p_sheet);
	if (p_sheet == active_sheet) {
		_restart_preview();
	}
	_set_dirty(true);
}

void StudioCharactersPage::_update_frame_mode_ui(int p_sheet) {
	const SheetEditor &sheet = sheets[p_sheet];
	const Dictionary animation = _get_animation(p_sheet);
	const Array frames = animation.get("frames", Array());
	const bool picked = !frames.is_empty();
	// Picked frames replace Row / Start Frame / Frame Count until Clear Frames.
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

// Auto-Fill 4-Dir Walk: walk_<dir> (0-1-2-1 with 3+ columns, else the whole row) and idle_<dir> (the
// middle frame) for the first four rows in MZ order. Animations with those names are replaced.
void StudioCharactersPage::_auto_fill_walk() {
	Dictionary character = _get_current_character();
	if (character.is_empty()) {
		return;
	}
	const int rows = _get_grid(SHEET_RPG, false);
	const int columns = _get_grid(SHEET_RPG, true);
	if (rows < 4) {
		_set_status(TTR("Auto-Fill needs an RPG sheet with at least 4 Columns (down, left, right, up)."));
		return;
	}
	const int fps = character.get("rpg_fps", DEFAULT_RPG_FPS);
	Array animations = character["rpg_animations"];
	Array generated;
	PackedStringArray names;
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
		generated.push_back(_make_animation(vformat("walk_%s", RPG_DIRECTIONS[d]), fps, walk));
		generated.push_back(_make_animation(vformat("idle_%s", RPG_DIRECTIONS[d]), fps, idle));
		names.push_back(vformat("walk_%s", RPG_DIRECTIONS[d]));
		names.push_back(vformat("idle_%s", RPG_DIRECTIONS[d]));
	}
	for (int i = animations.size() - 1; i >= 0; i--) {
		if (names.has(String(Dictionary(animations[i]).get("name", "")))) {
			animations.remove_at(i);
		}
	}
	for (int i = 0; i < generated.size(); i++) {
		animations.push_back(generated[i]);
	}
	_rebuild_animation_list(SHEET_RPG);
	_select_animation(SHEET_RPG, animations.size() - generated.size());
	_set_dirty(true);
	_set_status(TTR("Added walk_down / left / right / up and idle_down / left / right / up from the sheet's first four Columns."));
}

// ---------------------------------------------------------------------------
// Portraits & Voices.

void StudioCharactersPage::_fill_portraits() {
	const Dictionary character = _get_current_character();
	updating_fields = true;
	portrait_sheet_edit->set_text(character.get("portrait_sheet", String()));
	portrait_rows_spin->set_value_no_signal(character.get("portrait_rows", DEFAULT_PORTRAIT_ROWS));
	portrait_columns_spin->set_value_no_signal(character.get("portrait_columns", DEFAULT_PORTRAIT_COLUMNS));
	updating_fields = false;
	portrait_texture = _load_texture(character.get("portrait_sheet", String()));
	current_portrait_cell = -1;
	_rebuild_portrait_grid();
	_rebuild_voice_list();
	_select_voice(-1);
}

void StudioCharactersPage::_portrait_sheet_changed(const String &p_text) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character["portrait_sheet"] = p_text.strip_edges();
	portrait_texture = _load_texture(character["portrait_sheet"]);
	_rebuild_portrait_grid();
	_set_dirty(true);
}

void StudioCharactersPage::_portrait_grid_changed(double p_value) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character["portrait_rows"] = int(portrait_rows_spin->get_value());
	character["portrait_columns"] = int(portrait_columns_spin->get_value());
	current_portrait_cell = -1;
	_rebuild_portrait_grid();
	_set_dirty(true);
}

// One thumbnail button per cell, labeled with its expression name; clicking a cell edits its name.
void StudioCharactersPage::_rebuild_portrait_grid() {
	for (int i = portrait_grid->get_child_count() - 1; i >= 0; i--) {
		Node *child = portrait_grid->get_child(i);
		portrait_grid->remove_child(child);
		child->queue_free();
	}
	const Dictionary character = _get_current_character();
	const int rows = MAX(1, int(character.get("portrait_rows", DEFAULT_PORTRAIT_ROWS)));
	const int columns = MAX(1, int(character.get("portrait_columns", DEFAULT_PORTRAIT_COLUMNS)));
	portrait_grid->set_columns(columns);
	const Dictionary expressions = character.get("expressions", Dictionary());
	const String path = character.get("portrait_sheet", String());
	int cell_w = 0;
	int cell_h = 0;
	if (portrait_texture.is_valid()) {
		cell_w = portrait_texture->get_width() / columns;
		cell_h = portrait_texture->get_height() / rows;
		String info = vformat(TTR("Cells: %d x %d px (%d rows across x %d columns down)."), cell_w, cell_h, columns, rows);
		if (cell_w != MZ_PORTRAIT_CELL || cell_h != MZ_PORTRAIT_CELL) {
			info += " " + vformat(TTR("MZ portrait sheets use %d x %d px cells."), MZ_PORTRAIT_CELL, MZ_PORTRAIT_CELL);
		}
		portrait_info_label->set_text(info);
	} else {
		portrait_info_label->set_text(path.is_empty() ? TTR("Choose a portrait sheet (MZ: 4 rows across x 2 columns down).") : vformat(TTR("Can't load %s. Check that the file exists and has been imported."), path));
	}
	const int cells = MIN(rows * columns, MAX_PORTRAIT_CELLS);
	for (int cell = 0; cell < cells; cell++) {
		String name;
		const Array names = expressions.keys();
		for (int i = 0; i < names.size(); i++) {
			if (int(expressions[names[i]]) == cell) {
				name = names[i];
			}
		}
		Button *button = memnew(Button);
		button->set_toggle_mode(true);
		button->set_pressed(cell == current_portrait_cell);
		button->set_text(name.is_empty() ? vformat("%d", cell) : name);
		button->set_tooltip_text(vformat(TTR("Cell %d. Click to name its expression."), cell));
		button->set_custom_minimum_size(Size2(72, 88) * EDSCALE);
		button->set_icon_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		button->set_vertical_icon_alignment(VERTICAL_ALIGNMENT_TOP);
		button->set_expand_icon(true);
		if (cell_w > 0 && cell_h > 0) {
			Ref<AtlasTexture> atlas;
			atlas.instantiate();
			atlas->set_atlas(portrait_texture);
			atlas->set_region(Rect2((cell % columns) * cell_w, (cell / columns) * cell_h, cell_w, cell_h));
			button->set_button_icon(atlas);
		}
		button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_portrait_cell_pressed).bind(cell));
		portrait_grid->add_child(button);
	}
	// The selected cell's expression name.
	String current_name;
	const Array names = expressions.keys();
	for (int i = 0; i < names.size(); i++) {
		if (int(expressions[names[i]]) == current_portrait_cell) {
			current_name = names[i];
		}
	}
	updating_fields = true;
	expression_edit->set_text(current_name);
	updating_fields = false;
	expression_edit->set_editable(current_portrait_cell >= 0);
	portrait_cell_label->set_text(current_portrait_cell >= 0 ? vformat(TTR("Cell %d expression"), current_portrait_cell) : TTR("Click a cell to name it"));
}

void StudioCharactersPage::_portrait_cell_pressed(int p_cell) {
	current_portrait_cell = p_cell;
	_rebuild_portrait_grid();
	expression_edit->grab_focus();
	expression_edit->select_all();
}

// One name per cell: renaming a cell drops its old name, and a name used elsewhere moves here.
void StudioCharactersPage::_expression_changed(const String &p_text) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty() || current_portrait_cell < 0) {
		return;
	}
	Dictionary expressions = character["expressions"];
	const String name = p_text.strip_edges().to_lower();
	const Array names = expressions.keys();
	for (int i = 0; i < names.size(); i++) {
		if (int(expressions[names[i]]) == current_portrait_cell || String(names[i]) == name) {
			expressions.erase(names[i]);
		}
	}
	if (!name.is_empty()) {
		expressions[name] = current_portrait_cell;
	}
	Button *button = Object::cast_to<Button>(portrait_grid->get_child(current_portrait_cell));
	if (button) {
		button->set_text(name.is_empty() ? vformat("%d", current_portrait_cell) : name);
	}
	_set_dirty(true);
}

Dictionary StudioCharactersPage::_get_voices() const {
	return _get_current_character().get("voices", Dictionary());
}

void StudioCharactersPage::_rebuild_voice_list() {
	voice_list->clear();
	const Dictionary voices = _get_voices();
	const Array tags = voices.keys();
	for (int i = 0; i < tags.size(); i++) {
		voice_list->add_item(_voice_label(tags[i], voices[tags[i]]));
	}
}

void StudioCharactersPage::_select_voice(int p_index) {
	const Dictionary voices = _get_voices();
	current_voice = (p_index >= 0 && p_index < voices.size()) ? p_index : -1;
	voice_preview_player->stop();
	if (current_voice >= 0) {
		voice_list->select(current_voice);
	} else {
		voice_list->deselect_all();
	}
	voice_fields->set_visible(current_voice >= 0);
	remove_voice_button->set_disabled(current_voice < 0);
	play_voice_button->set_disabled(current_voice < 0);
	if (current_voice < 0) {
		return;
	}
	const String tag = voices.keys()[current_voice];
	updating_fields = true;
	voice_tag_edit->set_text(tag);
	voice_file_edit->set_text(voices[tag]);
	updating_fields = false;
}

void StudioCharactersPage::_voice_selected(int p_index) {
	_select_voice(p_index);
}

void StudioCharactersPage::_add_voice() {
	if (_get_current_character().is_empty()) {
		return;
	}
	Dictionary voices = _get_voices();
	String tag;
	for (int n = 1;; n++) {
		tag = "voice_" + itos(n);
		if (!voices.has(tag)) {
			break;
		}
	}
	voices[tag] = "";
	_rebuild_voice_list();
	_select_voice(voices.size() - 1);
	_set_dirty(true);
	voice_tag_edit->grab_focus();
	voice_tag_edit->select_all();
}

void StudioCharactersPage::_remove_voice_pressed() {
	const Dictionary voices = _get_voices();
	if (current_voice < 0 || current_voice >= voices.size()) {
		return;
	}
	delete_target = DELETE_VOICE;
	delete_dialog->set_text(vformat(TTR("Remove the voice \"%s\"? Its audio file isn't deleted."), String(voices.keys()[current_voice])));
	delete_dialog->popup_centered();
}

// Renames the tag in place, keeping its position. Half-typed or duplicate names wait until they're valid.
void StudioCharactersPage::_voice_tag_changed(const String &p_text) {
	Dictionary character = _get_current_character();
	const Dictionary voices = _get_voices();
	if (updating_fields || character.is_empty() || current_voice < 0 || current_voice >= voices.size()) {
		return;
	}
	const Array tags = voices.keys();
	const String old_tag = tags[current_voice];
	const String new_tag = p_text.strip_edges().to_lower();
	if (new_tag == old_tag) {
		return;
	}
	if (!new_tag.is_valid_ascii_identifier()) {
		_set_status(TTR("Voice tags use letters, digits and _, with no spaces, and can't start with a digit (for example \"surprise\")."));
		return;
	}
	if (voices.has(new_tag)) {
		_set_status(vformat(TTR("This character already has a \"%s\" voice."), new_tag));
		return;
	}
	Dictionary renamed;
	for (int i = 0; i < tags.size(); i++) {
		renamed[i == current_voice ? Variant(new_tag) : tags[i]] = voices[tags[i]];
	}
	character["voices"] = renamed;
	voice_list->set_item_text(current_voice, _voice_label(new_tag, renamed[new_tag]));
	_set_dirty(true);
}

void StudioCharactersPage::_voice_file_changed(const String &p_text) {
	Dictionary voices = _get_voices();
	if (updating_fields || current_voice < 0 || current_voice >= voices.size()) {
		return;
	}
	const String tag = voices.keys()[current_voice];
	voices[tag] = p_text.strip_edges();
	voice_list->set_item_text(current_voice, _voice_label(tag, voices[tag]));
	voice_preview_player->stop();
	_set_dirty(true);
}

void StudioCharactersPage::_play_voice() {
	const Dictionary voices = _get_voices();
	if (current_voice < 0 || current_voice >= voices.size()) {
		return;
	}
	const String path = voices[voices.keys()[current_voice]];
	Ref<AudioStream> stream;
	if (!path.is_empty() && ResourceLoader::exists(path, "AudioStream")) {
		stream = ResourceLoader::load(path, "AudioStream");
	}
	if (stream.is_null()) {
		_set_status(path.is_empty() ? TTR("Choose an audio file for this voice first.") : vformat(TTR("Can't load %s. Check that the file exists and has been imported."), path));
		return;
	}
	voice_preview_player->stop();
	voice_preview_player->set_stream(stream);
	voice_preview_player->play();
	_set_status(vformat(TTR("Playing %s."), path.get_file()));
}

// ---------------------------------------------------------------------------
// Files and deleting.

void StudioCharactersPage::_browse(int p_target) {
	browse_target = BrowseTarget(p_target);
	file_dialog->clear_filters();
	String current;
	if (browse_target == BROWSE_VOICE_FILE) {
		file_dialog->set_title(TTRC("Choose a Voice Clip"));
		file_dialog->add_filter("*.ogg, *.wav, *.mp3", TTRC("Audio Files"));
		current = voice_file_edit->get_text().strip_edges();
	} else {
		file_dialog->set_title(TTRC("Choose a Sheet"));
		file_dialog->add_filter("*.png", TTRC("PNG Images"));
		LineEdit *edit = browse_target == BROWSE_PORTRAIT_SHEET ? portrait_sheet_edit : sheets[browse_target == BROWSE_RPG_SHEET ? SHEET_RPG : SHEET_STORY].sheet_edit;
		current = edit->get_text().strip_edges();
	}
	file_dialog->set_current_dir(current.is_empty() ? String("res://characters") : current.get_base_dir());
	if (!current.is_empty()) {
		file_dialog->set_current_path(current);
	}
	file_dialog->popup_file_dialog();
}

void StudioCharactersPage::_file_selected(const String &p_path) {
	switch (browse_target) {
		case BROWSE_STORY_SHEET:
		case BROWSE_RPG_SHEET: {
			const int sheet = browse_target == BROWSE_RPG_SHEET ? SHEET_RPG : SHEET_STORY;
			sheets[sheet].sheet_edit->set_text(p_path);
			_sheet_path_changed(p_path, sheet);
		} break;
		case BROWSE_PORTRAIT_SHEET:
			portrait_sheet_edit->set_text(p_path);
			_portrait_sheet_changed(p_path);
			break;
		case BROWSE_VOICE_FILE:
			voice_file_edit->set_text(p_path);
			_voice_file_changed(p_path);
			break;
	}
}

void StudioCharactersPage::_delete_confirmed() {
	switch (delete_target) {
		case DELETE_CHARACTER: {
			if (current_character < 0) {
				return;
			}
			const int index = current_character;
			characters.remove_at(index);
			_rebuild_character_list();
			_select_character(MIN(index, characters.size() - 1));
		} break;
		case DELETE_ANIMATION: {
			Array animations = _get_animations(delete_sheet);
			const int index = sheets[delete_sheet].current_animation;
			if (index < 0 || index >= animations.size()) {
				return;
			}
			animations.remove_at(index);
			_rebuild_animation_list(delete_sheet);
			_select_animation(delete_sheet, MIN(index, animations.size() - 1));
		} break;
		case DELETE_VOICE: {
			Dictionary voices = _get_voices();
			if (current_voice < 0 || current_voice >= voices.size()) {
				return;
			}
			voices.erase(voices.keys()[current_voice]);
			_rebuild_voice_list();
			_select_voice(MIN(current_voice, voices.size() - 1));
		} break;
	}
	_set_dirty(true);
}

// ---------------------------------------------------------------------------
// Preview and sheet (the active sprite tab's).

void StudioCharactersPage::_show_active_sheet() {
	const SheetEditor &sheet = sheets[active_sheet];
	preview_heading->set_text(active_sheet == SHEET_RPG ? TTR("RPG Sprite Preview") : TTR("Story Sprite Preview"));
	preview_atlas->set_atlas(sheet.texture);
	sheet_rect->set_texture(sheet.texture);
	sheet_overlay->set_default_cursor_shape(sheet.manual_pick_check->is_pressed() ? Control::CURSOR_POINTING_HAND : Control::CURSOR_ARROW);
	_restart_preview();
}

void StudioCharactersPage::_restart_preview() {
	preview_frame = 0;
	_show_preview_frame();
	_update_preview_timer();
}

void StudioCharactersPage::_update_preview_timer() {
	const Dictionary animation = _get_animation(active_sheet);
	const bool run = preview_playing && is_visible_in_tree() && sheets[active_sheet].texture.is_valid() && _get_animation_cells(animation, _get_grid(active_sheet, true)).size() > 1;
	if (run) {
		preview_timer->set_wait_time(1.0 / MAX(1, int(animation["fps"])));
		preview_timer->start();
	} else {
		preview_timer->stop();
	}
	play_pause_button->set_text(preview_playing ? TTR("Pause") : TTR("Play"));
}

void StudioCharactersPage::_preview_tick() {
	const Dictionary animation = _get_animation(active_sheet);
	const int count = _get_animation_cells(animation, _get_grid(active_sheet, true)).size();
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

void StudioCharactersPage::_show_preview_frame() {
	sheet_overlay->queue_redraw(); // The grid and the playing cell follow every frame change.
	const SheetEditor &sheet = sheets[active_sheet];
	const Dictionary animation = _get_animation(active_sheet);
	const int rows = _get_grid(active_sheet, false);
	const int columns = _get_grid(active_sheet, true);
	String problem;
	if (sheet.texture.is_null()) {
		problem = active_sheet == SHEET_RPG ? TTR("No RPG sheet loaded.") : TTR("No story sheet loaded.");
	} else if (animation.is_empty()) {
		problem = TTR("Add or select an animation to preview it.");
	}
	// Frame width = sheet width / columns; frame height = sheet height / rows.
	const int frame_w = problem.is_empty() ? sheet.texture->get_width() / columns : 0;
	const int frame_h = problem.is_empty() ? sheet.texture->get_height() / rows : 0;
	if (problem.is_empty() && (frame_w <= 0 || frame_h <= 0)) {
		problem = TTR("Rows or Columns are larger than the sheet has pixels.");
	}
	const Vector<int> cells = _get_animation_cells(animation, columns);
	const int index = cells.is_empty() ? 0 : cells[preview_frame % cells.size()];
	if (problem.is_empty() && index >= columns * rows) {
		problem = vformat(TTR("Frame %d of \"%s\" is outside the sheet (%d rows across x %d columns down)."), preview_frame + 1, String(animation["name"]), columns, rows);
	}
	if (!problem.is_empty()) {
		preview_rect->set_texture(Ref<Texture2D>());
		preview_rect->set_custom_minimum_size(Size2(96, 96) * EDSCALE);
		preview_label->set_text(problem);
		return;
	}
	preview_atlas->set_region(Rect2((index % columns) * frame_w, (index / columns) * frame_h, frame_w, frame_h));
	preview_rect->set_texture(preview_atlas);
	preview_rect->set_custom_minimum_size(Size2(frame_w, frame_h) * preview_zoom);
	preview_label->set_text(vformat(TTR("%s: frame %d of %d at %d fps"), String(animation["name"]), preview_frame + 1, cells.size(), int(animation["fps"])));
}

void StudioCharactersPage::_play_pause_pressed() {
	preview_playing = !preview_playing;
	const Dictionary animation = _get_animation(active_sheet);
	const int count = _get_animation_cells(animation, _get_grid(active_sheet, true)).size();
	if (preview_playing && !bool(animation.get("loop", true)) && preview_frame >= count - 1) {
		preview_frame = 0; // Replay a one-shot animation from the start.
		_show_preview_frame();
	}
	_update_preview_timer();
}

void StudioCharactersPage::_step_pressed() {
	preview_playing = false;
	const int count = _get_animation_cells(_get_animation(active_sheet), _get_grid(active_sheet, true)).size();
	preview_frame = count > 0 ? (preview_frame + 1) % count : 0;
	_show_preview_frame();
	_update_preview_timer();
}

void StudioCharactersPage::_zoom_selected(int p_index) {
	preview_zoom = CLAMP(p_index + 1, 1, 3);
	_show_preview_frame();
}

bool StudioCharactersPage::_get_sheet_layout(Rect2 &r_cell_area, Size2 &r_cell_size, int &r_columns, int &r_rows) const {
	const Ref<Texture2D> &texture = sheets[active_sheet].texture;
	if (_get_current_character().is_empty() || texture.is_null()) {
		return false;
	}
	const int tex_w = texture->get_width();
	const int tex_h = texture->get_height();
	r_columns = _get_grid(active_sheet, true);
	r_rows = _get_grid(active_sheet, false);
	const int frame_w = tex_w / r_columns; // Same integer frame size the animated preview cuts with.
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
void StudioCharactersPage::_sheet_overlay_draw() {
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
	const Vector<int> cells = _get_animation_cells(_get_animation(active_sheet), columns);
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
void StudioCharactersPage::_sheet_overlay_gui_input(const Ref<InputEvent> &p_event) {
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

void StudioCharactersPage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED) {
		if (!is_visible_in_tree()) {
			preview_timer->stop();
			voice_preview_player->stop();
		} else if (!dirty) {
			_load_from_disk(); // Pick up edits made outside Studio. Unsaved edits are kept.
		} else {
			_update_preview_timer();
		}
	}
}

void StudioCharactersPage::reveal(const String &p_character_id) {
	for (int i = 0; i < characters.size(); i++) {
		if (String(Dictionary(characters[i]).get("id", String())) == p_character_id) {
			_select_character(i);
			return;
		}
	}
}

void StudioCharactersPage::set_installment_id(const String &p_installment_id) {
	if (installment_id == p_installment_id) {
		return;
	}
	installment_id = p_installment_id;
	if (is_visible_in_tree() && !dirty) {
		_load_from_disk(); // For example, right after "Initialize Installment" creates characters.json.
	}
}

StudioCharactersPage::StudioCharactersPage() {
	// Three FL Studio-style sub-windows (studio_dock_window.h): the Characters Browser, the Character
	// Properties and the Sprite Sheet & Animation Preview.
	dock_canvas = memnew(StudioDockCanvas);
	dock_canvas->set_page_id("characters");
	add_child(dock_canvas);

	// Left column: the roster.
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(180, 0) * EDSCALE);
	dock_canvas->add_window("browser", TTR("Characters Browser"), StudioUI::frame(left), Rect2(0, 0, 0.2, 1), Size2(180, 140));
	Label *list_heading = memnew(Label);
	list_heading->set_text(TTRC("Characters"));
	StudioTheme::make_header(list_heading);
	left->add_child(list_heading);
	character_tree = memnew(StudioFolderTree);
	character_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	character_tree->set_tooltip_text(TTRC("Ctrl+Click or Shift+Click selects several characters; drag them onto a folder."));
	character_tree->connect("entry_selected", callable_mp(this, &StudioCharactersPage::_character_selected));
	character_tree->connect("move_requested", callable_mp(this, &StudioCharactersPage::_move_characters));
	character_tree->connect("duplicate_requested", callable_mp(this, &StudioCharactersPage::_duplicate_characters));
	character_tree->connect("delete_requested", callable_mp(this, &StudioCharactersPage::_delete_characters));
	character_tree->set_delete_confirmation(true, TTRC("Scenes, maps and dialogue that use these IDs keep them as text. Nothing is written until Save All."));
	character_tree->set_list_key("characters");
	left->add_child(character_tree);
	new_character_button = memnew(Button);
	new_character_button->set_text(TTRC("+ New Character"));
	new_character_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_new_character));
	left->add_child(new_character_button);
	delete_character_button = memnew(Button);
	delete_character_button->set_text(TTRC("Delete..."));
	StudioUI::style_delete_button(delete_character_button);
	delete_character_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_delete_character_pressed));
	left->add_child(delete_character_button);
	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	// Center column: identity bar over the three tabs.
	VBoxContainer *center_box = memnew(VBoxContainer);
	center_box->set_h_size_flags(SIZE_EXPAND_FILL);
	center_box->set_stretch_ratio(1.4);
	dock_canvas->add_window("properties", TTR("Character Properties"), StudioUI::frame(center_box), Rect2(0.2, 0, 0.45, 1), Size2(320, 220));
	center = center_box;
	HBoxContainer *identity = memnew(HBoxContainer);
	center_box->add_child(StudioUI::frame(identity));
	Label *id_label = memnew(Label);
	id_label->set_text(TTRC("Character ID"));
	identity->add_child(id_label);
	id_edit = memnew(LineEdit);
	id_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	id_edit->set_placeholder("rm_char_nova");
	id_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_id_changed));
	identity->add_child(id_edit);
	Label *name_label = memnew(Label);
	name_label->set_text(TTRC("Display Name"));
	identity->add_child(name_label);
	name_edit = memnew(LineEdit);
	name_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	name_edit->set_placeholder(TTRC("Nova"));
	name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_name_changed));
	identity->add_child(name_edit);

	tabs = memnew(TabContainer);
	tabs->set_v_size_flags(SIZE_EXPAND_FILL);
	tabs->connect("tab_changed", callable_mp(this, &StudioCharactersPage::_tab_changed));
	center_box->add_child(tabs);

	// Story Sprite and RPG Sprite: the same editor for each sheet.
	for (int s = 0; s < SHEET_MAX; s++) {
		SheetEditor &sheet = sheets[s];
		ScrollContainer *scroll = memnew(ScrollContainer);
		scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
		tabs->add_child(scroll);
		tabs->set_tab_title(s, s == SHEET_RPG ? TTRC("RPG Sprite") : TTRC("Story Sprite"));
		VBoxContainer *box = memnew(VBoxContainer);
		box->set_h_size_flags(SIZE_EXPAND_FILL);
		scroll->add_child(box);

		GridContainer *grid = _make_grid(box);
		HBoxContainer *sheet_row = memnew(HBoxContainer);
		sheet.sheet_edit = memnew(LineEdit);
		sheet.sheet_edit->set_h_size_flags(SIZE_EXPAND_FILL);
		sheet.sheet_edit->set_placeholder(s == SHEET_RPG ? String("res://characters/nova_rpg.png") : String("res://characters/nova_sprites.png"));
		sheet.sheet_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_sheet_path_changed).bind(s));
		sheet_row->add_child(sheet.sheet_edit);
		Button *browse = memnew(Button);
		browse->set_text(TTRC("Browse..."));
		browse->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_browse).bind(int(s == SHEET_RPG ? BROWSE_RPG_SHEET : BROWSE_STORY_SHEET)));
		sheet_row->add_child(browse);
		_add_field_row(grid, TTRC("Sheet"), sheet_row);
		// Rows before Columns.
		// Rows (listed first) is the horizontal, left-to-right frame count, stored as `columns`; Columns is
		// the vertical, up-and-down count, stored as `rows`.
		sheet.columns_spin = _make_spin(1, MAX_GRID);
		sheet.columns_spin->set_default_value(s == SHEET_RPG ? DEFAULT_RPG_COLUMNS : DEFAULT_COLUMNS);
		sheet.columns_spin->set_tooltip_text(TTRC("Frames across the sheet, left to right."));
		sheet.columns_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_grid_changed).bind(s));
		_add_field_row(grid, TTRC("Rows"), _with_slider(sheet.columns_spin));
		sheet.rows_spin = _make_spin(1, MAX_GRID);
		sheet.rows_spin->set_default_value(s == SHEET_RPG ? DEFAULT_RPG_ROWS : DEFAULT_ROWS);
		sheet.rows_spin->set_tooltip_text(TTRC("Frames down the sheet, top to bottom."));
		sheet.rows_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_grid_changed).bind(s));
		_add_field_row(grid, TTRC("Columns"), _with_slider(sheet.rows_spin));
		sheet.fps_spin = _make_spin(1, 60);
		sheet.fps_spin->set_default_value(s == SHEET_RPG ? DEFAULT_RPG_FPS : DEFAULT_FPS);
		sheet.fps_spin->set_suffix("fps");
		sheet.fps_spin->set_tooltip_text(TTRC("Used by new animations; each animation has its own FPS."));
		sheet.fps_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_grid_changed).bind(s));
		_add_field_row(grid, TTRC("Default FPS"), _with_slider(sheet.fps_spin));
		sheet.frame_size_label = memnew(Label);
		sheet.frame_size_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		box->add_child(sheet.frame_size_label);

		if (s == SHEET_RPG) {
			rpg_hint_label = memnew(Label);
			rpg_hint_label->set_text(TTRC("Maps play walk_down / walk_left / walk_right / walk_up while moving and idle_<direction> (or idle) while standing. Without them, the first four Columns (down, left, right, up) play a 0-1-2-1 walk."));
			rpg_hint_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
			rpg_hint_label->add_theme_color_override(SceneStringName(font_color), Color(0.7, 0.7, 0.7));
			box->add_child(rpg_hint_label);
			Button *auto_fill = memnew(Button);
			auto_fill->set_text(TTRC("Auto-Fill 4-Dir Walk"));
			auto_fill->set_tooltip_text(TTRC("Create walk_* and idle_* for down, left, right and up from the sheet's first four Columns, replacing animations with those names."));
			auto_fill->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_auto_fill_walk));
			box->add_child(auto_fill);
		}

		// Animations, with their editor inline.
		VBoxContainer *animations_box = memnew(VBoxContainer);
		box->add_child(StudioUI::frame(animations_box));
		Label *animations_heading = memnew(Label);
		animations_heading->set_text(TTRC("Animations"));
		StudioTheme::make_header(animations_heading);
		animations_box->add_child(animations_heading);
		sheet.animation_list = memnew(ItemList);
		sheet.animation_list->set_custom_minimum_size(Size2(0, 110) * EDSCALE);
		sheet.animation_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioCharactersPage::_animation_selected).bind(s));
		animations_box->add_child(sheet.animation_list);
		HBoxContainer *animation_buttons = memnew(HBoxContainer);
		animations_box->add_child(animation_buttons);
		Button *add_animation = memnew(Button);
		add_animation->set_text(TTRC("+ Animation"));
		add_animation->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_add_animation).bind(s));
		animation_buttons->add_child(add_animation);
		if (s != SHEET_RPG) {
			Button *add_vertical = memnew(Button);
			add_vertical->set_text(TTRC("+ Walk Up / Down"));
			add_vertical->set_tooltip_text(TTRC("Add walk_up and walk_down rows, played when walking with W / S in Free (X/Z) movement. Without them the sheet walks left or right."));
			add_vertical->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_add_vertical_walks).bind(s));
			animation_buttons->add_child(add_vertical);
		}
		sheet.remove_animation_button = memnew(Button);
		sheet.remove_animation_button->set_text(TTRC("Remove"));
		StudioUI::style_delete_button(sheet.remove_animation_button);
		sheet.remove_animation_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_remove_animation_pressed).bind(s));
		animation_buttons->add_child(sheet.remove_animation_button);

		VBoxContainer *fields = memnew(VBoxContainer);
		animations_box->add_child(fields);
		sheet.animation_fields = fields;
		GridContainer *anim_grid = memnew(GridContainer);
		anim_grid->set_columns(2);
		fields->add_child(anim_grid);
		sheet.anim_name_edit = memnew(LineEdit);
		sheet.anim_name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_anim_name_changed).bind(s));
		_add_field_row(anim_grid, TTRC("Name"), sheet.anim_name_edit);
		sheet.anim_fps_spin = _make_spin(1, 60);
		sheet.anim_fps_spin->set_default_value(s == SHEET_RPG ? DEFAULT_RPG_FPS : DEFAULT_FPS);
		sheet.anim_fps_spin->set_suffix("fps");
		sheet.anim_fps_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_anim_value_changed).bind(s));
		_add_field_row(anim_grid, TTRC("FPS"), _with_slider(sheet.anim_fps_spin));
		sheet.anim_loop_check = memnew(CheckBox);
		sheet.anim_loop_check->set_text(TTRC("Repeat (off: plays once and holds the last frame)"));
		sheet.anim_loop_check->connect(SceneStringName(toggled), callable_mp(this, &StudioCharactersPage::_anim_loop_toggled).bind(s));
		_add_field_row(anim_grid, TTRC("Loop"), sheet.anim_loop_check);
		sheet.anim_row_spin = _make_spin(0, MAX_GRID - 1);
		sheet.anim_row_spin->set_default_value(0);
		sheet.anim_row_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_anim_value_changed).bind(s));
		sheet.anim_row_spin->set_tooltip_text(TTRC("Which strip of frames, counted from the top."));
		_add_field_row(anim_grid, TTRC("Column"), _with_slider(sheet.anim_row_spin));
		sheet.anim_start_spin = _make_spin(0, MAX_GRID - 1);
		sheet.anim_start_spin->set_default_value(0);
		sheet.anim_start_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_anim_value_changed).bind(s));
		_add_field_row(anim_grid, TTRC("Start Frame"), _with_slider(sheet.anim_start_spin));
		sheet.anim_count_spin = _make_spin(1, MAX_GRID * MAX_GRID);
		sheet.anim_count_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_anim_value_changed).bind(s));
		_add_field_row(anim_grid, TTRC("Frame Count"), _with_slider(sheet.anim_count_spin));
		HBoxContainer *pick_row = memnew(HBoxContainer);
		fields->add_child(pick_row);
		sheet.manual_pick_check = memnew(CheckBox);
		sheet.manual_pick_check->set_text(TTRC("Manual Frame Pick"));
		sheet.manual_pick_check->set_tooltip_text(TTRC("Click cells on the sheet (right column) to add them in order; right-click removes the last."));
		sheet.manual_pick_check->connect(SceneStringName(toggled), callable_mp(this, &StudioCharactersPage::_manual_pick_toggled).bind(s));
		pick_row->add_child(sheet.manual_pick_check);
		sheet.clear_frames_button = memnew(Button);
		sheet.clear_frames_button->set_text(TTRC("Clear Frames"));
		sheet.clear_frames_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_clear_frames).bind(s));
		pick_row->add_child(sheet.clear_frames_button);
		sheet.frames_label = memnew(Label);
		sheet.frames_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		fields->add_child(sheet.frames_label);
	}

	// Portraits & Voices.
	ScrollContainer *portrait_scroll = memnew(ScrollContainer);
	portrait_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	tabs->add_child(portrait_scroll);
	tabs->set_tab_title(TAB_PORTRAITS, TTRC("Portraits & Voices"));
	_build_sprite3d_tab();
	VBoxContainer *portrait_box = memnew(VBoxContainer);
	portrait_box->set_h_size_flags(SIZE_EXPAND_FILL);
	portrait_scroll->add_child(portrait_box);
	GridContainer *portrait_fields = _make_grid(portrait_box);
	HBoxContainer *portrait_row = memnew(HBoxContainer);
	portrait_sheet_edit = memnew(LineEdit);
	portrait_sheet_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	portrait_sheet_edit->set_placeholder("res://characters/nova_portraits.png");
	portrait_sheet_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_portrait_sheet_changed));
	portrait_row->add_child(portrait_sheet_edit);
	Button *portrait_browse = memnew(Button);
	portrait_browse->set_text(TTRC("Browse..."));
	portrait_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_browse).bind(int(BROWSE_PORTRAIT_SHEET)));
	portrait_row->add_child(portrait_browse);
	_add_field_row(portrait_fields, TTRC("Portrait Sheet"), portrait_row);
	// As for sprite sheets: Rows is the across count (`portrait_columns`), Columns the down count (`portrait_rows`).
	portrait_columns_spin = _make_spin(1, 8);
	portrait_columns_spin->set_tooltip_text(TTRC("Cells across the sheet, left to right."));
	portrait_columns_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_portrait_grid_changed));
	_add_field_row(portrait_fields, TTRC("Rows"), _with_slider(portrait_columns_spin));
	portrait_rows_spin = _make_spin(1, 8);
	portrait_rows_spin->set_tooltip_text(TTRC("Cells down the sheet, top to bottom."));
	portrait_rows_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_portrait_grid_changed));
	_add_field_row(portrait_fields, TTRC("Columns"), _with_slider(portrait_rows_spin));
	portrait_info_label = memnew(Label);
	portrait_info_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	portrait_box->add_child(portrait_info_label);
	portrait_grid = memnew(GridContainer);
	portrait_box->add_child(StudioUI::frame(portrait_grid));
	HBoxContainer *expression_row = memnew(HBoxContainer);
	portrait_box->add_child(expression_row);
	portrait_cell_label = memnew(Label);
	expression_row->add_child(portrait_cell_label);
	expression_edit = memnew(LineEdit);
	expression_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	expression_edit->set_placeholder(TTRC("neutral, happy, sad, confused..."));
	expression_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_expression_changed));
	expression_row->add_child(expression_edit);

	VBoxContainer *voices_box = memnew(VBoxContainer);
	portrait_box->add_child(StudioUI::frame(voices_box));
	Label *voices_heading = memnew(Label);
	voices_heading->set_text(TTRC("Voice Snippets"));
	StudioTheme::make_header(voices_heading);
	voices_box->add_child(voices_heading);
	voice_list = memnew(ItemList);
	voice_list->set_custom_minimum_size(Size2(0, 90) * EDSCALE);
	voice_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioCharactersPage::_voice_selected));
	voices_box->add_child(voice_list);
	HBoxContainer *voice_buttons = memnew(HBoxContainer);
	voices_box->add_child(voice_buttons);
	Button *add_voice = memnew(Button);
	add_voice->set_text(TTRC("+ Voice"));
	add_voice->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_add_voice));
	voice_buttons->add_child(add_voice);
	remove_voice_button = memnew(Button);
	remove_voice_button->set_text(TTRC("Remove"));
	StudioUI::style_delete_button(remove_voice_button);
	remove_voice_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_remove_voice_pressed));
	voice_buttons->add_child(remove_voice_button);
	play_voice_button = memnew(Button);
	play_voice_button->set_text(String::utf8("▶ ") + TTR("Play"));
	play_voice_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_play_voice));
	voice_buttons->add_child(play_voice_button);
	GridContainer *voice_grid = memnew(GridContainer);
	voice_grid->set_columns(2);
	voices_box->add_child(voice_grid);
	voice_fields = voice_grid;
	voice_tag_edit = memnew(LineEdit);
	voice_tag_edit->set_placeholder("surprise");
	voice_tag_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_voice_tag_changed));
	_add_field_row(voice_grid, TTRC("Tag"), voice_tag_edit);
	HBoxContainer *voice_file_row = memnew(HBoxContainer);
	voice_file_edit = memnew(LineEdit);
	voice_file_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	voice_file_edit->set_placeholder("res://characters/nova_surprise.ogg");
	voice_file_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_voice_file_changed));
	voice_file_row->add_child(voice_file_edit);
	Button *voice_browse = memnew(Button);
	voice_browse->set_text(TTRC("Browse..."));
	voice_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_browse).bind(int(BROWSE_VOICE_FILE)));
	voice_file_row->add_child(voice_browse);
	_add_field_row(voice_grid, TTRC("Audio"), voice_file_row);

	// Right column: the live preview over the clickable sheet, with a draggable split.
	VSplitContainer *right_split = memnew(VSplitContainer);
	right_split->set_h_size_flags(SIZE_EXPAND_FILL);
	right_split->set_custom_minimum_size(Size2(260, 0) * EDSCALE);
	dock_canvas->add_window("preview", TTR("Sprite Sheet & Animation Preview"), right_split, Rect2(0.65, 0, 0.35, 1), Size2(260, 240));
	right = right_split;

	VBoxContainer *preview_box = memnew(VBoxContainer);
	right_split->add_child(StudioUI::frame(preview_box));
	preview_heading = memnew(Label);
	preview_box->add_child(preview_heading);
	HBoxContainer *transport = memnew(HBoxContainer);
	preview_box->add_child(transport);
	play_pause_button = memnew(Button);
	play_pause_button->set_custom_minimum_size(Size2(64, 0) * EDSCALE);
	play_pause_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_play_pause_pressed));
	transport->add_child(play_pause_button);
	Button *step_button = memnew(Button);
	step_button->set_text(TTRC("Step Frame"));
	step_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_step_pressed));
	transport->add_child(step_button);
	zoom_option = memnew(OptionButton);
	zoom_option->add_item("1x");
	zoom_option->add_item("2x");
	zoom_option->add_item("3x");
	zoom_option->select(preview_zoom - 1);
	zoom_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioCharactersPage::_zoom_selected));
	transport->add_child(zoom_option);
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
	preview_rect->set_texture_filter(TEXTURE_FILTER_NEAREST); // Keep pixel art crisp when zoomed.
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
	sheet_overlay->connect(SceneStringName(draw), callable_mp(this, &StudioCharactersPage::_sheet_overlay_draw));
	sheet_overlay->connect(SceneStringName(gui_input), callable_mp(this, &StudioCharactersPage::_sheet_overlay_gui_input));
	sheet_overlay->connect(SceneStringName(resized), callable_mp((CanvasItem *)sheet_overlay, &CanvasItem::queue_redraw));
	sheet_rect->add_child(sheet_overlay);
	sheet_overlay->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);

	preview_timer = memnew(Timer);
	preview_timer->connect("timeout", callable_mp(this, &StudioCharactersPage::_preview_tick));
	add_child(preview_timer);
	voice_preview_player = memnew(AudioStreamPlayer);
	add_child(voice_preview_player);

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	file_dialog->connect("file_selected", callable_mp(this, &StudioCharactersPage::_file_selected));
	add_child(file_dialog);

	delete_dialog = memnew(ConfirmationDialog);
	delete_dialog->set_title(TTRC("Delete"));
	delete_dialog->set_ok_button_text(TTRC("Delete"));
	StudioUI::style_delete_button(delete_dialog->get_ok_button());
	delete_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioCharactersPage::_delete_confirmed));
	add_child(delete_dialog);

	_set_dirty(false);
	new_character_button->set_disabled(true);
	_select_character(-1);
}
