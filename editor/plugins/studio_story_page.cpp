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

#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/plugins/studio_scene3d_editor.h"

#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_npc_generator.h" // StudioNpc: pools, presets and idle frames.
#include "editor/plugins/studio_prop_pages.h"
#include "editor/plugins/studio_canvas_fx.h"
#include "scene/gui/color_picker.h"
#include "editor/settings/editor_settings.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI, StudioDoors, StudioDoorPicker, StudioAreas.
#include "editor/plugins/studio_folder_tree.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/aspect_ratio_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/control.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_container.h"
#include "scene/main/viewport.h"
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
static constexpr double MIN_PLAYER_SCALE = 0.25;
static constexpr double MAX_PLAYER_SCALE = 4.0;
static constexpr int DEFAULT_START_X = 240;
static constexpr double MIN_CAMERA_ZOOM = 0.5;
static constexpr double MAX_CAMERA_ZOOM = 2.5;

// Field specs for the five entity kinds. Positions (x, y) are the bottom-center point, in scene pixels.
enum StoryFieldType {
	FIELD_TEXT,
	FIELD_TEXTURE, // A PNG path, with Browse.
	FIELD_DOOR, // target_door, edited with the shared Target Area / Target Door picker.
	FIELD_INT,
	FIELD_FLOAT,
	FIELD_BOOL,
	FIELD_ENUM,
	FIELD_CHARACTER, // An ID from res://data/characters.json.
	FIELD_SWITCH, // A Switch ID from the Database (flags.json), or empty for "always".
	FIELD_NPC, // An NPC preset ID (npc_presets.json), or empty for a static image prop (Stage 4C.5).
	FIELD_COLOR, // A "rrggbb" color with a picker; the spec's options hold the default (Stage 4D).
};

struct StoryFieldSpec {
	const char *key;
	const char *label;
	StoryFieldType type;
	double min_value;
	double max_value;
	double default_value; // For FIELD_INT, FIELD_FLOAT and FIELD_BOOL. -1 for "y" means the scene's floor_y.
	const char *options; // For FIELD_ENUM: comma-separated; the first is the default.
};

static const StoryFieldSpec CAST_FIELDS[] = {
	{ "character_id", TTRC("Character"), FIELD_CHARACTER, 0, 0, 0, "" },
	{ "x", TTRC("X"), FIELD_INT, 0, MAX_SCENE_WIDTH, 960, "" },
	{ "y", TTRC("Y"), FIELD_INT, 0, VIEW_HEIGHT, -1, "" },
	{ "facing", TTRC("Facing"), FIELD_ENUM, 0, 0, 0, "right,left" },
	{ "scale", TTRC("Scale"), FIELD_FLOAT, 0.25, 4.0, 1.0, "" }, // The member's own size; Player Size doesn't change it.
	{ "condition_switch", TTRC("Only When Switch"), FIELD_SWITCH, 0, 0, 0, "" }, // Stage 4C: empty means always.
	{ "condition_state", TTRC("Switch Is"), FIELD_ENUM, 0, 0, 0, "on,off" },
};

static const StoryFieldSpec PROP_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "display_name", TTRC("Display Name"), FIELD_TEXT, 0, 0, 0, "" }, // Stage 4D: hover nameplates; empty uses the ID.
	{ "texture", TTRC("Texture"), FIELD_TEXTURE, 0, 0, 0, "" },
	{ "npc_preset", TTRC("NPC Preset"), FIELD_NPC, 0, 0, 0, "" }, // Stage 4C.5: empty shows the Texture.
	{ "facing", TTRC("Facing"), FIELD_ENUM, 0, 0, 0, "right,left" },
	{ "passable", TTRC("Passable"), FIELD_BOOL, 0, 0, 0, "" }, // Off (the default): solid in Play.
	{ "x", TTRC("X"), FIELD_INT, 0, MAX_SCENE_WIDTH, 960, "" },
	{ "y", TTRC("Y"), FIELD_INT, 0, VIEW_HEIGHT, -1, "" },
	{ "scale", TTRC("Scale"), FIELD_FLOAT, LAYER_MIN_SCALE, LAYER_MAX_SCALE, 1.0, "" },
	{ "in_front", TTRC("In Front of Player"), FIELD_BOOL, 0, 0, 0, "" },
	{ "condition_switch", TTRC("Only When Switch"), FIELD_SWITCH, 0, 0, 0, "" }, // Stage 4C: empty means always.
	{ "condition_state", TTRC("Switch Is"), FIELD_ENUM, 0, 0, 0, "on,off" },
};

// The Player (scene["start"]). It has no ID: there's only ever one.
static const StoryFieldSpec SPAWN_FIELDS[] = {
	{ "x", TTRC("X"), FIELD_INT, 0, MAX_SCENE_WIDTH, DEFAULT_START_X, "" },
	{ "y", TTRC("Y"), FIELD_INT, 0, VIEW_HEIGHT, -1, "" },
	{ "walk_in_steps", TTRC("Walk-In Steps"), FIELD_INT, 0, 64, 0, "" },
};

static const StoryFieldSpec EXIT_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "display_name", TTRC("Display Name"), FIELD_TEXT, 0, 0, 0, "" }, // Stage 4D: hover nameplates; empty uses the ID.
	{ "type", TTRC("Type"), FIELD_ENUM, 0, 0, 0, "door,screen_edge,locked" },
	{ "x", TTRC("X"), FIELD_INT, 0, MAX_SCENE_WIDTH, 960, "" },
	{ "y", TTRC("Y"), FIELD_INT, 0, VIEW_HEIGHT, -1, "" },
	{ "width", TTRC("Width"), FIELD_INT, 1, MAX_SCENE_WIDTH, 120, "" },
	{ "height", TTRC("Height"), FIELD_INT, 1, VIEW_HEIGHT, 240, "" },
	{ "target_door", TTRC("Target Door"), FIELD_DOOR, 0, 0, 0, "" },
	{ "locked_message", TTRC("Locked Message"), FIELD_TEXT, 0, 0, 0, "" },
	{ "transition", TTRC("Transition"), FIELD_ENUM, 0, 0, 0, "fade,video" },
	{ "transition_video", TTRC("Transition Video"), FIELD_TEXT, 0, 0, 0, "" },
};

static const StoryFieldSpec TRIGGER_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "display_name", TTRC("Display Name"), FIELD_TEXT, 0, 0, 0, "" }, // Stage 4D: hover nameplates; empty uses the ID.
	{ "type", TTRC("Type"), FIELD_ENUM, 0, 0, 0, "tripwire,interact,on_enter,auto" }, // Stage 4D Part 2: auto = Autorun on Area Enter.
	{ "x", TTRC("X"), FIELD_INT, 0, MAX_SCENE_WIDTH, 960, "" },
	{ "y", TTRC("Y"), FIELD_INT, 0, VIEW_HEIGHT, -1, "" },
	{ "width", TTRC("Width"), FIELD_INT, 1, MAX_SCENE_WIDTH, 160, "" },
	{ "height", TTRC("Height"), FIELD_INT, 1, VIEW_HEIGHT, 240, "" },
	{ "event_id", TTRC("Event ID"), FIELD_TEXT, 0, 0, 0, "" }, // An older trigger's dialogue_id is kept as-is.
	{ "once", TTRC("Once"), FIELD_BOOL, 0, 0, 1, "" },
	{ "condition_switch", TTRC("Only When Switch"), FIELD_SWITCH, 0, 0, 0, "" }, // Stage 4C: empty means always.
	{ "condition_state", TTRC("Switch Is"), FIELD_ENUM, 0, 0, 0, "on,off" },
};

// Stage 4D: point lights, centered on (x, y), and god rays, shining from (x, y).
static const StoryFieldSpec LIGHT_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "x", TTRC("X"), FIELD_INT, 0, MAX_SCENE_WIDTH, 960, "" },
	{ "y", TTRC("Y"), FIELD_INT, 0, VIEW_HEIGHT, 540, "" },
	{ "color", TTRC("Color"), FIELD_COLOR, 0, 0, 0, "ffd9a0" },
	{ "radius", TTRC("Radius (px)"), FIELD_FLOAT, 16, 4000, 280, "" },
	{ "intensity", TTRC("Intensity"), FIELD_FLOAT, 0, 2, 1, "" },
	{ "softness", TTRC("Softness"), FIELD_FLOAT, 0.1, 2, 1, "" }, // Wider, gentler falloff above 1.
	{ "style", TTRC("Style"), FIELD_ENUM, 0, 0, 0, "smooth,warm_glow,spotlight" },
	{ "flicker_speed", TTRC("Flicker Speed"), FIELD_FLOAT, 0, 10, 0, "" },
	{ "flicker_amount", TTRC("Flicker Amount"), FIELD_FLOAT, 0, 1, 0, "" },
	{ "affect_characters", TTRC("Tint Characters"), FIELD_BOOL, 0, 0, 1, "" }, // Play tints cast, prop NPCs, walkers and the player inside the radius.
	{ "condition_switch", TTRC("Only When Switch"), FIELD_SWITCH, 0, 0, 0, "" }, // Stage 4D Part 2: empty means always.
	{ "condition_state", TTRC("Switch Is"), FIELD_ENUM, 0, 0, 0, "on,off" },
};

static const StoryFieldSpec RAY_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "x", TTRC("X"), FIELD_INT, 0, MAX_SCENE_WIDTH, 960, "" },
	{ "y", TTRC("Y"), FIELD_INT, 0, VIEW_HEIGHT, 0, "" },
	{ "angle", TTRC("Angle (degrees from down)"), FIELD_FLOAT, -180, 180, 15, "" },
	{ "width", TTRC("Width (px)"), FIELD_FLOAT, 8, 4000, 220, "" },
	{ "length", TTRC("Length (px)"), FIELD_FLOAT, 16, 8000, 700, "" },
	{ "color", TTRC("Color"), FIELD_COLOR, 0, 0, 0, "fff2c0" },
	{ "intensity", TTRC("Intensity"), FIELD_FLOAT, 0, 2, 0.7, "" },
	{ "shimmer", TTRC("Shimmer"), FIELD_FLOAT, 0, 1, 0.3, "" },
	{ "softness", TTRC("Softness"), FIELD_FLOAT, 0.1, 2, 1, "" }, // Softer sides and a longer fade above 1.
	{ "dust", TTRC("Dust"), FIELD_FLOAT, 0, 1, 0.4, "" }, // Streaks and floating motes in the shaft.
	{ "condition_switch", TTRC("Only When Switch"), FIELD_SWITCH, 0, 0, 0, "" }, // Stage 4D Part 2: empty means always.
	{ "condition_state", TTRC("Switch Is"), FIELD_ENUM, 0, 0, 0, "on,off" },
};

struct StoryFieldList {
	const StoryFieldSpec *fields;
	int count;
};

static StoryFieldList _get_fields(int p_kind) {
	switch (p_kind) {
		case StudioStoryPage::KIND_CHARACTER:
			return { CAST_FIELDS, int(std_size(CAST_FIELDS)) };
		case StudioStoryPage::KIND_PROP:
			return { PROP_FIELDS, int(std_size(PROP_FIELDS)) };
		case StudioStoryPage::KIND_SPAWN:
			return { SPAWN_FIELDS, int(std_size(SPAWN_FIELDS)) };
		case StudioStoryPage::KIND_EXIT:
			return { EXIT_FIELDS, int(std_size(EXIT_FIELDS)) };
		case StudioStoryPage::KIND_LIGHT:
			return { LIGHT_FIELDS, int(std_size(LIGHT_FIELDS)) };
		case StudioStoryPage::KIND_RAY:
			return { RAY_FIELDS, int(std_size(RAY_FIELDS)) };
		default:
			return { TRIGGER_FIELDS, int(std_size(TRIGGER_FIELDS)) };
	}
}

// Scene file key, tab title, ID prefix and preview color for each kind. The Player is scene["start"], one
// Dictionary rather than a list. Exit IDs are Door IDs, made by _add_entity.
static constexpr const char *KIND_KEYS[] = { "characters", "props", "start", "exits", "triggers", "lights", "god_rays" };
static constexpr const char *KIND_TITLES[] = { TTRC("Cast"), TTRC("Props"), TTRC("Spawns"), TTRC("Exits"), TTRC("Triggers"), TTRC("Lights"), TTRC("God Rays") };
static constexpr const char *KIND_ID_PREFIXES[] = { "", "prop", "", "", "trigger", "light", "ray" };
static const Color KIND_COLORS[] = { Color(0.35, 0.6, 1.0), Color(0.9, 0.9, 0.5), Color(0.35, 0.9, 0.45), Color(1.0, 0.6, 0.2), Color(0.75, 0.45, 1.0), Color(1.0, 0.82, 0.35), Color(1.0, 0.95, 0.7) };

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

