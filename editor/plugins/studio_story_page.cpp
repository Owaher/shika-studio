/**************************************************************************/
/*  studio_story_page.cpp                                                 */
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

#include "studio_story_page.h"

#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_dialogue_editor.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/aspect_ratio_container.h"
#include "scene/gui/base_button.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/control.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/tab_container.h"
#include "scene/resources/font.h"
#include "scene/scene_string_names.h"

static constexpr const char *SCENES_DIR = "res://scenes";
static constexpr const char *CHARACTERS_PATH = "res://data/characters.json";
static constexpr int SCENE_SCHEMA_VERSION = 1;
static constexpr int VIEW_WIDTH = 1920; // One screen; wider scenes pan with the camera slider.
static constexpr int VIEW_HEIGHT = 1080;
static constexpr int MAX_SCENE_WIDTH = 15360;
static constexpr int DEFAULT_FLOOR_Y = 860;
static constexpr int CAST_BOX_WIDTH = 96; // Placeholder size for a placed character in the preview.
static constexpr int CAST_BOX_HEIGHT = 192;
static constexpr int LAYER_MIN_OFFSET_X = -4096;
static constexpr int LAYER_MIN_OFFSET_Y = -2160;
static constexpr int LAYER_MAX_OFFSET_Y = 2160;
static constexpr double LAYER_MIN_SCALE = 0.05;
static constexpr double LAYER_MAX_SCALE = 10.0;

// Field specs for the four entity kinds. Positions (x, y) are the bottom-center point, in scene pixels.
enum StoryFieldType {
	FIELD_TEXT,
	FIELD_INT,
	FIELD_BOOL,
	FIELD_ENUM,
	FIELD_CHARACTER, // An ID from res://data/characters.json.
};

struct StoryFieldSpec {
	const char *key;
	const char *label;
	StoryFieldType type;
	int min_value;
	int max_value;
	int default_value; // For FIELD_INT and FIELD_BOOL. -1 for "y" means the scene's floor_y.
	const char *options; // For FIELD_ENUM: comma-separated; the first is the default.
};

static const StoryFieldSpec CAST_FIELDS[] = {
	{ "character_id", TTRC("Character"), FIELD_CHARACTER, 0, 0, 0, "" },
	{ "x", TTRC("X"), FIELD_INT, 0, MAX_SCENE_WIDTH, 960, "" },
	{ "y", TTRC("Y"), FIELD_INT, 0, VIEW_HEIGHT, -1, "" },
	{ "facing", TTRC("Facing"), FIELD_ENUM, 0, 0, 0, "right,left" },
};

static const StoryFieldSpec SPAWN_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "x", TTRC("X"), FIELD_INT, 0, MAX_SCENE_WIDTH, 960, "" },
	{ "y", TTRC("Y"), FIELD_INT, 0, VIEW_HEIGHT, -1, "" },
	{ "walk_in_steps", TTRC("Walk-In Steps"), FIELD_INT, 0, 64, 0, "" },
};

static const StoryFieldSpec EXIT_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "type", TTRC("Type"), FIELD_ENUM, 0, 0, 0, "door,screen_edge,locked" },
	{ "x", TTRC("X"), FIELD_INT, 0, MAX_SCENE_WIDTH, 960, "" },
	{ "y", TTRC("Y"), FIELD_INT, 0, VIEW_HEIGHT, -1, "" },
	{ "width", TTRC("Width"), FIELD_INT, 1, MAX_SCENE_WIDTH, 120, "" },
	{ "height", TTRC("Height"), FIELD_INT, 1, VIEW_HEIGHT, 240, "" },
	{ "target_scene", TTRC("Target Scene"), FIELD_TEXT, 0, 0, 0, "" },
	{ "target_spawn", TTRC("Target Spawn"), FIELD_TEXT, 0, 0, 0, "" },
	{ "locked_message", TTRC("Locked Message"), FIELD_TEXT, 0, 0, 0, "" },
	{ "transition", TTRC("Transition"), FIELD_ENUM, 0, 0, 0, "fade,video" },
	{ "transition_video", TTRC("Transition Video"), FIELD_TEXT, 0, 0, 0, "" },
};

