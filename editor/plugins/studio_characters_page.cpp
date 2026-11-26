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
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/themes/editor_scale.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/control.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/timer.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_stream.h"

static constexpr const char *CHARACTERS_PATH = "res://data/characters.json";
static constexpr int DEFAULT_COLUMNS = 13;
static constexpr int DEFAULT_ROWS = 4;
static constexpr int DEFAULT_FPS = 8;
static constexpr int MZ_PORTRAIT_CELL = 144;

// Offered in order by "+ Animation" until each name is used.
static constexpr const char *SUGGESTED_ANIMATIONS[] = { "idle", "walk", "talk", "sit", "react" };
// Expression names given to slots 0-3 of a new character.
static constexpr const char *DEFAULT_EXPRESSIONS[] = { "neutral", "happy", "sad", "confused" };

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

// Fills in missing fields and turns JSON numbers (parsed as floats) back into ints, so a save
// writes `13`, not `13.0`. Unknown keys are kept.
static void _normalize_character(Dictionary &r_character) {
	r_character["id"] = _get_string(r_character, "id");
	r_character["display_name"] = _get_string(r_character, "display_name");
	r_character["sprite_sheet"] = _get_string(r_character, "sprite_sheet");
	r_character["columns"] = MAX(1, _get_int(r_character, "columns", DEFAULT_COLUMNS));
	r_character["rows"] = MAX(1, _get_int(r_character, "rows", DEFAULT_ROWS));
	const int fps = CLAMP(_get_int(r_character, "fps", DEFAULT_FPS), 1, 60);
	r_character["fps"] = fps;
	const Variant flip_left = r_character.get("flip_left", true);
	r_character["flip_left"] = flip_left.get_type() == Variant::BOOL ? bool(flip_left) : true;

	const Variant animations_value = r_character.get("animations", Array());
	const Array animations_in = animations_value.get_type() == Variant::ARRAY ? Array(animations_value) : Array();
	Array animations;
	for (int i = 0; i < animations_in.size(); i++) {
		if (animations_in[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary animation = animations_in[i];
		animation["name"] = _get_string(animation, "name");
		animation["row"] = MAX(0, _get_int(animation, "row", 0));
		animation["start_frame"] = MAX(0, _get_int(animation, "start_frame", 0));
		animation["frame_count"] = MAX(1, _get_int(animation, "frame_count", 1));
		animation["fps"] = CLAMP(_get_int(animation, "fps", fps), 1, 60);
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
	r_character["animations"] = animations;

	r_character["portrait_sheet"] = _get_string(r_character, "portrait_sheet");
	const Variant expressions_value = r_character.get("expressions", Dictionary());
	const Dictionary expressions_in = expressions_value.get_type() == Variant::DICTIONARY ? Dictionary(expressions_value) : Dictionary();
	Dictionary expressions;
	const Array names = expressions_in.keys();
	for (int i = 0; i < names.size(); i++) {
		const int slot = _get_int(expressions_in, names[i], -1);
		if (names[i].get_type() == Variant::STRING && slot >= 0 && slot < 8) {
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

	r_character["rpg_sprite_sheet"] = _get_string(r_character, "rpg_sprite_sheet");
	r_character["rpg_columns"] = CLAMP(_get_int(r_character, "rpg_columns", 3), 1, 64);
	r_character["rpg_rows"] = CLAMP(_get_int(r_character, "rpg_rows", 4), 1, 64);
	r_character["notes"] = _get_string(r_character, "notes");
}

static String _character_label(const Dictionary &p_character) {
	const String id = p_character.get("id", String());
	const String display_name = p_character.get("display_name", String());
	return display_name.is_empty() ? id : vformat("%s (%s)", display_name, id);
}

static constexpr const char *RPG_DIRECTION_LABELS[] = { TTRC("Down"), TTRC("Left"), TTRC("Right"), TTRC("Up") };

static String _voice_label(const String &p_tag, const String &p_path) {
	return vformat("%s - %s", p_tag, p_path.is_empty() ? TTR("(no file)") : p_path.get_file());
}

static String _animation_label(const Dictionary &p_animation) {
	const String name = p_animation.get("name", String());
	const Array frames = p_animation.get("frames", Array());
	if (!frames.is_empty()) {
		return vformat(TTR("%s - %d picked frames"), name, frames.size());
	}
	return vformat(TTR("%s - row %d, %d frames"), name, int(p_animation.get("row", 0)), int(p_animation.get("frame_count", 1)));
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

static SpinBox *_make_spin(int p_min, int p_max) {
	SpinBox *spin = memnew(SpinBox);
	spin->set_min(p_min);
	spin->set_max(p_max);
	spin->set_step(1);
	spin->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	return spin;
}

static void _add_field_row(GridContainer *p_grid, const String &p_label, Control *p_field) {
	Label *label = memnew(Label);
	label->set_text(p_label);
	p_grid->add_child(label);
	p_field->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(p_field);
}

Dictionary StudioCharactersPage::_get_current_character() const {
	if (current_character < 0 || current_character >= characters.size()) {
		return Dictionary();
	}
	return characters[current_character];
}

Dictionary StudioCharactersPage::_get_current_animation() const {
	const Dictionary character = _get_current_character();
	const Array animations = character.get("animations", Array());
	if (current_animation < 0 || current_animation >= animations.size()) {
		return Dictionary();
	}
	return animations[current_animation];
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

void StudioCharactersPage::_load_from_disk() {
	const String keep_id = _get_current_character().get("id", String());

	data_loaded = false;
	file_data = Dictionary();
	characters = Array();
	current_character = -1;
	current_animation = -1;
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
	character_list->clear();
	for (int i = 0; i < characters.size(); i++) {
		character_list->add_item(_character_label(characters[i]));
	}
}

void StudioCharactersPage::_rebuild_animation_list() {
	animation_list->clear();
	const Array animations = _get_current_character().get("animations", Array());
	for (int i = 0; i < animations.size(); i++) {
		animation_list->add_item(_animation_label(animations[i]));
	}
}

void StudioCharactersPage::_select_character(int p_index) {
	current_character = p_index;
	current_animation = -1;
	if (p_index >= 0) {
		character_list->select(p_index);
		character_list->ensure_current_is_visible();
	} else {
		character_list->deselect_all();
	}
	details->set_visible(p_index >= 0);
	_fill_character_fields();
}

void StudioCharactersPage::_select_animation(int p_index) {
	current_animation = p_index;
	if (p_index >= 0) {
		animation_list->select(p_index);
		animation_list->ensure_current_is_visible();
	} else {
		animation_list->deselect_all();
	}
	animation_fields->set_visible(p_index >= 0);
	remove_animation_button->set_disabled(p_index < 0);
	_fill_animation_fields();
	_update_frame_mode_ui();
	_restart_preview();
}

void StudioCharactersPage::_fill_character_fields() {
	const Dictionary character = _get_current_character();
	if (character.is_empty()) {
		sprite_texture.unref();
		portrait_texture.unref();
		sheet_rect->set_texture(Ref<Texture2D>());
		preview_timer->stop();
		voice_preview_player->stop();
		rpg_texture.unref();
		return;
	}

	updating_fields = true;
	id_edit->set_text(character["id"]);
	name_edit->set_text(character["display_name"]);
	sprite_sheet_edit->set_text(character["sprite_sheet"]);
	columns_spin->set_value_no_signal(character["columns"]);
	rows_spin->set_value_no_signal(character["rows"]);
	fps_spin->set_value_no_signal(character["fps"]);
	left_facing_option->select(bool(character["flip_left"]) ? 0 : 1);
	portrait_sheet_edit->set_text(character["portrait_sheet"]);
	rpg_sheet_edit->set_text(character["rpg_sprite_sheet"]);
	rpg_columns_spin->set_value_no_signal(character["rpg_columns"]);
	rpg_rows_spin->set_value_no_signal(character["rpg_rows"]);

	const Dictionary expressions = character["expressions"];
	for (int slot = 0; slot < PORTRAIT_SLOTS; slot++) {
		expression_edits[slot]->set_text(String());
	}
	const Array names = expressions.keys();
	for (int i = 0; i < names.size(); i++) {
		expression_edits[int(expressions[names[i]])]->set_text(names[i]);
	}
	updating_fields = false;

	sprite_texture = _load_texture(character["sprite_sheet"]);
	preview_atlas->set_atlas(sprite_texture);
	sheet_rect->set_texture(sprite_texture);
	portrait_texture = _load_texture(character["portrait_sheet"]);
	_update_frame_size_label();
	_update_portrait_previews();
	rpg_texture = _load_texture(character["rpg_sprite_sheet"]);
	_update_rpg_preview();
	_rebuild_voice_list();
	_select_voice(-1); // Also stops any clip that's playing.

	_rebuild_animation_list();
	const Array animations = character["animations"];
	_select_animation(animations.is_empty() ? -1 : 0);
}

void StudioCharactersPage::_fill_animation_fields() {
	const Dictionary animation = _get_current_animation();
	if (animation.is_empty()) {
		return;
	}
	updating_fields = true;
	anim_name_edit->set_text(animation["name"]);
	anim_row_spin->set_value_no_signal(animation["row"]);
	anim_start_spin->set_value_no_signal(animation["start_frame"]);
	anim_count_spin->set_value_no_signal(animation["frame_count"]);
	anim_fps_spin->set_value_no_signal(animation["fps"]);
	updating_fields = false;
}

void StudioCharactersPage::_update_frame_size_label() {
	const Dictionary character = _get_current_character();
	const String sheet = character.get("sprite_sheet", String());
	if (sprite_texture.is_null()) {
		frame_size_label->set_text(sheet.is_empty() ? TTR("Choose a story sprite sheet.") : vformat(TTR("Can't load %s. Check that the file exists and has been imported."), sheet));
		return;
	}
	const int columns = character["columns"];
	const int rows = character["rows"];
	const int width = sprite_texture->get_width();
	const int height = sprite_texture->get_height();
	String text = vformat(TTR("Frame size: %d x %d px (sheet %d x %d, %d columns x %d rows)"), width / columns, height / rows, width, height, columns, rows);
	if (width % columns != 0 || height % rows != 0) {
		text += "\n" + TTR("The sheet doesn't divide evenly by this grid, so check Columns and Rows.");
	}
	frame_size_label->set_text(text);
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

	Dictionary idle;
	idle["name"] = "idle";
	idle["row"] = 0;
	idle["start_frame"] = 0;
	idle["frame_count"] = 4;
	idle["fps"] = DEFAULT_FPS;
	idle["frames"] = Array();
	Array animations;
	animations.push_back(idle);

	Dictionary expressions;
	for (int slot = 0; slot < int(std_size(DEFAULT_EXPRESSIONS)); slot++) {
		expressions[DEFAULT_EXPRESSIONS[slot]] = slot;
	}

	// Key order here is the order written to characters.json.
	Dictionary character;
	character["id"] = id;
	character["display_name"] = TTR("New Character");
	character["sprite_sheet"] = "";
	character["columns"] = DEFAULT_COLUMNS;
	character["rows"] = DEFAULT_ROWS;
	character["fps"] = DEFAULT_FPS;
	character["flip_left"] = true;
	character["animations"] = animations;
	character["portrait_sheet"] = "";
	character["expressions"] = expressions;
	character["voices"] = Dictionary();
	character["rpg_sprite_sheet"] = "";
	character["rpg_columns"] = 3;
	character["rpg_rows"] = 4;
	character["notes"] = "";

	characters.push_back(character);
	_rebuild_character_list();
	_select_character(characters.size() - 1);
	_set_dirty(true);
	id_edit->grab_focus();
	id_edit->select_all();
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
	character_list->set_item_text(current_character, _character_label(character));
	_set_dirty(true);
}

void StudioCharactersPage::_name_changed(const String &p_text) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character["display_name"] = p_text.strip_edges();
	character_list->set_item_text(current_character, _character_label(character));
	_set_dirty(true);
}

void StudioCharactersPage::_sprite_sheet_changed(const String &p_text) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character["sprite_sheet"] = p_text.strip_edges();
	sprite_texture = _load_texture(character["sprite_sheet"]);
	preview_atlas->set_atlas(sprite_texture);
	sheet_rect->set_texture(sprite_texture);
	_update_frame_size_label();
	_restart_preview();
	_set_dirty(true);
}

void StudioCharactersPage::_grid_value_changed(double p_value) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character["columns"] = int(columns_spin->get_value());
	character["rows"] = int(rows_spin->get_value());
	character["fps"] = int(fps_spin->get_value()); // Default for new animations.
	_update_frame_size_label();
	_restart_preview();
	_set_dirty(true);
}

void StudioCharactersPage::_left_facing_selected(int p_index) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character["flip_left"] = p_index == 0;
	_show_preview_frame();
	_set_dirty(true);
}

void StudioCharactersPage::_animation_selected(int p_index) {
	_select_animation(p_index);
}

void StudioCharactersPage::_add_animation() {
	Dictionary character = _get_current_character();
	if (character.is_empty()) {
		return;
	}
	Array animations = character["animations"];

	String name = "anim_" + itos(animations.size() + 1);
	for (const char *suggested : SUGGESTED_ANIMATIONS) {
		bool used = false;
		for (int i = 0; i < animations.size(); i++) {
			used = used || String(Dictionary(animations[i]).get("name", String())) == suggested;
		}
		if (!used) {
			name = suggested;
			break;
		}
	}

	Dictionary animation;
	animation["name"] = name;
	animation["row"] = MIN(animations.size(), int(character["rows"]) - 1);
	animation["start_frame"] = 0;
	animation["frame_count"] = int(character["columns"]);
	animation["fps"] = int(character["fps"]);
	animation["frames"] = Array();
	animations.push_back(animation);

	_rebuild_animation_list();
	_select_animation(animations.size() - 1);
	_set_dirty(true);
}

void StudioCharactersPage::_remove_animation() {
	Dictionary character = _get_current_character();
	Array animations = character.get("animations", Array());
	if (current_animation < 0 || current_animation >= animations.size()) {
		return;
	}
	animations.remove_at(current_animation);
	_rebuild_animation_list();
	_select_animation(MIN(current_animation, animations.size() - 1));
	_set_dirty(true);
}

void StudioCharactersPage::_anim_name_changed(const String &p_text) {
	Dictionary animation = _get_current_animation();
	if (updating_fields || animation.is_empty()) {
		return;
	}
	animation["name"] = p_text.strip_edges();
	animation_list->set_item_text(current_animation, _animation_label(animation));
	_show_preview_frame();
	_set_dirty(true);
}

void StudioCharactersPage::_anim_value_changed(double p_value) {
	Dictionary animation = _get_current_animation();
	if (updating_fields || animation.is_empty()) {
		return;
	}
	animation["row"] = int(anim_row_spin->get_value());
	animation["start_frame"] = int(anim_start_spin->get_value());
	animation["frame_count"] = int(anim_count_spin->get_value());
	animation["fps"] = int(anim_fps_spin->get_value());
	animation_list->set_item_text(current_animation, _animation_label(animation));
	_restart_preview();
	_set_dirty(true);
}

void StudioCharactersPage::_portrait_sheet_changed(const String &p_text) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character["portrait_sheet"] = p_text.strip_edges();
	portrait_texture = _load_texture(character["portrait_sheet"]);
	_update_portrait_previews();
	_set_dirty(true);
}

void StudioCharactersPage::_expression_changed(const String &p_text, int p_slot) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	// Rebuild name -> slot from all 8 boxes. If a name appears twice, its first slot wins.
	Dictionary expressions;
	String duplicate;
	for (int slot = 0; slot < PORTRAIT_SLOTS; slot++) {
		const String name = expression_edits[slot]->get_text().strip_edges();
		if (name.is_empty()) {
			continue;
		}
		if (expressions.has(name)) {
			duplicate = name;
		} else {
			expressions[name] = slot;
		}
	}
	character["expressions"] = expressions;
	if (!duplicate.is_empty()) {
		_set_status(vformat(TTR("The expression \"%s\" is in more than one slot. Only its first slot is used."), duplicate));
	}
	_set_dirty(true);
}

void StudioCharactersPage::_browse(int p_target) {
	browse_target = BrowseTarget(p_target);
	LineEdit *edit = voice_file_edit;
	if (browse_target == BROWSE_SPRITE_SHEET) {
		edit = sprite_sheet_edit;
	} else if (browse_target == BROWSE_PORTRAIT_SHEET) {
		edit = portrait_sheet_edit;
	} else if (browse_target == BROWSE_RPG_SHEET) {
		edit = rpg_sheet_edit;
	}
	file_dialog->clear_filters();
	if (browse_target == BROWSE_VOICE_FILE) {
		file_dialog->set_title(TTRC("Choose a Voice Clip"));
		file_dialog->add_filter("*.ogg, *.wav, *.mp3", TTRC("Audio Files"));
	} else {
		file_dialog->set_title(TTRC("Choose a PNG Sheet"));
		file_dialog->add_filter("*.png", TTRC("PNG Images"));
	}
	const String current = edit->get_text().strip_edges();
	if (!current.is_empty()) {
		file_dialog->set_current_path(current);
	} else {
		file_dialog->set_current_dir("res://characters");
	}
	file_dialog->popup_file_dialog();
}

void StudioCharactersPage::_file_selected(const String &p_path) {
	if (browse_target == BROWSE_SPRITE_SHEET) {
		sprite_sheet_edit->set_text(p_path);
		_sprite_sheet_changed(p_path);
	} else if (browse_target == BROWSE_PORTRAIT_SHEET) {
		portrait_sheet_edit->set_text(p_path);
		_portrait_sheet_changed(p_path);
	} else if (browse_target == BROWSE_RPG_SHEET) {
		rpg_sheet_edit->set_text(p_path);
		_rpg_sheet_changed(p_path);
	} else {
		voice_file_edit->set_text(p_path);
		_voice_file_changed(p_path);
	}
}

void StudioCharactersPage::_rpg_sheet_changed(const String &p_text) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character["rpg_sprite_sheet"] = p_text.strip_edges();
	rpg_texture = _load_texture(character["rpg_sprite_sheet"]);
	_update_rpg_preview();
	_set_dirty(true);
}