// The dropdown label for a preset ID: the built-ins' names, or a custom preset's ID.
static String _mood_preset_label(const String &p_key) {
	for (const MoodPreset &preset : MOOD_PRESETS) {
		if (p_key == preset.key) {
			return TTRGET(preset.label);
		}
	}
	return p_key;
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
			case FIELD_TEXTURE:
			case FIELD_DOOR:
			case FIELD_CHARACTER:
			case FIELD_SWITCH:
			case FIELD_NPC:
				r_entity[field.key] = _get_string(r_entity, field.key);
				break;
			case FIELD_COLOR: {
				const String value = _get_string(r_entity, field.key);
				r_entity[field.key] = Color::html_is_valid(value) ? Color::html(value).to_html(false) : String(field.options);
			} break;
			case FIELD_INT: {
				const int default_value = field.default_value < 0 ? p_floor_y : int(field.default_value);
				r_entity[field.key] = CLAMP(_get_int(r_entity, field.key, default_value), int(field.min_value), int(field.max_value));
			} break;
			case FIELD_FLOAT:
				r_entity[field.key] = CLAMP(_get_float(r_entity, field.key, field.default_value), field.min_value, field.max_value);
				break;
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

// A scene mood copied from a Database preset ({id, <effect>: {enabled, amount}}).
static Dictionary _make_mood(const Dictionary &p_preset) {
	Dictionary mood;
	const String id = _get_string(p_preset, "id");
	mood["preset"] = id.is_empty() ? String("neutral") : id;
	for (int i = 0; i < StudioStoryPage::MOOD_EFFECT_COUNT; i++) {
		const Variant value = p_preset.get(MOOD_EFFECTS[i], Dictionary());
		const Dictionary in = value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
		Dictionary effect;
		effect["enabled"] = _get_bool(in, "enabled", false);
		effect["amount"] = CLAMP(_get_float(in, "amount", 0.0), 0.0, 1.0);
		mood[MOOD_EFFECTS[i]] = effect;
	}
	return mood;
}

// Any preset ID is kept, so a custom preset (or one that was deleted) survives a save.
static void _normalize_mood(Dictionary &r_mood) {
	const String preset = _get_string(r_mood, "preset");
	r_mood["preset"] = preset.is_empty() ? String("neutral") : preset;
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
	const char *list_keys[] = { "layers", "props", "characters", "spawns", "exits", "triggers" };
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
	if (data.has("start") && data["start"].get_type() != Variant::DICTIONARY) {
		return TTR("\"start\" isn't an object.");
	}
	return String();
}

// Brings a scene up to the current format and returns a note about what changed (empty if nothing
// worth mentioning): character_scale becomes player_scale, spawns become the single start.
static String _normalize_scene(Dictionary &r_scene) {
	String note;
	r_scene["schema_version"] = _get_int(r_scene, "schema_version", SCENE_SCHEMA_VERSION);
	r_scene["id"] = _get_string(r_scene, "id");
	r_scene["title"] = _get_string(r_scene, "title");
	r_scene["chapter"] = CLAMP(_get_int(r_scene, "chapter", 1), 1, 99);
	r_scene["width"] = CLAMP(_get_int(r_scene, "width", VIEW_WIDTH), VIEW_WIDTH, MAX_SCENE_WIDTH);
	const int floor_y = CLAMP(_get_int(r_scene, "floor_y", DEFAULT_FLOOR_Y), 0, VIEW_HEIGHT);
	r_scene["floor_y"] = floor_y;
	// Player Size. An older file's character_scale becomes player_scale and isn't written back.
	const double player_scale = r_scene.has("player_scale") ? _get_float(r_scene, "player_scale", 1.0) : _get_float(r_scene, "character_scale", 1.0);
	r_scene["player_scale"] = CLAMP(player_scale, MIN_PLAYER_SCALE, MAX_PLAYER_SCALE);
	r_scene.erase("character_scale");
	r_scene["camera_zoom"] = CLAMP(_get_float(r_scene, "camera_zoom", 1.0), MIN_CAMERA_ZOOM, MAX_CAMERA_ZOOM);
	r_scene["camera_offset_y"] = CLAMP(_get_int(r_scene, "camera_offset_y", 0), -VIEW_HEIGHT, VIEW_HEIGHT);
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

	// The single Player start. Older files' spawns load as start (the one named "start", else the first).
	Dictionary start;
	if (r_scene.get("start", Variant()).get_type() == Variant::DICTIONARY) {
		start = r_scene["start"];
	} else {
		const Array spawns = r_scene.get("spawns", Array());
		for (int i = 0; i < spawns.size(); i++) {
			if (start.is_empty() || _get_string(spawns[i], "id") == "start") {
				start = Dictionary(spawns[i]).duplicate();
			}
		}
		if (spawns.size() > 1) {
			note = vformat(TTR("This scene had %d spawns. Doors now bring the player to other doors, so only the Player start is kept; the others are dropped when you save."), spawns.size());
		}
		start.erase("id");
		if (start.is_empty()) {
			start["x"] = DEFAULT_START_X;
		}
	}
	r_scene.erase("spawns");
	_normalize_entity(start, StudioStoryPage::KIND_SPAWN, floor_y);
	r_scene["start"] = start;

	for (int kind = 0; kind < StudioStoryPage::KIND_MAX; kind++) {
		if (kind == StudioStoryPage::KIND_SPAWN) {
			continue;
		}
		Array entities = r_scene.get(KIND_KEYS[kind], Array());
		for (int i = 0; i < entities.size(); i++) {
			Dictionary entity = entities[i];
			_normalize_entity(entity, kind, floor_y);
		}
		r_scene[KIND_KEYS[kind]] = entities;
	}

	// Spec key order first, then any keys Studio doesn't know, so converted files save tidily.
	const char *ordered_keys[] = { "schema_version", "id", "title", "chapter", "width", "floor_y", "player_scale", "camera_zoom", "camera_offset_y", "music", "mood", "layers", "props", "characters", "start", "exits", "triggers" };
	Dictionary ordered;
	for (const char *key : ordered_keys) {
		ordered[key] = r_scene[key];
	}
	const Array keys = r_scene.keys();
	for (int i = 0; i < keys.size(); i++) {
		if (!ordered.has(keys[i])) {
			ordered[keys[i]] = r_scene[keys[i]];
		}
	}
	r_scene = ordered;
	return note;
}

static constexpr int DEFAULT_AMBIENCE_DENSITY = 6; // Stage 4C.5: walkers when a pool is first chosen.
static constexpr int MAX_AMBIENCE_DENSITY = 20;
static constexpr double DEFAULT_AMBIENCE_SPAWN_MIN = 2.0; // Stage 4D Part 2: seconds between off-screen spawns.
static constexpr double DEFAULT_AMBIENCE_SPAWN_MAX = 6.0;
static constexpr const char *AMBIENCE_BEHAVIORS[] = { "mixed", "pass_through", "stroll_pause", "door_to_door" };

// Optional condition (Stage 4C, see STUDIO_SPEC.md, "Conditional visibility"): placed cast, props and
// triggers can show (or run) only while a Switch is ON or OFF. Shown after the entry's label.
static String _condition_suffix(const Dictionary &p_entity) {
	const String condition = _get_string(p_entity, "condition_switch");
	if (condition.is_empty()) {
		return String();
	}
	return vformat("  [%s %s]", condition, _get_string(p_entity, "condition_state") == "off" ? "OFF" : "ON");
}

// Files only keep a condition that's set: an empty condition_switch drops both keys on write.
static void _strip_unused_conditions(Dictionary &r_area) {
	const char *keys[] = { "characters", "props", "triggers", "lights", "god_rays" };
	for (const char *key : keys) {
		const Variant list = r_area.get(key, Array());
		if (list.get_type() != Variant::ARRAY) {
			continue;
		}
		const Array entities = list;
		for (int i = 0; i < entities.size(); i++) {
			if (entities[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			Dictionary entity = entities[i];
			if (_get_string(entity, "condition_switch").is_empty()) {
				entity.erase("condition_switch");
				entity.erase("condition_state");
			}
		}
	}
	// Prop NPCs (Stage 4C.5): Facing and Passable only matter with an NPC preset, and pages only when there
	// are some, so static props save unchanged.
	const Variant prop_list = r_area.get("props", Array());
	if (prop_list.get_type() == Variant::ARRAY) {
		const Array props = prop_list;
		for (int i = 0; i < props.size(); i++) {
			if (props[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			Dictionary prop = props[i];
			if (_get_string(prop, "npc_preset").is_empty()) {
				prop.erase("npc_preset");
				prop.erase("facing");
				prop.erase("passable");
			}
			const Array pages = StudioPropPages::normalize_pages(prop.get("pages", Array()));
			if (pages.is_empty()) {
				prop.erase("pages");
			} else {
				prop["pages"] = pages;
			}
		}
	}
	// Stage 4D: an empty display_name, empty light / god ray lists and atmosphere effects at 0 aren't
	// written, so older files save unchanged.
	const char *named_keys[] = { "props", "exits", "triggers" };
	for (const char *key : named_keys) {
		const Variant named = r_area.get(key, Array());
		if (named.get_type() != Variant::ARRAY) {
			continue;
		}
		const Array named_list = named;
		for (int i = 0; i < named_list.size(); i++) {
			if (named_list[i].get_type() == Variant::DICTIONARY && _get_string(named_list[i], "display_name").is_empty()) {
				Dictionary entity = named_list[i];
				entity.erase("display_name");
			}
		}
	}
	const char *fx_lists[] = { "lights", "god_rays" };
	for (const char *key : fx_lists) {
		const Variant list = r_area.get(key, Variant());
		if (list.get_type() != Variant::ARRAY || Array(list).is_empty()) {
			r_area.erase(key);
		}
	}
	const char *atmosphere_keys[] = { "atmo_blur", "atmo_heat", "atmo_grain" };
	for (const char *key : atmosphere_keys) {
		const double value = CLAMP(_get_float(r_area, key, 0.0), 0.0, 1.0);
		if (value > 0) {
			r_area[key] = value;
		} else {
			r_area.erase(key);
		}
	}
	// Ambience Crowd: written only while a pool is chosen, so older files save unchanged.
	const char *range_keys[] = { "ambience_density", "ambience_density_min", "ambience_density_max", "ambience_spawn_min", "ambience_spawn_max", "ambience_behavior" };
	if (_get_string(r_area, "ambience_pool").is_empty()) {
		r_area.erase("ambience_pool");
		for (const char *key : range_keys) {
			r_area.erase(key);
		}
		r_area.erase("ambience_switch");
		r_area.erase("ambience_state");
	} else {
		// Stage 4D Part 2: a min / max range replaces the single density (an older file's density is both).
		const int legacy = CLAMP(_get_int(r_area, "ambience_density", DEFAULT_AMBIENCE_DENSITY), 0, MAX_AMBIENCE_DENSITY);
		int density_min = CLAMP(_get_int(r_area, "ambience_density_min", legacy), 0, MAX_AMBIENCE_DENSITY);
		int density_max = CLAMP(_get_int(r_area, "ambience_density_max", legacy), 0, MAX_AMBIENCE_DENSITY);
		if (density_max < density_min) {
			SWAP(density_min, density_max);
		}
		double spawn_min = CLAMP(_get_float(r_area, "ambience_spawn_min", DEFAULT_AMBIENCE_SPAWN_MIN), 0.5, 30.0);
		double spawn_max = CLAMP(_get_float(r_area, "ambience_spawn_max", DEFAULT_AMBIENCE_SPAWN_MAX), 0.5, 30.0);
		if (spawn_max < spawn_min) {
			SWAP(spawn_min, spawn_max);
		}
		r_area.erase("ambience_density");
		r_area["ambience_density_min"] = density_min;
		r_area["ambience_density_max"] = density_max;
		r_area["ambience_spawn_min"] = spawn_min;
		r_area["ambience_spawn_max"] = spawn_max;
		const String behavior = _get_string(r_area, "ambience_behavior");
		if (behavior == "pass_through" || behavior == "stroll_pause" || behavior == "door_to_door") {
			r_area["ambience_behavior"] = behavior;
		} else {
			r_area.erase("ambience_behavior"); // mixed
		}
		r_area["ambience_switch"] = _get_string(r_area, "ambience_switch");
		r_area["ambience_state"] = _get_string(r_area, "ambience_state") == "off" ? "off" : "on";
		if (_get_string(r_area, "ambience_switch").is_empty()) {
			r_area.erase("ambience_switch");
			r_area.erase("ambience_state");
		}
	}
}

static String _entity_base_label(const Dictionary &p_entity, int p_kind) {
	const Vector2i position(_get_int(p_entity, "x", 0), _get_int(p_entity, "y", 0));
	switch (p_kind) {
		case StudioStoryPage::KIND_CHARACTER: {
			const String id = _get_string(p_entity, "character_id");
			return vformat("%s @ (%d, %d)", id.is_empty() ? TTR("(no character)") : id, position.x, position.y);
		}
		case StudioStoryPage::KIND_SPAWN:
			return vformat(TTR("Player @ (%d, %d)"), position.x, position.y);
		case StudioStoryPage::KIND_EXIT: {
			const String target = _get_string(p_entity, "target_door");
			return vformat("%s (%s) -> %s", _get_string(p_entity, "id"), _get_string(p_entity, "type"), target.is_empty() ? TTR("(not linked)") : target);
		}
		case StudioStoryPage::KIND_TRIGGER: {
			const String event_id = _get_string(p_entity, "event_id");
			const String legacy = _get_string(p_entity, "dialogue_id");
			return vformat("%s (%s) -> %s", _get_string(p_entity, "id"), _get_string(p_entity, "type"), !event_id.is_empty() ? event_id : (legacy.is_empty() ? TTR("(no event)") : vformat(TTR("old dialogue %s"), legacy)));
		}
		default:
			return vformat("%s @ (%d, %d)", _get_string(p_entity, "id"), position.x, position.y);
	}
}

// Prop NPCs and State Pages (Stage 4C.5): shown after a prop's label.
static String _prop_suffix(const Dictionary &p_entity, int p_kind) {
	if (p_kind != StudioStoryPage::KIND_PROP) {
		return String();
	}
	String suffix;
	const String preset = _get_string(p_entity, "npc_preset");
	if (!preset.is_empty()) {
		suffix += vformat("  [npc %s%s]", preset, _get_bool(p_entity, "passable", false) ? TTR(", passable") : String());
	}
	const Variant pages = p_entity.get("pages", Array());
	if (pages.get_type() == Variant::ARRAY && !Array(pages).is_empty()) {
		suffix += vformat(TTR("  [%d pages]"), Array(pages).size());
	}
	return suffix;
}

static String _entity_label(const Dictionary &p_entity, int p_kind) {
	return _entity_base_label(p_entity, p_kind) + _condition_suffix(p_entity) + _prop_suffix(p_entity, p_kind);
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

// A numeric field as an HSlider + SpinBox pair sharing one range (Range::share), so both drag and typing
// work. Signals stay connected to the SpinBox; the slider moves the same shared value.
static Control *_with_slider(SpinBox *p_spin) {
	HBoxContainer *row = memnew(HBoxContainer);
	HSlider *slider = memnew(HSlider);
	slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	slider->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
	slider->set_custom_minimum_size(Size2(80, 0) * EDSCALE);
	p_spin->share(slider); // The slider takes the SpinBox's range and value.
	row->add_child(slider);
	p_spin->set_h_size_flags(Control::SIZE_FILL);
	p_spin->set_custom_minimum_size(Size2(96, 0) * EDSCALE);
	row->add_child(p_spin);
	return row;
}

// A titled inspector section in its own 1 px frame. Returns the box to fill.
static VBoxContainer *_make_section(Control *p_parent, const String &p_title) {
	VBoxContainer *section = memnew(VBoxContainer);
	Label *heading = memnew(Label);
	heading->set_text(p_title);
	section->add_child(heading);
	p_parent->add_child(StudioUI::frame(section));
	return section;
}

// ---------------------------------------------------------------------------
// Helpers.

Array StudioStoryPage::_get_entities(int p_kind) const {
	if (p_kind == KIND_SPAWN) {
		// The Player is the only spawn. The Array holds scene["start"] itself, so edits write through.
		Array player;
		if (scene.get("start", Variant()).get_type() == Variant::DICTIONARY) {
			player.push_back(scene["start"]);
		}
		return player;
	}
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
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioStoryPage::set_dirty_callback(const Callable &p_callback) {
	dirty_callback = p_callback;
	editor_3d->set_dirty_callback(p_callback);
}

bool StudioStoryPage::has_unsaved_changes() const {
	return dirty || editor_3d->has_unsaved_changes();
}

bool StudioStoryPage::has_unsaved_edits_to(const String &p_path) const {
	return (scene_open && dirty && loaded_path == p_path) || editor_3d->has_unsaved_edits_to(p_path);
}

void StudioStoryPage::_world_changed(int p_index) {
	scene_builder->set_visible(p_index == 0);
	editor_3d->set_visible(p_index == 1);
}

bool StudioStoryPage::save_if_dirty(String &r_summary) {
	if (dirty) {
		if (!_save_scene()) {
			world_option->select(0);
			_world_changed(0);
			return false;
		}
		r_summary = status_label->get_text();
	}
	if (editor_3d->has_unsaved_changes()) {
		String summary_3d;
		if (!editor_3d->save_if_dirty(summary_3d)) {
			world_option->select(1);
			_world_changed(1);
			return false;
		}
		r_summary = r_summary.is_empty() ? summary_3d : r_summary + " " + summary_3d;
	}
	return true;
}

// The focused control, in whichever Studio window has focus, so typing in one field (or dragging one
// slider) merges into one undo step.
ObjectID StudioStoryPage::_get_focus_source() const {
	const Window *windows[] = { entity_dialog, layers_dialog };
	for (const Window *window : windows) {
		if (window && window->is_visible() && window->has_focus()) {
			const Control *focus = window->gui_get_focus_owner();
			return focus ? focus->get_instance_id() : ObjectID();
		}
	}
	const Control *focus = get_viewport() ? get_viewport()->gui_get_focus_owner() : nullptr;
	return focus ? focus->get_instance_id() : ObjectID();
}

// Called after every edit: records the scene as it was before it (merging rapid edits to one field)
// and marks the scene unsaved.
void StudioStoryPage::_scene_changed() {
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	const ObjectID source = _get_focus_source();
	const bool merge = source.is_valid() && source == last_change_source && now - last_change_msec < UNDO_MERGE_MSEC && !undo_stack.is_empty();
	if (!merge && !committed.is_empty()) {
		undo_stack.push_back(committed);
		if (undo_stack.size() > MAX_UNDO) {
			undo_stack.remove_at(0);
		}
	}
	redo_stack.clear();
	committed = scene.duplicate(true);
	last_change_msec = now;
	last_change_source = source;
	_update_undo_buttons();
	_set_dirty(true);
}

void StudioStoryPage::_set_status(const String &p_text) {
	status_label->set_text(p_text);
}

void StudioStoryPage::_load_character_ids() {
	character_ids.clear();
	character_names.clear();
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
				character_names[id] = _get_string(characters[i], "display_name");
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
	Array entries;
	const bool folder_exists = DirAccess::dir_exists_absolute(SCENES_DIR);
	if (folder_exists) {
		PackedStringArray files = DirAccess::get_files_at(SCENES_DIR);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() != "json") {
				continue;
			}
			const String path = String(SCENES_DIR).path_join(file);
			// The open scene's folder is kept in memory and on disk alike, so the file is enough.
			const Dictionary data = StudioAreas::read(path);
			if (StudioScene3D::is_3d(data)) {
				continue; // 3D scenes are listed in the 3D view.
			}
			scene_files.push_back(path);
			Dictionary entry;
			entry["label"] = file.get_basename();
			entry["key"] = path;
			entry["folder"] = _get_string(data, "folder");
			entry["created"] = StudioFolders::get_created(data, int64_t(FileAccess::get_modified_time(path)));
			const String title = _get_string(data, "title");
			entry["tooltip"] = data.is_empty() ? vformat(TTR("%s can't be read."), path) : (title.is_empty() ? path : title + "\n" + path);
			if (data.is_empty()) {
				entry["color"] = Color(1.0, 0.42, 0.42);
			}
			entries.push_back(entry);
		}
	}
	scene_tree->set_entries(entries);
	new_scene_button->set_disabled(!folder_exists);
	if (!folder_exists) {
		_set_status(TTR("There's no res://scenes folder yet. Use \"Initialize Installment\" in the bar above."));
	}
	_select_loaded_scene_in_list();
}

void StudioStoryPage::_select_loaded_scene_in_list() {
	scene_tree->select_index(loaded_path.is_empty() ? -1 : scene_files.find(loaded_path));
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
	const String note = _normalize_scene(scene);
	loaded_path = p_path;
	scene_open = true;
	_set_dirty(false);
	_reset_undo();
	_fill_all();
	_select_loaded_scene_in_list();
	_set_status(note.is_empty() ? vformat(TTR("Opened %s."), p_path) : vformat(TTR("Opened %s."), p_path) + "\n" + note);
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

	Dictionary start;
	start["x"] = DEFAULT_START_X;
	start["y"] = DEFAULT_FLOOR_Y;
	start["walk_in_steps"] = 0;

	// Key order here is the order written to the scene file (see STUDIO_SPEC.md, "Scene format decisions").
	scene = Dictionary();
	scene["schema_version"] = SCENE_SCHEMA_VERSION;
	scene["id"] = id;
	scene["title"] = TTR("New Scene");
	scene["chapter"] = 1;
	scene["width"] = VIEW_WIDTH;
	scene["floor_y"] = DEFAULT_FLOOR_Y;
	scene["player_scale"] = 1.0;
	scene["camera_zoom"] = 1.0;
	scene["camera_offset_y"] = 0;
	scene["music"] = "";
	scene["mood"] = _make_mood(StudioDatabasePage::find_mood_preset("neutral"));
	scene["layers"] = Array();
	scene["props"] = Array();
	scene["characters"] = Array();
	scene["start"] = start;
	scene["exits"] = Array();
	scene["triggers"] = Array();
	scene["created"] = StudioFolders::now(); // For the Most Recent sort.

	loaded_path = String();
	scene_open = true;
	_reset_undo();
	_fill_all();
	_set_dirty(true);
	_select_loaded_scene_in_list();
	_set_status(vformat(TTR("New scene %s. It's saved to res://scenes/%s.json when you press Save All (Ctrl+S)."), id, id));
	id_edit->grab_focus();
	id_edit->select_all();
}

void StudioStoryPage::_close_scene() {
	scene = Dictionary();
	loaded_path = String();
	scene_open = false;
	_set_dirty(false);
	_reset_undo();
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

// Double-clicking the open scene in the list opens its Layers popup.
void StudioStoryPage::_scene_list_activated(int p_index) {
	if (scene_open && p_index >= 0 && p_index < scene_files.size() && scene_files[p_index] == loaded_path) {
		_open_layers_popup();
	}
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

bool StudioStoryPage::_save_scene() {
	if (!scene_open) {
		return false;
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
	for (int kind = KIND_PROP; kind < KIND_MAX; kind++) {
		if (kind == KIND_SPAWN) {
			continue; // The Player has no ID.
		}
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
	// Door IDs are unique across every scene and map (see STUDIO_SPEC.md, "Universal doors").
	PackedStringArray own_paths;
	own_paths.push_back(path);
	if (!loaded_path.is_empty()) {
		own_paths.push_back(loaded_path);
	}
	problems.append_array(StudioDoors::find_door_conflicts(_get_entities(KIND_EXIT), own_paths));
	if (!problems.is_empty()) {
		EditorNode::get_singleton()->show_warning(String("\n").join(problems), TTR("Scene Not Saved"));
		return false;
	}

	const Error err = write_scene_file(path, scene);
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), path, err));
		return false;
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
	return true;
}

// ---------------------------------------------------------------------------
// Scene management: folders, Rename, Duplicate and Delete (see STUDIO_SPEC.md, "Scene and map management").

PackedStringArray StudioStoryPage::_get_selected_scene_paths() const {
	PackedStringArray paths;
	for (int index : scene_tree->get_selected_indices()) {
		if (index >= 0 && index < scene_files.size()) {
			paths.push_back(scene_files[index]);
		}
	}
	if (paths.is_empty() && scene_open && !loaded_path.is_empty()) {
		paths.push_back(loaded_path);
	}
	return paths;
}

bool StudioStoryPage::_is_scene_unsaved(const String &p_path) const {
	if (scene_open && dirty && loaded_path == p_path) {
		return true;
	}
	return area_unsaved_callback.is_valid() && bool(area_unsaved_callback.call(p_path));
}

// Moving writes the "folder" field straight to each file. The open scene gets it in memory too (and in
// its undo history), so its unsaved edits stay unsaved and a later save keeps the folder.
void StudioStoryPage::_move_scenes(const PackedInt32Array &p_indices, const String &p_folder) {
	PackedStringArray errors;
	int moved = 0;
	for (int index : p_indices) {
		if (index < 0 || index >= scene_files.size()) {
			continue;
		}
		const String path = scene_files[index];
		if (scene_open && path == loaded_path) {
			Vector<Dictionary> snapshots = undo_stack;
			snapshots.append_array(redo_stack);
			snapshots.push_back(scene);
			snapshots.push_back(committed);
			for (int i = 0; i < snapshots.size(); i++) {
				Dictionary snapshot = snapshots[i]; // Shared, so this edits the stored snapshot.
				if (snapshot.is_empty()) {
					continue;
				}
				if (p_folder.is_empty()) {
					snapshot.erase("folder");
				} else {
					snapshot["folder"] = p_folder;
				}
			}
		}
		const String error = StudioAreas::set_folder(path, p_folder);
		if (error.is_empty()) {
			moved++;
		} else {
			errors.push_back(error);
		}
	}
	_refresh_scene_list();
	String status = p_folder.is_empty() ? vformat(TTR("Moved %d scene(s) out of their folder."), moved) : vformat(TTR("Moved %d scene(s) to %s."), moved, p_folder);
	if (!errors.is_empty()) {
		status += "\n" + String("\n").join(errors);
	}
	_set_status(status);
}

void StudioStoryPage::_scene_tree_request(const PackedInt32Array &p_indices, int p_id) {
	_scene_menu_action(p_id, p_indices);
}

void StudioStoryPage::_scene_menu_action(int p_id, const PackedInt32Array &p_indices) {
	PackedStringArray paths;
	for (int index : p_indices) {
		if (index >= 0 && index < scene_files.size()) {
			paths.push_back(scene_files[index]);
		}
	}
	if (paths.is_empty()) {
		return;
	}
	switch (p_id) {
		case SCENE_MENU_RENAME:
			area_actions->request_rename(paths[0]);
			break;
		case SCENE_MENU_DUPLICATE:
			for (const String &path : paths) {
				area_actions->duplicate(path); // Each copy is reported and listed.
			}
			break;
		case SCENE_MENU_DELETE:
			area_actions->request_delete(paths);
			break;
	}
}

void StudioStoryPage::_scene_button_pressed(int p_id) {
	const PackedStringArray paths = _get_selected_scene_paths();
	if (paths.is_empty()) {
		_set_status(TTR("Select a scene in the list first."));
		return;
	}
	PackedInt32Array indices;
	for (const String &path : paths) {
		indices.push_back(scene_files.find(path));
	}
	_scene_menu_action(p_id, indices);
}

// After Rename (old -> new), Duplicate ("" -> new) or Delete (old -> "").
void StudioStoryPage::_area_action_done(const String &p_old_path, const String &p_new_path, const String &p_status) {
	if (!p_old_path.is_empty() && scene_open && p_old_path == loaded_path) {
		if (p_new_path.is_empty()) {
			_close_scene();
		} else {
			_open_scene_file(p_new_path); // Renamed: it had no unsaved edits, so reopen it under its new name.
		}
	} else if (p_old_path.is_empty() && !p_new_path.is_empty() && !dirty) {
		_open_scene_file(p_new_path); // Show the new copy.
	}
	_refresh_scene_list();
	if (!p_status.is_empty()) {
		_set_status(p_status);
	}
}

Error StudioStoryPage::write_scene_file(const String &p_path, const Dictionary &p_scene) {
	Dictionary data = p_scene.duplicate(true);
	_normalize_scene(data);
	_strip_unused_conditions(data);
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return err;
	}
	if (!file->store_string(JSON::stringify(data, "\t", false) + "\n")) {
		return ERR_FILE_CANT_WRITE;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
	return OK;
}

// ---------------------------------------------------------------------------
// Filling widgets from data.

void StudioStoryPage::_fill_all() {
	inspector->set_visible(scene_open);
	layers_button->set_disabled(!scene_open);
	if (!scene_open) {
		layers_dialog->hide();
		entity_dialog->hide();
	}
	camera_x = 0;
	current_layer = -1;
	for (int kind = 0; kind < KIND_MAX; kind++) {
		current_entity[kind] = -1;
	}
	if (scene_open) {
		_fill_scene_fields();
		_fill_mood_fields();
		_reload_layer_textures();
		_reload_prop_textures();
		_rebuild_layer_list();
		_select_layer(-1);
		for (int kind = 0; kind < KIND_MAX; kind++) {
			_rebuild_entity_list(kind);
			_select_entity(kind, kind == KIND_SPAWN ? 0 : -1); // The Player is preselected, so a click moves it.
		}
	} else {
		layer_textures.clear();
		prop_textures.clear();
	}
	_update_undo_buttons();
	_update_camera_range();
	canvas->queue_redraw();
}

// After undo / redo: refills everything from `scene` but keeps the camera and the selections.
void StudioStoryPage::_refill_keeping_selection() {
	const int layer = current_layer;
	int entities[KIND_MAX];
	for (int kind = 0; kind < KIND_MAX; kind++) {
		entities[kind] = current_entity[kind];
	}
	_fill_scene_fields();
	_fill_mood_fields();
	_reload_layer_textures();
	_reload_prop_textures();
	_rebuild_layer_list();
	const int layer_count = Array(scene.get("layers", Array())).size();
	_select_layer(layer < layer_count ? layer : layer_count - 1);
	for (int kind = 0; kind < KIND_MAX; kind++) {
		_rebuild_entity_list(kind);
		const int count = _get_entities(kind).size();
		_select_entity(kind, entities[kind] < count ? entities[kind] : count - 1);
	}
	if (entity_dialog->is_visible() && _get_entity(dialog_kind, current_entity[dialog_kind]).is_empty()) {
		entity_dialog->hide(); // The entry it was editing is gone.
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
	player_size_spin->set_value_no_signal(scene["player_scale"]);
	camera_zoom_spin->set_value_no_signal(scene["camera_zoom"]);
	camera_offset_y_spin->set_value_no_signal(scene["camera_offset_y"]);
	music_edit->set_text(scene["music"]);
	updating_fields = false;
	_fill_ambience_fields();
	_fill_atmosphere_fields();
}

// ---------------------------------------------------------------------------
// Ambience Crowd (Stage 4C.5): the pool and Switch dropdowns are rebuilt each time, keeping an ID that's
// no longer there so it isn't lost.

void StudioStoryPage::_fill_ambience_fields() {
	const String pool = _get_string(scene, "ambience_pool");
	const String condition = _get_string(scene, "ambience_switch");
	updating_fields = true;
	ambience_pool_option->clear();
	ambience_pool_option->add_item(TTR("(none)"));
	ambience_pool_option->set_item_metadata(-1, String());
	const PackedStringArray pools = StudioNpc::list_pools();
	for (const String &id : pools) {
		ambience_pool_option->add_item(id);
		ambience_pool_option->set_item_metadata(-1, id);
	}
	if (!pool.is_empty() && !pools.has(pool)) {
		ambience_pool_option->add_item(vformat(TTR("%s (no NPC presets in it)"), pool));
		ambience_pool_option->set_item_metadata(-1, pool);
	}
	ambience_switch_option->clear();
	ambience_switch_option->add_item(TTR("(always)"));
	ambience_switch_option->set_item_metadata(-1, String());
	const PackedStringArray switches = StudioDatabasePage::list_ids(StudioDatabasePage::REG_FLAGS);
	for (const String &id : switches) {
		ambience_switch_option->add_item(id);
		ambience_switch_option->set_item_metadata(-1, id);
	}
	if (!condition.is_empty() && !switches.has(condition)) {
		ambience_switch_option->add_item(vformat(TTR("%s (not in the Database)"), condition));
		ambience_switch_option->set_item_metadata(-1, condition);
	}
	OptionButton *options[] = { ambience_pool_option, ambience_switch_option };
	const String values[] = { pool, condition };
	for (int o = 0; o < 2; o++) {
		int selected = 0;
		for (int item = 0; item < options[o]->get_item_count(); item++) {
			if (String(options[o]->get_item_metadata(item)) == values[o]) {
				selected = item;
			}
		}
		options[o]->select(selected);
	}
	const int legacy_density = CLAMP(_get_int(scene, "ambience_density", DEFAULT_AMBIENCE_DENSITY), 0, MAX_AMBIENCE_DENSITY);
	ambience_density_min_spin->set_value_no_signal(CLAMP(_get_int(scene, "ambience_density_min", legacy_density), 0, MAX_AMBIENCE_DENSITY));
	ambience_density_max_spin->set_value_no_signal(CLAMP(_get_int(scene, "ambience_density_max", legacy_density), 0, MAX_AMBIENCE_DENSITY));
	ambience_spawn_min_spin->set_value_no_signal(CLAMP(_get_float(scene, "ambience_spawn_min", DEFAULT_AMBIENCE_SPAWN_MIN), 0.5, 30.0));
	ambience_spawn_max_spin->set_value_no_signal(CLAMP(_get_float(scene, "ambience_spawn_max", DEFAULT_AMBIENCE_SPAWN_MAX), 0.5, 30.0));
	const String behavior = _get_string(scene, "ambience_behavior");
	int behavior_index = 0;
	for (int b = 0; b < int(std_size(AMBIENCE_BEHAVIORS)); b++) {
		if (behavior == AMBIENCE_BEHAVIORS[b]) {
			behavior_index = b;
		}
	}
	ambience_behavior_option->select(behavior_index);
	ambience_state_option->select(_get_string(scene, "ambience_state") == "off" ? 1 : 0);
	updating_fields = false;
	SpinBox *range_spins[] = { ambience_density_min_spin, ambience_density_max_spin, ambience_spawn_min_spin, ambience_spawn_max_spin };
	for (SpinBox *spin : range_spins) {
		spin->set_editable(!pool.is_empty());
	}
	ambience_behavior_option->set_disabled(pool.is_empty());
	ambience_switch_option->set_disabled(pool.is_empty());
	ambience_state_option->set_disabled(pool.is_empty() || condition.is_empty());
}

void StudioStoryPage::_ambience_changed() {
	if (updating_fields || !scene_open) {
		return;
	}
	const int pool_index = ambience_pool_option->get_selected();
	const String pool = pool_index >= 0 ? String(ambience_pool_option->get_item_metadata(pool_index)) : String();
	if (pool.is_empty()) {
		scene.erase("ambience_pool");
		const char *range_keys[] = { "ambience_density", "ambience_density_min", "ambience_density_max", "ambience_spawn_min", "ambience_spawn_max", "ambience_behavior" };
		for (const char *key : range_keys) {
			scene.erase(key);
		}
		scene.erase("ambience_switch");
		scene.erase("ambience_state");
	} else {
		const int switch_index = ambience_switch_option->get_selected();
		scene["ambience_pool"] = pool;
		scene.erase("ambience_density"); // Older single density: replaced by the range.
		int density_min = int(ambience_density_min_spin->get_value());
		int density_max = int(ambience_density_max_spin->get_value());
		double spawn_min = ambience_spawn_min_spin->get_value();
		double spawn_max = ambience_spawn_max_spin->get_value();
		// Keep min <= max: moving one end past the other drags the other end along.
		const int old_density_min = _get_int(scene, "ambience_density_min", -1);
		const double old_spawn_min = _get_float(scene, "ambience_spawn_min", -1.0);
		if (density_max < density_min) {
			if (density_min != old_density_min) {
				density_max = density_min;
			} else {
				density_min = density_max;
			}
		}
		if (spawn_max < spawn_min) {
			if (!Math::is_equal_approx(spawn_min, old_spawn_min)) {
				spawn_max = spawn_min;
			} else {
				spawn_min = spawn_max;
			}
		}
		scene["ambience_density_min"] = density_min;
		scene["ambience_density_max"] = density_max;
		scene["ambience_spawn_min"] = spawn_min;
		scene["ambience_spawn_max"] = spawn_max;
		const int behavior_index = ambience_behavior_option->get_selected();
		if (behavior_index > 0 && behavior_index < int(std_size(AMBIENCE_BEHAVIORS))) {
			scene["ambience_behavior"] = AMBIENCE_BEHAVIORS[behavior_index];
		} else {
			scene.erase("ambience_behavior");
		}
		scene["ambience_switch"] = switch_index >= 0 ? String(ambience_switch_option->get_item_metadata(switch_index)) : String();
		scene["ambience_state"] = ambience_state_option->get_selected() == 1 ? "off" : "on";
	}
	_fill_ambience_fields(); // Enables the fields that apply.
	_scene_changed();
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

void StudioStoryPage::_reload_prop_textures() {
	npc_presets = StudioNpc::load_presets();
	switch_defaults = StudioPropPages::load_switch_defaults();
	prop_textures.clear();
	const Array props = scene.get("props", Array());
	for (int i = 0; i < props.size(); i++) {
		prop_textures.push_back(_make_prop_texture(props[i]));
	}
}

void StudioStoryPage::_fill_mood_fields() {
	const Dictionary mood = scene["mood"];
	updating_fields = true;
	_rebuild_mood_options(mood["preset"]);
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
		if (i >= entity_widgets[p_kind].size()) {
			break; // Widgets are built from the same spec, so this only guards against a mismatch.
		}
		Control *widget = entity_widgets[p_kind][i];
		if (!widget && field.type != FIELD_DOOR) {
			continue;
		}
		switch (field.type) {
			case FIELD_TEXT:
			case FIELD_TEXTURE:
				if (LineEdit *edit = Object::cast_to<LineEdit>(widget)) {
					edit->set_text(entity[field.key]);
				}
				break;
			case FIELD_DOOR:
				// An older exit's target_scene preselects the Target Area until a Target Door is set.
				door_picker->set_target(door_areas, entity[field.key], _get_string(entity, "id"), loaded_path, _get_string(entity, "target_scene"));
				break;
			case FIELD_INT:
			case FIELD_FLOAT:
				if (SpinBox *spin = Object::cast_to<SpinBox>(widget)) {
					spin->set_value_no_signal(entity[field.key]);
				}
				break;
			case FIELD_BOOL:
				if (CheckBox *check = Object::cast_to<CheckBox>(widget)) {
					check->set_pressed_no_signal(entity[field.key]);
				}
				break;
			case FIELD_ENUM: {
				OptionButton *option = Object::cast_to<OptionButton>(widget);
				if (!option) {
					break;
				}
				const PackedStringArray options = String(field.options).split(",");
				option->select(MAX(0, options.find(entity[field.key])));
			} break;
			case FIELD_COLOR:
				if (ColorPickerButton *picker = Object::cast_to<ColorPickerButton>(widget)) {
					picker->set_pick_color(Color::html(String(entity[field.key])));
				}
				break;
			case FIELD_NPC: {
				// "(none)" first (a static image prop), then the NPC Generator's presets; keep a missing ID.
				OptionButton *option = Object::cast_to<OptionButton>(widget);
				if (!option) {
					break;
				}
				const String current = entity[field.key];
				const PackedStringArray ids = StudioNpc::list_ids();
				option->clear();
				option->add_item(TTR("(none: static image)"));
				option->set_item_metadata(-1, String());
				for (const String &id : ids) {
					option->add_item(id);
					option->set_item_metadata(-1, id);
				}
				if (!current.is_empty() && !ids.has(current)) {
					option->add_item(vformat(TTR("%s (not in the NPC Generator)"), current));
					option->set_item_metadata(-1, current);
				}
				int selected = 0;
				for (int item = 0; item < option->get_item_count(); item++) {
					if (String(option->get_item_metadata(item)) == current) {
						selected = item;
					}
				}
				option->select(selected);
			} break;
			case FIELD_SWITCH: {
				// "(always)" first, then the Database's Switches; keep an ID that isn't there so it isn't lost.
				OptionButton *option = Object::cast_to<OptionButton>(widget);
				if (!option) {
					break;
				}
				const String current = entity[field.key];
				const PackedStringArray switches = StudioDatabasePage::list_ids(StudioDatabasePage::REG_FLAGS);
				option->clear();
				option->add_item(TTR("(always)"));
				option->set_item_metadata(-1, String());
				for (const String &id : switches) {
					option->add_item(id);
					option->set_item_metadata(-1, id);
				}
				if (!current.is_empty() && !switches.has(current)) {
					option->add_item(vformat(TTR("%s (not in the Database)"), current));
					option->set_item_metadata(-1, current);
				}
				int selected = 0;
				for (int item = 0; item < option->get_item_count(); item++) {
					if (String(option->get_item_metadata(item)) == current) {
						selected = item;
					}
				}
				option->select(selected);
			} break;
			case FIELD_CHARACTER: {
				// Rebuild from characters.json each time; keep an ID that's no longer there so it isn't lost.
				OptionButton *option = Object::cast_to<OptionButton>(widget);
				if (!option) {
					break;
				}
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
	if (p_kind == KIND_PROP) {
		_update_prop_rows();
	}
}

// ---------------------------------------------------------------------------
// Prop NPCs and State Pages (Stage 4C.5 Part 3).

// The active page's NPC preset idle frame (facing as the page or prop says), else the static Texture.
Ref<Texture2D> StudioStoryPage::_make_prop_texture(const Dictionary &p_prop) const {
	const Dictionary state = StudioPropPages::resolve(p_prop, switch_defaults);
	const String preset_id = state["npc_preset"];
	if (!preset_id.is_empty()) {
		const String facing = String(state["facing"]).is_empty() ? String("right") : String(state["facing"]);
		const Ref<Texture2D> idle = StudioNpc::make_idle_texture(StudioNpc::find_preset(npc_presets, preset_id), false, facing);
		if (idle.is_valid()) {
			return idle;
		}
	}
	return _load_texture(_get_string(p_prop, "texture"));
}

// Facing and Passable show only with an NPC preset, Texture only without one.
void StudioStoryPage::_update_prop_rows() {
	const Dictionary prop = _get_entity(KIND_PROP, current_entity[KIND_PROP]);
	const bool npc = !_get_string(prop, "npc_preset").is_empty();
	const StoryFieldList list = _get_fields(KIND_PROP);
	for (int i = 0; i < list.count && i < entity_widgets[KIND_PROP].size(); i++) {
		const String key = list.fields[i].key;
		if (key != "facing" && key != "passable" && key != "texture") {
			continue;
		}
		const bool show = key == "texture" ? !npc : npc;
		Node *cell = entity_widgets[KIND_PROP][i];
		while (cell && cell->get_parent() && !Object::cast_to<GridContainer>(cell->get_parent())) {
			cell = cell->get_parent();
		}
		GridContainer *grid = cell ? Object::cast_to<GridContainer>(cell->get_parent()) : nullptr;
		if (!grid) {
			continue;
		}
		Object::cast_to<Control>(cell)->set_visible(show);
		const int index = cell->get_index();
		Control *label = index > 0 ? Object::cast_to<Control>(grid->get_child(index - 1)) : nullptr;
		if (label) {
			label->set_visible(show);
		}
	}
	const Variant pages = prop.get("pages", Array());
	const int count = pages.get_type() == Variant::ARRAY ? Array(pages).size() : 0;
	prop_pages_button->set_text(count == 0 ? TTR("State Pages...") : vformat(TTR("State Pages (%d)..."), count));
}

void StudioStoryPage::_edit_prop_pages() {
	const Dictionary prop = _get_entity(KIND_PROP, current_entity[KIND_PROP]);
	if (prop.is_empty()) {
		return;
	}
	prop_pages_dialog->edit(prop.get("pages", Array()), false, vformat(TTR("State Pages - %s"), _get_string(prop, "id")), callable_mp(this, &StudioStoryPage::_prop_pages_done));
}

void StudioStoryPage::_prop_pages_done(const Array &p_pages) {
	const int index = current_entity[KIND_PROP];
	Dictionary prop = _get_entity(KIND_PROP, index);
	if (!scene_open || prop.is_empty()) {
		return;
	}
	if (p_pages.is_empty()) {
		prop.erase("pages");
	} else {
		prop["pages"] = p_pages;
	}
	if (index < prop_textures.size()) {
		prop_textures.write[index] = _make_prop_texture(prop);
	}
	entity_lists[KIND_PROP]->set_item_text(index, _entity_label(prop, KIND_PROP));
	_update_prop_rows();
	canvas->queue_redraw();
	_scene_changed();
}

// ---------------------------------------------------------------------------
// Stage 4D Part 1: hover nameplates, atmosphere, lights and god rays.

// Where an entity is drawn, in canvas pixels (empty for kinds without nameplates).
Rect2 StudioStoryPage::_get_entity_canvas_rect(int p_kind, int p_index) const {
	const Dictionary entity = _get_entity(p_kind, p_index);
	if (entity.is_empty()) {
		return Rect2();
	}
	const Vector2 position(_get_int(entity, "x", 0), _get_int(entity, "y", 0));
	const real_t scale = canvas->get_size().x / VIEW_WIDTH;
	if (scale <= 0) {
		return Rect2();
	}
	const Vector2 anchor = (position - Vector2(camera_x, 0)) * scale;
	switch (p_kind) {
		case KIND_PROP: {
			const Rect2 rect = _get_prop_rect(p_index);
			return Rect2(rect.position * scale, rect.size * scale);
		}
		case KIND_CHARACTER: {
			const Vector2 size = Vector2(CAST_BOX_WIDTH, CAST_BOX_HEIGHT) * real_t(_get_float(entity, "scale", 1.0)) * scale;
			return Rect2(anchor - Vector2(size.x * 0.5, size.y), size);
		}
		case KIND_EXIT:
		case KIND_TRIGGER: {
			const Vector2 size = Vector2(_get_int(entity, "width", 120), _get_int(entity, "height", 240)) * scale;
			return Rect2(anchor - Vector2(size.x * 0.5, size.y), size);
		}
		case KIND_LIGHT:
		case KIND_RAY: {
			const real_t half = 12 * EDSCALE;
			return Rect2(anchor - Vector2(half, half), Vector2(half, half) * 2);
		}
		default:
			return Rect2();
	}
}

// Cast: the character's Display Name. Props: display_name, else the active State Page's speaker, else
// the NPC preset, else the ID. Doors and triggers: display_name, else the ID.
String StudioStoryPage::_entity_display_name(int p_kind, const Dictionary &p_entity) const {
	const String custom = _get_string(p_entity, "display_name");
	if (p_kind == KIND_CHARACTER) {
		const String id = _get_string(p_entity, "character_id");
		const String name = character_names.get(id, String());
		return name.is_empty() ? id : name;
	}
	if (!custom.is_empty()) {
		return custom;
	}
	if (p_kind == KIND_PROP) {
		const Dictionary state = StudioPropPages::resolve(p_entity, switch_defaults);
		if (!String(state["speaker"]).is_empty()) {
			return state["speaker"];
		}
		if (!String(state["npc_preset"]).is_empty()) {
			return state["npc_preset"];
		}
	}
	return _get_string(p_entity, "id");
}

// The cast member, prop, door or trigger under the mouse (the smallest, when several overlap) gets its
// name next to the cursor. Nothing shows while the mouse is off the canvas or over nothing.
void StudioStoryPage::_draw_nameplates() {
	if (!hover_inside) {
		return;
	}
	const int kinds[] = { KIND_CHARACTER, KIND_PROP, KIND_EXIT, KIND_TRIGGER };
	int hovered_kind = -1;
	int hovered_index = -1;
	real_t hovered_area = 0;
	for (int kind : kinds) {
		const int count = _get_entities(kind).size();
		for (int i = 0; i < count; i++) {
			const Rect2 rect = _get_entity_canvas_rect(kind, i);
			if (rect.has_area() && rect.has_point(hover_point) && (hovered_kind < 0 || rect.get_area() < hovered_area)) {
				hovered_kind = kind;
				hovered_index = i;
				hovered_area = rect.get_area();
			}
		}
	}
	if (hovered_kind >= 0) {
		StudioFx::draw_nameplate(canvas, hover_point, _entity_display_name(hovered_kind, _get_entity(hovered_kind, hovered_index)), 1.0, Rect2(Point2(), canvas->get_size()));
	}
}

// Lights and god rays are drawn per pixel by the shader layers over the canvas (_draw_fx_layer). Here the
// layers are asked to follow the canvas, and with p_markers a small handle and the ID mark each one.
void StudioStoryPage::_draw_lights_and_rays(bool p_markers) {
	if (ray_fx_layer) {
		ray_fx_layer->queue_redraw();
	}
	if (light_fx_layer) {
		light_fx_layer->queue_redraw();
	}
	if (!p_markers) {
		return;
	}
	const Ref<Font> font = canvas->get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = canvas->get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	const int marker_kinds[] = { KIND_LIGHT, KIND_RAY };
	for (int kind : marker_kinds) {
		const Array entities = _get_entities(kind);
		for (int i = 0; i < entities.size(); i++) {
			const Rect2 rect = _get_entity_canvas_rect(kind, i);
			canvas->draw_circle(rect.get_center(), rect.size.x * 0.35, Color(KIND_COLORS[kind], 0.85));
			canvas->draw_arc(rect.get_center(), rect.size.x * 0.5, 0, Math::TAU, 24, Color(0, 0, 0, 0.8), 1.5 * EDSCALE);
			if (kind == KIND_RAY) {
				// A short tick shows which way the ray points.
				const real_t angle = Math::deg_to_rad(real_t(_get_float(entities[i], "angle", 15)));
				canvas->draw_line(rect.get_center(), rect.get_center() + Vector2(-Math::sin(angle), Math::cos(angle)) * rect.size.x * 1.2, KIND_COLORS[kind], 2 * EDSCALE);
			}
			if (font.is_valid()) {
				canvas->draw_string(font, rect.get_end() + Vector2(2, 0) * EDSCALE, _get_string(entities[i], "id"), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, KIND_COLORS[kind]);
			}
		}
	}
}

// One layer draws every god ray, the other every point light, with the Play tab's shaders.
void StudioStoryPage::_draw_fx_layer(bool p_rays) {
	if (!scene_open) {
		return;
	}
	CanvasItem *layer = p_rays ? ray_fx_layer : light_fx_layer;
	const real_t world_scale = (canvas->get_size().x / VIEW_WIDTH);
	const auto to_canvas = [&](const Vector2 &p_world) {
		return (p_world - Vector2(camera_x, 0)) * (canvas->get_size().x / VIEW_WIDTH);
	};
	const Array entities = _get_entities(p_rays ? KIND_RAY : KIND_LIGHT);
	for (int i = 0; i < entities.size(); i++) {
		const Dictionary entity = entities[i];
		const Vector2 at = to_canvas(Vector2(_get_int(entity, "x", 0), _get_int(entity, "y", 0)));
		// Stage 4D Part 2: a light or ray whose Switch condition is off with the Database defaults draws faint.
		const real_t shown = StudioPropPages::switch_matches(switch_defaults, _get_string(entity, "condition_switch"), _get_string(entity, "condition_state") != "off") ? real_t(1) : real_t(0.25);
		if (p_rays) {
			StudioFx::draw_god_ray(layer, at, _get_float(entity, "angle", 15), _get_float(entity, "width", 220) * world_scale, _get_float(entity, "length", 700) * world_scale, StudioFx::get_color(entity, "color", Color(1.0, 0.95, 0.75)), _get_float(entity, "intensity", 0.7) * shown, _get_float(entity, "softness", 1.0), _get_float(entity, "dust", 0.4), _get_float(entity, "shimmer", 0.3));
		} else {
			StudioFx::draw_light(layer, at, _get_float(entity, "radius", 280) * world_scale, StudioFx::get_color(entity, "color", Color(1.0, 0.85, 0.6)), _get_float(entity, "intensity", 1.0) * shown, _get_float(entity, "softness", 1.0), StudioFx::get_light_style(entity));
		}
	}
}

void StudioStoryPage::_fill_atmosphere_fields() {
	const char *keys[] = { "atmo_blur", "atmo_heat", "atmo_grain" };
	updating_fields = true;
	for (int i = 0; i < 3; i++) {
		atmosphere_spins[i]->set_value_no_signal(CLAMP(_get_float(scene, keys[i], 0.0), 0.0, 1.0));
	}
	updating_fields = false;
}

// Blur, Heat Shimmer and Film Grain: kept only while above 0.
void StudioStoryPage::_atmosphere_changed(double p_value) {
	if (updating_fields || !scene_open) {
		return;
	}
	const char *keys[] = { "atmo_blur", "atmo_heat", "atmo_grain" };
	for (int i = 0; i < 3; i++) {
		const double value = atmosphere_spins[i]->get_value();
		if (value > 0) {
			scene[keys[i]] = value;
		} else {
			scene.erase(keys[i]);
		}
	}
	canvas->queue_redraw();
	_scene_changed();
}

void StudioStoryPage::_entity_color_changed(const Color &p_color, int p_kind, int p_field) {
	_set_entity_field(p_kind, p_field, p_color.to_html(false));
}

void StudioStoryPage::_guides_changed() {
	horizon_spin->set_editable(guides_check->is_pressed());
	if (EditorSettings::get_singleton()) {
		EditorSettings::get_singleton()->set_project_metadata("studio_story_guides", "enabled", guides_check->is_pressed());
		EditorSettings::get_singleton()->set_project_metadata("studio_story_guides", "horizon_y", int(horizon_spin->get_value()));
	}
	canvas->queue_redraw();
}

// The Play tab's camera frame (Camera Zoom and Camera Offset Y, centered on this view) with a 90% safe
// area, and a horizon line with perspective lines from its vanishing point. Editor-only.
void StudioStoryPage::_draw_camera_guides(real_t p_scale) {
	if (!guides_check->is_pressed()) {
		return;
	}
	const real_t camera_zoom = CLAMP(real_t(_get_float(scene, "camera_zoom", 1.0)), real_t(MIN_CAMERA_ZOOM), real_t(MAX_CAMERA_ZOOM));
	const Vector2 view = Vector2(VIEW_WIDTH, VIEW_HEIGHT) / camera_zoom;
	const Vector2 center(VIEW_WIDTH * 0.5, VIEW_HEIGHT * 0.5 + _get_int(scene, "camera_offset_y", 0));
	const Rect2 frame(center - view * 0.5, view);
	const Rect2 safe = frame.grow_individual(-view.x * 0.05, -view.y * 0.05, -view.x * 0.05, -view.y * 0.05);
	const Color frame_color(0.35, 0.9, 1.0, 0.9);
	const real_t width = 2 * EDSCALE;
	canvas->draw_rect(Rect2(frame.position * p_scale, frame.size * p_scale), frame_color, false, width);
	const Vector2 corners[] = { safe.position, Vector2(safe.get_end().x, safe.position.y), safe.get_end(), Vector2(safe.position.x, safe.get_end().y) };
	for (int c = 0; c < 4; c++) {
		canvas->draw_dashed_line(corners[c] * p_scale, corners[(c + 1) % 4] * p_scale, Color(frame_color, 0.6), 1 * EDSCALE, 10 * EDSCALE);
	}
	// Rule-of-thirds ticks inside the frame.
	for (int t = 1; t < 3; t++) {
		const real_t x = frame.position.x + frame.size.x * t / 3;
		const real_t y = frame.position.y + frame.size.y * t / 3;
		canvas->draw_line(Vector2(x, frame.position.y) * p_scale, Vector2(x, frame.get_end().y) * p_scale, Color(frame_color, 0.18), 1 * EDSCALE);
		canvas->draw_line(Vector2(frame.position.x, y) * p_scale, Vector2(frame.get_end().x, y) * p_scale, Color(frame_color, 0.18), 1 * EDSCALE);
	}
	const Ref<Font> font = canvas->get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = canvas->get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	if (font.is_valid()) {
		canvas->draw_string(font, frame.position * p_scale + Vector2(4, font_size + 2) * EDSCALE, vformat(TTR("Play camera %.2fx (dashed: 90%% safe area)"), camera_zoom), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, frame_color);
	}

	// Horizon and perspective: lines from the vanishing point down through the floor line.
	const real_t horizon = horizon_spin->get_value();
	const Color horizon_color(1.0, 0.45, 0.85, 0.85);
	canvas->draw_line(Vector2(0, horizon) * p_scale, Vector2(VIEW_WIDTH, horizon) * p_scale, horizon_color, width);
	const Vector2 vanishing(VIEW_WIDTH * 0.5, horizon);
	for (int i = -4; i <= 8; i++) {
		const Vector2 bottom(VIEW_WIDTH * real_t(i) / 4, VIEW_HEIGHT);
		canvas->draw_line(vanishing * p_scale, bottom * p_scale, Color(horizon_color, 0.3), 1 * EDSCALE);
	}
	canvas->draw_circle(vanishing * p_scale, 4 * EDSCALE, horizon_color);
	if (font.is_valid()) {
		canvas->draw_string(font, Vector2(4 * EDSCALE, horizon * p_scale - 4 * EDSCALE), TTR("Horizon"), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, horizon_color);
	}
}

// ---------------------------------------------------------------------------
// Undo / redo: 30 whole-scene snapshots (Ctrl+Z, Ctrl+Y or Ctrl+Shift+Z).

void StudioStoryPage::_reset_undo() {
	undo_stack.clear();
	redo_stack.clear();
	committed = scene_open ? scene.duplicate(true) : Dictionary();
	last_change_source = ObjectID();
	_update_undo_buttons();
}

void StudioStoryPage::_undo() {
	if (!scene_open || undo_stack.is_empty()) {
		return;
	}
	redo_stack.push_back(scene.duplicate(true));
	scene = undo_stack[undo_stack.size() - 1].duplicate(true); // A copy, so later edits leave the stack alone.
	undo_stack.remove_at(undo_stack.size() - 1);
	committed = scene.duplicate(true);
	last_change_source = ObjectID(); // The next edit starts a new step.
	_refill_keeping_selection();
	_set_dirty(true);
	_update_undo_buttons();
}

void StudioStoryPage::_redo() {
	if (!scene_open || redo_stack.is_empty()) {
		return;
	}
	undo_stack.push_back(scene.duplicate(true));
	scene = redo_stack[redo_stack.size() - 1].duplicate(true);
	redo_stack.remove_at(redo_stack.size() - 1);
	committed = scene.duplicate(true);
	last_change_source = ObjectID();
	_refill_keeping_selection();
	_set_dirty(true);
	_update_undo_buttons();
}

void StudioStoryPage::_update_undo_buttons() {
	undo_button->set_disabled(!scene_open || undo_stack.is_empty());
	redo_button->set_disabled(!scene_open || redo_stack.is_empty());
}

// ---------------------------------------------------------------------------
// Scene and audio fields.

void StudioStoryPage::_id_changed(const String &p_text) {
	if (updating_fields || !scene_open) {
		return;
	}
	scene["id"] = p_text.strip_edges();
	_scene_changed();
}

void StudioStoryPage::_title_changed(const String &p_text) {
	if (updating_fields || !scene_open) {
		return;
	}
	scene["title"] = p_text.strip_edges();
	_scene_changed();
}

void StudioStoryPage::_music_changed(const String &p_text) {
	if (updating_fields || !scene_open) {
		return;
	}
	scene["music"] = p_text.strip_edges(); // Empty keeps the previous scene's music playing.
	_scene_changed();
}

void StudioStoryPage::_scene_value_changed(double p_value) {
	if (updating_fields || !scene_open) {
		return;
	}
	scene["chapter"] = int(chapter_spin->get_value());
	scene["width"] = int(width_spin->get_value());
	scene["floor_y"] = int(floor_spin->get_value());
	scene["player_scale"] = player_size_spin->get_value(); // Player Size: the player only, never the cast.
	scene["camera_zoom"] = camera_zoom_spin->get_value();
	scene["camera_offset_y"] = int(camera_offset_y_spin->get_value());
	_update_camera_range();
	canvas->queue_redraw();
	_scene_changed();
}

void StudioStoryPage::_camera_changed(double p_value) {
	camera_x = p_value;
	_update_camera_range();
	canvas->queue_redraw();
}

// ---------------------------------------------------------------------------
// Layers popup. Index 0 is drawn first (furthest back).

void StudioStoryPage::_open_layers_popup() {
	if (!scene_open) {
		return;
	}
	_rebuild_layer_list();
	_select_layer(current_layer);
	layers_dialog->set_title(vformat(TTR("Layers - %s"), String(scene["id"])));
	if (!layers_dialog->is_visible()) {
		layers_dialog->popup_centered_clamped(Size2(460, 560) * EDSCALE, 0.8);
	}
}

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
	_scene_changed();
}

void StudioStoryPage::_remove_layer_pressed() {
	const Dictionary layer = _get_current_layer();
	if (layer.is_empty()) {
		return;
	}
	_popup_delete(DELETE_LAYER, vformat(TTR("Remove the layer \"%s\"? Its image file isn't deleted."), _layer_label(current_layer, layer)));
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
	_scene_changed();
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
	_scene_changed();
}

void StudioStoryPage::_layer_name_changed(const String &p_text) {
	Dictionary layer = _get_current_layer();
	if (updating_fields || layer.is_empty()) {
		return;
	}
	layer["name"] = p_text.strip_edges();
	layer_list->set_item_text(current_layer, _layer_label(current_layer, layer));
	_scene_changed();
}

void StudioStoryPage::_layer_texture_changed(const String &p_text) {
	Dictionary layer = _get_current_layer();
	if (updating_fields || layer.is_empty()) {
		return;
	}
	layer["texture"] = p_text.strip_edges();
	layer_textures.write[current_layer] = _load_texture(layer["texture"]);
	canvas->queue_redraw();
	_scene_changed();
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
	_scene_changed();
}

void StudioStoryPage::_layer_front_toggled(bool p_pressed) {
	Dictionary layer = _get_current_layer();
	if (updating_fields || layer.is_empty()) {
		return;
	}
	layer["in_front"] = p_pressed;
	layer_list->set_item_text(current_layer, _layer_label(current_layer, layer));
	canvas->queue_redraw();
	_scene_changed();
}

// ---------------------------------------------------------------------------
// Mood. Choosing a preset sets every effect; each effect can then be adjusted.

// Built-in and custom presets from the Database. A preset the scene names that no longer exists is
// listed as missing, so its name isn't lost.
void StudioStoryPage::_rebuild_mood_options(const String &p_current) {
	mood_option->clear();
	int selected = -1;
	for (int i = 0; i < mood_presets.size(); i++) {
		const String id = _get_string(mood_presets[i], "id");
		mood_option->add_item(_mood_preset_label(id));
		mood_option->set_item_metadata(-1, i);
		if (id == p_current) {
			selected = mood_option->get_item_count() - 1;
		}
	}
	if (selected < 0 && !p_current.is_empty()) {
		mood_option->add_item(vformat(TTR("%s (missing from the Database)"), p_current));
		mood_option->set_item_metadata(-1, -1);
		selected = mood_option->get_item_count() - 1;
	}
	mood_option->select(MAX(0, selected));
}

void StudioStoryPage::_mood_preset_selected(int p_index) {
	const int preset = (p_index >= 0 && p_index < mood_option->get_item_count()) ? int(mood_option->get_item_metadata(p_index)) : -1;
	if (updating_fields || !scene_open || preset < 0 || preset >= mood_presets.size()) {
		return;
	}
	scene["mood"] = _make_mood(mood_presets[preset]);
	_fill_mood_fields();
	canvas->queue_redraw();
	_scene_changed();
}

void StudioStoryPage::_mood_effect_toggled(bool p_pressed, int p_effect) {
	if (updating_fields || !scene_open) {
		return;
	}
	Dictionary effect = Dictionary(scene["mood"])[MOOD_EFFECTS[p_effect]];
	effect["enabled"] = p_pressed;
	_scene_changed();
}

void StudioStoryPage::_mood_amount_changed(double p_value, int p_effect) {
	if (updating_fields || !scene_open) {
		return;
	}
	Dictionary effect = Dictionary(scene["mood"])[MOOD_EFFECTS[p_effect]];
	effect["amount"] = p_value;
	_scene_changed();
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
	if (!scene_open || p_kind == KIND_SPAWN) {
		return; // The Player is the only spawn, so there's nothing to insert.
	}
	Array entities = _get_entities(p_kind);
	Dictionary entity;
	_normalize_entity(entity, p_kind, _get_floor_y());

	// New items appear in the middle of the current view, on the floor.
	entity["x"] = CLAMP(int(camera_x) + VIEW_WIDTH / 2, 0, _get_width());
	entity["y"] = p_kind == KIND_LIGHT ? MAX(0, _get_floor_y() - 320) : (p_kind == KIND_RAY ? 0 : _get_floor_y());
	if (p_kind == KIND_CHARACTER) {
		entity["character_id"] = character_ids.is_empty() ? String() : character_ids[0];
	} else {
		// Doors get <installment>_ch<NN>_door_<scene slug>_<n>, unique across every scene and map.
		const String scene_id = _get_string(scene, "id");
		const int slug_at = scene_id.find("_scene_");
		const String slug = slug_at >= 0 ? scene_id.substr(slug_at + 7) : scene_id;
		const String door_prefix = vformat("%s_ch%s_door_%s", installment_id.is_empty() ? String("story") : installment_id, String::num_int64(int(scene["chapter"])).pad_zeros(2), slug);
		const Array areas = p_kind == KIND_EXIT ? StudioDoors::list_areas(loaded_path, "scene", scene) : Array();
		String id;
		for (int n = 1;; n++) {
			id = p_kind == KIND_EXIT ? vformat("%s_%d", door_prefix, n) : vformat("%s_%d", KIND_ID_PREFIXES[p_kind], n);
			bool used = p_kind == KIND_EXIT && StudioDoors::find_area_of_door(areas, id) >= 0;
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
	if (p_kind == KIND_PROP) {
		prop_textures.push_back(Ref<Texture2D>());
	}
	_rebuild_entity_list(p_kind);
	_select_entity(p_kind, entities.size() - 1);
	_scene_changed();
}

// Area music from Database > Music (Stage 4D Part 2). Item metadata: the track's path.
void StudioStoryPage::_fill_music_picker() {
	music_pick_option->clear();
	music_pick_option->add_item(TTR("Database..."));
	music_pick_option->set_item_metadata(0, String());
	const Array tracks = StudioDatabasePage::list_entries(StudioDatabasePage::REG_MUSIC);
	for (int i = 0; i < tracks.size(); i++) {
		const Dictionary track = tracks[i];
		const String name = _get_string(track, "name");
		music_pick_option->add_item(name.is_empty() ? _get_string(track, "id") : vformat("%s  (%s)", name, _get_string(track, "id")));
		music_pick_option->set_item_metadata(-1, _get_string(track, "path"));
	}
	if (tracks.is_empty()) {
		music_pick_option->add_item(TTR("(no Music in the Database yet)"));
		music_pick_option->set_item_disabled(1, true);
	}
	music_pick_option->select(0);
}

void StudioStoryPage::_music_picked(int p_index) {
	const String path = p_index > 0 ? String(music_pick_option->get_item_metadata(p_index)) : String();
	music_pick_option->select(0);
	if (path.is_empty()) {
		return;
	}
	music_edit->set_text(path);
	_music_changed(path);
}

// Prop Library (Stage 4D Part 2): lists Database > Prop Library under the button.
void StudioStoryPage::_open_prop_library() {
	if (!scene_open || !library_menu) {
		return;
	}
	library_props = StudioDatabasePage::list_entries(StudioDatabasePage::REG_PROPS);
	library_menu->clear();
	for (int i = 0; i < library_props.size(); i++) {
		const Dictionary entry = library_props[i];
		const String name = _get_string(entry, "name");
		library_menu->add_item(name.is_empty() ? _get_string(entry, "id") : vformat("%s  (%s)", name, _get_string(entry, "id")), i);
	}
	if (library_props.is_empty()) {
		library_menu->add_item(TTR("(The Prop Library is empty. Add presets in Database > Prop Library.)"), -1);
		library_menu->set_item_disabled(0, true);
	}
	library_menu->set_position(library_button->get_screen_position() + Vector2(0, library_button->get_size().y));
	library_menu->reset_size();
	library_menu->popup();
}

// Inserts a prop like Insert + does, then copies the preset's prop fields onto it.
void StudioStoryPage::_library_prop_picked(int p_id) {
	if (!scene_open || p_id < 0 || p_id >= library_props.size()) {
		return;
	}
	const Dictionary preset = library_props[p_id];
	_add_entity(KIND_PROP);
	const int index = current_entity[KIND_PROP];
	Dictionary entity = _get_entity(KIND_PROP, index);
	if (entity.is_empty()) {
		return;
	}
	const char *copied[] = { "texture", "display_name", "npc_preset", "scale", "passable" };
	for (const char *key : copied) {
		const Variant value = preset.get(key, Variant());
		if (value.get_type() == Variant::NIL || (value.get_type() == Variant::STRING && String(value).is_empty())) {
			continue;
		}
		entity[key] = value;
	}
	entity["library_id"] = _get_string(preset, "id"); // Where it came from (Problem Checker, Search).
	if (index >= 0 && index < prop_textures.size()) {
		prop_textures.write[index] = _make_prop_texture(entity);
	}
	_rebuild_entity_list(KIND_PROP);
	_select_entity(KIND_PROP, index);
	canvas->queue_redraw();
	_scene_changed();
	_set_status(vformat(TTR("Placed %s from the Prop Library."), _get_string(preset, "id")));
}

// Delete key, or Delete in the entry's popup: asks first. The Player can't be deleted.
void StudioStoryPage::_request_remove_entity(int p_kind) {
	if (p_kind == KIND_SPAWN) {
		_set_status(TTR("The Player start can't be deleted. Click the preview to move it."));
		return;
	}
	const int index = current_entity[p_kind];
	if (_get_entity(p_kind, index).is_empty()) {
		return;
	}
	delete_kind = p_kind;
	_popup_delete(DELETE_ENTITY, vformat(TTR("Delete %s \"%s\"?"), TTRGET(KIND_TITLES[p_kind]), entity_lists[p_kind]->get_item_text(index)));
}

void StudioStoryPage::_remove_entity(int p_kind) {
	Array entities = _get_entities(p_kind);
	const int index = current_entity[p_kind];
	if (p_kind == KIND_SPAWN || index < 0 || index >= entities.size()) {
		return;
	}
	entities.remove_at(index);
	if (p_kind == KIND_PROP && index < prop_textures.size()) {
		prop_textures.remove_at(index);
	}
	_rebuild_entity_list(p_kind);
	_select_entity(p_kind, MIN(index, entities.size() - 1));
	canvas->queue_redraw();
	_scene_changed();
}

void StudioStoryPage::_set_entity_field(int p_kind, int p_field, const Variant &p_value) {
	Dictionary entity = _get_entity(p_kind, current_entity[p_kind]);
	if (updating_fields || entity.is_empty()) {
		return;
	}
	const String key = _get_fields(p_kind).fields[p_field].key;
	entity[key] = p_value;
	if (p_kind == KIND_PROP && current_entity[p_kind] < prop_textures.size()) {
		prop_textures.write[current_entity[p_kind]] = _make_prop_texture(entity); // Texture, NPC Preset or Facing.
	}
	if (p_kind == KIND_PROP && key == "npc_preset") {
		_update_prop_rows();
	}
	entity_lists[p_kind]->set_item_text(current_entity[p_kind], _entity_label(entity, p_kind));
	canvas->queue_redraw();
	_scene_changed();
}

void StudioStoryPage::_entity_text_changed(const String &p_text, int p_kind, int p_field) {
	_set_entity_field(p_kind, p_field, p_text.strip_edges());
}

void StudioStoryPage::_entity_value_changed(double p_value, int p_kind, int p_field) {
	const bool is_float = _get_fields(p_kind).fields[p_field].type == FIELD_FLOAT;
	_set_entity_field(p_kind, p_field, is_float ? Variant(p_value) : Variant(int(p_value)));
}

void StudioStoryPage::_entity_toggled(bool p_pressed, int p_kind, int p_field) {
	_set_entity_field(p_kind, p_field, p_pressed);
}

void StudioStoryPage::_entity_option_selected(int p_index, int p_kind, int p_field) {
	const StoryFieldSpec &field = _get_fields(p_kind).fields[p_field];
	if (field.type == FIELD_CHARACTER || field.type == FIELD_SWITCH || field.type == FIELD_NPC) {
		OptionButton *option = p_field < entity_widgets[p_kind].size() ? Object::cast_to<OptionButton>(entity_widgets[p_kind][p_field]) : nullptr;
		if (!option) {
			return;
		}
		_set_entity_field(p_kind, p_field, String(option->get_item_metadata(p_index)));
	} else {
		_set_entity_field(p_kind, p_field, String(field.options).split(",")[p_index]);
	}
}

// Double-click: edit that entry in a popup. Changes apply live; OK just closes.
void StudioStoryPage::_entity_activated(int p_index, int p_kind) {
	_select_entity(p_kind, p_index);
	if (_get_entity(p_kind, p_index).is_empty()) {
		return;
	}
	dialog_kind = p_kind;
	if (p_kind == KIND_EXIT) {
		door_areas = StudioDoors::list_areas(loaded_path, "scene", scene); // Fresh, for the Target pickers.
		_fill_entity_fields(KIND_EXIT);
	}
	for (int kind = 0; kind < KIND_MAX; kind++) {
		entity_field_boxes[kind]->set_visible(kind == p_kind);
	}
	entity_delete_button->set_visible(p_kind != KIND_SPAWN); // The Player can't be deleted.
	entity_dialog->set_title(p_kind == KIND_SPAWN ? TTR("Edit Player") : vformat(TTR("Edit %s - %s"), TTRGET(KIND_TITLES[p_kind]), entity_lists[p_kind]->get_item_text(p_index)));
	entity_dialog->reset_size();
	entity_dialog->popup_centered(Size2(440, 0) * EDSCALE);
}

void StudioStoryPage::_entity_dialog_action(const StringName &p_action) {
	if (p_action == SNAME("delete")) {
		_request_remove_entity(dialog_kind);
	}
}

// Delete asks before removing the selected entry. It does nothing on the Player.
void StudioStoryPage::_entity_list_gui_input(const Ref<InputEvent> &p_event, int p_kind) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->get_keycode() == Key::KEY_DELETE && current_entity[p_kind] >= 0 && p_kind != KIND_SPAWN) {
		_request_remove_entity(p_kind);
		entity_lists[p_kind]->accept_event();
	}
}

// Shows the delete confirmation over whichever window is open, so it never fails to appear.
void StudioStoryPage::_popup_delete(DeleteTarget p_target, const String &p_text) {
	delete_target = p_target;
	ConfirmationDialog *dialog = delete_dialog;
	if (entity_dialog->is_visible()) {
		dialog = entity_delete_dialog;
	} else if (layers_dialog->is_visible()) {
		dialog = layer_delete_dialog;
	}
	dialog->set_text(p_text);
	dialog->popup_centered();
}

void StudioStoryPage::_delete_confirmed() {
	const DeleteTarget target = delete_target;
	delete_target = DELETE_NONE;
	if (target == DELETE_ENTITY) {
		entity_dialog->hide();
		_remove_entity(delete_kind);
	} else if (target == DELETE_LAYER) {
		_remove_layer();
	}
}

// Target Door picked in the Exit popup. Linking a door retires the exit's older target fields.
void StudioStoryPage::_door_target_changed(const String &p_door_id) {
	Dictionary exit = _get_entity(KIND_EXIT, current_entity[KIND_EXIT]);
	if (exit.is_empty()) {
		return;
	}
	exit["target_door"] = p_door_id;
	if (!p_door_id.is_empty()) {
		exit.erase("target_scene");
		exit.erase("target_spawn");
	}
	entity_lists[KIND_EXIT]->set_item_text(current_entity[KIND_EXIT], _entity_label(exit, KIND_EXIT));
	canvas->queue_redraw();
	_scene_changed();
}

// Create Return Door: adds p_new_id to p_area at its Player start, leading back to this exit, links this
// exit to it, and saves that area (or, for this same scene, adds it here as an unsaved edit).
void StudioStoryPage::_create_return_door(const Dictionary &p_area, const String &p_new_id) {
	Dictionary exit = _get_entity(KIND_EXIT, current_entity[KIND_EXIT]);
	const String own_id = _get_string(exit, "id");
	if (exit.is_empty() || !_is_valid_id(own_id)) {
		EditorNode::get_singleton()->show_warning(TTR("Give this door a valid ID first."));
		return;
	}
	if (!_is_valid_id(p_new_id)) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("\"%s\" isn't a valid Door ID. Use lowercase letters, digits and _, and don't start with a digit."), p_new_id));
		return;
	}
	door_areas = StudioDoors::list_areas(loaded_path, "scene", scene);
	if (StudioDoors::find_area_of_door(door_areas, p_new_id) >= 0) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("The Door ID \"%s\" is already used. Choose another."), p_new_id));
		return;
	}
	const String area_path = p_area.get("path", String());
	const bool same_scene = area_path == loaded_path && String(p_area.get("kind", "")) == "scene";
	const Dictionary start = p_area.get("start", Dictionary());
	Dictionary door;
	door["id"] = p_new_id;
	if (String(p_area.get("kind", "")) == "map") {
		door["x"] = _get_int(start, "x", 0); // Tiles.
		door["y"] = _get_int(start, "y", 0);
		door["width"] = 1;
		door["height"] = 1;
	} else {
		door["type"] = "door";
		door["x"] = _get_int(start, "x", DEFAULT_START_X);
		door["y"] = _get_int(start, "y", DEFAULT_FLOOR_Y);
		door["width"] = 120;
		door["height"] = 240;
	}
	door["target_door"] = own_id;
	door["locked_message"] = "";
	door["transition"] = "fade";
	door["transition_video"] = "";

	if (same_scene) {
		Array exits = _get_entities(KIND_EXIT);
		_normalize_entity(door, KIND_EXIT, _get_floor_y());
		exits.push_back(door);
	} else {
		if (area_path.is_empty()) {
			EditorNode::get_singleton()->show_warning(TTR("Save the target area first."));
			return;
		}
		if (area_unsaved_callback.is_valid() && bool(area_unsaved_callback.call(area_path))) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("%s is open with unsaved edits on another tab. Save or discard them there first."), area_path), TTR("Return Door Not Created"));
			return;
		}
		const String error = StudioDoors::add_door_to_file(area_path, door);
		if (!error.is_empty()) {
			EditorNode::get_singleton()->show_warning(error, TTR("Return Door Not Created"));
			return;
		}
	}
	exit["target_door"] = p_new_id;
	exit.erase("target_scene");
	exit.erase("target_spawn");
	door_areas = StudioDoors::list_areas(loaded_path, "scene", scene);
	const int exit_index = current_entity[KIND_EXIT];
	_rebuild_entity_list(KIND_EXIT);
	_select_entity(KIND_EXIT, exit_index);
	_scene_changed();
	_set_status(same_scene ? vformat(TTR("Added the return door %s to this scene and linked both doors. Save the scene to keep them."), p_new_id) : vformat(TTR("Created %s in %s and linked both doors. Save this scene to keep this door's link."), p_new_id, area_path));
}