static const StoryFieldSpec TRIGGER_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "type", TTRC("Type"), FIELD_ENUM, 0, 0, 0, "tripwire,interact,on_enter" },
	{ "x", TTRC("X"), FIELD_INT, 0, MAX_SCENE_WIDTH, 960, "" },
	{ "y", TTRC("Y"), FIELD_INT, 0, VIEW_HEIGHT, -1, "" },
	{ "width", TTRC("Width"), FIELD_INT, 1, MAX_SCENE_WIDTH, 160, "" },
	{ "height", TTRC("Height"), FIELD_INT, 1, VIEW_HEIGHT, 240, "" },
	{ "dialogue_id", TTRC("Dialogue ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "once", TTRC("Once"), FIELD_BOOL, 0, 0, 1, "" },
};

struct StoryFieldList {
	const StoryFieldSpec *fields;
	int count;
};

static StoryFieldList _get_fields(int p_kind) {
	switch (p_kind) {
		case StudioStoryPage::KIND_CHARACTER:
			return { CAST_FIELDS, int(std_size(CAST_FIELDS)) };
		case StudioStoryPage::KIND_SPAWN:
			return { SPAWN_FIELDS, int(std_size(SPAWN_FIELDS)) };
		case StudioStoryPage::KIND_EXIT:
			return { EXIT_FIELDS, int(std_size(EXIT_FIELDS)) };
		default:
			return { TRIGGER_FIELDS, int(std_size(TRIGGER_FIELDS)) };
	}
}

// Scene file key, tab title, ID prefix and preview color for each kind.
static constexpr const char *KIND_KEYS[] = { "characters", "spawns", "exits", "triggers" };
static constexpr const char *KIND_TITLES[] = { TTRC("Cast"), TTRC("Spawns"), TTRC("Exits"), TTRC("Triggers") };
static constexpr const char *KIND_ID_PREFIXES[] = { "", "spawn", "exit", "trigger" };
static const Color KIND_COLORS[] = { Color(0.35, 0.6, 1.0), Color(0.35, 0.9, 0.45), Color(1.0, 0.6, 0.2), Color(0.75, 0.45, 1.0) };

// Mood effects and presets. An amount of 0 means the effect is off in that preset.
static constexpr const char *MOOD_EFFECTS[] = { "vignette", "fog", "dust", "rain", "color_grade", "glow" };
static constexpr const char *MOOD_EFFECT_LABELS[] = { TTRC("Vignette"), TTRC("Fog"), TTRC("Dust"), TTRC("Rain"), TTRC("Color Grade"), TTRC("Glow") };

struct MoodPreset {
	const char *key;
	const char *label;
	float amounts[StudioStoryPage::MOOD_EFFECT_COUNT];
};

static const MoodPreset MOOD_PRESETS[] = {
	{ "neutral", TTRC("Neutral"), { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f } },
	{ "warm_evening", TTRC("Warm Evening"), { 0.35f, 0.0f, 0.3f, 0.0f, 0.6f, 0.4f } },
	{ "sterile_white", TTRC("Sterile White"), { 0.15f, 0.2f, 0.0f, 0.0f, 0.5f, 0.6f } },
	{ "cold_blizzard", TTRC("Cold Blizzard"), { 0.5f, 0.6f, 0.5f, 0.0f, 0.7f, 0.2f } },
};

static int _find_mood_preset(const String &p_key) {
	for (int i = 0; i < int(std_size(MOOD_PRESETS)); i++) {
		if (p_key == MOOD_PRESETS[i].key) {
			return i;
		}
	}
	return -1;
}

// Reading values from parsed JSON.
static int _get_int(const Dictionary &p_dict, const String &p_key, int p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? int(value) : p_default;
}

static double _get_float(const Dictionary &p_dict, const String &p_key, double p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : p_default;
}

static bool _get_bool(const Dictionary &p_dict, const String &p_key, bool p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return value.get_type() == Variant::BOOL ? bool(value) : p_default;
}

static String _get_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static bool _is_valid_id(const String &p_id) {
	return p_id.is_valid_ascii_identifier() && p_id == p_id.to_lower();
}

// True if p_id looks like <installment>_ch<NN>_scene_<slug>.
static bool _matches_scene_pattern(const String &p_id, const String &p_installment_id) {
	const String prefix = p_installment_id + "_ch";
	if (p_installment_id.is_empty() || !p_id.begins_with(prefix) || p_id.length() < prefix.length() + 2) {
		return false;
	}
	const String digits = p_id.substr(prefix.length(), 2);
	const String rest = p_id.substr(prefix.length() + 2);
	return digits.is_valid_int() && rest.begins_with("_scene_") && rest.length() > String("_scene_").length();
}

static Ref<Texture2D> _load_texture(const String &p_path) {
	if (p_path.is_empty() || !ResourceLoader::exists(p_path, "Texture2D")) {
		return Ref<Texture2D>();
	}
	return ResourceLoader::load(p_path, "Texture2D");
}

// Fills in missing fields of an entity and turns JSON numbers back into ints. Unknown keys are kept.
static void _normalize_entity(Dictionary &r_entity, int p_kind, int p_floor_y) {
	const StoryFieldList list = _get_fields(p_kind);
	for (int i = 0; i < list.count; i++) {
		const StoryFieldSpec &field = list.fields[i];
		switch (field.type) {
			case FIELD_TEXT:
			case FIELD_CHARACTER:
				r_entity[field.key] = _get_string(r_entity, field.key);
				break;
			case FIELD_INT: {
				const int default_value = field.default_value < 0 ? p_floor_y : field.default_value;
				r_entity[field.key] = CLAMP(_get_int(r_entity, field.key, default_value), field.min_value, field.max_value);
			} break;
			case FIELD_BOOL:
				r_entity[field.key] = _get_bool(r_entity, field.key, field.default_value != 0);
				break;
			case FIELD_ENUM: {
				const PackedStringArray options = String(field.options).split(",");
				const String value = _get_string(r_entity, field.key);
				r_entity[field.key] = options.has(value) ? value : options[0];
			} break;
		}
	}
}

static void _normalize_layer(Dictionary &r_layer) {
	r_layer["name"] = _get_string(r_layer, "name");
	r_layer["texture"] = _get_string(r_layer, "texture");
	// Stage 3B-1.5: position and size of the image in the scene. Older files default to (0, 0) at 1.0.
	r_layer["offset_x"] = CLAMP(_get_int(r_layer, "offset_x", 0), LAYER_MIN_OFFSET_X, MAX_SCENE_WIDTH);
	r_layer["offset_y"] = CLAMP(_get_int(r_layer, "offset_y", 0), LAYER_MIN_OFFSET_Y, LAYER_MAX_OFFSET_Y);
	r_layer["scale"] = CLAMP(_get_float(r_layer, "scale", 1.0), LAYER_MIN_SCALE, LAYER_MAX_SCALE);
	r_layer["parallax_x"] = CLAMP(_get_float(r_layer, "parallax_x", 1.0), 0.0, 2.0);
	r_layer["parallax_y"] = CLAMP(_get_float(r_layer, "parallax_y", 1.0), 0.0, 2.0);
	r_layer["opacity"] = CLAMP(_get_float(r_layer, "opacity", 1.0), 0.0, 1.0);
	r_layer["in_front"] = _get_bool(r_layer, "in_front", false);
}

static Dictionary _make_mood(int p_preset) {
	Dictionary mood;
	mood["preset"] = MOOD_PRESETS[p_preset].key;
	for (int i = 0; i < StudioStoryPage::MOOD_EFFECT_COUNT; i++) {
		Dictionary effect;
		effect["enabled"] = MOOD_PRESETS[p_preset].amounts[i] > 0.0f;
		effect["amount"] = MOOD_PRESETS[p_preset].amounts[i];
		mood[MOOD_EFFECTS[i]] = effect;
	}
	return mood;
}

static void _normalize_mood(Dictionary &r_mood) {
	const String preset = _get_string(r_mood, "preset");
	r_mood["preset"] = _find_mood_preset(preset) >= 0 ? preset : String("neutral");
	for (int i = 0; i < StudioStoryPage::MOOD_EFFECT_COUNT; i++) {
		const Variant effect_value = r_mood.get(MOOD_EFFECTS[i], Dictionary());
		Dictionary effect = effect_value.get_type() == Variant::DICTIONARY ? Dictionary(effect_value) : Dictionary();
		effect["enabled"] = _get_bool(effect, "enabled", false);
		effect["amount"] = CLAMP(_get_float(effect, "amount", 0.0), 0.0, 1.0);
		r_mood[MOOD_EFFECTS[i]] = effect;
	}
}

// Checks the shape of a parsed scene file. Returns an empty string if it can be edited safely.
static String _check_scene_structure(const Variant &p_data) {
	if (p_data.get_type() != Variant::DICTIONARY) {
		return TTR("The file isn't a JSON object.");
	}
	const Dictionary data = p_data;
	const char *list_keys[] = { "layers", "characters", "spawns", "exits", "triggers" };
	for (const char *key : list_keys) {
		if (!data.has(key)) {
			continue;
		}
		if (data[key].get_type() != Variant::ARRAY) {
			return vformat(TTR("\"%s\" isn't a list."), key);
		}
		const Array entries = data[key];
		for (int i = 0; i < entries.size(); i++) {
			if (entries[i].get_type() != Variant::DICTIONARY) {
				return vformat(TTR("Entry %d of \"%s\" isn't an object."), i + 1, key);
			}
		}
	}
	if (data.has("mood") && data["mood"].get_type() != Variant::DICTIONARY) {
		return TTR("\"mood\" isn't an object.");
	}
	return String();
}

static void _normalize_scene(Dictionary &r_scene) {
	r_scene["schema_version"] = _get_int(r_scene, "schema_version", SCENE_SCHEMA_VERSION);
	r_scene["id"] = _get_string(r_scene, "id");
	r_scene["title"] = _get_string(r_scene, "title");
	r_scene["chapter"] = CLAMP(_get_int(r_scene, "chapter", 1), 1, 99);
	r_scene["width"] = CLAMP(_get_int(r_scene, "width", VIEW_WIDTH), VIEW_WIDTH, MAX_SCENE_WIDTH);
	const int floor_y = CLAMP(_get_int(r_scene, "floor_y", DEFAULT_FLOOR_Y), 0, VIEW_HEIGHT);
	r_scene["floor_y"] = floor_y;
	r_scene["music"] = _get_string(r_scene, "music");

	Dictionary mood = r_scene.get("mood", Dictionary());
	_normalize_mood(mood);
	r_scene["mood"] = mood;

	Array layers = r_scene.get("layers", Array());
	for (int i = 0; i < layers.size(); i++) {
		Dictionary layer = layers[i];
		_normalize_layer(layer);
	}
	r_scene["layers"] = layers;

	for (int kind = 0; kind < StudioStoryPage::KIND_MAX; kind++) {
		Array entities = r_scene.get(KIND_KEYS[kind], Array());
		for (int i = 0; i < entities.size(); i++) {
			Dictionary entity = entities[i];
			_normalize_entity(entity, kind, floor_y);
		}
		r_scene[KIND_KEYS[kind]] = entities;
	}
}

static String _entity_label(const Dictionary &p_entity, int p_kind) {
	const Vector2i position(_get_int(p_entity, "x", 0), _get_int(p_entity, "y", 0));
	switch (p_kind) {
		case StudioStoryPage::KIND_CHARACTER: {
			const String id = _get_string(p_entity, "character_id");
			return vformat("%s @ (%d, %d)", id.is_empty() ? TTR("(no character)") : id, position.x, position.y);
		}
		case StudioStoryPage::KIND_EXIT: {
			const String target = _get_string(p_entity, "target_scene");
			return vformat("%s (%s) -> %s", _get_string(p_entity, "id"), _get_string(p_entity, "type"), target.is_empty() ? "?" : target);
		}
		case StudioStoryPage::KIND_TRIGGER:
			return vformat("%s (%s)", _get_string(p_entity, "id"), _get_string(p_entity, "type"));
		default:
			return vformat("%s @ (%d, %d)", _get_string(p_entity, "id"), position.x, position.y);
	}
}

static String _layer_label(int p_index, const Dictionary &p_layer) {
	const String name = _get_string(p_layer, "name");
	String text = vformat("%d. %s (x%.2f)", p_index + 1, name.is_empty() ? TTR("(unnamed)") : name, _get_float(p_layer, "parallax_x", 1.0));
	if (_get_bool(p_layer, "in_front", false)) {
		text += " " + TTR("[in front]");
	}
	return text;
}

static SpinBox *_make_spin(double p_min, double p_max, double p_step) {
	SpinBox *spin = memnew(SpinBox);
	spin->set_min(p_min);
	spin->set_max(p_max);
	spin->set_step(p_step);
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

static GridContainer *_make_grid(Control *p_parent) {
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	p_parent->add_child(grid);
	return grid;
}

static void _add_heading(Control *p_parent, const String &p_text) {
	p_parent->add_child(memnew(HSeparator));
	Label *heading = memnew(Label);
	heading->set_text(p_text);
	p_parent->add_child(heading);
}

// ---------------------------------------------------------------------------
// Helpers.

Array StudioStoryPage::_get_entities(int p_kind) const {
	return scene.get(KIND_KEYS[p_kind], Array());
}

Dictionary StudioStoryPage::_get_entity(int p_kind, int p_index) const {
	const Array entities = _get_entities(p_kind);
	if (p_index < 0 || p_index >= entities.size()) {
		return Dictionary();
	}
	return entities[p_index];
}

Dictionary StudioStoryPage::_get_current_layer() const {
	const Array layers = scene.get("layers", Array());
	if (current_layer < 0 || current_layer >= layers.size()) {
		return Dictionary();
	}
	return layers[current_layer];
}

int StudioStoryPage::_get_width() const {
	return scene.get("width", VIEW_WIDTH);
}

int StudioStoryPage::_get_floor_y() const {
	return scene.get("floor_y", DEFAULT_FLOOR_Y);
}

void StudioStoryPage::_set_dirty(bool p_dirty) {
	dirty = p_dirty;
	save_button->set_text(dirty ? TTR("Save Scene (unsaved)") : TTR("Save Scene"));
}

void StudioStoryPage::_set_status(const String &p_text) {
	status_label->set_text(p_text);
}

void StudioStoryPage::_load_character_ids() {
	character_ids.clear();
	if (!FileAccess::exists(CHARACTERS_PATH)) {
		return;
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(CHARACTERS_PATH)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return;
	}
	const Variant list = Dictionary(json->get_data()).get("characters", Variant());
	if (list.get_type() != Variant::ARRAY) {
		return;
	}
	const Array characters = list;
	for (int i = 0; i < characters.size(); i++) {
		if (characters[i].get_type() == Variant::DICTIONARY) {
			const String id = _get_string(characters[i], "id");
			if (!id.is_empty()) {
				character_ids.push_back(id);
			}
		}
	}
}

Vector2 StudioStoryPage::_canvas_to_scene(const Vector2 &p_point) const {
	const real_t scale = canvas->get_size().x / VIEW_WIDTH;
	if (scale <= 0) {
		return Vector2();
	}
	return Vector2(p_point.x / scale + camera_x, p_point.y / scale);
}

// ---------------------------------------------------------------------------
// Scene files.

void StudioStoryPage::_refresh_scene_list() {
	scene_files.clear();
	scene_list->clear();
	const bool folder_exists = DirAccess::dir_exists_absolute(SCENES_DIR);
	if (folder_exists) {
		PackedStringArray files = DirAccess::get_files_at(SCENES_DIR);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() == "json") {
				scene_files.push_back(String(SCENES_DIR).path_join(file));
				scene_list->add_item(file.get_basename());
			}
		}
	}
	new_scene_button->set_disabled(!folder_exists);
	if (!folder_exists) {
		_set_status(TTR("There's no res://scenes folder yet. Use \"Initialize Installment\" in the bar above."));
	}
	_select_loaded_scene_in_list();
}