void StudioCharactersPage::_rpg_grid_changed(double p_value) {
	Dictionary character = _get_current_character();
	if (updating_fields || character.is_empty()) {
		return;
	}
	character["rpg_columns"] = int(rpg_columns_spin->get_value());
	character["rpg_rows"] = int(rpg_rows_spin->get_value());
	_update_rpg_preview();
	_set_dirty(true);
}

// Frame 0 of each direction's row: Down, Left, Right, Up (MZ order).
void StudioCharactersPage::_update_rpg_preview() {
	const Dictionary character = _get_current_character();
	const String sheet = character.get("rpg_sprite_sheet", String());
	const int columns = character.get("rpg_columns", 3);
	const int rows = character.get("rpg_rows", 4);
	const Size2 frame = rpg_texture.is_valid() ? Size2(rpg_texture->get_width() / columns, rpg_texture->get_height() / rows) : Size2();
	if (rpg_texture.is_null()) {
		rpg_info_label->set_text(sheet.is_empty() ? TTR("Optional: a top-down sheet for RPG maps, for example res://characters/nova_rpg.png.") : vformat(TTR("Can't load %s. Check that the file exists and has been imported."), sheet));
	} else {
		String text = vformat(TTR("Frame size: %d x %d px (%d columns x %d rows)"), int(frame.x), int(frame.y), columns, rows);
		if (rpg_texture->get_width() % columns != 0 || rpg_texture->get_height() % rows != 0) {
			text += "\n" + TTR("The sheet doesn't divide evenly by this grid, so check Columns and Rows.");
		}
		rpg_info_label->set_text(text);
	}
	for (int d = 0; d < RPG_DIRECTIONS; d++) {
		if (rpg_texture.is_valid() && frame.x > 0 && frame.y > 0 && d < rows) {
			rpg_preview_atlases[d]->set_atlas(rpg_texture);
			rpg_preview_atlases[d]->set_region(Rect2(Vector2(0, d * frame.y), frame));
			rpg_preview_rects[d]->set_texture(rpg_preview_atlases[d]);
		} else {
			rpg_preview_rects[d]->set_texture(Ref<Texture2D>());
		}
	}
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
	current_voice = p_index;
	voice_preview_player->stop();
	if (p_index >= 0) {
		voice_list->select(p_index);
		voice_list->ensure_current_is_visible();
	} else {
		voice_list->deselect_all();
	}
	voice_fields->set_visible(p_index >= 0);
	remove_voice_button->set_disabled(p_index < 0);
	play_voice_button->set_disabled(p_index < 0);
	if (p_index < 0) {
		return;
	}
	const Dictionary voices = _get_voices();
	const String tag = voices.keys()[p_index];
	updating_fields = true;
	voice_tag_edit->set_text(tag);
	voice_file_edit->set_text(voices[tag]);
	updating_fields = false;
}