// ---------------------------------------------------------------------------
// Files.

// Edit Event: shows the trigger's event on the Events tab, or prepares a new one. An empty event_id gets
// <installment>_ch<NN>_evt_<scene slug>_<trigger id>, which marks the scene unsaved. An older trigger's
// dialogue_id is passed along, so a new event starts with a Text command for it.
void StudioStoryPage::_edit_trigger_event() {
	Dictionary trigger = _get_entity(KIND_TRIGGER, current_entity[KIND_TRIGGER]);
	if (!scene_open || trigger.is_empty()) {
		return;
	}
	entity_dialog->hide();
	String event_id = _get_string(trigger, "event_id");
	if (event_id.is_empty()) {
		const String chapter = String::num_int64(int(scene["chapter"])).pad_zeros(2);
		const String scene_id = _get_string(scene, "id");
		const int slug_at = scene_id.find("_scene_");
		const String slug = slug_at >= 0 ? scene_id.substr(slug_at + 7) : scene_id;
		event_id = vformat("%s_ch%s_evt_%s_%s", installment_id.is_empty() ? String("story") : installment_id, chapter, slug, _get_string(trigger, "id"));
		trigger["event_id"] = event_id;
		_fill_entity_fields(KIND_TRIGGER);
		entity_lists[KIND_TRIGGER]->set_item_text(current_entity[KIND_TRIGGER], _entity_label(trigger, KIND_TRIGGER));
		_scene_changed();
		_set_status(vformat(TTR("Linked the trigger to the event %s. Save the scene to keep the link."), event_id));
	}
	if (edit_event_callback.is_valid()) {
		edit_event_callback.call(event_id, _get_string(trigger, "dialogue_id"));
	}
}