void StudioStoryPage::_select_loaded_scene_in_list() {
	scene_list->deselect_all();
	const int index = scene_files.find(loaded_path);
	if (!loaded_path.is_empty() && index >= 0) {
		scene_list->select(index);
		scene_list->ensure_current_is_visible();
	}
}

void StudioStoryPage::_open_scene_file(const String &p_path) {
	Ref<JSON> json;
	json.instantiate();
	const Error err = json->parse(FileAccess::get_file_as_string(p_path));
	const String problem = err != OK ? vformat(TTR("line %d: %s"), json->get_error_line(), json->get_error_message()) : _check_scene_structure(json->get_data());
	if (!problem.is_empty()) {
		// Never edit (and later overwrite) a file that couldn't be read.
		_set_status(vformat(TTR("%s can't be opened (%s). Fix it, then select it again."), p_path, problem));
		_select_loaded_scene_in_list();
		return;
	}

	scene = json->get_data();
	_normalize_scene(scene);
	loaded_path = p_path;
	scene_open = true;
	_set_dirty(false);
	_fill_all();
	_select_loaded_scene_in_list();
	_set_status(vformat(TTR("Opened %s."), p_path));
}

void StudioStoryPage::_create_new_scene() {
	const String prefix = (installment_id.is_empty() ? String("scene") : installment_id) + "_ch01_scene_";
	String id;
	for (int n = 1;; n++) {
		id = prefix + String::num_int64(n).pad_zeros(2);
		if (!FileAccess::exists(String(SCENES_DIR).path_join(id + ".json"))) {
			break;
		}
	}

	Dictionary spawn;
	spawn["id"] = "start";
	spawn["x"] = 240;
	spawn["y"] = DEFAULT_FLOOR_Y;
	spawn["walk_in_steps"] = 0;
	Array spawns;
	spawns.push_back(spawn);

	// Key order here is the order written to the scene file (see STUDIO_SPEC.md, "Scene format decisions").
	scene = Dictionary();
	scene["schema_version"] = SCENE_SCHEMA_VERSION;
	scene["id"] = id;
	scene["title"] = TTR("New Scene");
	scene["chapter"] = 1;
	scene["width"] = VIEW_WIDTH;
	scene["floor_y"] = DEFAULT_FLOOR_Y;
	scene["music"] = "";
	scene["mood"] = _make_mood(0);
	scene["layers"] = Array();
	scene["characters"] = Array();
	scene["spawns"] = spawns;
	scene["exits"] = Array();
	scene["triggers"] = Array();

	loaded_path = String();
	scene_open = true;
	_fill_all();
	_set_dirty(true);
	_select_loaded_scene_in_list();
	_set_status(vformat(TTR("New scene %s. It's saved to res://scenes/%s.json when you press Save Scene."), id, id));
	id_edit->grab_focus();
	id_edit->select_all();
}

void StudioStoryPage::_close_scene() {
	scene = Dictionary();
	loaded_path = String();
	scene_open = false;
	_set_dirty(false);
	_fill_all();
}

void StudioStoryPage::_scene_list_selected(int p_index) {
	if (p_index < 0 || p_index >= scene_files.size() || scene_files[p_index] == loaded_path) {
		return;
	}
	if (dirty) {
		pending_action = p_index;
		_select_loaded_scene_in_list(); // Keep showing the open scene until the user decides.
		discard_dialog->popup_centered();
		return;
	}
	_open_scene_file(scene_files[p_index]);
}

void StudioStoryPage::_new_scene_pressed() {
	if (dirty) {
		pending_action = PENDING_NEW_SCENE;
		discard_dialog->popup_centered();
		return;
	}
	_create_new_scene();
}

void StudioStoryPage::_discard_confirmed() {
	const int action = pending_action;
	pending_action = PENDING_NONE;
	_set_dirty(false);
	if (action == PENDING_NEW_SCENE) {
		_create_new_scene();
	} else if (action >= 0 && action < scene_files.size()) {
		_open_scene_file(scene_files[action]);
	}
}

void StudioStoryPage::_save_scene() {
	if (!scene_open) {
		return;
	}

	PackedStringArray problems;
	const String id = scene["id"];
	if (!_is_valid_id(id)) {
		problems.push_back(vformat(TTR("Scene ID \"%s\" isn't valid. Use lowercase letters, digits and _, and don't start with a digit."), id));
	}
	const String path = String(SCENES_DIR).path_join(id + ".json");
	if (problems.is_empty() && FileAccess::exists(path) && path != loaded_path) {
		problems.push_back(vformat(TTR("%s already exists. Choose another Scene ID."), path));
	}
	for (int kind = KIND_SPAWN; kind < KIND_MAX; kind++) {
		const Array entities = _get_entities(kind);
		PackedStringArray seen;
		for (int i = 0; i < entities.size(); i++) {
			const String entity_id = _get_string(entities[i], "id");
			if (!_is_valid_id(entity_id)) {
				problems.push_back(vformat(TTR("%s %d: \"%s\" isn't a valid ID."), KIND_TITLES[kind], i + 1, entity_id));
			} else if (seen.has(entity_id)) {
				problems.push_back(vformat(TTR("%s %d: the ID \"%s\" is used more than once."), KIND_TITLES[kind], i + 1, entity_id));
			}
			seen.push_back(entity_id);
		}
	}
	if (!problems.is_empty()) {
		EditorNode::get_singleton()->show_warning(String("\n").join(problems), TTR("Scene Not Saved"));
		return;
	}

	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(scene, "\t", false) + "\n")) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), path, file.is_null() ? err : ERR_FILE_CANT_WRITE));
		return;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}

	String status = vformat(TTR("Saved %s."), path);
	if (!loaded_path.is_empty() && loaded_path != path) {
		status += "\n" + vformat(TTR("The ID changed, so this was saved as a new file. %s is still there."), loaded_path);
	}
	if (!_matches_scene_pattern(id, installment_id)) {
		// The naming rule is a convention, so it's a reminder and doesn't block saving.
		status += "\n" + vformat(TTR("The ID doesn't follow the %s_ch<NN>_scene_<slug> naming rule."), installment_id.is_empty() ? String("<installment>") : installment_id);
	}
	loaded_path = path;
	_set_dirty(false);
	_refresh_scene_list();
	_set_status(status);
}

// ---------------------------------------------------------------------------
// Filling widgets from data.

void StudioStoryPage::_fill_all() {
	inspector->set_visible(scene_open);
	save_button->set_disabled(!scene_open);
	camera_x = 0;
	current_layer = -1;
	for (int kind = 0; kind < KIND_MAX; kind++) {
		current_entity[kind] = -1;
	}
	if (scene_open) {
		_fill_scene_fields();
		_fill_mood_fields();
		_reload_layer_textures();
		_rebuild_layer_list();
		_select_layer(-1);
		for (int kind = 0; kind < KIND_MAX; kind++) {
			_rebuild_entity_list(kind);
			_select_entity(kind, -1);
		}
	} else {
		layer_textures.clear();
	}
	_update_camera_range();
	canvas->queue_redraw();
}

void StudioStoryPage::_fill_scene_fields() {
	updating_fields = true;
	id_edit->set_text(scene["id"]);
	title_edit->set_text(scene["title"]);
	chapter_spin->set_value_no_signal(scene["chapter"]);
	width_spin->set_value_no_signal(scene["width"]);
	floor_spin->set_value_no_signal(scene["floor_y"]);
	music_edit->set_text(scene["music"]);
	updating_fields = false;
}