void StudioCharactersPage::_voice_selected(int p_index) {
	_select_voice(p_index);
}

void StudioCharactersPage::_add_voice() {
	Dictionary voices = _get_voices();
	if (_get_current_character().is_empty()) {
		return;
	}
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

void StudioCharactersPage::_remove_voice() {
	Dictionary voices = _get_voices();
	if (current_voice < 0 || current_voice >= voices.size()) {
		return;
	}
	voices.erase(voices.keys()[current_voice]);
	_rebuild_voice_list();
	_select_voice(MIN(current_voice, voices.size() - 1));
	_set_dirty(true);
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

void StudioCharactersPage::_restart_preview() {
	preview_frame = 0;
	_show_preview_frame();
	_update_preview_timer();
}

void StudioCharactersPage::_update_preview_timer() {
	const Dictionary animation = _get_current_animation();
	const int columns = _get_current_character().get("columns", 1);
	const bool run = is_visible_in_tree() && sprite_texture.is_valid() && _get_animation_cells(animation, columns).size() > 1;
	if (run) {
		preview_timer->set_wait_time(1.0 / MAX(1, int(animation["fps"])));
		preview_timer->start();
	} else {
		preview_timer->stop();
	}
}

void StudioCharactersPage::_preview_tick() {
	const Dictionary animation = _get_current_animation();
	if (animation.is_empty()) {
		preview_timer->stop();
		return;
	}
	const int columns = _get_current_character().get("columns", 1);
	preview_frame = (preview_frame + 1) % MAX(1, _get_animation_cells(animation, columns).size());
	_show_preview_frame();
}

void StudioCharactersPage::_show_preview_frame() {
	const Dictionary character = _get_current_character();
	const Dictionary animation = _get_current_animation();
	sheet_overlay->queue_redraw(); // Grid, animation cells and the playing cell follow every frame change.

	String problem;
	if (sprite_texture.is_null()) {
		problem = TTR("No sprite sheet loaded.");
	} else if (animation.is_empty()) {
		problem = TTR("Add or select an animation to preview it.");
	}

	const int columns = character.get("columns", 1);
	const int rows = character.get("rows", 1);
	const int frame_w = problem.is_empty() ? sprite_texture->get_width() / columns : 0;
	const int frame_h = problem.is_empty() ? sprite_texture->get_height() / rows : 0;
	if (problem.is_empty() && (frame_w <= 0 || frame_h <= 0)) {
		problem = TTR("The grid has more columns or rows than the sheet has pixels.");
	}

	const String name = animation.get("name", String());
	const Vector<int> cells = _get_animation_cells(animation, columns);
	const int index = cells.is_empty() ? 0 : cells[preview_frame % cells.size()];
	if (problem.is_empty() && index >= columns * rows) {
		problem = vformat(TTR("Frame %d of \"%s\" is outside the sheet's %d x %d grid."), preview_frame + 1, name, columns, rows);
	}

	if (!problem.is_empty()) {
		preview_rect->set_texture(Ref<Texture2D>());
		preview_label->set_text(problem);
		return;
	}

	preview_atlas->set_region(Rect2((index % columns) * frame_w, (index / columns) * frame_h, frame_w, frame_h));
	preview_rect->set_texture(preview_atlas);

	const bool facing_left = preview_left_check->is_pressed();
	const bool mirror_left = character.get("flip_left", true);
	preview_rect->set_flip_h(facing_left && mirror_left);

	String text = vformat(TTR("%s: frame %d of %d at %d fps"), name, preview_frame + 1, cells.size(), int(animation["fps"]));
	if (facing_left && !mirror_left) {
		text += "\n" + TTR("This character's left-facing frames are drawn separately, so select its left-facing animation instead.");
	}
	preview_label->set_text(text);
}

void StudioCharactersPage::_update_portrait_previews() {
	const String sheet = _get_current_character().get("portrait_sheet", String());
	int cell_w = 0;
	int cell_h = 0;
	if (portrait_texture.is_valid()) {
		cell_w = portrait_texture->get_width() / PORTRAIT_COLUMNS;
		cell_h = portrait_texture->get_height() / PORTRAIT_ROWS;
		String info = vformat(TTR("Cells: %d x %d px."), cell_w, cell_h);
		if (cell_w != MZ_PORTRAIT_CELL || cell_h != MZ_PORTRAIT_CELL) {
			info += " " + vformat(TTR("MZ portrait sheets use %d x %d px cells (%d x %d sheet)."), MZ_PORTRAIT_CELL, MZ_PORTRAIT_CELL, MZ_PORTRAIT_CELL * PORTRAIT_COLUMNS, MZ_PORTRAIT_CELL * PORTRAIT_ROWS);
		}
		portrait_info_label->set_text(info);
	} else {
		portrait_info_label->set_text(sheet.is_empty() ? TTR("Choose a portrait sheet (4 columns x 2 rows).") : vformat(TTR("Can't load %s. Check that the file exists and has been imported."), sheet));
	}

	for (int slot = 0; slot < PORTRAIT_SLOTS; slot++) {
		if (cell_w > 0 && cell_h > 0) {
			portrait_atlases[slot]->set_atlas(portrait_texture);
			portrait_atlases[slot]->set_region(Rect2((slot % PORTRAIT_COLUMNS) * cell_w, (slot / PORTRAIT_COLUMNS) * cell_h, cell_w, cell_h));
			portrait_rects[slot]->set_texture(portrait_atlases[slot]);
		} else {
			portrait_rects[slot]->set_texture(Ref<Texture2D>());
		}
	}
}

bool StudioCharactersPage::_get_sheet_layout(Rect2 &r_cell_area, Size2 &r_cell_size, int &r_columns, int &r_rows) const {
	const Dictionary character = _get_current_character();
	if (character.is_empty() || sprite_texture.is_null()) {
		return false;
	}
	const int tex_w = sprite_texture->get_width();
	const int tex_h = sprite_texture->get_height();
	r_columns = character["columns"];
	r_rows = character["rows"];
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

void StudioCharactersPage::_sheet_overlay_draw() {
	Rect2 area;
	Size2 cell;
	int columns = 0;
	int rows = 0;
	if (!_get_sheet_layout(area, cell, columns, rows)) {
		return;
	}
	const Color grid_color(1, 1, 1, 0.3);
	const Color animation_color(0.3, 0.6, 1.0, 0.3);
	const Color playing_color(1.0, 0.85, 0.2);
	const auto cell_rect = [&](int p_index) {
		return Rect2(area.position + Vector2(p_index % columns, p_index / columns) * cell, cell);
	};

	// Every cell the selected animation uses.
	const Vector<int> cells = _get_animation_cells(_get_current_animation(), columns);
	Vector<int> filled;
	for (int index : cells) {
		if (index >= 0 && index < columns * rows && !filled.has(index)) {
			sheet_overlay->draw_rect(cell_rect(index), animation_color);
			filled.push_back(index);
		}
	}

	// Columns x Rows grid.
	for (int c = 0; c <= columns; c++) {
		const real_t x = area.position.x + c * cell.x;
		sheet_overlay->draw_line(Vector2(x, area.position.y), Vector2(x, area.get_end().y), grid_color);
	}
	for (int r = 0; r <= rows; r++) {
		const real_t y = area.position.y + r * cell.y;
		sheet_overlay->draw_line(Vector2(area.position.x, y), Vector2(area.get_end().x, y), grid_color);
	}

	// The cell playing right now.
	if (!cells.is_empty()) {
		const int playing = cells[preview_frame % cells.size()];
		if (playing >= 0 && playing < columns * rows) {
			sheet_overlay->draw_rect(cell_rect(playing), playing_color, false, 2 * EDSCALE);
		}
	}
}

void StudioCharactersPage::_sheet_overlay_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> mb = p_event;
	if (!manual_pick_check->is_pressed() || mb.is_null() || !mb->is_pressed()) {
		return;
	}
	Dictionary animation = _get_current_animation();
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
	_frames_changed();
}

void StudioCharactersPage::_manual_pick_toggled(bool p_pressed) {
	sheet_overlay->set_default_cursor_shape(p_pressed ? Control::CURSOR_POINTING_HAND : Control::CURSOR_ARROW);
}

void StudioCharactersPage::_clear_frames() {
	Dictionary animation = _get_current_animation();
	if (animation.is_empty()) {
		return;
	}
	Array frames = animation["frames"];
	if (frames.is_empty()) {
		return;
	}
	frames.clear();
	_frames_changed();
}

void StudioCharactersPage::_frames_changed() {
	animation_list->set_item_text(current_animation, _animation_label(_get_current_animation()));
	_update_frame_mode_ui();
	_restart_preview();
	_set_dirty(true);
}

void StudioCharactersPage::_update_frame_mode_ui() {
	const Dictionary animation = _get_current_animation();
	const Array frames = animation.get("frames", Array());
	const bool picked = !frames.is_empty();

	// Picked frames replace Row / Start Frame / Frame Count until "Clear Frames".
	anim_row_spin->set_editable(!picked);
	anim_start_spin->set_editable(!picked);
	anim_count_spin->set_editable(!picked);
	clear_frames_button->set_disabled(!picked);
	manual_pick_check->set_disabled(animation.is_empty());

	if (animation.is_empty()) {
		frames_label->set_text(String());
	} else if (!picked) {
		frames_label->set_text(TTR("Frames: none picked, so Row, Start Frame and Frame Count are used."));
	} else {
		PackedStringArray parts;
		for (int i = 0; i < frames.size(); i++) {
			parts.push_back(itos(int(frames[i])));
		}
		frames_label->set_text(vformat(TTR("Frames: [%s]"), String(", ").join(parts)));
	}
}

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
	// Left column: character list and file actions.
	// Framed columns with draggable splits: the list, then (once a character is open) fields and preview.
	HSplitContainer *columns = StudioUI::make_columns();
	add_child(columns);

	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(180, 0) * EDSCALE);
	columns->add_child(StudioUI::frame(left));

	Label *list_heading = memnew(Label);
	list_heading->set_text(TTRC("Characters"));
	left->add_child(list_heading);

	character_list = memnew(ItemList);
	character_list->set_v_size_flags(SIZE_EXPAND_FILL);
	character_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioCharactersPage::_character_selected));
	left->add_child(character_list);

	new_character_button = memnew(Button);
	new_character_button->set_text(TTRC("+ New Character"));
	new_character_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_new_character));
	left->add_child(new_character_button);


	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	details = memnew(HBoxContainer);
	details->set_h_size_flags(SIZE_EXPAND_FILL);
	details->hide();
	columns->add_child(details);
	HSplitContainer *details_split = StudioUI::make_columns(); // Fields | preview.
	details->add_child(details_split);

	// Middle column: character fields and animations.
	ScrollContainer *middle_scroll = memnew(ScrollContainer);
	middle_scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	middle_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	details_split->add_child(StudioUI::frame(middle_scroll));

	VBoxContainer *middle = memnew(VBoxContainer);
	middle->set_h_size_flags(SIZE_EXPAND_FILL);
	middle_scroll->add_child(middle);

	GridContainer *fields = memnew(GridContainer);
	fields->set_columns(2);
	middle->add_child(fields);

	id_edit = memnew(LineEdit);
	id_edit->set_placeholder("rm_char_nova");
	id_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_id_changed));
	_add_field_row(fields, TTRC("Character ID"), id_edit);

	name_edit = memnew(LineEdit);
	name_edit->set_placeholder("Nova");
	name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_name_changed));
	_add_field_row(fields, TTRC("Display Name"), name_edit);

	HBoxContainer *sprite_row = memnew(HBoxContainer);
	sprite_sheet_edit = memnew(LineEdit);
	sprite_sheet_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	sprite_sheet_edit->set_placeholder("res://characters/nova_sprites.png");
	sprite_sheet_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_sprite_sheet_changed));
	sprite_row->add_child(sprite_sheet_edit);
	Button *sprite_browse = memnew(Button);
	sprite_browse->set_text(TTRC("Browse..."));
	sprite_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_browse).bind(int(BROWSE_SPRITE_SHEET)));
	sprite_row->add_child(sprite_browse);
	_add_field_row(fields, TTRC("Story Sprite Sheet"), sprite_row);

	columns_spin = _make_spin(1, 256);
	columns_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_grid_value_changed));
	_add_field_row(fields, TTRC("Columns"), columns_spin);

	rows_spin = _make_spin(1, 256);
	rows_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_grid_value_changed));
	_add_field_row(fields, TTRC("Rows"), rows_spin);

	fps_spin = _make_spin(1, 60);
	fps_spin->set_suffix("fps");
	fps_spin->set_tooltip_text(TTRC("Default FPS for new animations."));
	fps_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_grid_value_changed));
	_add_field_row(fields, TTRC("Default FPS"), fps_spin);

	left_facing_option = memnew(OptionButton);
	left_facing_option->add_item(TTRC("Mirror right-facing frames"));
	left_facing_option->add_item(TTRC("Drawn separately"));
	left_facing_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioCharactersPage::_left_facing_selected));
	_add_field_row(fields, TTRC("Left-Facing"), left_facing_option);

	frame_size_label = memnew(Label);
	frame_size_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	middle->add_child(frame_size_label);

	// RPG chibi sprite sheet: top-down, one row per direction.
	middle->add_child(memnew(HSeparator));
	Label *rpg_heading = memnew(Label);
	rpg_heading->set_text(TTRC("RPG Chibi Sprite Sheet"));
	middle->add_child(rpg_heading);
	GridContainer *rpg_grid = memnew(GridContainer);
	rpg_grid->set_columns(2);
	middle->add_child(rpg_grid);

	HBoxContainer *rpg_row = memnew(HBoxContainer);
	rpg_sheet_edit = memnew(LineEdit);
	rpg_sheet_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	rpg_sheet_edit->set_placeholder("res://characters/nova_rpg.png");
	rpg_sheet_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_rpg_sheet_changed));
	rpg_row->add_child(rpg_sheet_edit);
	Button *rpg_browse = memnew(Button);
	rpg_browse->set_text(TTRC("Browse..."));
	rpg_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_browse).bind(int(BROWSE_RPG_SHEET)));
	rpg_row->add_child(rpg_browse);
	_add_field_row(rpg_grid, TTRC("RPG Sheet"), rpg_row);

	rpg_columns_spin = _make_spin(1, 64);
	rpg_columns_spin->set_tooltip_text(TTRC("Frames per direction (MZ sheets use 3)."));
	rpg_columns_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_rpg_grid_changed));
	_add_field_row(rpg_grid, TTRC("Columns"), rpg_columns_spin);

	rpg_rows_spin = _make_spin(1, 64);
	rpg_rows_spin->set_tooltip_text(TTRC("One row per direction: down, left, right, up."));
	rpg_rows_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_rpg_grid_changed));
	_add_field_row(rpg_grid, TTRC("Rows"), rpg_rows_spin);

	rpg_info_label = memnew(Label);
	rpg_info_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	middle->add_child(rpg_info_label);

	HBoxContainer *rpg_preview_row = memnew(HBoxContainer);
	middle->add_child(rpg_preview_row);
	for (int d = 0; d < RPG_DIRECTIONS; d++) {
		VBoxContainer *cell = memnew(VBoxContainer);
		rpg_preview_row->add_child(cell);
		rpg_preview_atlases[d].instantiate();
		rpg_preview_rects[d] = memnew(TextureRect);
		rpg_preview_rects[d]->set_custom_minimum_size(Size2(56, 72) * EDSCALE);
		rpg_preview_rects[d]->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
		rpg_preview_rects[d]->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
		rpg_preview_rects[d]->set_texture_filter(TEXTURE_FILTER_NEAREST);
		cell->add_child(rpg_preview_rects[d]);
		Label *direction = memnew(Label);
		direction->set_text(RPG_DIRECTION_LABELS[d]);
		direction->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		cell->add_child(direction);
	}

	middle->add_child(memnew(HSeparator));

	Label *animations_heading = memnew(Label);
	animations_heading->set_text(TTRC("Animations"));
	middle->add_child(animations_heading);

	animation_list = memnew(ItemList);
	animation_list->set_custom_minimum_size(Size2(0, 120) * EDSCALE);
	animation_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioCharactersPage::_animation_selected));
	middle->add_child(animation_list);

	HBoxContainer *animation_buttons = memnew(HBoxContainer);
	middle->add_child(animation_buttons);
	Button *add_animation_button = memnew(Button);
	add_animation_button->set_text(TTRC("+ Animation"));
	add_animation_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_add_animation));
	animation_buttons->add_child(add_animation_button);
	remove_animation_button = memnew(Button);
	remove_animation_button->set_text(TTRC("Remove"));
	remove_animation_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_remove_animation));
	animation_buttons->add_child(remove_animation_button);

	animation_fields = memnew(VBoxContainer);
	middle->add_child(animation_fields);
	GridContainer *animation_grid = memnew(GridContainer);
	animation_grid->set_columns(2);
	animation_fields->add_child(animation_grid);

	anim_name_edit = memnew(LineEdit);
	anim_name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_anim_name_changed));
	_add_field_row(animation_grid, TTRC("Name"), anim_name_edit);

	anim_row_spin = _make_spin(0, 255);
	anim_row_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_anim_value_changed));
	_add_field_row(animation_grid, TTRC("Row"), anim_row_spin);

	anim_start_spin = _make_spin(0, 255);
	anim_start_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_anim_value_changed));
	_add_field_row(animation_grid, TTRC("Start Frame"), anim_start_spin);

	anim_count_spin = _make_spin(1, 1024);
	anim_count_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_anim_value_changed));
	_add_field_row(animation_grid, TTRC("Frame Count"), anim_count_spin);

	anim_fps_spin = _make_spin(1, 60);
	anim_fps_spin->set_suffix("fps");
	anim_fps_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCharactersPage::_anim_value_changed));
	_add_field_row(animation_grid, TTRC("FPS"), anim_fps_spin);

	Label *frames_hint = memnew(Label);
	frames_hint->set_text(TTRC("Frames run left to right from the start frame and continue on the next row."));
	frames_hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	animation_fields->add_child(frames_hint);

	// Right column: live preview, portrait sheet and expression slots.
	ScrollContainer *right_scroll = memnew(ScrollContainer);
	right_scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	right_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	details_split->add_child(StudioUI::frame(right_scroll));

	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(SIZE_EXPAND_FILL);
	right_scroll->add_child(right);

	Label *preview_heading = memnew(Label);
	preview_heading->set_text(TTRC("Preview"));
	right->add_child(preview_heading);

	// Animated frame on the left, full sheet with its grid overlay on the right.
	HBoxContainer *preview_row = memnew(HBoxContainer);
	right->add_child(preview_row);

	VBoxContainer *frame_column = memnew(VBoxContainer);
	preview_row->add_child(frame_column);

	preview_atlas.instantiate();
	preview_rect = memnew(TextureRect);
	preview_rect->set_custom_minimum_size(Size2(192, 192) * EDSCALE);
	preview_rect->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	preview_rect->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	preview_rect->set_texture_filter(TEXTURE_FILTER_NEAREST); // Keep pixel art crisp when scaled up.
	frame_column->add_child(preview_rect);

	preview_left_check = memnew(CheckBox);
	preview_left_check->set_text(TTRC("Preview facing left"));
	preview_left_check->connect(SceneStringName(toggled), callable_mp(this, &StudioCharactersPage::_show_preview_frame).unbind(1));
	frame_column->add_child(preview_left_check);

	preview_label = memnew(Label);
	preview_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	frame_column->add_child(preview_label);

	VBoxContainer *sheet_column = memnew(VBoxContainer);
	sheet_column->set_h_size_flags(SIZE_EXPAND_FILL);
	preview_row->add_child(sheet_column);

	sheet_rect = memnew(TextureRect);
	sheet_rect->set_custom_minimum_size(Size2(256, 192) * EDSCALE);
	sheet_rect->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	sheet_rect->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	sheet_rect->set_texture_filter(TEXTURE_FILTER_NEAREST);
	sheet_column->add_child(sheet_rect);

	sheet_overlay = memnew(Control);
	sheet_overlay->set_mouse_filter(Control::MOUSE_FILTER_PASS); // Wheel events still reach the scroll container.
	sheet_overlay->connect(SceneStringName(draw), callable_mp(this, &StudioCharactersPage::_sheet_overlay_draw));
	sheet_overlay->connect(SceneStringName(gui_input), callable_mp(this, &StudioCharactersPage::_sheet_overlay_gui_input));
	sheet_rect->add_child(sheet_overlay);
	sheet_overlay->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);

	HBoxContainer *pick_row = memnew(HBoxContainer);
	sheet_column->add_child(pick_row);

	manual_pick_check = memnew(CheckBox);
	manual_pick_check->set_text(TTRC("Manual Frame Pick"));
	manual_pick_check->set_tooltip_text(TTRC("Left-click a cell to add it to the animation. Right-click removes the last frame."));
	manual_pick_check->connect(SceneStringName(toggled), callable_mp(this, &StudioCharactersPage::_manual_pick_toggled));
	pick_row->add_child(manual_pick_check);

	clear_frames_button = memnew(Button);
	clear_frames_button->set_text(TTRC("Clear Frames"));
	clear_frames_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_clear_frames));
	pick_row->add_child(clear_frames_button);

	frames_label = memnew(Label);
	frames_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	sheet_column->add_child(frames_label);

	preview_timer = memnew(Timer);
	preview_timer->connect("timeout", callable_mp(this, &StudioCharactersPage::_preview_tick));
	add_child(preview_timer);

	right->add_child(memnew(HSeparator));

	Label *portrait_heading = memnew(Label);
	portrait_heading->set_text(TTRC("Portrait Sheet"));
	right->add_child(portrait_heading);

	HBoxContainer *portrait_row = memnew(HBoxContainer);
	right->add_child(portrait_row);
	portrait_sheet_edit = memnew(LineEdit);
	portrait_sheet_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	portrait_sheet_edit->set_placeholder("res://characters/nova_portraits.png");
	portrait_sheet_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_portrait_sheet_changed));
	portrait_row->add_child(portrait_sheet_edit);
	Button *portrait_browse = memnew(Button);
	portrait_browse->set_text(TTRC("Browse..."));
	portrait_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_browse).bind(int(BROWSE_PORTRAIT_SHEET)));
	portrait_row->add_child(portrait_browse);

	portrait_info_label = memnew(Label);
	portrait_info_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	right->add_child(portrait_info_label);

	// 4 x 2 grid matching the sheet: thumbnail, slot number and expression name.
	GridContainer *portrait_grid = memnew(GridContainer);
	portrait_grid->set_columns(PORTRAIT_COLUMNS);
	right->add_child(portrait_grid);
	for (int slot = 0; slot < PORTRAIT_SLOTS; slot++) {
		VBoxContainer *cell = memnew(VBoxContainer);
		cell->set_h_size_flags(SIZE_EXPAND_FILL);
		portrait_grid->add_child(cell);

		portrait_atlases[slot].instantiate();
		portrait_rects[slot] = memnew(TextureRect);
		portrait_rects[slot]->set_custom_minimum_size(Size2(72, 72) * EDSCALE);
		portrait_rects[slot]->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
		portrait_rects[slot]->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
		cell->add_child(portrait_rects[slot]);

		Label *slot_label = memnew(Label);
		slot_label->set_text(vformat(TTR("Slot %d"), slot));
		slot_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		cell->add_child(slot_label);

		expression_edits[slot] = memnew(LineEdit);
		expression_edits[slot]->set_placeholder(TTRC("unused"));
		expression_edits[slot]->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_expression_changed).bind(slot));
		cell->add_child(expression_edits[slot]);
	}

	// Voice snippets, used in dialogue as :Tag:.
	right->add_child(memnew(HSeparator));
	Label *voices_heading = memnew(Label);
	voices_heading->set_text(TTRC("Voice Snippets"));
	right->add_child(voices_heading);

	voice_list = memnew(ItemList);
	voice_list->set_custom_minimum_size(Size2(0, 90) * EDSCALE);
	voice_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioCharactersPage::_voice_selected));
	right->add_child(voice_list);

	HBoxContainer *voice_buttons = memnew(HBoxContainer);
	right->add_child(voice_buttons);
	Button *add_voice_button = memnew(Button);
	add_voice_button->set_text(TTRC("+ Voice"));
	add_voice_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_add_voice));
	voice_buttons->add_child(add_voice_button);
	remove_voice_button = memnew(Button);
	remove_voice_button->set_text(TTRC("Remove"));
	remove_voice_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_remove_voice));
	voice_buttons->add_child(remove_voice_button);
	play_voice_button = memnew(Button);
	play_voice_button->set_text(TTRC("Play"));
	play_voice_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCharactersPage::_play_voice));
	voice_buttons->add_child(play_voice_button);

	voice_fields = memnew(VBoxContainer);
	right->add_child(voice_fields);
	GridContainer *voice_grid = memnew(GridContainer);
	voice_grid->set_columns(2);
	voice_fields->add_child(voice_grid);

	voice_tag_edit = memnew(LineEdit);
	voice_tag_edit->set_placeholder("surprise");
	voice_tag_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCharactersPage::_voice_tag_changed));
	_add_field_row(voice_grid, TTRC("Tag Name"), voice_tag_edit);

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
	_add_field_row(voice_grid, TTRC("Audio File"), voice_file_row);

	Label *voice_hint = memnew(Label);
	voice_hint->set_text(TTRC("Use :Tag: in dialogue lines to play a snippet, for example :Surprise:."));
	voice_hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	voice_fields->add_child(voice_hint);

	voice_preview_player = memnew(AudioStreamPlayer);
	add_child(voice_preview_player);

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	file_dialog->connect("file_selected", callable_mp(this, &StudioCharactersPage::_file_selected));
	add_child(file_dialog);

	_set_dirty(false);
	new_character_button->set_disabled(true);
}