void StudioStoryPage::set_open_prop_callback(const Callable &p_callback) {
	editor_3d->set_open_prop_callback(p_callback);
}

void StudioStoryPage::set_edit_event_callback(const Callable &p_callback) {
	edit_event_callback = p_callback;
	editor_3d->set_edit_event_callback(p_callback); // The 3D event picker's Open in Events.
}

void StudioStoryPage::set_area_unsaved_callback(const Callable &p_callback) {
	area_unsaved_callback = p_callback;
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
		// Layer and prop images are browsed from inside their popups, so each popup has its own file dialog.
		EditorFileDialog *dialog = browse_target == BROWSE_LAYER_TEXTURE ? layer_file_dialog : prop_file_dialog;
		current = browse_target == BROWSE_LAYER_TEXTURE ? layer_texture_edit->get_text().strip_edges() : _get_string(_get_entity(KIND_PROP, current_entity[KIND_PROP]), "texture");
		dialog->set_current_dir("res://backgrounds");
		if (!current.is_empty()) {
			dialog->set_current_path(current);
		}
		dialog->popup_file_dialog();
		return;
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
	} else if (browse_target == BROWSE_LAYER_TEXTURE) {
		layer_texture_edit->set_text(p_path);
		_layer_texture_changed(p_path);
	} else {
		const StoryFieldList list = _get_fields(KIND_PROP);
		for (int i = 0; i < list.count; i++) {
			if (list.fields[i].type == FIELD_TEXTURE) {
				Object::cast_to<LineEdit>(entity_widgets[KIND_PROP][i])->set_text(p_path);
				_set_entity_field(KIND_PROP, i, p_path);
			}
		}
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

// Where prop p_index is drawn, in scene pixels (camera applied): its image, scaled, standing on (x, y).
Rect2 StudioStoryPage::_get_prop_rect(int p_index) const {
	const Dictionary prop = Array(scene.get("props", Array())).get(p_index);
	const Size2 size = (p_index < prop_textures.size() && prop_textures[p_index].is_valid()) ? prop_textures[p_index]->get_size() * real_t(_get_float(prop, "scale", 1.0)) : Size2(64, 64);
	const Vector2 bottom_center(_get_int(prop, "x", 0) - camera_x, _get_int(prop, "y", 0));
	return Rect2(bottom_center - Vector2(size.x * 0.5, size.y), size);
}

void StudioStoryPage::_draw_props(bool p_in_front, real_t p_scale) {
	const Array props = scene.get("props", Array());
	for (int i = 0; i < props.size(); i++) {
		const Dictionary prop = props[i];
		if (_get_bool(prop, "in_front", false) != p_in_front) {
			continue;
		}
		const Rect2 rect = _get_prop_rect(i);
		const Rect2 dest(rect.position * p_scale, rect.size * p_scale);
		if (i < prop_textures.size() && prop_textures[i].is_valid()) {
			// The active State Page (by the Switches' defaults): NPC sprites face right and mirror for left,
			// and a hidden prop is drawn faint so it can still be placed.
			const Dictionary state = StudioPropPages::resolve(prop, switch_defaults);
			Rect2 drawn = dest;
			if (!String(state["npc_preset"]).is_empty() && String(state["facing"]) == "left") {
				drawn.size.x = -drawn.size.x; // Mirrored over the same span, as in the Play tab.
			}
			canvas->draw_texture_rect(prop_textures[i], drawn, false, Color(1, 1, 1, bool(state["visible"]) ? 1.0 : 0.35));
		} else {
			canvas->draw_rect(dest, KIND_COLORS[KIND_PROP], false, 2 * EDSCALE); // No image yet.
		}
	}
}

void StudioStoryPage::_canvas_draw() {
	const Size2 size = canvas->get_size();
	canvas->draw_rect(Rect2(Point2(), size), Color(0.08, 0.08, 0.1));
	// Blur / Heat Shimmer / Film Grain preview (Stage 4D), drawn by the overlay over this canvas.
	StudioFx::set_atmosphere(atmosphere_overlay, scene_open ? _get_float(scene, "atmo_blur", 0) : 0, scene_open ? _get_float(scene, "atmo_heat", 0) : 0, scene_open ? _get_float(scene, "atmo_grain", 0) : 0);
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
	const auto box = [&](const Dictionary &p_entity, real_t p_width, real_t p_height) {
		const Vector2 bottom_center = (Vector2(_get_int(p_entity, "x", 0), _get_int(p_entity, "y", 0)) - camera) * scale;
		return Rect2(bottom_center - Vector2(p_width * 0.5, p_height) * scale, Vector2(p_width, p_height) * scale);
	};
	const real_t outline = 2 * EDSCALE;

	// 1. Layers and props behind the player, 2. placed characters and the Player, 3. layers and props in front.
	_draw_layers(false, scale);
	_draw_props(false, scale);
	// Placed cast stand on their (x, y) at their own scale only; Player Size scales just the Player.
	const auto cast_size = [&](const Dictionary &p_member) {
		return Vector2(CAST_BOX_WIDTH, CAST_BOX_HEIGHT) * real_t(_get_float(p_member, "scale", 1.0));
	};
	const Vector2 player_box = Vector2(CAST_BOX_WIDTH, CAST_BOX_HEIGHT) * real_t(_get_float(scene, "player_scale", 1.0));
	const Array cast = _get_entities(KIND_CHARACTER);
	for (int i = 0; i < cast.size(); i++) {
		const Vector2 cast_box = cast_size(cast[i]);
		const Rect2 rect = box(cast[i], cast_box.x, cast_box.y);
		canvas->draw_rect(rect, Color(KIND_COLORS[KIND_CHARACTER], 0.35));
		canvas->draw_rect(rect, KIND_COLORS[KIND_CHARACTER], false, outline);
		draw_label(rect.position + Vector2(0, -4 * EDSCALE), _get_string(cast[i], "character_id"), KIND_COLORS[KIND_CHARACTER]);
	}
	// The Player marker: a green box at Player Size on the start point.
	const Dictionary start = scene.get("start", Dictionary());
	if (!start.is_empty()) {
		const Rect2 rect = box(start, player_box.x, player_box.y);
		canvas->draw_rect(rect, Color(KIND_COLORS[KIND_SPAWN], 0.3));
		canvas->draw_rect(rect, KIND_COLORS[KIND_SPAWN], false, outline);
		canvas->draw_circle(Vector2(rect.get_center().x, rect.get_end().y), 6 * EDSCALE, KIND_COLORS[KIND_SPAWN]);
		draw_label(rect.position + Vector2(0, -4 * EDSCALE), TTR("Player"), KIND_COLORS[KIND_SPAWN]);
	}
	_draw_layers(true, scale);
	_draw_props(true, scale);
	_draw_lights_and_rays(true); // Stage 4D: light glows and god rays, with their handles.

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
			rect = box(selected, player_box.x, player_box.y);
		} else if (active_kind == KIND_PROP) {
			const Rect2 prop_rect = _get_prop_rect(current_entity[KIND_PROP]);
			rect = Rect2(prop_rect.position * scale, prop_rect.size * scale);
		} else if (active_kind == KIND_CHARACTER) {
			const Vector2 cast_box = cast_size(selected);
			rect = box(selected, cast_box.x, cast_box.y);
		} else if (active_kind == KIND_LIGHT || active_kind == KIND_RAY) {
			rect = _get_entity_canvas_rect(active_kind, current_entity[active_kind]);
		} else {
			rect = box(selected, _get_int(selected, "width", 120), _get_int(selected, "height", 240));
		}
		canvas->draw_rect(rect.grow(3 * EDSCALE), Color(1, 1, 1), false, outline);
	}

	// 6. Camera guides and hover nameplates (Stage 4D), over everything.
	_draw_camera_guides(scale);
	_draw_nameplates();
}