void StudioStoryPage::_update_camera_range() {
	const int max_camera = MAX(0, _get_width() - VIEW_WIDTH);
	camera_x = CLAMP(camera_x, real_t(0), real_t(max_camera));
	camera_slider->set_max(MAX(1, max_camera));
	camera_slider->set_value_no_signal(camera_x);
	camera_slider->set_visible(scene_open && max_camera > 0);
	camera_label->set_visible(scene_open && max_camera > 0);
	camera_label->set_text(vformat(TTR("Camera X: %d of %d"), int(camera_x), max_camera));
}

void StudioStoryPage::_rebuild_layer_list() {
	layer_list->clear();
	const Array layers = scene.get("layers", Array());
	for (int i = 0; i < layers.size(); i++) {
		layer_list->add_item(_layer_label(i, layers[i]));
	}
}

void StudioStoryPage::_select_layer(int p_index) {
	current_layer = p_index;
	const int count = Array(scene.get("layers", Array())).size();
	if (p_index >= 0) {
		layer_list->select(p_index);
		layer_list->ensure_current_is_visible();
	} else {
		layer_list->deselect_all();
	}
	layer_fields->set_visible(p_index >= 0);
	remove_layer_button->set_disabled(p_index < 0);
	layer_up_button->set_disabled(p_index <= 0);
	layer_down_button->set_disabled(p_index < 0 || p_index >= count - 1);
	_fill_layer_fields();
}

void StudioStoryPage::_fill_layer_fields() {
	const Dictionary layer = _get_current_layer();
	if (layer.is_empty()) {
		return;
	}
	updating_fields = true;
	layer_name_edit->set_text(layer["name"]);
	layer_texture_edit->set_text(layer["texture"]);
	layer_x_spin->set_value_no_signal(layer["offset_x"]);
	layer_y_spin->set_value_no_signal(layer["offset_y"]);
	layer_scale_spin->set_value_no_signal(layer["scale"]);
	parallax_x_spin->set_value_no_signal(layer["parallax_x"]);
	parallax_y_spin->set_value_no_signal(layer["parallax_y"]);
	opacity_spin->set_value_no_signal(layer["opacity"]);
	in_front_check->set_pressed_no_signal(layer["in_front"]);
	updating_fields = false;
}

void StudioStoryPage::_reload_layer_textures() {
	layer_textures.clear();
	const Array layers = scene.get("layers", Array());
	for (int i = 0; i < layers.size(); i++) {
		layer_textures.push_back(_load_texture(_get_string(layers[i], "texture")));
	}
}

void StudioStoryPage::_fill_mood_fields() {
	const Dictionary mood = scene["mood"];
	updating_fields = true;
	mood_option->select(MAX(0, _find_mood_preset(mood["preset"])));
	for (int i = 0; i < MOOD_EFFECT_COUNT; i++) {
		const Dictionary effect = mood[MOOD_EFFECTS[i]];
		effect_checks[i]->set_pressed_no_signal(effect["enabled"]);
		effect_sliders[i]->set_value_no_signal(effect["amount"]);
	}
	updating_fields = false;
}

void StudioStoryPage::_rebuild_entity_list(int p_kind) {
	entity_lists[p_kind]->clear();
	const Array entities = _get_entities(p_kind);
	for (int i = 0; i < entities.size(); i++) {
		entity_lists[p_kind]->add_item(_entity_label(entities[i], p_kind));
	}
}

void StudioStoryPage::_select_entity(int p_kind, int p_index) {
	current_entity[p_kind] = p_index;
	if (p_index >= 0) {
		entity_lists[p_kind]->select(p_index);
		entity_lists[p_kind]->ensure_current_is_visible();
	} else {
		entity_lists[p_kind]->deselect_all();
	}
	entity_field_boxes[p_kind]->set_visible(p_index >= 0);
	remove_entity_buttons[p_kind]->set_disabled(p_index < 0);
	if (p_kind == KIND_TRIGGER) {
		edit_dialogue_button->set_disabled(p_index < 0);
	}
	_fill_entity_fields(p_kind);
	canvas->queue_redraw();
}

void StudioStoryPage::_fill_entity_fields(int p_kind) {
	const Dictionary entity = _get_entity(p_kind, current_entity[p_kind]);
	if (entity.is_empty()) {
		return;
	}
	const StoryFieldList list = _get_fields(p_kind);
	updating_fields = true;
	for (int i = 0; i < list.count; i++) {
		const StoryFieldSpec &field = list.fields[i];
		Control *widget = entity_widgets[p_kind][i];
		switch (field.type) {
			case FIELD_TEXT:
				Object::cast_to<LineEdit>(widget)->set_text(entity[field.key]);
				break;
			case FIELD_INT:
				Object::cast_to<SpinBox>(widget)->set_value_no_signal(entity[field.key]);
				break;
			case FIELD_BOOL:
				Object::cast_to<CheckBox>(widget)->set_pressed_no_signal(entity[field.key]);
				break;
			case FIELD_ENUM: {
				OptionButton *option = Object::cast_to<OptionButton>(widget);
				const PackedStringArray options = String(field.options).split(",");
				option->select(MAX(0, options.find(entity[field.key])));
			} break;
			case FIELD_CHARACTER: {
				// Rebuild from characters.json each time; keep an ID that's no longer there so it isn't lost.
				OptionButton *option = Object::cast_to<OptionButton>(widget);
				const String current = entity[field.key];
				option->clear();
				for (const String &id : character_ids) {
					option->add_item(id);
					option->set_item_metadata(-1, id);
				}
				if (!current.is_empty() && !character_ids.has(current)) {
					option->add_item(vformat(TTR("%s (not in characters.json)"), current));
					option->set_item_metadata(-1, current);
				}
				if (option->get_item_count() == 0) {
					option->add_item(TTR("(no characters yet)"));
					option->set_item_metadata(-1, String());
				}
				int selected = 0;
				for (int item = 0; item < option->get_item_count(); item++) {
					if (String(option->get_item_metadata(item)) == current) {
						selected = item;
					}
				}
				option->select(selected);
			} break;
		}
	}
	updating_fields = false;
}

// ---------------------------------------------------------------------------
// Scene and audio fields.

void StudioStoryPage::_id_changed(const String &p_text) {
	if (updating_fields || !scene_open) {
		return;
	}
	scene["id"] = p_text.strip_edges();
	_set_dirty(true);
}

void StudioStoryPage::_title_changed(const String &p_text) {
	if (updating_fields || !scene_open) {
		return;
	}
	scene["title"] = p_text.strip_edges();
	_set_dirty(true);
}

void StudioStoryPage::_music_changed(const String &p_text) {
	if (updating_fields || !scene_open) {
		return;
	}
	scene["music"] = p_text.strip_edges(); // Empty keeps the previous scene's music playing.
	_set_dirty(true);
}