void StudioStoryPage::_canvas_gui_input(const Ref<InputEvent> &p_event) {
	if (!scene_open) {
		return;
	}
	// Ctrl+Z undo, Ctrl+Y / Ctrl+Shift+Z redo (the preview takes focus when clicked).
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->is_command_or_control_pressed()) {
		if (key->get_keycode() == Key::Z && !key->is_shift_pressed()) {
			_undo();
			canvas->accept_event();
		} else if (key->get_keycode() == Key::Y || (key->get_keycode() == Key::Z && key->is_shift_pressed())) {
			_redo();
			canvas->accept_event();
		}
		return;
	}
	const Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_null()) {
		return;
	}
	// Hover nameplates (Stage 4D) follow the mouse.
	hover_point = mouse->get_position();
	hover_inside = true;
	const Ref<InputEventMouseMotion> hover_motion = p_event;
	if (hover_motion.is_valid()) {
		canvas->queue_redraw();
	}
	const Vector2 point = _canvas_to_scene(mouse->get_position());
	const Vector2i scene_point(CLAMP(int(Math::round(point.x)), 0, _get_width()), CLAMP(int(Math::round(point.y)), 0, VIEW_HEIGHT));
	readout_label->set_text(vformat(TTR("Cursor: (%d, %d)"), scene_point.x, scene_point.y));

	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MouseButton::RIGHT) {
		canvas->accept_event();
		_open_canvas_menu(mb->get_position(), canvas->get_screen_position() + mb->get_position());
		return;
	}
	if (mb.is_null() || !mb->is_pressed() || mb->get_button_index() != MouseButton::LEFT) {
		return;
	}
	canvas->accept_event();
	canvas->grab_focus(); // So Ctrl+Z / Ctrl+Y reach the page before the editor's own shortcuts.

	if (click_target == CLICK_LAYER) {
		Dictionary layer = _get_current_layer();
		if (layer.is_empty()) {
			_set_status(TTR("Select a layer in the Layers popup, then click the preview to place it."));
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
		_scene_changed();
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
	_scene_changed();
}

void StudioStoryPage::_canvas_mouse_exited() {
	readout_label->set_text(TTR("Cursor: outside the preview"));
	hover_inside = false;
	canvas->queue_redraw();
}

void StudioStoryPage::_click_target_selected(int p_index) {
	click_target = p_index == CLICK_LAYER ? CLICK_LAYER : CLICK_ENTITY;
}

// The placed item under a canvas point, front-most first: in-front props, cast, triggers, doors,
// then props behind the player. The Player isn't included (it can't be copied or deleted).
bool StudioStoryPage::_hit_test(const Vector2 &p_canvas_point, int &r_kind, int &r_index) const {
	const real_t scale = canvas->get_size().x / VIEW_WIDTH;
	if (scale <= 0) {
		return false;
	}
	const auto box = [&](const Dictionary &p_entity, real_t p_width, real_t p_height) {
		const Vector2 bottom_center = (Vector2(_get_int(p_entity, "x", 0), _get_int(p_entity, "y", 0)) - Vector2(camera_x, 0)) * scale;
		return Rect2(bottom_center - Vector2(p_width * 0.5, p_height) * scale, Vector2(p_width, p_height) * scale);
	};
	const int marker_kinds[] = { KIND_LIGHT, KIND_RAY }; // Stage 4D: their small handles come first.
	for (int kind : marker_kinds) {
		for (int i = _get_entities(kind).size() - 1; i >= 0; i--) {
			if (_get_entity_canvas_rect(kind, i).has_point(p_canvas_point)) {
				r_kind = kind;
				r_index = i;
				return true;
			}
		}
	}
	const Array props = _get_entities(KIND_PROP);
	const auto prop_hit = [&](bool p_in_front) {
		for (int i = props.size() - 1; i >= 0; i--) {
			if (_get_bool(props[i], "in_front", false) != p_in_front) {
				continue;
			}
			const Rect2 rect = _get_prop_rect(i);
			if (Rect2(rect.position * scale, rect.size * scale).has_point(p_canvas_point)) {
				r_kind = KIND_PROP;
				r_index = i;
				return true;
			}
		}
		return false;
	};
	if (prop_hit(true)) {
		return true;
	}
	const Array cast = _get_entities(KIND_CHARACTER);
	for (int i = cast.size() - 1; i >= 0; i--) {
		const real_t member_scale = _get_float(cast[i], "scale", 1.0);
		if (box(cast[i], CAST_BOX_WIDTH * member_scale, CAST_BOX_HEIGHT * member_scale).has_point(p_canvas_point)) {
			r_kind = KIND_CHARACTER;
			r_index = i;
			return true;
		}
	}
	for (int kind = KIND_TRIGGER; kind >= KIND_EXIT; kind--) {
		const Array zones = _get_entities(kind);
		for (int i = zones.size() - 1; i >= 0; i--) {
			if (box(zones[i], _get_int(zones[i], "width", 120), _get_int(zones[i], "height", 240)).has_point(p_canvas_point)) {
				r_kind = kind;
				r_index = i;
				return true;
			}
		}
	}
	return prop_hit(false);
}

void StudioStoryPage::_open_canvas_menu(const Vector2 &p_canvas_point, const Vector2 &p_screen_point) {
	const Vector2 point = _canvas_to_scene(p_canvas_point);
	menu_point = Vector2i(CLAMP(int(Math::round(point.x)), 0, _get_width()), CLAMP(int(Math::round(point.y)), 0, VIEW_HEIGHT));
	menu_kind = -1;
	menu_index = -1;
	if (_hit_test(p_canvas_point, menu_kind, menu_index)) {
		entity_tabs->set_current_tab(menu_kind); // Show and select what was right-clicked.
		_select_entity(menu_kind, menu_index);
	}
	const bool hit = menu_kind >= 0;
	canvas_menu->clear();
	canvas_menu->add_icon_item(get_editor_theme_icon(SNAME("ActionCopy")), hit ? vformat(TTR("Copy %s"), entity_lists[menu_kind]->get_item_text(menu_index)) : TTR("Copy"), CANVAS_COPY);
	canvas_menu->set_item_disabled(-1, !hit);
	canvas_menu->add_icon_item(get_editor_theme_icon(SNAME("ActionPaste")), TTR("Paste Here"), CANVAS_PASTE);
	canvas_menu->set_item_disabled(-1, clipboard_kind < 0);
	canvas_menu->add_separator();
	canvas_menu->add_icon_item(get_editor_theme_icon(SNAME("Remove")), TTR("Delete..."), CANVAS_DELETE);
	canvas_menu->set_item_icon_modulate(-1, Color(1.0, 0.42, 0.42)); // Red, like every Studio Delete.
	canvas_menu->set_item_disabled(-1, !hit);
	canvas_menu->set_position(p_screen_point);
	canvas_menu->reset_size();
	canvas_menu->popup();
}

// A pasted door, trigger or prop gets <base>_copy (or _copy_2, ...); doors stay unique across every area.
String StudioStoryPage::_unique_paste_id(int p_kind, const String &p_base) const {
	const Array entities = _get_entities(p_kind);
	const Array areas = p_kind == KIND_EXIT ? StudioDoors::list_areas(loaded_path, "scene", scene) : Array();
	for (int n = 1;; n++) {
		const String id = n == 1 ? p_base + "_copy" : vformat("%s_copy_%d", p_base, n);
		bool used = p_kind == KIND_EXIT && StudioDoors::find_area_of_door(areas, id) >= 0;
		for (int i = 0; i < entities.size() && !used; i++) {
			used = _get_string(entities[i], "id") == id;
		}
		if (!used) {
			return id;
		}
	}
}

void StudioStoryPage::_canvas_menu_id_pressed(int p_id) {
	if (!scene_open) {
		return;
	}
	switch (p_id) {
		case CANVAS_COPY: {
			const Dictionary entity = _get_entity(menu_kind, menu_index);
			if (!entity.is_empty()) {
				canvas_clipboard = entity.duplicate(true);
				clipboard_kind = menu_kind;
				_set_status(vformat(TTR("Copied %s. Right-click the preview and choose Paste Here."), entity_lists[menu_kind]->get_item_text(menu_index)));
			}
		} break;
		case CANVAS_PASTE: {
			if (clipboard_kind < 0 || clipboard_kind == KIND_SPAWN) {
				return;
			}
			Dictionary entity = canvas_clipboard.duplicate(true);
			entity["x"] = menu_point.x;
			entity["y"] = menu_point.y;
			if (clipboard_kind != KIND_CHARACTER) {
				entity["id"] = _unique_paste_id(clipboard_kind, _get_string(entity, "id"));
			}
			if (clipboard_kind == KIND_EXIT) {
				entity["target_door"] = ""; // A copied door would otherwise share its partner; link it anew.
			}
			Array entities = _get_entities(clipboard_kind);
			entities.push_back(entity);
			if (clipboard_kind == KIND_PROP) {
				prop_textures.push_back(_make_prop_texture(entity));
			}
			_rebuild_entity_list(clipboard_kind);
			entity_tabs->set_current_tab(clipboard_kind);
			_select_entity(clipboard_kind, entities.size() - 1);
			canvas->queue_redraw();
			_scene_changed(); // One undo step.
		} break;
		case CANVAS_DELETE: {
			if (menu_kind >= 0) {
				_request_remove_entity(menu_kind); // Asks first; the removal is one undo step.
			}
		} break;
	}
}

// ---------------------------------------------------------------------------

void StudioStoryPage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		mood_presets = StudioDatabasePage::list_mood_presets(); // Custom presets from the Database tab.
		if (scene_open) {
			_fill_mood_fields();
		}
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

// Ctrl+Z undo, Ctrl+Y / Ctrl+Shift+Z redo, while the Story tab is shown. Text fields keep their own
// text undo while they have focus; their edits are still undo steps here.
void StudioStoryPage::shortcut_input(const Ref<InputEvent> &p_event) {
	if (!scene_open || !is_visible_in_tree() || !scene_builder->is_visible()) { // The 3D Diorama has its own.
		return;
	}
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo() || !key->is_command_or_control_pressed()) {
		return;
	}
	if (key->get_keycode() == Key::Z && !key->is_shift_pressed()) {
		_undo();
		get_viewport()->set_input_as_handled();
	} else if (key->get_keycode() == Key::Y || (key->get_keycode() == Key::Z && key->is_shift_pressed())) {
		_redo();
		get_viewport()->set_input_as_handled();
	}
}

// Problem Checker: show a file and, when given, select one of its entities.
void StudioStoryPage::reveal(const String &p_path, const String &p_kind_key, const String &p_entity_id) {
	if (StudioScene3D::is_3d(StudioAreas::read(p_path))) {
		world_option->select(1);
		_world_changed(1);
		editor_3d->reveal(p_path, p_kind_key, p_entity_id); // Selects the object or marker (Milestone 3).
		return;
	}
	world_option->select(0);
	_world_changed(0);
	if (!(scene_open && loaded_path == p_path)) {
		if (dirty) {
			_set_status(vformat(TTR("Save or discard this tab's unsaved edits, then show %s again."), p_path.get_file()));
			return;
		}
		_open_scene_file(p_path);
	}
	for (int kind = 0; kind < KIND_MAX && !p_kind_key.is_empty(); kind++) {
		if (p_kind_key != KIND_KEYS[kind]) {
			continue;
		}
		const Array entities = _get_entities(kind);
		for (int i = 0; i < entities.size(); i++) {
			if (_get_string(entities[i], "id") == p_entity_id) {
				entity_tabs->set_current_tab(kind);
				_select_entity(kind, i);
				_entity_activated(i, kind); // Open its popup, where the problem can be fixed.
				return;
			}
		}
	}
}