void StudioStoryPage::_scene_value_changed(double p_value) {
	if (updating_fields || !scene_open) {
		return;
	}
	scene["chapter"] = int(chapter_spin->get_value());
	scene["width"] = int(width_spin->get_value());
	scene["floor_y"] = int(floor_spin->get_value());
	_update_camera_range();
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioStoryPage::_camera_changed(double p_value) {
	camera_x = p_value;
	_update_camera_range();
	canvas->queue_redraw();
}

// ---------------------------------------------------------------------------
// Layers. Index 0 is drawn first (furthest back).

void StudioStoryPage::_layer_selected(int p_index) {
	_select_layer(p_index);
}

void StudioStoryPage::_add_layer() {
	if (!scene_open) {
		return;
	}
	Array layers = scene["layers"];
	Dictionary layer;
	layer["name"] = "layer_" + itos(layers.size() + 1);
	layer["texture"] = "";
	layer["offset_x"] = 0;
	layer["offset_y"] = 0;
	layer["scale"] = 1.0;
	layer["parallax_x"] = 1.0;
	layer["parallax_y"] = 1.0;
	layer["opacity"] = 1.0;
	layer["in_front"] = false;
	layers.push_back(layer);
	layer_textures.push_back(Ref<Texture2D>());
	_rebuild_layer_list();
	_select_layer(layers.size() - 1);
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioStoryPage::_remove_layer() {
	Array layers = scene.get("layers", Array());
	if (current_layer < 0 || current_layer >= layers.size()) {
		return;
	}
	layers.remove_at(current_layer);
	layer_textures.remove_at(current_layer);
	_rebuild_layer_list();
	_select_layer(MIN(current_layer, layers.size() - 1));
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioStoryPage::_move_layer(int p_direction) {
	Array layers = scene.get("layers", Array());
	const int target = current_layer + p_direction;
	if (current_layer < 0 || target < 0 || target >= layers.size()) {
		return;
	}
	const Variant moved = layers[current_layer];
	layers[current_layer] = layers[target];
	layers[target] = moved;
	const Ref<Texture2D> moved_texture = layer_textures[current_layer];
	layer_textures.write[current_layer] = layer_textures[target];
	layer_textures.write[target] = moved_texture;
	_rebuild_layer_list();
	_select_layer(target);
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioStoryPage::_layer_name_changed(const String &p_text) {
	Dictionary layer = _get_current_layer();
	if (updating_fields || layer.is_empty()) {
		return;
	}
	layer["name"] = p_text.strip_edges();
	layer_list->set_item_text(current_layer, _layer_label(current_layer, layer));
	_set_dirty(true);
}

void StudioStoryPage::_layer_texture_changed(const String &p_text) {
	Dictionary layer = _get_current_layer();
	if (updating_fields || layer.is_empty()) {
		return;
	}
	layer["texture"] = p_text.strip_edges();
	layer_textures.write[current_layer] = _load_texture(layer["texture"]);
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioStoryPage::_layer_value_changed(double p_value) {
	Dictionary layer = _get_current_layer();
	if (updating_fields || layer.is_empty()) {
		return;
	}
	layer["offset_x"] = int(layer_x_spin->get_value());
	layer["offset_y"] = int(layer_y_spin->get_value());
	layer["scale"] = layer_scale_spin->get_value();
	layer["parallax_x"] = parallax_x_spin->get_value();
	layer["parallax_y"] = parallax_y_spin->get_value();
	layer["opacity"] = opacity_spin->get_value();
	layer_list->set_item_text(current_layer, _layer_label(current_layer, layer));
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioStoryPage::_layer_front_toggled(bool p_pressed) {
	Dictionary layer = _get_current_layer();
	if (updating_fields || layer.is_empty()) {
		return;
	}
	layer["in_front"] = p_pressed;
	layer_list->set_item_text(current_layer, _layer_label(current_layer, layer));
	canvas->queue_redraw();
	_set_dirty(true);
}

// ---------------------------------------------------------------------------
// Mood. Choosing a preset sets every effect; each effect can then be adjusted.

void StudioStoryPage::_mood_preset_selected(int p_index) {
	if (updating_fields || !scene_open || p_index < 0 || p_index >= int(std_size(MOOD_PRESETS))) {
		return;
	}
	scene["mood"] = _make_mood(p_index);
	_fill_mood_fields();
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioStoryPage::_mood_effect_toggled(bool p_pressed, int p_effect) {
	if (updating_fields || !scene_open) {
		return;
	}
	Dictionary effect = Dictionary(scene["mood"])[MOOD_EFFECTS[p_effect]];
	effect["enabled"] = p_pressed;
	_set_dirty(true);
}

void StudioStoryPage::_mood_amount_changed(double p_value, int p_effect) {
	if (updating_fields || !scene_open) {
		return;
	}
	Dictionary effect = Dictionary(scene["mood"])[MOOD_EFFECTS[p_effect]];
	effect["amount"] = p_value;
	_set_dirty(true);
}

// ---------------------------------------------------------------------------
// Cast, spawns, exits and triggers.

void StudioStoryPage::_entity_tab_changed(int p_tab) {
	active_kind = CLAMP(p_tab, 0, KIND_MAX - 1);
	canvas->queue_redraw();
}

void StudioStoryPage::_entity_selected(int p_index, int p_kind) {
	_select_entity(p_kind, p_index);
}

void StudioStoryPage::_add_entity(int p_kind) {
	if (!scene_open) {
		return;
	}
	Array entities = _get_entities(p_kind);
	Dictionary entity;
	_normalize_entity(entity, p_kind, _get_floor_y());

	// New items appear in the middle of the current view, on the floor.
	entity["x"] = CLAMP(int(camera_x) + VIEW_WIDTH / 2, 0, _get_width());
	entity["y"] = _get_floor_y();
	if (p_kind == KIND_CHARACTER) {
		entity["character_id"] = character_ids.is_empty() ? String() : character_ids[0];
	} else {
		String id;
		for (int n = 1;; n++) {
			id = vformat("%s_%d", KIND_ID_PREFIXES[p_kind], n);
			bool used = false;
			for (int i = 0; i < entities.size(); i++) {
				used = used || _get_string(entities[i], "id") == id;
			}
			if (!used) {
				break;
			}
		}
		entity["id"] = id;
	}

	entities.push_back(entity);
	_rebuild_entity_list(p_kind);
	_select_entity(p_kind, entities.size() - 1);
	_set_dirty(true);
}

void StudioStoryPage::_remove_entity(int p_kind) {
	Array entities = _get_entities(p_kind);
	const int index = current_entity[p_kind];
	if (index < 0 || index >= entities.size()) {
		return;
	}
	entities.remove_at(index);
	_rebuild_entity_list(p_kind);
	_select_entity(p_kind, MIN(index, entities.size() - 1));
	_set_dirty(true);
}

void StudioStoryPage::_set_entity_field(int p_kind, int p_field, const Variant &p_value) {
	Dictionary entity = _get_entity(p_kind, current_entity[p_kind]);
	if (updating_fields || entity.is_empty()) {
		return;
	}
	entity[_get_fields(p_kind).fields[p_field].key] = p_value;
	entity_lists[p_kind]->set_item_text(current_entity[p_kind], _entity_label(entity, p_kind));
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioStoryPage::_entity_text_changed(const String &p_text, int p_kind, int p_field) {
	_set_entity_field(p_kind, p_field, p_text.strip_edges());
}

void StudioStoryPage::_entity_value_changed(double p_value, int p_kind, int p_field) {
	_set_entity_field(p_kind, p_field, int(p_value));
}

void StudioStoryPage::_entity_toggled(bool p_pressed, int p_kind, int p_field) {
	_set_entity_field(p_kind, p_field, p_pressed);
}

void StudioStoryPage::_entity_option_selected(int p_index, int p_kind, int p_field) {
	const StoryFieldSpec &field = _get_fields(p_kind).fields[p_field];
	if (field.type == FIELD_CHARACTER) {
		OptionButton *option = Object::cast_to<OptionButton>(entity_widgets[p_kind][p_field]);
		_set_entity_field(p_kind, p_field, String(option->get_item_metadata(p_index)));
	} else {
		_set_entity_field(p_kind, p_field, String(field.options).split(",")[p_index]);
	}
}

// ---------------------------------------------------------------------------
// Files.

// Opens the trigger's dialogue in Dialogue Script, or prepares a new one. An empty dialogue_id
// gets <installment>_ch<NN>_dlg_<trigger id>, which marks the scene unsaved.
void StudioStoryPage::_edit_trigger_dialogue() {
	Dictionary trigger = _get_entity(KIND_TRIGGER, current_entity[KIND_TRIGGER]);
	if (!scene_open || trigger.is_empty()) {
		return;
	}
	String dialogue_id = _get_string(trigger, "dialogue_id");
	if (dialogue_id.is_empty()) {
		const String chapter = String::num_int64(int(scene["chapter"])).pad_zeros(2);
		dialogue_id = vformat("%s_ch%s_dlg_%s", installment_id.is_empty() ? String("story") : installment_id, chapter, _get_string(trigger, "id"));
		trigger["dialogue_id"] = dialogue_id;
		_fill_entity_fields(KIND_TRIGGER);
		entity_lists[KIND_TRIGGER]->set_item_text(current_entity[KIND_TRIGGER], _entity_label(trigger, KIND_TRIGGER));
		_set_dirty(true);
		_set_status(vformat(TTR("Linked the trigger to %s. Save the scene to keep the link."), dialogue_id));
	}
	edit_dialogue(dialogue_id, _get_string(scene, "id"));
}

void StudioStoryPage::edit_dialogue(const String &p_dialogue_id, const String &p_owner_id) {
	_set_mode(MODE_DIALOGUE_SCRIPT);
	dialogue_editor->open_or_prepare(p_dialogue_id, p_owner_id);
}

void StudioStoryPage::_set_mode(int p_mode) {
	const bool dialogue_mode = p_mode == MODE_DIALOGUE_SCRIPT;
	scene_mode_button->set_pressed_no_signal(!dialogue_mode);
	dialogue_mode_button->set_pressed_no_signal(dialogue_mode);
	scene_builder->set_visible(!dialogue_mode);
	dialogue_editor->set_visible(dialogue_mode); // Its own visibility handler reloads its lists.
}

void StudioStoryPage::_browse(int p_target) {
	browse_target = BrowseTarget(p_target);
	file_dialog->clear_filters();
	String current;
	if (browse_target == BROWSE_MUSIC) {
		file_dialog->add_filter("*.ogg, *.mp3, *.wav", TTRC("Audio Files"));
		current = music_edit->get_text().strip_edges();
		file_dialog->set_current_dir("res://music");
	} else {
		file_dialog->add_filter("*.png", TTRC("PNG Images"));
		current = layer_texture_edit->get_text().strip_edges();
		file_dialog->set_current_dir("res://backgrounds");
	}
	if (!current.is_empty()) {
		file_dialog->set_current_path(current);
	}
	file_dialog->popup_file_dialog();
}

void StudioStoryPage::_file_selected(const String &p_path) {
	if (browse_target == BROWSE_MUSIC) {
		music_edit->set_text(p_path);
		_music_changed(p_path);
	} else {
		layer_texture_edit->set_text(p_path);
		_layer_texture_changed(p_path);
	}
}

// ---------------------------------------------------------------------------
// Preview.

// Where layer p_index is drawn on screen, in scene pixels (camera applied, before canvas scaling).
// Empty if the layer has no loaded texture.
Rect2 StudioStoryPage::_get_layer_rect(int p_index) const {
	const Array layers = scene.get("layers", Array());
	if (p_index < 0 || p_index >= layers.size() || p_index >= layer_textures.size() || layer_textures[p_index].is_null()) {
		return Rect2();
	}
	const Dictionary layer = layers[p_index];
	// Parallax 1.0 moves with the scene; 0.0 stays fixed to the screen.
	const Vector2 position(real_t(layer["offset_x"]) - camera_x * real_t(layer["parallax_x"]), real_t(layer["offset_y"]));
	return Rect2(position, layer_textures[p_index]->get_size() * real_t(layer["scale"]));
}

// A background at (0, 0) that covers at least one full screen. Click-to-place never moves these.
bool StudioStoryPage::_is_full_screen_layer(int p_index) const {
	const Dictionary layer = Array(scene.get("layers", Array())).get(p_index);
	const Rect2 rect = _get_layer_rect(p_index);
	return int(layer.get("offset_x", 0)) == 0 && int(layer.get("offset_y", 0)) == 0 && rect.size.x >= VIEW_WIDTH && rect.size.y >= VIEW_HEIGHT;
}

void StudioStoryPage::_draw_layers(bool p_in_front, real_t p_scale) {
	const Array layers = scene.get("layers", Array());
	for (int i = 0; i < layers.size() && i < layer_textures.size(); i++) {
		const Dictionary layer = layers[i];
		const Ref<Texture2D> &texture = layer_textures[i];
		if (texture.is_null() || bool(layer["in_front"]) != p_in_front) {
			continue;
		}
		const Rect2 rect = _get_layer_rect(i);
		canvas->draw_texture_rect(texture, Rect2(rect.position * p_scale, rect.size * p_scale), false, Color(1, 1, 1, float(layer["opacity"])));
	}
}

void StudioStoryPage::_canvas_draw() {
	const Size2 size = canvas->get_size();
	canvas->draw_rect(Rect2(Point2(), size), Color(0.08, 0.08, 0.1));
	if (!scene_open) {
		return;
	}
	const real_t scale = size.x / VIEW_WIDTH;
	const Vector2 camera(camera_x, 0);
	const Ref<Font> font = canvas->get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = canvas->get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	const auto draw_label = [&](const Vector2 &p_position, const String &p_text, const Color &p_color) {
		if (font.is_valid()) {
			canvas->draw_string(font, p_position, p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, p_color);
		}
	};
	// Box whose bottom-center is (x, y), in canvas pixels.
	const auto box = [&](const Dictionary &p_entity, int p_width, int p_height) {
		const Vector2 bottom_center = (Vector2(_get_int(p_entity, "x", 0), _get_int(p_entity, "y", 0)) - camera) * scale;
		return Rect2(bottom_center - Vector2(p_width * 0.5, p_height) * scale, Vector2(p_width, p_height) * scale);
	};
	const real_t outline = 2 * EDSCALE;

	// 1. Layers behind the player, 2. placed characters, 3. layers in front of the player.
	_draw_layers(false, scale);
	const Array cast = _get_entities(KIND_CHARACTER);
	for (int i = 0; i < cast.size(); i++) {
		const Rect2 rect = box(cast[i], CAST_BOX_WIDTH, CAST_BOX_HEIGHT);
		canvas->draw_rect(rect, Color(KIND_COLORS[KIND_CHARACTER], 0.35));
		canvas->draw_rect(rect, KIND_COLORS[KIND_CHARACTER], false, outline);
		draw_label(rect.position + Vector2(0, -4 * EDSCALE), _get_string(cast[i], "character_id"), KIND_COLORS[KIND_CHARACTER]);
	}
	_draw_layers(true, scale);

	// 4. Guides and markers, always on top.
	const real_t floor_y = _get_floor_y() * scale;
	canvas->draw_dashed_line(Vector2(0, floor_y), Vector2(size.x, floor_y), Color(1, 0.9, 0.3, 0.9), outline, 8 * EDSCALE);
	draw_label(Vector2(4 * EDSCALE, floor_y - 4 * EDSCALE), TTR("Walkable Floor"), Color(1, 0.9, 0.3));

	for (int kind = KIND_EXIT; kind <= KIND_TRIGGER; kind++) {
		const Array zones = _get_entities(kind);
		for (int i = 0; i < zones.size(); i++) {
			const Rect2 rect = box(zones[i], _get_int(zones[i], "width", 120), _get_int(zones[i], "height", 240));
			canvas->draw_rect(rect, Color(KIND_COLORS[kind], 0.2));
			canvas->draw_rect(rect, KIND_COLORS[kind], false, outline);
			draw_label(rect.position + Vector2(4 * EDSCALE, font_size + 2 * EDSCALE), _entity_label(zones[i], kind), KIND_COLORS[kind]);
		}
	}

	const Array spawns = _get_entities(KIND_SPAWN);
	for (int i = 0; i < spawns.size(); i++) {
		const Vector2 point = (Vector2(_get_int(spawns[i], "x", 0), _get_int(spawns[i], "y", 0)) - camera) * scale;
		canvas->draw_circle(point, 7 * EDSCALE, KIND_COLORS[KIND_SPAWN]);
		draw_label(point + Vector2(10 * EDSCALE, -6 * EDSCALE), _get_string(spawns[i], "id"), KIND_COLORS[KIND_SPAWN]);
	}

	// Subtle outline around the selected layer, unless it's a full background at (0, 0).
	const Dictionary layer = _get_current_layer();
	const Rect2 layer_rect = _get_layer_rect(current_layer);
	if (!layer.is_empty() && layer_rect.has_area()) {
		const bool offset = int(layer["offset_x"]) != 0 || int(layer["offset_y"]) != 0;
		const bool smaller = layer_rect.size.x < _get_width() || layer_rect.size.y < VIEW_HEIGHT;
		if (offset || smaller) {
			canvas->draw_rect(Rect2(layer_rect.position * scale, layer_rect.size * scale), Color(1, 1, 1, 0.6), false, 1 * EDSCALE);
		}
	}

	// 5. White outline around the selected item of the active tab.
	const Dictionary selected = _get_entity(active_kind, current_entity[active_kind]);
	if (!selected.is_empty()) {
		Rect2 rect;
		if (active_kind == KIND_SPAWN) {
			const Vector2 point = (Vector2(_get_int(selected, "x", 0), _get_int(selected, "y", 0)) - camera) * scale;
			rect = Rect2(point - Vector2(12, 12) * EDSCALE, Vector2(24, 24) * EDSCALE);
		} else if (active_kind == KIND_CHARACTER) {
			rect = box(selected, CAST_BOX_WIDTH, CAST_BOX_HEIGHT);
		} else {
			rect = box(selected, _get_int(selected, "width", 120), _get_int(selected, "height", 240));
		}
		canvas->draw_rect(rect.grow(3 * EDSCALE), Color(1, 1, 1), false, outline);
	}
}

void StudioStoryPage::_canvas_gui_input(const Ref<InputEvent> &p_event) {
	if (!scene_open) {
		return;
	}
	const Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_null()) {
		return;
	}
	const Vector2 point = _canvas_to_scene(mouse->get_position());
	const Vector2i scene_point(CLAMP(int(Math::round(point.x)), 0, _get_width()), CLAMP(int(Math::round(point.y)), 0, VIEW_HEIGHT));
	readout_label->set_text(vformat(TTR("Cursor: (%d, %d)"), scene_point.x, scene_point.y));

	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_null() || !mb->is_pressed() || mb->get_button_index() != MouseButton::LEFT) {
		return;
	}
	canvas->accept_event();

	if (click_target == CLICK_LAYER) {
		Dictionary layer = _get_current_layer();
		if (layer.is_empty()) {
			_set_status(TTR("Select a layer in Parallax Layers, then click the preview to place it."));
			return;
		}
		if (_is_full_screen_layer(current_layer)) {
			// Guard against shifting a full background by accident; the X/Y fields still move it.
			_set_status(TTR("This layer is a full-screen background at (0, 0), so clicks don't move it. Use the X and Y fields instead."));
			return;
		}
		// The click sets the layer's bottom-center, like the other items. Parallax is undone so the
		// layer lands under the cursor even when the camera is panned. Without a texture, it sets the top-left.
		const Rect2 rect = _get_layer_rect(current_layer);
		const Vector2 screen_point = point - Vector2(camera_x, 0);
		const real_t new_x = screen_point.x + camera_x * real_t(layer["parallax_x"]) - rect.size.x * 0.5;
		const real_t new_y = screen_point.y - rect.size.y;
		layer["offset_x"] = CLAMP(int(Math::round(new_x)), LAYER_MIN_OFFSET_X, MAX_SCENE_WIDTH);
		layer["offset_y"] = CLAMP(int(Math::round(new_y)), LAYER_MIN_OFFSET_Y, LAYER_MAX_OFFSET_Y);
		_fill_layer_fields();
		canvas->queue_redraw();
		_set_dirty(true);
		return;
	}

	// Left-click places the selected item of the active tab at the clicked point.
	Dictionary entity = _get_entity(active_kind, current_entity[active_kind]);
	if (entity.is_empty()) {
		_set_status(vformat(TTR("Select an item in the %s tab, then click the preview to place it."), KIND_TITLES[active_kind]));
		return;
	}
	entity["x"] = scene_point.x;
	entity["y"] = scene_point.y;
	entity_lists[active_kind]->set_item_text(current_entity[active_kind], _entity_label(entity, active_kind));
	_fill_entity_fields(active_kind);
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioStoryPage::_canvas_mouse_exited() {
	readout_label->set_text(TTR("Cursor: outside the preview"));
}

void StudioStoryPage::_click_target_selected(int p_index) {
	click_target = p_index == CLICK_LAYER ? CLICK_LAYER : CLICK_ENTITY;
}

// ---------------------------------------------------------------------------

void StudioStoryPage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		_load_character_ids();
		_refresh_scene_list();
		if (scene_open && !dirty && !loaded_path.is_empty()) {
			if (FileAccess::exists(loaded_path)) {
				_open_scene_file(loaded_path); // Pick up edits made outside Studio. Unsaved edits are kept.
			} else {
				_close_scene();
			}
		} else if (scene_open) {
			_fill_entity_fields(KIND_CHARACTER); // Refresh the Cast picker from characters.json.
		}
	}
}

void StudioStoryPage::set_installment_id(const String &p_installment_id) {
	dialogue_editor->set_installment_id(p_installment_id); // Prefix for new dialogue IDs, for example rm_ch01_dlg_01.
	if (installment_id == p_installment_id) {
		return;
	}
	installment_id = p_installment_id;
	if (is_visible_in_tree()) {
		_refresh_scene_list(); // For example, right after "Initialize Installment" creates res://scenes.
	}
}

StudioStoryPage::StudioStoryPage() {
	// Mode bar: Scene Builder | Dialogue Script.
	HBoxContainer *mode_bar = memnew(HBoxContainer);
	add_child(mode_bar);
	Ref<ButtonGroup> mode_group;
	mode_group.instantiate();
	scene_mode_button = memnew(Button);
	scene_mode_button->set_text(TTRC("Scene Builder"));
	scene_mode_button->set_toggle_mode(true);
	scene_mode_button->set_button_group(mode_group);
	scene_mode_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_set_mode).bind(int(MODE_SCENE_BUILDER)));
	mode_bar->add_child(scene_mode_button);
	dialogue_mode_button = memnew(Button);
	dialogue_mode_button->set_text(TTRC("Dialogue Script"));
	dialogue_mode_button->set_toggle_mode(true);
	dialogue_mode_button->set_button_group(mode_group);
	dialogue_mode_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_set_mode).bind(int(MODE_DIALOGUE_SCRIPT)));
	mode_bar->add_child(dialogue_mode_button);

	// Scene Builder: the three existing columns.
	scene_builder = memnew(HBoxContainer);
	scene_builder->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(scene_builder);

	// Left column: scene browser.
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(220, 0) * EDSCALE);
	scene_builder->add_child(left);

	Label *scenes_heading = memnew(Label);
	scenes_heading->set_text(TTRC("Scenes"));
	left->add_child(scenes_heading);

	scene_list = memnew(ItemList);
	scene_list->set_v_size_flags(SIZE_EXPAND_FILL);
	scene_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_scene_list_selected));
	left->add_child(scene_list);

	new_scene_button = memnew(Button);
	new_scene_button->set_text(TTRC("+ New Scene"));
	new_scene_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_new_scene_pressed));
	left->add_child(new_scene_button);

	save_button = memnew(Button);
	save_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_save_scene));
	left->add_child(save_button);

	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	// Center column: 16:9 preview of one screen (1920 x 1080 scene pixels), camera slider and readout.
	VBoxContainer *center = memnew(VBoxContainer);
	center->set_h_size_flags(SIZE_EXPAND_FILL);
	center->set_stretch_ratio(2);
	scene_builder->add_child(center);

	AspectRatioContainer *viewport_frame = memnew(AspectRatioContainer);
	viewport_frame->set_ratio(16.0 / 9.0);
	viewport_frame->set_stretch_mode(AspectRatioContainer::STRETCH_FIT);
	viewport_frame->set_v_size_flags(SIZE_EXPAND_FILL);
	center->add_child(viewport_frame);

	canvas = memnew(Control);
	canvas->set_custom_minimum_size(Size2(480, 270) * EDSCALE);
	canvas->set_clip_contents(true);
	canvas->set_default_cursor_shape(CURSOR_CROSS);
	canvas->connect(SceneStringName(draw), callable_mp(this, &StudioStoryPage::_canvas_draw));
	canvas->connect(SceneStringName(gui_input), callable_mp(this, &StudioStoryPage::_canvas_gui_input));
	canvas->connect(SceneStringName(mouse_exited), callable_mp(this, &StudioStoryPage::_canvas_mouse_exited));
	viewport_frame->add_child(canvas);

	camera_label = memnew(Label);
	center->add_child(camera_label);

	camera_slider = memnew(HSlider);
	camera_slider->set_min(0);
	camera_slider->set_step(1);
	camera_slider->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_camera_changed));
	center->add_child(camera_slider);

	readout_label = memnew(Label);
	readout_label->set_text(TTRC("Cursor: outside the preview"));
	center->add_child(readout_label);

	HBoxContainer *click_row = memnew(HBoxContainer);
	center->add_child(click_row);
	Label *click_label = memnew(Label);
	click_label->set_text(TTRC("Click Canvas Moves:"));
	click_row->add_child(click_label);
	click_target_option = memnew(OptionButton);
	click_target_option->add_item(TTRC("Active Entity Tab"), CLICK_ENTITY);
	click_target_option->add_item(TTRC("Selected Layer"), CLICK_LAYER);
	click_target_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_click_target_selected));
	click_row->add_child(click_target_option);

	Label *click_hint = memnew(Label);
	click_hint->set_text(TTRC("Left-click the preview to place the selected item (or the selected layer). Positions are the bottom-center point. Full-screen backgrounds at (0, 0) only move with their X and Y fields."));
	click_hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	center->add_child(click_hint);

	// Right column: scrollable scene inspector.
	ScrollContainer *right_scroll = memnew(ScrollContainer);
	right_scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	right_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	scene_builder->add_child(right_scroll);

	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(SIZE_EXPAND_FILL);
	right_scroll->add_child(right);
	inspector = right;

	// Scene and audio.
	Label *scene_heading = memnew(Label);
	scene_heading->set_text(TTRC("Scene & Audio"));
	right->add_child(scene_heading);
	GridContainer *scene_grid = _make_grid(right);

	id_edit = memnew(LineEdit);
	id_edit->set_placeholder("rm_ch01_scene_dorm_room");
	id_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioStoryPage::_id_changed));
	_add_field_row(scene_grid, TTRC("Scene ID"), id_edit);

	title_edit = memnew(LineEdit);
	title_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioStoryPage::_title_changed));
	_add_field_row(scene_grid, TTRC("Title"), title_edit);

	chapter_spin = _make_spin(1, 99, 1);
	chapter_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_scene_value_changed));
	_add_field_row(scene_grid, TTRC("Chapter"), chapter_spin);

	width_spin = _make_spin(VIEW_WIDTH, MAX_SCENE_WIDTH, 1);
	width_spin->set_suffix("px");
	width_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_scene_value_changed));
	_add_field_row(scene_grid, TTRC("Width"), width_spin);

	floor_spin = _make_spin(0, VIEW_HEIGHT, 1);
	floor_spin->set_suffix("px");
	floor_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_scene_value_changed));
	_add_field_row(scene_grid, TTRC("Walkable Floor Y"), floor_spin);

	HBoxContainer *music_row = memnew(HBoxContainer);
	music_edit = memnew(LineEdit);
	music_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	music_edit->set_placeholder(TTRC("Empty: keep the previous scene's music"));
	music_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioStoryPage::_music_changed));
	music_row->add_child(music_edit);
	Button *music_browse = memnew(Button);
	music_browse->set_text(TTRC("Browse..."));
	music_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_browse).bind(int(BROWSE_MUSIC)));
	music_row->add_child(music_browse);
	_add_field_row(scene_grid, TTRC("Music"), music_row);

	// Parallax layers.
	_add_heading(right, TTRC("Parallax Layers"));
	layer_list = memnew(ItemList);
	layer_list->set_custom_minimum_size(Size2(0, 110) * EDSCALE);
	layer_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_layer_selected));
	right->add_child(layer_list);

	HBoxContainer *layer_buttons = memnew(HBoxContainer);
	right->add_child(layer_buttons);
	Button *add_layer_button = memnew(Button);
	add_layer_button->set_text(TTRC("+ Layer"));
	add_layer_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_add_layer));
	layer_buttons->add_child(add_layer_button);
	remove_layer_button = memnew(Button);
	remove_layer_button->set_text(TTRC("Remove"));
	remove_layer_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_remove_layer));
	layer_buttons->add_child(remove_layer_button);
	layer_up_button = memnew(Button);
	layer_up_button->set_text(TTRC("Up"));
	layer_up_button->set_tooltip_text(TTRC("Move the layer back (drawn earlier)."));
	layer_up_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_move_layer).bind(-1));
	layer_buttons->add_child(layer_up_button);
	layer_down_button = memnew(Button);
	layer_down_button->set_text(TTRC("Down"));
	layer_down_button->set_tooltip_text(TTRC("Move the layer forward (drawn later)."));
	layer_down_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_move_layer).bind(1));
	layer_buttons->add_child(layer_down_button);

	VBoxContainer *layer_box = memnew(VBoxContainer);
	right->add_child(layer_box);
	layer_fields = layer_box;
	GridContainer *layer_grid = _make_grid(layer_box);

	layer_name_edit = memnew(LineEdit);
	layer_name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioStoryPage::_layer_name_changed));
	_add_field_row(layer_grid, TTRC("Layer Name"), layer_name_edit);

	HBoxContainer *texture_row = memnew(HBoxContainer);
	layer_texture_edit = memnew(LineEdit);
	layer_texture_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	layer_texture_edit->set_placeholder("res://backgrounds/dorm_room_back.png");
	layer_texture_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioStoryPage::_layer_texture_changed));
	texture_row->add_child(layer_texture_edit);
	Button *texture_browse = memnew(Button);
	texture_browse->set_text(TTRC("Browse..."));
	texture_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_browse).bind(int(BROWSE_LAYER_TEXTURE)));
	texture_row->add_child(texture_browse);
	_add_field_row(layer_grid, TTRC("Texture"), texture_row);

	layer_x_spin = _make_spin(LAYER_MIN_OFFSET_X, MAX_SCENE_WIDTH, 1);
	layer_x_spin->set_suffix("px");
	layer_x_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_layer_value_changed));
	_add_field_row(layer_grid, TTRC("X"), layer_x_spin);

	layer_y_spin = _make_spin(LAYER_MIN_OFFSET_Y, LAYER_MAX_OFFSET_Y, 1);
	layer_y_spin->set_suffix("px");
	layer_y_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_layer_value_changed));
	_add_field_row(layer_grid, TTRC("Y"), layer_y_spin);

	layer_scale_spin = _make_spin(LAYER_MIN_SCALE, LAYER_MAX_SCALE, 0.01);
	layer_scale_spin->set_suffix("x");
	layer_scale_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_layer_value_changed));
	_add_field_row(layer_grid, TTRC("Scale"), layer_scale_spin);

	parallax_x_spin = _make_spin(0.0, 2.0, 0.05);
	parallax_x_spin->set_tooltip_text(TTRC("1.0 moves with the scene. 0.0 stays fixed to the screen (for example, a sky)."));
	parallax_x_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_layer_value_changed));
	_add_field_row(layer_grid, TTRC("Parallax X"), parallax_x_spin);

	parallax_y_spin = _make_spin(0.0, 2.0, 0.05);
	parallax_y_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_layer_value_changed));
	_add_field_row(layer_grid, TTRC("Parallax Y"), parallax_y_spin);

	opacity_spin = _make_spin(0.0, 1.0, 0.05);
	opacity_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_layer_value_changed));
	_add_field_row(layer_grid, TTRC("Opacity"), opacity_spin);

	in_front_check = memnew(CheckBox);
	in_front_check->set_text(TTRC("Drawn over the player"));
	in_front_check->connect(SceneStringName(toggled), callable_mp(this, &StudioStoryPage::_layer_front_toggled));
	_add_field_row(layer_grid, TTRC("In Front of Player"), in_front_check);

	// Mood and shaders.
	_add_heading(right, TTRC("Mood & Shaders"));
	GridContainer *mood_grid = _make_grid(right);
	mood_option = memnew(OptionButton);
	for (const MoodPreset &preset : MOOD_PRESETS) {
		mood_option->add_item(preset.label);
	}
	mood_option->set_tooltip_text(TTRC("Choosing a preset sets every effect below. You can then adjust each one."));
	mood_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_mood_preset_selected));
	_add_field_row(mood_grid, TTRC("Preset"), mood_option);

	for (int i = 0; i < MOOD_EFFECT_COUNT; i++) {
		effect_checks[i] = memnew(CheckBox);
		effect_checks[i]->set_text(MOOD_EFFECT_LABELS[i]);
		effect_checks[i]->connect(SceneStringName(toggled), callable_mp(this, &StudioStoryPage::_mood_effect_toggled).bind(i));
		mood_grid->add_child(effect_checks[i]);

		effect_sliders[i] = memnew(HSlider);
		effect_sliders[i]->set_min(0.0);
		effect_sliders[i]->set_max(1.0);
		effect_sliders[i]->set_step(0.01);
		effect_sliders[i]->set_h_size_flags(SIZE_EXPAND_FILL);
		effect_sliders[i]->set_v_size_flags(SIZE_SHRINK_CENTER);
		effect_sliders[i]->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_mood_amount_changed).bind(i));
		mood_grid->add_child(effect_sliders[i]);
	}

	// Cast, spawns, exits and triggers: one tab each, built from the field specs.
	_add_heading(right, TTRC("Cast, Spawns, Exits & Triggers"));
	entity_tabs = memnew(TabContainer);
	entity_tabs->connect("tab_changed", callable_mp(this, &StudioStoryPage::_entity_tab_changed));
	right->add_child(entity_tabs);

	for (int kind = 0; kind < KIND_MAX; kind++) {
		VBoxContainer *tab = memnew(VBoxContainer);
		entity_tabs->add_child(tab);
		entity_tabs->set_tab_title(kind, KIND_TITLES[kind]);

		entity_lists[kind] = memnew(ItemList);
		entity_lists[kind]->set_custom_minimum_size(Size2(0, 100) * EDSCALE);
		entity_lists[kind]->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_entity_selected).bind(kind));
		tab->add_child(entity_lists[kind]);

		HBoxContainer *buttons = memnew(HBoxContainer);
		tab->add_child(buttons);
		Button *add_button = memnew(Button);
		add_button->set_text(TTRC("+ Add"));
		add_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_add_entity).bind(kind));
		buttons->add_child(add_button);
		remove_entity_buttons[kind] = memnew(Button);
		remove_entity_buttons[kind]->set_text(TTRC("Remove"));
		remove_entity_buttons[kind]->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_remove_entity).bind(kind));
		buttons->add_child(remove_entity_buttons[kind]);
		if (kind == KIND_TRIGGER) {
			edit_dialogue_button = memnew(Button);
			edit_dialogue_button->set_text(TTRC("Edit Dialogue"));
			edit_dialogue_button->set_tooltip_text(TTRC("Open this trigger's dialogue in Dialogue Script, or start a new one."));
			edit_dialogue_button->set_disabled(true);
			edit_dialogue_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_edit_trigger_dialogue));
			buttons->add_child(edit_dialogue_button);
		}

		VBoxContainer *field_box = memnew(VBoxContainer);
		tab->add_child(field_box);
		entity_field_boxes[kind] = field_box;
		GridContainer *grid = _make_grid(field_box);

		const StoryFieldList list = _get_fields(kind);
		for (int i = 0; i < list.count; i++) {
			const StoryFieldSpec &field = list.fields[i];
			Control *widget = nullptr;
			switch (field.type) {
				case FIELD_TEXT: {
					LineEdit *edit = memnew(LineEdit);
					edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioStoryPage::_entity_text_changed).bind(kind, i));
					widget = edit;
				} break;
				case FIELD_INT: {
					SpinBox *spin = _make_spin(field.min_value, field.max_value, 1);
					spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_entity_value_changed).bind(kind, i));
					widget = spin;
				} break;
				case FIELD_BOOL: {
					CheckBox *check = memnew(CheckBox);
					check->connect(SceneStringName(toggled), callable_mp(this, &StudioStoryPage::_entity_toggled).bind(kind, i));
					widget = check;
				} break;
				case FIELD_ENUM:
				case FIELD_CHARACTER: {
					OptionButton *option = memnew(OptionButton);
					if (field.type == FIELD_ENUM) {
						for (const String &item : String(field.options).split(",")) {
							option->add_item(item);
						}
					}
					option->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_entity_option_selected).bind(kind, i));
					widget = option;
				} break;
			}
			_add_field_row(grid, field.label, widget);
			entity_widgets[kind].push_back(widget);
		}
	}

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_title(TTRC("Choose a File"));
	file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	file_dialog->connect("file_selected", callable_mp(this, &StudioStoryPage::_file_selected));
	add_child(file_dialog);

	discard_dialog = memnew(ConfirmationDialog);
	discard_dialog->set_title(TTRC("Unsaved Scene"));
	discard_dialog->set_text(TTRC("This scene has unsaved changes. Discard them?"));
	discard_dialog->set_ok_button_text(TTRC("Discard"));
	discard_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioStoryPage::_discard_confirmed));
	add_child(discard_dialog);

	// Dialogue Script: hidden until its mode is chosen.
	dialogue_editor = memnew(StudioDialogueEditor);
	dialogue_editor->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(dialogue_editor);
	_set_mode(MODE_SCENE_BUILDER);

	_set_dirty(false);
	_fill_all();
}