void StudioStoryPage::set_installment_id(const String &p_installment_id) {
	if (installment_id == p_installment_id) {
		return;
	}
	installment_id = p_installment_id;
	editor_3d->set_installment_id(p_installment_id);
	if (is_visible_in_tree()) {
		_refresh_scene_list(); // For example, right after "Initialize Installment" creates res://scenes.
	}
}

StudioStoryPage::StudioStoryPage() {
	// Scene Builder: three framed columns with draggable splits, so the side panels can be narrowed to
	// enlarge the preview.
	HBoxContainer *world_bar = memnew(HBoxContainer);
	add_child(world_bar);
	Label *world_label = memnew(Label);
	world_label->set_text(TTRC("Scenes"));
	world_bar->add_child(world_label);
	world_option = memnew(OptionButton);
	world_option->add_item(TTRC("2D Scene Builder"));
	world_option->add_item(TTRC("3D Diorama"));
	world_option->set_tooltip_text(TTRC("2D scenes use the layered Scene Builder. 3D scenes (\"world\": \"3d\") are Node3D dioramas with a placeable camera."));
	world_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_world_changed));
	world_bar->add_child(world_option);

	scene_builder = StudioUI::make_columns();
	add_child(scene_builder);
	editor_3d = memnew(StudioScene3DEditor);
	editor_3d->set_v_size_flags(SIZE_EXPAND_FILL);
	editor_3d->hide();
	add_child(editor_3d);

	// Left column: scene browser.
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(180, 0) * EDSCALE);
	scene_builder->add_child(StudioUI::frame(left));

	Label *scenes_heading = memnew(Label);
	scenes_heading->set_text(TTRC("Scenes"));
	left->add_child(scenes_heading);

	scene_tree = memnew(StudioFolderTree);
	scene_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	scene_tree->set_tooltip_text(TTRC("Double-click the open scene to edit its layers. Ctrl+Click or Shift+Click selects several; drag them onto a folder."));
	scene_tree->add_menu_item(SCENE_MENU_RENAME, TTRC("Rename..."), SNAME("Rename"), false, true);
	// Duplicate, Cut, Paste and Delete are the tree's built-in items; Delete asks with the link check.
	scene_tree->set_delete_confirmation(false);
	scene_tree->connect("duplicate_requested", callable_mp(this, &StudioStoryPage::_scene_tree_request).bind(int(SCENE_MENU_DUPLICATE)));
	scene_tree->connect("delete_requested", callable_mp(this, &StudioStoryPage::_scene_tree_request).bind(int(SCENE_MENU_DELETE)));
	scene_tree->connect("entry_selected", callable_mp(this, &StudioStoryPage::_scene_list_selected));
	scene_tree->connect("entry_activated", callable_mp(this, &StudioStoryPage::_scene_list_activated));
	scene_tree->connect("move_requested", callable_mp(this, &StudioStoryPage::_move_scenes));
	scene_tree->connect("menu_action", callable_mp(this, &StudioStoryPage::_scene_menu_action));
	scene_tree->set_list_key("story");
	left->add_child(scene_tree);

	area_actions = memnew(StudioAreaActions);
	area_actions->setup(TTR("scene"), callable_mp(this, &StudioStoryPage::_is_scene_unsaved), callable_mp(this, &StudioStoryPage::_area_action_done));
	add_child(area_actions);

	HBoxContainer *manage_row = memnew(HBoxContainer);
	left->add_child(manage_row);
	rename_scene_button = memnew(Button);
	rename_scene_button->set_text(TTRC("Rename..."));
	rename_scene_button->set_tooltip_text(TTRC("Rename the selected scene: its file and ID change together."));
	rename_scene_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_scene_button_pressed).bind(int(SCENE_MENU_RENAME)));
	manage_row->add_child(rename_scene_button);
	duplicate_scene_button = memnew(Button);
	duplicate_scene_button->set_text(TTRC("Duplicate"));
	duplicate_scene_button->set_tooltip_text(TTRC("Copy the selected scene to a new ID, with new Door and Trigger IDs."));
	duplicate_scene_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_scene_button_pressed).bind(int(SCENE_MENU_DUPLICATE)));
	manage_row->add_child(duplicate_scene_button);
	delete_scene_button = memnew(Button);
	delete_scene_button->set_text(TTRC("Delete"));
	delete_scene_button->set_tooltip_text(TTRC("Delete the selected scene(s), after asking."));
	StudioUI::style_delete_button(delete_scene_button);
	delete_scene_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_scene_button_pressed).bind(int(SCENE_MENU_DELETE)));
	manage_row->add_child(delete_scene_button);

	new_scene_button = memnew(Button);
	new_scene_button->set_text(TTRC("+ New Scene"));
	new_scene_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_new_scene_pressed));
	left->add_child(new_scene_button);


	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	// Center column: tool bar, 16:9 preview of one screen (1920 x 1080 scene pixels), camera slider and readout.
	VBoxContainer *center = memnew(VBoxContainer);
	center->set_h_size_flags(SIZE_EXPAND_FILL);
	center->set_stretch_ratio(2);
	scene_builder->add_child(StudioUI::frame(center));

	HBoxContainer *tool_bar = memnew(HBoxContainer);
	center->add_child(StudioUI::frame(tool_bar));
	layers_button = memnew(Button);
	layers_button->set_text(TTRC("Layers..."));
	layers_button->set_tooltip_text(TTRC("Edit the parallax layers: add, remove, reorder and set each layer's image and position."));
	layers_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_open_layers_popup));
	tool_bar->add_child(layers_button);
	tool_bar->add_child(memnew(VSeparator));
	undo_button = memnew(Button);
	undo_button->set_text(TTRC("Undo"));
	undo_button->set_tooltip_text(TTRC("Undo the last change to this scene (Ctrl+Z)."));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_undo));
	tool_bar->add_child(undo_button);
	redo_button = memnew(Button);
	redo_button->set_text(TTRC("Redo"));
	redo_button->set_tooltip_text(TTRC("Redo (Ctrl+Y or Ctrl+Shift+Z)."));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_redo));
	tool_bar->add_child(redo_button);
	tool_bar->add_child(memnew(VSeparator));
	Label *click_label = memnew(Label);
	click_label->set_text(TTRC("Click Canvas Moves:"));
	tool_bar->add_child(click_label);
	click_target_option = memnew(OptionButton);
	click_target_option->add_item(TTRC("Active Entity Tab"), CLICK_ENTITY);
	click_target_option->add_item(TTRC("Selected Layer"), CLICK_LAYER);
	click_target_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_click_target_selected));
	tool_bar->add_child(click_target_option);

	AspectRatioContainer *viewport_frame = memnew(AspectRatioContainer);
	viewport_frame->set_ratio(16.0 / 9.0);
	viewport_frame->set_stretch_mode(AspectRatioContainer::STRETCH_FIT);
	viewport_frame->set_v_size_flags(SIZE_EXPAND_FILL);
	// The preview over the camera slider, readout and hint, with a draggable split.
	VSplitContainer *center_split = memnew(VSplitContainer);
	center_split->set_v_size_flags(SIZE_EXPAND_FILL);
	center->add_child(center_split);
	center_split->add_child(StudioUI::frame(viewport_frame)); // Canvas frame.
	VBoxContainer *below_canvas = memnew(VBoxContainer);
	center_split->add_child(below_canvas);

	canvas = memnew(Control);
	canvas->set_custom_minimum_size(Size2(480, 270) * EDSCALE);
	canvas->set_clip_contents(true);
	canvas->set_focus_mode(FOCUS_CLICK); // Receives Ctrl+Z / Ctrl+Y before the editor's own shortcuts.
	canvas->set_default_cursor_shape(CURSOR_CROSS);
	canvas->connect(SceneStringName(draw), callable_mp(this, &StudioStoryPage::_canvas_draw));
	canvas->connect(SceneStringName(gui_input), callable_mp(this, &StudioStoryPage::_canvas_gui_input));
	canvas->connect(SceneStringName(mouse_exited), callable_mp(this, &StudioStoryPage::_canvas_mouse_exited));
	viewport_frame->add_child(canvas);
	// Stage 4D: shader-drawn god rays and lights, then the atmosphere preview, over the canvas.
	ray_fx_layer = StudioFx::add_light_layer(canvas, true);
	ray_fx_layer->connect(SceneStringName(draw), callable_mp(this, &StudioStoryPage::_draw_fx_layer).bind(true));
	light_fx_layer = StudioFx::add_light_layer(canvas, false);
	light_fx_layer->connect(SceneStringName(draw), callable_mp(this, &StudioStoryPage::_draw_fx_layer).bind(false));
	atmosphere_overlay = StudioFx::add_atmosphere_overlay(canvas);

	camera_label = memnew(Label);
	below_canvas->add_child(camera_label);

	camera_slider = memnew(HSlider);
	camera_slider->set_min(0);
	camera_slider->set_step(1);
	camera_slider->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_camera_changed));
	below_canvas->add_child(camera_slider);

	readout_label = memnew(Label);
	readout_label->set_text(TTRC("Cursor: outside the preview"));
	below_canvas->add_child(readout_label);

	// Camera safe-area and perspective guides (Stage 4D): editor-only, remembered per project.
	HBoxContainer *guides_row = memnew(HBoxContainer);
	below_canvas->add_child(guides_row);
	guides_check = memnew(CheckBox);
	guides_check->set_text(TTRC("Camera Guides"));
	guides_check->set_tooltip_text(TTRC("Show the Play camera's frame (Camera Zoom, Camera Offset Y) with a 90% safe area, plus a horizon line and perspective lines. Editor-only; nothing is saved in the scene."));
	guides_row->add_child(guides_check);
	Label *horizon_label = memnew(Label);
	horizon_label->set_text(TTRC("Horizon Y"));
	guides_row->add_child(horizon_label);
	horizon_spin = _make_spin(0, VIEW_HEIGHT, 1);
	horizon_spin->set_suffix("px");
	guides_row->add_child(horizon_spin);
	const bool guides_on = EditorSettings::get_singleton() ? bool(EditorSettings::get_singleton()->get_project_metadata("studio_story_guides", "enabled", false)) : false;
	const int horizon = EditorSettings::get_singleton() ? int(EditorSettings::get_singleton()->get_project_metadata("studio_story_guides", "horizon_y", 420)) : 420;
	guides_check->set_pressed_no_signal(guides_on);
	horizon_spin->set_value_no_signal(horizon);
	horizon_spin->set_editable(guides_on);
	guides_check->connect(SceneStringName(toggled), callable_mp(this, &StudioStoryPage::_guides_changed).unbind(1));
	horizon_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_guides_changed).unbind(1));

	Label *click_hint = memnew(Label);
	click_hint->set_text(TTRC("Left-click the preview to place the selected item (or the selected layer). Positions are the bottom-center point. Full-screen backgrounds at (0, 0) only move with their X and Y fields."));
	click_hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	below_canvas->add_child(click_hint);

	// Right column: scrollable scene inspector, one framed section per group.
	ScrollContainer *right_scroll = memnew(ScrollContainer);
	right_scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	right_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	scene_builder->add_child(StudioUI::frame(right_scroll));

	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(SIZE_EXPAND_FILL);
	right_scroll->add_child(right);
	inspector = right;

	// Scene and audio.
	VBoxContainer *scene_section = _make_section(right, TTRC("Scene & Audio"));
	GridContainer *scene_grid = _make_grid(scene_section);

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
	_add_field_row(scene_grid, TTRC("Width"), _with_slider(width_spin));

	floor_spin = _make_spin(0, VIEW_HEIGHT, 1);
	floor_spin->set_suffix("px");
	floor_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_scene_value_changed));
	_add_field_row(scene_grid, TTRC("Walkable Floor Y"), _with_slider(floor_spin));

	player_size_spin = _make_spin(MIN_PLAYER_SCALE, MAX_PLAYER_SCALE, 0.05);
	player_size_spin->set_suffix("x");
	player_size_spin->set_tooltip_text(TTRC("The player's size in this scene, to match the background's perspective. Placed cast use only their own Scale."));
	player_size_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_scene_value_changed));
	_add_field_row(scene_grid, TTRC("Player Size"), _with_slider(player_size_spin));

	camera_zoom_spin = _make_spin(MIN_CAMERA_ZOOM, MAX_CAMERA_ZOOM, 0.05);
	camera_zoom_spin->set_suffix("x");
	camera_zoom_spin->set_tooltip_text(TTRC("Starting camera zoom in the Play tab. Camera Zoom commands multiply it."));
	camera_zoom_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_scene_value_changed));
	_add_field_row(scene_grid, TTRC("Camera Zoom"), _with_slider(camera_zoom_spin));

	camera_offset_y_spin = _make_spin(-VIEW_HEIGHT, VIEW_HEIGHT, 1);
	camera_offset_y_spin->set_suffix("px");
	camera_offset_y_spin->set_tooltip_text(TTRC("Moves the Play tab camera's vertical center (negative is up)."));
	camera_offset_y_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_scene_value_changed));
	_add_field_row(scene_grid, TTRC("Camera Offset Y"), _with_slider(camera_offset_y_spin));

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
	music_pick_option = memnew(OptionButton);
	music_pick_option->set_tooltip_text(TTRC("Pick a track from Database > Music (type to jump in the list)."));
	music_pick_option->get_popup()->connect("about_to_popup", callable_mp(this, &StudioStoryPage::_fill_music_picker));
	music_pick_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_music_picked));
	music_row->add_child(music_pick_option);
	_fill_music_picker();
	_add_field_row(scene_grid, TTRC("Music"), music_row);

	// Atmosphere (Stage 4D): screen effects over the whole view, also shown in this preview.
	VBoxContainer *atmosphere_section = _make_section(right, TTRC("Atmosphere"));
	GridContainer *atmosphere_grid = _make_grid(atmosphere_section);
	const char *atmosphere_labels[] = { TTRC("Blur"), TTRC("Heat Shimmer"), TTRC("Film Grain") };
	const char *atmosphere_tips[] = { TTRC("Softens the whole view (0: sharp)."), TTRC("Wavy, rising air over the whole view."), TTRC("Moving film-grain noise.") };
	for (int i = 0; i < 3; i++) {
		atmosphere_spins[i] = _make_spin(0.0, 1.0, 0.05);
		atmosphere_spins[i]->set_tooltip_text(atmosphere_tips[i]);
		atmosphere_spins[i]->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_atmosphere_changed));
		_add_field_row(atmosphere_grid, atmosphere_labels[i], _with_slider(atmosphere_spins[i]));
	}

	// Ambience Crowd (Stage 4C.5): Tier 3 background walkers in the Play tab.
	VBoxContainer *ambience_section = _make_section(right, TTRC("Ambience Crowd"));
	GridContainer *ambience_grid = _make_grid(ambience_section);
	ambience_pool_option = memnew(OptionButton);
	ambience_pool_option->set_tooltip_text(TTRC("Play spawns walkers picked at random from this pool of NPC presets (Characters > NPC Generator). They can't be talked to and never block anyone."));
	ambience_pool_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Pool"), ambience_pool_option);
	// Stage 4D Part 2: density and spawn-timer ranges, and the walkers' behavior.
	ambience_density_min_spin = _make_spin(0, MAX_AMBIENCE_DENSITY, 1);
	ambience_density_min_spin->set_tooltip_text(TTRC("The fewest walkers Play aims for at once (0-20)."));
	ambience_density_min_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Density Min"), _with_slider(ambience_density_min_spin));
	ambience_density_max_spin = _make_spin(0, MAX_AMBIENCE_DENSITY, 1);
	ambience_density_max_spin->set_tooltip_text(TTRC("The most walkers at once (0-20). Play re-rolls its target inside the range after each spawn."));
	ambience_density_max_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Density Max"), _with_slider(ambience_density_max_spin));
	ambience_spawn_min_spin = _make_spin(0.5, 30.0, 0.5);
	ambience_spawn_min_spin->set_tooltip_text(TTRC("Shortest wait (seconds) before another walker enters from off-screen while the crowd is below its target."));
	ambience_spawn_min_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Spawn Every Min (s)"), _with_slider(ambience_spawn_min_spin));
	ambience_spawn_max_spin = _make_spin(0.5, 30.0, 0.5);
	ambience_spawn_max_spin->set_tooltip_text(TTRC("Longest wait (seconds) between off-screen spawns."));
	ambience_spawn_max_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Spawn Every Max (s)"), _with_slider(ambience_spawn_max_spin));
	ambience_behavior_option = memnew(OptionButton);
	ambience_behavior_option->add_item(TTRC("Mixed"));
	ambience_behavior_option->add_item(TTRC("Pass Through"));
	ambience_behavior_option->add_item(TTRC("Stroll & Pause"));
	ambience_behavior_option->add_item(TTRC("Door to Door"));
	ambience_behavior_option->set_tooltip_text(TTRC("Pass Through: crosses the view edge to edge. Stroll & Pause: walks in, stands 1-3 s looking around, walks out. Door to Door: between an off-screen edge and a door, fading at the doorway. Mixed rolls one per walker."));
	ambience_behavior_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Behavior"), ambience_behavior_option);
	ambience_switch_option = memnew(OptionButton);
	ambience_switch_option->set_tooltip_text(TTRC("The crowd walks only while this Switch matches Switch Is. (always): whenever the pool is set."));
	ambience_switch_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Only When Switch"), ambience_switch_option);
	ambience_state_option = memnew(OptionButton);
	ambience_state_option->add_item("on");
	ambience_state_option->add_item("off");
	ambience_state_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Switch Is"), ambience_state_option);

	// Mood and shaders.
	VBoxContainer *mood_section = _make_section(right, TTRC("Mood & Shaders"));
	GridContainer *mood_grid = _make_grid(mood_section);
	mood_option = memnew(OptionButton); // Filled from the Database's mood presets by _rebuild_mood_options().
	mood_option->set_tooltip_text(TTRC("Choosing a preset sets every effect below. You can then adjust each one. Add custom presets on the Database tab."));
	mood_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_mood_preset_selected));
	_add_field_row(mood_grid, TTRC("Preset"), mood_option);

	for (int i = 0; i < MOOD_EFFECT_COUNT; i++) {
		effect_checks[i] = memnew(CheckBox);
		effect_checks[i]->set_text(MOOD_EFFECT_LABELS[i]);
		effect_checks[i]->connect(SceneStringName(toggled), callable_mp(this, &StudioStoryPage::_mood_effect_toggled).bind(i));
		mood_grid->add_child(effect_checks[i]);

		// Slider + SpinBox pair: the SpinBox shares the slider's 0-1 range.
		HBoxContainer *amount_row = memnew(HBoxContainer);
		amount_row->set_h_size_flags(SIZE_EXPAND_FILL);
		effect_sliders[i] = memnew(HSlider);
		effect_sliders[i]->set_min(0.0);
		effect_sliders[i]->set_max(1.0);
		effect_sliders[i]->set_step(0.01);
		effect_sliders[i]->set_h_size_flags(SIZE_EXPAND_FILL);
		effect_sliders[i]->set_v_size_flags(SIZE_SHRINK_CENTER);
		effect_sliders[i]->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_mood_amount_changed).bind(i));
		amount_row->add_child(effect_sliders[i]);
		SpinBox *amount_spin = memnew(SpinBox);
		amount_spin->set_custom_minimum_size(Size2(80, 0) * EDSCALE);
		effect_sliders[i]->share(amount_spin); // The SpinBox takes the slider's range and value.
		amount_row->add_child(amount_spin);
		mood_grid->add_child(amount_row);
	}

	// Cast, props, the Player, doors and triggers: one tab each, built from the field specs.
	VBoxContainer *entity_section = _make_section(right, TTRC("Cast, Props, Spawns, Exits & Triggers"));
	entity_tabs = memnew(TabContainer);
	entity_tabs->connect("tab_changed", callable_mp(this, &StudioStoryPage::_entity_tab_changed));
	entity_section->add_child(entity_tabs);

	// One popup holds every kind's fields; double-clicking an entry shows that kind's box.
	entity_dialog = memnew(AcceptDialog);
	entity_dialog->set_ok_button_text(TTRC("OK"));
	entity_delete_button = entity_dialog->add_button(TTRC("Delete"), true, "delete");
	StudioUI::style_delete_button(entity_delete_button);
	entity_dialog->connect("custom_action", callable_mp(this, &StudioStoryPage::_entity_dialog_action));
	add_child(entity_dialog);
	VBoxContainer *dialog_body = memnew(VBoxContainer);
	entity_dialog->add_child(dialog_body);

	prop_file_dialog = memnew(EditorFileDialog);
	prop_file_dialog->set_title(TTRC("Choose a Prop PNG"));
	prop_file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	prop_file_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	prop_file_dialog->add_filter("*.png", TTRC("PNG Images"));
	prop_file_dialog->connect("file_selected", callable_mp(this, &StudioStoryPage::_file_selected));
	entity_dialog->add_child(prop_file_dialog);
	prop_pages_dialog = memnew(StudioPropPagesDialog);
	entity_dialog->add_child(prop_pages_dialog); // Over the prop popup, like its file dialog. // Exclusive windows can't stack from the main window.

	entity_delete_dialog = memnew(ConfirmationDialog);
	entity_dialog->add_child(entity_delete_dialog);

	for (int kind = 0; kind < KIND_MAX; kind++) {
		VBoxContainer *tab = memnew(VBoxContainer);
		entity_tabs->add_child(tab);
		entity_tabs->set_tab_title(kind, KIND_TITLES[kind]);

		entity_lists[kind] = memnew(ItemList);
		entity_lists[kind]->set_custom_minimum_size(Size2(0, kind == KIND_SPAWN ? 40 : 100) * EDSCALE);
		entity_lists[kind]->set_tooltip_text(kind == KIND_SPAWN ? TTRC("The Player's start in this scene. Double-click to edit it; it can't be deleted.") : TTRC("Double-click an entry to edit it. Delete removes the selected entry (after asking)."));
		entity_lists[kind]->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_entity_selected).bind(kind));
		entity_lists[kind]->connect("item_activated", callable_mp(this, &StudioStoryPage::_entity_activated).bind(kind));
		entity_lists[kind]->connect(SceneStringName(gui_input), callable_mp(this, &StudioStoryPage::_entity_list_gui_input).bind(kind));
		tab->add_child(entity_lists[kind]);

		// A list-row style button right under the entries. The Spawns tab only ever holds the Player.
		if (kind != KIND_SPAWN) {
			Button *insert_button = memnew(Button);
			insert_button->set_text(TTRC("Insert +"));
			insert_button->set_flat(true);
			insert_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
			insert_button->set_h_size_flags(SIZE_EXPAND_FILL);
			insert_button->set_tooltip_text(vformat(TTR("Insert a new %s entry and select it."), TTRGET(KIND_TITLES[kind])));
			insert_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_add_entity).bind(kind));
			tab->add_child(insert_button);
			if (kind == KIND_PROP) {
				// Stage 4D Part 2: reusable presets from Database > Prop Library.
				library_button = memnew(Button);
				library_button->set_text(TTRC("Place from Library..."));
				library_button->set_flat(true);
				library_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
				library_button->set_h_size_flags(SIZE_EXPAND_FILL);
				library_button->set_tooltip_text(TTRC("Insert a prop from Database > Prop Library, with its texture, display name, NPC preset, scale and passable setting."));
				library_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_open_prop_library));
				tab->add_child(library_button);
				library_menu = memnew(PopupMenu);
				library_menu->connect(SceneStringName(id_pressed), callable_mp(this, &StudioStoryPage::_library_prop_picked));
				tab->add_child(library_menu);
			}
		}

		VBoxContainer *field_box = memnew(VBoxContainer);
		field_box->hide();
		dialog_body->add_child(field_box);
		entity_field_boxes[kind] = field_box;
		if (kind == KIND_PROP) {
			prop_pages_button = memnew(Button);
			prop_pages_button->set_text(TTRC("State Pages..."));
			prop_pages_button->set_tooltip_text(TTRC("Pages switch this prop's visibility, facing and NPC preset by Switch, and give it Quick Talk lines on interact."));
			prop_pages_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_edit_prop_pages));
			field_box->add_child(prop_pages_button);
		}
		if (kind == KIND_TRIGGER) {
			edit_event_button = memnew(Button);
			edit_event_button->set_text(TTRC("Edit Event"));
			edit_event_button->set_tooltip_text(TTRC("Show this trigger's event on the Events tab, or start a new one."));
			edit_event_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_edit_trigger_event));
			field_box->add_child(edit_event_button);
		}
		GridContainer *grid = _make_grid(field_box);

		const StoryFieldList list = _get_fields(kind);
		for (int i = 0; i < list.count; i++) {
			const StoryFieldSpec &field = list.fields[i];
			Control *widget = nullptr;
			Control *row = nullptr;
			switch (field.type) {
				case FIELD_TEXT:
				case FIELD_TEXTURE: {
					LineEdit *edit = memnew(LineEdit);
					edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioStoryPage::_entity_text_changed).bind(kind, i));
					widget = edit;
					if (field.type == FIELD_TEXTURE) {
						HBoxContainer *path_row = memnew(HBoxContainer);
						edit->set_h_size_flags(SIZE_EXPAND_FILL);
						edit->set_placeholder("res://backgrounds/desk_lamp.png");
						path_row->add_child(edit);
						Button *browse = memnew(Button);
						browse->set_text(TTRC("Browse..."));
						browse->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_browse).bind(int(BROWSE_PROP_TEXTURE)));
						path_row->add_child(browse);
						row = path_row;
					}
				} break;
				case FIELD_DOOR: {
					// Target Area + Target Door + Create Return Door, after the box's grid.
					door_picker = memnew(StudioDoorPicker);
					door_picker->set_callbacks(callable_mp(this, &StudioStoryPage::_door_target_changed), callable_mp(this, &StudioStoryPage::_create_return_door));
				} break;
				case FIELD_INT:
				case FIELD_FLOAT: {
					SpinBox *spin = _make_spin(field.min_value, field.max_value, field.type == FIELD_FLOAT ? 0.05 : 1.0);
					spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_entity_value_changed).bind(kind, i));
					widget = spin;
					row = _with_slider(spin);
				} break;
				case FIELD_BOOL: {
					CheckBox *check = memnew(CheckBox);
					check->connect(SceneStringName(toggled), callable_mp(this, &StudioStoryPage::_entity_toggled).bind(kind, i));
					widget = check;
				} break;
				case FIELD_COLOR: {
					ColorPickerButton *picker = memnew(ColorPickerButton);
					picker->set_edit_alpha(false);
					picker->set_custom_minimum_size(Size2(80, 24) * EDSCALE);
					picker->connect("color_changed", callable_mp(this, &StudioStoryPage::_entity_color_changed).bind(kind, i));
					widget = picker;
				} break;
				case FIELD_ENUM:
				case FIELD_CHARACTER:
				case FIELD_SWITCH:
				case FIELD_NPC: {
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
			if (widget) {
				_add_field_row(grid, field.label, row ? row : widget);
			}
			entity_widgets[kind].push_back(widget);
		}
		if (kind == KIND_EXIT && door_picker) {
			field_box->add_child(StudioUI::frame(door_picker));
		}
	}

	// Layers popup: the layer list with + Layer, Remove, Up and Down, then the selected layer's fields.
	// Not exclusive, so the preview can still be clicked to place the selected layer.
	layers_dialog = memnew(AcceptDialog);
	layers_dialog->set_title(TTRC("Layers"));
	layers_dialog->set_ok_button_text(TTRC("Close"));
	layers_dialog->set_exclusive(false);
	add_child(layers_dialog);
	VBoxContainer *layers_body = memnew(VBoxContainer);
	layers_dialog->add_child(layers_body);

	Label *layers_hint = memnew(Label);
	layers_hint->set_text(TTRC("Drawn top to bottom, so the first layer is furthest back."));
	layers_body->add_child(layers_hint);
	layer_list = memnew(ItemList);
	layer_list->set_custom_minimum_size(Size2(0, 140) * EDSCALE);
	layer_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioStoryPage::_layer_selected));
	layers_body->add_child(StudioUI::frame(layer_list));

	HBoxContainer *layer_buttons = memnew(HBoxContainer);
	layers_body->add_child(layer_buttons);
	Button *add_layer_button = memnew(Button);
	add_layer_button->set_text(TTRC("+ Layer"));
	add_layer_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_add_layer));
	layer_buttons->add_child(add_layer_button);
	remove_layer_button = memnew(Button);
	remove_layer_button->set_text(TTRC("Remove"));
	StudioUI::style_delete_button(remove_layer_button);
	remove_layer_button->connect(SceneStringName(pressed), callable_mp(this, &StudioStoryPage::_remove_layer_pressed));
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
	layers_body->add_child(StudioUI::frame(layer_box));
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
	_add_field_row(layer_grid, TTRC("X"), _with_slider(layer_x_spin));

	layer_y_spin = _make_spin(LAYER_MIN_OFFSET_Y, LAYER_MAX_OFFSET_Y, 1);
	layer_y_spin->set_suffix("px");
	layer_y_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_layer_value_changed));
	_add_field_row(layer_grid, TTRC("Y"), _with_slider(layer_y_spin));

	layer_scale_spin = _make_spin(LAYER_MIN_SCALE, LAYER_MAX_SCALE, 0.01);
	layer_scale_spin->set_suffix("x");
	layer_scale_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_layer_value_changed));
	_add_field_row(layer_grid, TTRC("Scale"), _with_slider(layer_scale_spin));

	parallax_x_spin = _make_spin(0.0, 2.0, 0.05);
	parallax_x_spin->set_tooltip_text(TTRC("1.0 moves with the scene. 0.0 stays fixed to the screen (for example, a sky)."));
	parallax_x_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_layer_value_changed));
	_add_field_row(layer_grid, TTRC("Parallax X"), _with_slider(parallax_x_spin));

	parallax_y_spin = _make_spin(0.0, 2.0, 0.05);
	parallax_y_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_layer_value_changed));
	_add_field_row(layer_grid, TTRC("Parallax Y"), _with_slider(parallax_y_spin));

	opacity_spin = _make_spin(0.0, 1.0, 0.05);
	opacity_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioStoryPage::_layer_value_changed));
	_add_field_row(layer_grid, TTRC("Opacity"), _with_slider(opacity_spin));

	in_front_check = memnew(CheckBox);
	in_front_check->set_text(TTRC("Drawn over the player"));
	in_front_check->connect(SceneStringName(toggled), callable_mp(this, &StudioStoryPage::_layer_front_toggled));
	_add_field_row(layer_grid, TTRC("In Front of Player"), in_front_check);

	layer_file_dialog = memnew(EditorFileDialog);
	layer_file_dialog->set_title(TTRC("Choose a Layer PNG"));
	layer_file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	layer_file_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	layer_file_dialog->add_filter("*.png", TTRC("PNG Images"));
	layer_file_dialog->connect("file_selected", callable_mp(this, &StudioStoryPage::_file_selected));
	layers_dialog->add_child(layer_file_dialog);

	layer_delete_dialog = memnew(ConfirmationDialog);
	layers_dialog->add_child(layer_delete_dialog);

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

	delete_dialog = memnew(ConfirmationDialog);
	add_child(delete_dialog);
	for (ConfirmationDialog *dialog : { delete_dialog, entity_delete_dialog, layer_delete_dialog }) {
		dialog->set_title(TTRC("Delete"));
		dialog->set_ok_button_text(TTRC("Delete"));
		StudioUI::style_delete_button(dialog->get_ok_button());
		dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioStoryPage::_delete_confirmed));
	}

	canvas_menu = memnew(PopupMenu);
	canvas_menu->connect(SceneStringName(id_pressed), callable_mp(this, &StudioStoryPage::_canvas_menu_id_pressed));
	add_child(canvas_menu);

	set_process_shortcut_input(true);
	_set_dirty(false);
	_fill_all();
}
