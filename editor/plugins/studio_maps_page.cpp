/**************************************************************************/
/*  studio_maps_page.cpp                                                  */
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

#include "studio_maps_page.h"

#include "core/input/input.h"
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
#include "editor/plugins/studio_database_page.h"
#include "scene/gui/popup_menu.h"
#include "editor/plugins/studio_npc_generator.h" // StudioNpc: pools, presets and idle frames.
#include "editor/plugins/studio_prop_pages.h"
#include "editor/plugins/studio_canvas_fx.h"
#include "scene/gui/color_picker.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI, StudioDoors, StudioDoorPicker, StudioAreas.
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/plugins/studio_scene3d_editor.h"
#include "editor/plugins/studio_folder_tree.h"
#include "editor/themes/editor_scale.h"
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
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_bar.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_container.h"
#include "scene/resources/font.h"
#include "scene/scene_string_names.h"

static constexpr const char *MAPS_DIR = "res://maps";
static constexpr const char *CHARACTERS_PATH = "res://data/characters.json";
static constexpr int MAP_SCHEMA_VERSION = 1;
static constexpr int DEFAULT_TILE_SIZE = 48;
static constexpr int DEFAULT_MAP_SIZE = 50;
static constexpr int MIN_MAP_SIZE = 10;
static constexpr int MAX_MAP_SIZE = 200;
static constexpr int MIN_TILE_SIZE = 8;
static constexpr int MAX_TILE_SIZE = 256;
static constexpr int MAX_PIXEL = MAX_MAP_SIZE * MAX_TILE_SIZE;
static constexpr double ZOOM_LEVELS[] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 };
static constexpr double MIN_CAMERA_ZOOM = 0.5;
static constexpr double MAX_CAMERA_ZOOM = 2.5;
static constexpr int DEFAULT_ZOOM_INDEX = 3;
// MZ row order of a 4-direction RPG sheet, matched to the cast's `facing`.
static constexpr const char *FACING_ROWS[] = { "down", "left", "right", "up" };

// Field specs for the five entity kinds. Cast, spawns, exits and triggers use tile coordinates
// (x, y = the top-left tile; width, height in tiles). Props use pixels (x, y = bottom-center).
enum MapFieldType {
	FIELD_TEXT,
	FIELD_PATH, // Text with a Browse button (a PNG for props).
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

struct MapFieldSpec {
	const char *key;
	const char *label;
	MapFieldType type;
	double min_value;
	double max_value;
	double default_value; // For FIELD_INT, FIELD_FLOAT and FIELD_BOOL.
	const char *options; // For FIELD_ENUM: comma-separated; the first is the default.
};

static const MapFieldSpec CAST_FIELDS[] = {
	{ "character_id", TTRC("Character"), FIELD_CHARACTER, 0, 0, 0, "" },
	{ "x", TTRC("Tile X"), FIELD_INT, 0, MAX_MAP_SIZE - 1, 0, "" },
	{ "y", TTRC("Tile Y"), FIELD_INT, 0, MAX_MAP_SIZE - 1, 0, "" },
	{ "facing", TTRC("Facing"), FIELD_ENUM, 0, 0, 0, "down,up,left,right" },
	{ "passable", TTRC("Passable"), FIELD_BOOL, 0, 0, 0, "" }, // Off (the default): solid, so the player can't walk through.
	{ "condition_switch", TTRC("Only When Switch"), FIELD_SWITCH, 0, 0, 0, "" }, // Stage 4C: empty means always.
	{ "condition_state", TTRC("Switch Is"), FIELD_ENUM, 0, 0, 0, "on,off" },
};

static const MapFieldSpec PROP_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "display_name", TTRC("Display Name"), FIELD_TEXT, 0, 0, 0, "" }, // Stage 4D: hover nameplates; empty uses the ID.
	{ "texture", TTRC("Texture"), FIELD_PATH, 0, 0, 0, "" },
	{ "npc_preset", TTRC("NPC Preset"), FIELD_NPC, 0, 0, 0, "" }, // Stage 4C.5: empty shows the Texture.
	{ "facing", TTRC("Facing"), FIELD_ENUM, 0, 0, 0, "down,up,left,right" },
	{ "passable", TTRC("Passable"), FIELD_BOOL, 0, 0, 0, "" }, // Off (the default): solid in Play.
	{ "x", TTRC("X (px)"), FIELD_INT, 0, MAX_PIXEL, 0, "" },
	{ "y", TTRC("Y (px)"), FIELD_INT, 0, MAX_PIXEL, 0, "" },
	{ "scale", TTRC("Scale"), FIELD_FLOAT, 0.05, 10.0, 1.0, "" },
	{ "above_player", TTRC("Above Player"), FIELD_BOOL, 0, 0, 0, "" },
	{ "condition_switch", TTRC("Only When Switch"), FIELD_SWITCH, 0, 0, 0, "" }, // Stage 4C: empty means always.
	{ "condition_state", TTRC("Switch Is"), FIELD_ENUM, 0, 0, 0, "on,off" },
};

// The Player (map["start"]). It has no ID: there's only ever one.
static const MapFieldSpec SPAWN_FIELDS[] = {
	{ "x", TTRC("Tile X"), FIELD_INT, 0, MAX_MAP_SIZE - 1, 0, "" },
	{ "y", TTRC("Tile Y"), FIELD_INT, 0, MAX_MAP_SIZE - 1, 0, "" },
	{ "facing", TTRC("Facing"), FIELD_ENUM, 0, 0, 0, "down,up,left,right" },
};

static const MapFieldSpec EXIT_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "display_name", TTRC("Display Name"), FIELD_TEXT, 0, 0, 0, "" }, // Stage 4D: hover nameplates; empty uses the ID.
	{ "x", TTRC("Tile X"), FIELD_INT, 0, MAX_MAP_SIZE - 1, 0, "" },
	{ "y", TTRC("Tile Y"), FIELD_INT, 0, MAX_MAP_SIZE - 1, 0, "" },
	{ "width", TTRC("Width (tiles)"), FIELD_INT, 1, MAX_MAP_SIZE, 1, "" },
	{ "height", TTRC("Height (tiles)"), FIELD_INT, 1, MAX_MAP_SIZE, 1, "" },
	{ "target_door", TTRC("Target Door"), FIELD_DOOR, 0, 0, 0, "" },
	{ "locked_message", TTRC("Locked Message"), FIELD_TEXT, 0, 0, 0, "" },
	{ "transition", TTRC("Transition"), FIELD_ENUM, 0, 0, 0, "fade,video" },
	{ "transition_video", TTRC("Transition Video"), FIELD_TEXT, 0, 0, 0, "" },
};

static const MapFieldSpec TRIGGER_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "display_name", TTRC("Display Name"), FIELD_TEXT, 0, 0, 0, "" }, // Stage 4D: hover nameplates; empty uses the ID.
	{ "type", TTRC("Type"), FIELD_ENUM, 0, 0, 0, "tripwire,interact,on_enter,auto" }, // Stage 4D Part 2: auto = Autorun on Area Enter.
	{ "x", TTRC("Tile X"), FIELD_INT, 0, MAX_MAP_SIZE - 1, 0, "" },
	{ "y", TTRC("Tile Y"), FIELD_INT, 0, MAX_MAP_SIZE - 1, 0, "" },
	{ "width", TTRC("Width (tiles)"), FIELD_INT, 1, MAX_MAP_SIZE, 1, "" },
	{ "height", TTRC("Height (tiles)"), FIELD_INT, 1, MAX_MAP_SIZE, 1, "" },
	{ "event_id", TTRC("Event ID"), FIELD_TEXT, 0, 0, 0, "" }, // An older trigger's dialogue_id is kept as-is.
	{ "once", TTRC("Once"), FIELD_BOOL, 0, 0, 1, "" },
	{ "condition_switch", TTRC("Only When Switch"), FIELD_SWITCH, 0, 0, 0, "" }, // Stage 4C: empty means always.
	{ "condition_state", TTRC("Switch Is"), FIELD_ENUM, 0, 0, 0, "on,off" },
};

// Stage 4D: point lights, centered on (x, y), and god rays, shining from (x, y).
static const MapFieldSpec LIGHT_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "x", TTRC("X (px)"), FIELD_INT, 0, MAX_PIXEL, 0, "" },
	{ "y", TTRC("Y (px)"), FIELD_INT, 0, MAX_PIXEL, 0, "" },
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

static const MapFieldSpec RAY_FIELDS[] = {
	{ "id", TTRC("ID"), FIELD_TEXT, 0, 0, 0, "" },
	{ "x", TTRC("X (px)"), FIELD_INT, 0, MAX_PIXEL, 0, "" },
	{ "y", TTRC("Y (px)"), FIELD_INT, 0, MAX_PIXEL, 0, "" },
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

struct MapFieldList {
	const MapFieldSpec *fields;
	int count;
};

static MapFieldList _get_fields(int p_kind) {
	switch (p_kind) {
		case StudioMapsPage::KIND_CHARACTER:
			return { CAST_FIELDS, int(std_size(CAST_FIELDS)) };
		case StudioMapsPage::KIND_PROP:
			return { PROP_FIELDS, int(std_size(PROP_FIELDS)) };
		case StudioMapsPage::KIND_SPAWN:
			return { SPAWN_FIELDS, int(std_size(SPAWN_FIELDS)) };
		case StudioMapsPage::KIND_EXIT:
			return { EXIT_FIELDS, int(std_size(EXIT_FIELDS)) };
		case StudioMapsPage::KIND_LIGHT:
			return { LIGHT_FIELDS, int(std_size(LIGHT_FIELDS)) };
		case StudioMapsPage::KIND_RAY:
			return { RAY_FIELDS, int(std_size(RAY_FIELDS)) };
		default:
			return { TRIGGER_FIELDS, int(std_size(TRIGGER_FIELDS)) };
	}
}

// Map file key, tab title, ID prefix and canvas color for each kind. The Player is map["start"], one
// Dictionary rather than a list. Exit IDs are Door IDs, made by _add_entity.
static constexpr const char *KIND_KEYS[] = { "characters", "props", "start", "exits", "triggers", "lights", "god_rays" };
static constexpr const char *KIND_TITLES[] = { TTRC("Cast"), TTRC("Props"), TTRC("Spawns"), TTRC("Exits"), TTRC("Triggers"), TTRC("Lights"), TTRC("God Rays") };
static constexpr const char *KIND_ID_PREFIXES[] = { "", "prop", "", "", "trigger", "light", "ray" };
static const Color KIND_COLORS[] = { Color(0.35, 0.6, 1.0), Color(0.9, 0.9, 0.5), Color(0.35, 0.9, 0.45), Color(1.0, 0.6, 0.2), Color(0.75, 0.45, 1.0), Color(1.0, 0.82, 0.35), Color(1.0, 0.95, 0.7) };

static constexpr const char *TOOL_LABELS[] = { TTRC("Paint Tile"), TTRC("Erase Tile"), TTRC("Toggle Collision"), TTRC("Place Entity") };
static constexpr const char *TOOL_TOOLTIPS[] = {
	TTRC("Paint the palette's selected tile. Drag to paint several cells."),
	TTRC("Clear tiles. Drag to clear several cells."),
	TTRC("Block or unblock cells. A drag sets every cell to the first cell's new state."),
	TTRC("Move the selected item of the active tab to the clicked tile (props: to the clicked pixel)."),
};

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

// True if p_id looks like <installment>_ch<NN>_map_<slug>.
static bool _matches_map_pattern(const String &p_id, const String &p_installment_id) {
	const String prefix = p_installment_id + "_ch";
	if (p_installment_id.is_empty() || !p_id.begins_with(prefix) || p_id.length() < prefix.length() + 2) {
		return false;
	}
	const String rest = p_id.substr(prefix.length() + 2);
	return p_id.substr(prefix.length(), 2).is_valid_int() && rest.begins_with("_map_") && rest.length() > String("_map_").length();
}

static Ref<Texture2D> _load_texture(const String &p_path) {
	if (p_path.is_empty() || !ResourceLoader::exists(p_path, "Texture2D")) {
		return Ref<Texture2D>();
	}
	return ResourceLoader::load(p_path, "Texture2D");
}

// Returns a p_height x p_width grid of ints, copying what fits from p_value and filling the rest.
static Array _normalize_grid(const Variant &p_value, int p_width, int p_height, int p_fill, int p_min, int p_max) {
	const Array rows_in = p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array();
	Array rows;
	for (int y = 0; y < p_height; y++) {
		const Array row_in = (y < rows_in.size() && rows_in[y].get_type() == Variant::ARRAY) ? Array(rows_in[y]) : Array();
		Array row;
		for (int x = 0; x < p_width; x++) {
			const Variant cell = x < row_in.size() ? row_in[x] : Variant(p_fill);
			const bool number = cell.get_type() == Variant::INT || cell.get_type() == Variant::FLOAT;
			row.push_back(number ? CLAMP(int(cell), p_min, p_max) : p_fill);
		}
		rows.push_back(row);
	}
	return rows;
}

// One row per line, so a tile map stays readable and diffs well in git. p_indent is the
// indentation of the key that holds the grid.
static String _grid_to_json(const Array &p_rows, const String &p_indent) {
	String text = "[\n";
	for (int y = 0; y < p_rows.size(); y++) {
		const Array row = p_rows[y];
		PackedStringArray cells;
		for (int x = 0; x < row.size(); x++) {
			cells.push_back(itos(int(row[x])));
		}
		text += p_indent + "\t[" + String(", ").join(cells) + "]" + (y + 1 < p_rows.size() ? ",\n" : "\n");
	}
	return text + p_indent + "]";
}

static Dictionary _make_layer(const String &p_name, int p_width, int p_height) {
	Dictionary layer;
	layer["name"] = p_name;
	layer["visible"] = true;
	layer["tiles"] = _normalize_grid(Array(), p_width, p_height, -1, -1, 1 << 20);
	return layer;
}

// Fills in missing fields of an entity and turns JSON numbers back into ints. Unknown keys are kept.
static void _normalize_entity(Dictionary &r_entity, int p_kind) {
	const MapFieldList list = _get_fields(p_kind);
	for (int i = 0; i < list.count; i++) {
		const MapFieldSpec &field = list.fields[i];
		switch (field.type) {
			case FIELD_TEXT:
			case FIELD_PATH:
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
			case FIELD_INT:
				r_entity[field.key] = CLAMP(_get_int(r_entity, field.key, int(field.default_value)), int(field.min_value), int(field.max_value));
				break;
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

// Checks the shape of a parsed map file. Returns an empty string if it can be edited safely.
static String _check_map_structure(const Variant &p_data) {
	if (p_data.get_type() != Variant::DICTIONARY) {
		return TTR("The file isn't a JSON object.");
	}
	const Dictionary data = p_data;
	const char *grid_keys[] = { "ground", "collision" }; // "ground" is the pre-layers format.
	for (const char *key : grid_keys) {
		if (!data.has(key)) {
			continue;
		}
		if (data[key].get_type() != Variant::ARRAY) {
			return vformat(TTR("\"%s\" isn't a list of rows."), key);
		}
		const Array rows = data[key];
		for (int y = 0; y < rows.size(); y++) {
			if (rows[y].get_type() != Variant::ARRAY) {
				return vformat(TTR("Row %d of \"%s\" isn't a list."), y + 1, key);
			}
		}
	}
	if (data.has("layers")) {
		if (data["layers"].get_type() != Variant::ARRAY) {
			return TTR("\"layers\" isn't a list.");
		}
		const Array layers = data["layers"];
		for (int i = 0; i < layers.size(); i++) {
			if (layers[i].get_type() != Variant::DICTIONARY) {
				return vformat(TTR("Layer %d isn't an object."), i + 1);
			}
			const Variant tiles = Dictionary(layers[i]).get("tiles", Array());
			if (tiles.get_type() != Variant::ARRAY) {
				return vformat(TTR("Layer %d's \"tiles\" isn't a list of rows."), i + 1);
			}
			const Array rows = tiles;
			for (int y = 0; y < rows.size(); y++) {
				if (rows[y].get_type() != Variant::ARRAY) {
					return vformat(TTR("Row %d of layer %d isn't a list."), y + 1, i + 1);
				}
			}
		}
	}
	if (data.has("start") && data["start"].get_type() != Variant::DICTIONARY) {
		return TTR("\"start\" isn't an object.");
	}
	const char *list_keys[] = { "characters", "props", "spawns", "exits", "triggers" };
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
	return String();
}

// Brings a map up to the current format. Returns a note about what changed (empty if nothing worth
// mentioning): spawns become the single start.
static String _normalize_map(Dictionary &r_map) {
	String note;
	r_map["schema_version"] = _get_int(r_map, "schema_version", MAP_SCHEMA_VERSION);
	r_map["id"] = _get_string(r_map, "id");
	r_map["title"] = _get_string(r_map, "title");
	r_map["chapter"] = CLAMP(_get_int(r_map, "chapter", 1), 1, 99);
	r_map["tile_size"] = CLAMP(_get_int(r_map, "tile_size", DEFAULT_TILE_SIZE), MIN_TILE_SIZE, MAX_TILE_SIZE);
	const int width = CLAMP(_get_int(r_map, "width", DEFAULT_MAP_SIZE), MIN_MAP_SIZE, MAX_MAP_SIZE);
	const int height = CLAMP(_get_int(r_map, "height", DEFAULT_MAP_SIZE), MIN_MAP_SIZE, MAX_MAP_SIZE);
	r_map["width"] = width;
	r_map["height"] = height;
	r_map["tileset"] = _get_string(r_map, "tileset");
	r_map["music"] = _get_string(r_map, "music");
	r_map["camera_zoom"] = CLAMP(_get_float(r_map, "camera_zoom", 1.0), MIN_CAMERA_ZOOM, MAX_CAMERA_ZOOM);
	r_map["camera_offset_x"] = CLAMP(_get_int(r_map, "camera_offset_x", 0), -MAX_PIXEL, MAX_PIXEL);
	r_map["camera_offset_y"] = CLAMP(_get_int(r_map, "camera_offset_y", 0), -MAX_PIXEL, MAX_PIXEL);

	// Tile layers, bottom to top. A pre-layers map's single "ground" grid becomes one "Ground" layer.
	Array layers;
	const Variant layers_value = r_map.get("layers", Variant());
	if (layers_value.get_type() == Variant::ARRAY) {
		const Array layers_in = layers_value;
		for (int i = 0; i < layers_in.size(); i++) {
			Dictionary layer = layers_in[i];
			const String name = _get_string(layer, "name");
			layer["name"] = name.is_empty() ? vformat("Layer %d", i + 1) : name;
			layer["visible"] = _get_bool(layer, "visible", true);
			layer["tiles"] = _normalize_grid(layer.get("tiles", Array()), width, height, -1, -1, 1 << 20);
			layers.push_back(layer);
		}
	} else if (r_map.has("ground")) {
		Dictionary ground = _make_layer("Ground", width, height);
		ground["tiles"] = _normalize_grid(r_map["ground"], width, height, -1, -1, 1 << 20);
		layers.push_back(ground);
	}
	if (layers.is_empty()) {
		layers.push_back(_make_layer("Ground", width, height));
	}
	r_map.erase("ground");
	r_map["layers"] = layers;
	r_map["collision"] = _normalize_grid(r_map.get("collision", Array()), width, height, 0, 0, 1);

	// The single Player start. Older maps' spawns load as start (the one named "start", else the first).
	Dictionary start;
	if (r_map.get("start", Variant()).get_type() == Variant::DICTIONARY) {
		start = r_map["start"];
	} else {
		const Array spawns = r_map.get("spawns", Array());
		for (int i = 0; i < spawns.size(); i++) {
			if (start.is_empty() || _get_string(spawns[i], "id") == "start") {
				start = Dictionary(spawns[i]).duplicate();
			}
		}
		if (spawns.size() > 1) {
			note = vformat(TTR("This map had %d spawns. Doors now bring the player to other doors, so only the Player start is kept; the others are dropped when you save."), spawns.size());
		}
		start.erase("id");
		if (start.is_empty()) {
			start["x"] = width / 2;
			start["y"] = height / 2;
		}
	}
	r_map.erase("spawns");
	_normalize_entity(start, StudioMapsPage::KIND_SPAWN);
	start["x"] = MIN(int(start["x"]), width - 1);
	start["y"] = MIN(int(start["y"]), height - 1);
	r_map["start"] = start;

	for (int kind = 0; kind < StudioMapsPage::KIND_MAX; kind++) {
		if (kind == StudioMapsPage::KIND_SPAWN) {
			continue;
		}
		Array entities = r_map.get(KIND_KEYS[kind], Array());
		for (int i = 0; i < entities.size(); i++) {
			Dictionary entity = entities[i];
			_normalize_entity(entity, kind);
		}
		r_map[KIND_KEYS[kind]] = entities;
	}

	// Spec key order first, then any keys Studio doesn't know, so converted files save tidily.
	const char *ordered_keys[] = { "schema_version", "id", "title", "chapter", "tile_size", "width", "height", "tileset", "music", "camera_zoom", "camera_offset_x", "camera_offset_y", "layers", "collision", "props", "characters", "start", "exits", "triggers" };
	Dictionary ordered;
	for (const char *key : ordered_keys) {
		ordered[key] = r_map[key];
	}
	const Array keys = r_map.keys();
	for (int i = 0; i < keys.size(); i++) {
		if (!ordered.has(keys[i])) {
			ordered[keys[i]] = r_map[keys[i]];
		}
	}
	r_map = ordered;
	return note;
}

// The map as file text: tab-indented JSON, with each grid one row per line. Layer tiles sit three
// levels deep (map -> layers -> layer), collision one level deep.
static String _map_to_text(const Dictionary &p_map) {
	Dictionary out = p_map.duplicate();
	const Array layers = p_map.get("layers", Array());
	Array out_layers;
	for (int i = 0; i < layers.size(); i++) {
		Dictionary layer = Dictionary(layers[i]).duplicate();
		layer["tiles"] = vformat("__STUDIO_LAYER_%d__", i);
		out_layers.push_back(layer);
	}
	out["layers"] = out_layers;
	out["collision"] = "__STUDIO_COLLISION__";
	String text = JSON::stringify(out, "\t", false);
	for (int i = 0; i < layers.size(); i++) {
		text = text.replace(vformat("\"__STUDIO_LAYER_%d__\"", i), _grid_to_json(Dictionary(layers[i])["tiles"], "\t\t\t"));
	}
	return text.replace("\"__STUDIO_COLLISION__\"", _grid_to_json(p_map["collision"], "\t")) + "\n";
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
		case StudioMapsPage::KIND_CHARACTER: {
			const String id = _get_string(p_entity, "character_id");
			return vformat("%s @ (%d, %d)%s", id.is_empty() ? TTR("(no character)") : id, position.x, position.y, _get_bool(p_entity, "passable", false) ? TTR("  [passable]") : String());
		}
		case StudioMapsPage::KIND_PROP:
			return vformat("%s @ (%d, %d) px", _get_string(p_entity, "id"), position.x, position.y);
		case StudioMapsPage::KIND_SPAWN:
			return vformat(TTR("Player @ (%d, %d)"), position.x, position.y);
		case StudioMapsPage::KIND_EXIT: {
			const String target = _get_string(p_entity, "target_door");
			return vformat("%s -> %s", _get_string(p_entity, "id"), target.is_empty() ? TTR("(not linked)") : target);
		}
		case StudioMapsPage::KIND_TRIGGER: {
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
	if (p_kind != StudioMapsPage::KIND_PROP) {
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
// work. Signals stay connected to the SpinBox.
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

Array StudioMapsPage::_get_entities(int p_kind) const {
	if (p_kind == KIND_SPAWN) {
		// The Player is the only spawn. The Array holds map["start"] itself, so edits write through.
		Array player;
		if (map.get("start", Variant()).get_type() == Variant::DICTIONARY) {
			player.push_back(map["start"]);
		}
		return player;
	}
	return map.get(KIND_KEYS[p_kind], Array());
}

Dictionary StudioMapsPage::_get_entity(int p_kind, int p_index) const {
	const Array entities = _get_entities(p_kind);
	if (p_index < 0 || p_index >= entities.size()) {
		return Dictionary();
	}
	return entities[p_index];
}

int StudioMapsPage::_get_width() const {
	return map.get("width", DEFAULT_MAP_SIZE);
}

int StudioMapsPage::_get_height() const {
	return map.get("height", DEFAULT_MAP_SIZE);
}

int StudioMapsPage::_get_tile_size() const {
	return map.get("tile_size", DEFAULT_TILE_SIZE);
}

int StudioMapsPage::_get_tileset_columns() const {
	return tileset_texture.is_valid() ? tileset_texture->get_width() / _get_tile_size() : 0;
}

void StudioMapsPage::_set_dirty(bool p_dirty) {
	dirty = p_dirty;
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioMapsPage::set_dirty_callback(const Callable &p_callback) {
	dirty_callback = p_callback;
	editor_3d->set_dirty_callback(p_callback);
}

bool StudioMapsPage::has_unsaved_changes() const {
	return dirty || editor_3d->has_unsaved_changes();
}

bool StudioMapsPage::has_unsaved_edits_to(const String &p_path) const {
	return (map_open && dirty && loaded_path == p_path) || editor_3d->has_unsaved_edits_to(p_path);
}

void StudioMapsPage::_world_changed(int p_index) {
	tile_columns->set_visible(p_index == 0);
	editor_3d->set_visible(p_index == 1);
}

bool StudioMapsPage::save_if_dirty(String &r_summary) {
	if (dirty) {
		if (!_save_map()) {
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

void StudioMapsPage::_set_status(const String &p_text) {
	status_label->set_text(p_text);
}

// Character IDs for the Cast picker, plus each character's RPG sheet for drawing placed cast.
void StudioMapsPage::_load_characters() {
	character_ids.clear();
	character_names.clear();
	rpg_sprites.clear();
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
			const Dictionary character = characters[i];
			const String id = _get_string(character, "id");
			if (id.is_empty()) {
				continue;
			}
			character_ids.push_back(id);
			character_names[id] = _get_string(character, "display_name");
			RpgSprite sprite;
			sprite.texture = _load_texture(_get_string(character, "rpg_sprite_sheet"));
			sprite.columns = CLAMP(_get_int(character, "rpg_columns", 3), 1, 64);
			sprite.rows = CLAMP(_get_int(character, "rpg_rows", 4), 1, 64);
			rpg_sprites.insert(id, sprite);
		}
	}
}

Array StudioMapsPage::_get_layers() const {
	return map.get("layers", Array());
}

Dictionary StudioMapsPage::_get_current_layer() const {
	const Array layers = _get_layers();
	return (current_layer >= 0 && current_layer < layers.size()) ? Dictionary(layers[current_layer]) : Dictionary();
}

// ---------------------------------------------------------------------------
// Map files.

void StudioMapsPage::_refresh_map_list() {
	map_files.clear();
	Array entries;
	const bool folder_exists = DirAccess::dir_exists_absolute(MAPS_DIR);
	if (folder_exists) {
		PackedStringArray files = DirAccess::get_files_at(MAPS_DIR);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() != "json") {
				continue;
			}
			const String path = String(MAPS_DIR).path_join(file);
			const Dictionary data = StudioAreas::read(path);
			if (StudioScene3D::is_3d(data)) {
				continue; // 3D maps are listed in the 3D Map view.
			}
			map_files.push_back(path);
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
	map_tree->set_entries(entries);
	// Installments made before Stage 3C have no res://maps; saving creates it, so New Map only needs an installment.
	new_map_button->set_disabled(!folder_exists && installment_id.is_empty());
	if (!folder_exists) {
		_set_status(installment_id.is_empty() ? TTR("There's no installment yet. Use \"Initialize Installment\" in the bar above.") : TTR("There's no res://maps folder yet. It's created when you save your first map."));
	}
	_select_loaded_in_list();
}

void StudioMapsPage::_select_loaded_in_list() {
	map_tree->select_index(loaded_path.is_empty() ? -1 : map_files.find(loaded_path));
}

// ---------------------------------------------------------------------------
// Map management: folders, Rename, Duplicate and Delete (see STUDIO_SPEC.md, "Scene and map management").

PackedStringArray StudioMapsPage::_get_selected_map_paths() const {
	PackedStringArray paths;
	for (int index : map_tree->get_selected_indices()) {
		if (index >= 0 && index < map_files.size()) {
			paths.push_back(map_files[index]);
		}
	}
	if (paths.is_empty() && map_open && !loaded_path.is_empty()) {
		paths.push_back(loaded_path);
	}
	return paths;
}

bool StudioMapsPage::_is_map_unsaved(const String &p_path) const {
	if (map_open && dirty && loaded_path == p_path) {
		return true;
	}
	return area_unsaved_callback.is_valid() && bool(area_unsaved_callback.call(p_path));
}

// Moving writes the "folder" field straight to each file; the open map gets it in memory too, so its
// unsaved edits stay unsaved and a later save keeps the folder. (Map undo steps hold only the grids.)
void StudioMapsPage::_move_maps(const PackedInt32Array &p_indices, const String &p_folder) {
	PackedStringArray errors;
	int moved = 0;
	for (int index : p_indices) {
		if (index < 0 || index >= map_files.size()) {
			continue;
		}
		const String path = map_files[index];
		if (map_open && path == loaded_path) {
			if (p_folder.is_empty()) {
				map.erase("folder");
			} else {
				map["folder"] = p_folder;
			}
		}
		const String error = StudioAreas::set_folder(path, p_folder);
		if (error.is_empty()) {
			moved++;
		} else {
			errors.push_back(error);
		}
	}
	_refresh_map_list();
	String status = p_folder.is_empty() ? vformat(TTR("Moved %d map(s) out of their folder."), moved) : vformat(TTR("Moved %d map(s) to %s."), moved, p_folder);
	if (!errors.is_empty()) {
		status += "\n" + String("\n").join(errors);
	}
	_set_status(status);
}

void StudioMapsPage::_map_tree_request(const PackedInt32Array &p_indices, int p_id) {
	_map_menu_action(p_id, p_indices);
}

void StudioMapsPage::_map_menu_action(int p_id, const PackedInt32Array &p_indices) {
	PackedStringArray paths;
	for (int index : p_indices) {
		if (index >= 0 && index < map_files.size()) {
			paths.push_back(map_files[index]);
		}
	}
	if (paths.is_empty()) {
		return;
	}
	switch (p_id) {
		case MAP_MENU_RENAME:
			area_actions->request_rename(paths[0]);
			break;
		case MAP_MENU_DUPLICATE:
			for (const String &path : paths) {
				area_actions->duplicate(path); // Each copy is reported and listed.
			}
			break;
		case MAP_MENU_DELETE:
			area_actions->request_delete(paths);
			break;
	}
}

void StudioMapsPage::_map_button_pressed(int p_id) {
	const PackedStringArray paths = _get_selected_map_paths();
	if (paths.is_empty()) {
		_set_status(TTR("Select a map in the list first."));
		return;
	}
	PackedInt32Array indices;
	for (const String &path : paths) {
		indices.push_back(map_files.find(path));
	}
	_map_menu_action(p_id, indices);
}

// After Rename (old -> new), Duplicate ("" -> new) or Delete (old -> "").
void StudioMapsPage::_area_action_done(const String &p_old_path, const String &p_new_path, const String &p_status) {
	if (!p_old_path.is_empty() && map_open && p_old_path == loaded_path) {
		if (p_new_path.is_empty()) {
			_close_map();
		} else {
			_open_map_file(p_new_path); // Renamed: it had no unsaved edits, so reopen it under its new name.
		}
	} else if (p_old_path.is_empty() && !p_new_path.is_empty() && !dirty) {
		_open_map_file(p_new_path); // Show the new copy.
	}
	_refresh_map_list();
	if (!p_status.is_empty()) {
		_set_status(p_status);
	}
}

void StudioMapsPage::_open_map_file(const String &p_path) {
	Ref<JSON> json;
	json.instantiate();
	const Error err = json->parse(FileAccess::get_file_as_string(p_path));
	const String problem = err != OK ? vformat(TTR("line %d: %s"), json->get_error_line(), json->get_error_message()) : _check_map_structure(json->get_data());
	if (!problem.is_empty()) {
		// Never edit (and later overwrite) a file that couldn't be read.
		_set_status(vformat(TTR("%s can't be opened (%s). Fix it, then select it again."), p_path, problem));
		_select_loaded_in_list();
		return;
	}

	map = json->get_data();
	const bool legacy_ground = map.has("ground") && !map.has("layers");
	const String note = _normalize_map(map);
	loaded_path = p_path;
	map_open = true;
	undo_stack.clear();
	redo_stack.clear();
	_set_dirty(false);
	_fill_all();
	_select_loaded_in_list();
	String status = legacy_ground ? vformat(TTR("Opened %s. Its single ground grid is now the \"Ground\" layer; saving writes the new layers format."), p_path) : vformat(TTR("Opened %s."), p_path);
	if (!note.is_empty()) {
		status += "\n" + note;
	}
	_set_status(status);
}

void StudioMapsPage::_create_new_map() {
	const String prefix = (installment_id.is_empty() ? String("map") : installment_id) + "_ch01_map_";
	String id;
	for (int n = 1;; n++) {
		id = prefix + String::num_int64(n).pad_zeros(2);
		if (!FileAccess::exists(String(MAPS_DIR).path_join(id + ".json"))) {
			break;
		}
	}

	Dictionary start;
	start["x"] = DEFAULT_MAP_SIZE / 2;
	start["y"] = DEFAULT_MAP_SIZE / 2;
	start["facing"] = "down";

	// Key order here is the order written to the map file (see STUDIO_SPEC.md, "Map format decisions").
	map = Dictionary();
	map["schema_version"] = MAP_SCHEMA_VERSION;
	map["id"] = id;
	map["title"] = TTR("New Map");
	map["chapter"] = 1;
	map["tile_size"] = DEFAULT_TILE_SIZE;
	map["width"] = DEFAULT_MAP_SIZE;
	map["height"] = DEFAULT_MAP_SIZE;
	map["tileset"] = "";
	map["music"] = "";
	map["camera_zoom"] = 1.0;
	map["camera_offset_x"] = 0;
	map["camera_offset_y"] = 0;
	Array layers;
	layers.push_back(_make_layer("Ground", DEFAULT_MAP_SIZE, DEFAULT_MAP_SIZE));
	map["layers"] = layers;
	map["collision"] = _normalize_grid(Array(), DEFAULT_MAP_SIZE, DEFAULT_MAP_SIZE, 0, 0, 1);
	map["props"] = Array();
	map["characters"] = Array();
	map["start"] = start;
	map["exits"] = Array();
	map["triggers"] = Array();
	map["created"] = StudioFolders::now(); // For the Most Recent sort.

	loaded_path = String();
	map_open = true;
	undo_stack.clear();
	redo_stack.clear();
	current_layer = 0;
	_fill_all();
	_set_dirty(true);
	_select_loaded_in_list();
	_set_status(vformat(TTR("New map %s. It's saved to res://maps/%s.json when you press Save All (Ctrl+S)."), id, id));
	id_edit->grab_focus();
	id_edit->select_all();
}

void StudioMapsPage::_close_map() {
	map = Dictionary();
	loaded_path = String();
	map_open = false;
	_set_dirty(false);
	_fill_all();
}

void StudioMapsPage::_map_list_selected(int p_index) {
	if (p_index < 0 || p_index >= map_files.size() || map_files[p_index] == loaded_path) {
		return;
	}
	if (dirty) {
		pending_action = p_index;
		_select_loaded_in_list(); // Keep showing the open map until the user decides.
		discard_dialog->popup_centered();
		return;
	}
	_open_map_file(map_files[p_index]);
}

// Double-clicking the open map in the list opens its Layers popup.
void StudioMapsPage::_map_list_activated(int p_index) {
	if (map_open && p_index >= 0 && p_index < map_files.size() && map_files[p_index] == loaded_path) {
		_open_layers_popup();
	}
}

void StudioMapsPage::_new_map_pressed() {
	if (dirty) {
		pending_action = PENDING_NEW_MAP;
		discard_dialog->popup_centered();
		return;
	}
	_create_new_map();
}

void StudioMapsPage::_discard_confirmed() {
	const int action = pending_action;
	pending_action = PENDING_NONE;
	_set_dirty(false);
	if (action == PENDING_NEW_MAP) {
		_create_new_map();
	} else if (action >= 0 && action < map_files.size()) {
		_open_map_file(map_files[action]);
	}
}

bool StudioMapsPage::_save_map() {
	if (!map_open) {
		return false;
	}

	PackedStringArray problems;
	const String id = map["id"];
	if (!_is_valid_id(id)) {
		problems.push_back(vformat(TTR("Map ID \"%s\" isn't valid. Use lowercase letters, digits and _, and don't start with a digit."), id));
	}
	const String path = String(MAPS_DIR).path_join(id + ".json");
	if (problems.is_empty() && FileAccess::exists(path) && path != loaded_path) {
		problems.push_back(vformat(TTR("%s already exists. Choose another Map ID."), path));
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
		EditorNode::get_singleton()->show_warning(String("\n").join(problems), TTR("Map Not Saved"));
		return false;
	}

	const String text = _map_to_text(map);
	Error err = OK;
	if (!DirAccess::dir_exists_absolute(MAPS_DIR)) {
		err = DirAccess::make_dir_recursive_absolute(MAPS_DIR);
		if (err != OK) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't create the folder %s (error %d)."), MAPS_DIR, err));
			return false;
		}
	}
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(text)) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), path, file.is_null() ? err : ERR_FILE_CANT_WRITE));
		return false;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}

	String status = vformat(TTR("Saved %s."), path);
	if (!loaded_path.is_empty() && loaded_path != path) {
		status += "\n" + vformat(TTR("The ID changed, so this was saved as a new file. %s is still there."), loaded_path);
	}
	if (!_matches_map_pattern(id, installment_id)) {
		// The naming rule is a convention, so it's a reminder and doesn't block saving.
		status += "\n" + vformat(TTR("The ID doesn't follow the %s_ch<NN>_map_<slug> naming rule."), installment_id.is_empty() ? String("<installment>") : installment_id);
	}
	loaded_path = path;
	_set_dirty(false);
	_refresh_map_list();
	_set_status(status);
	return true;
}

Error StudioMapsPage::write_map_file(const String &p_path, const Dictionary &p_map) {
	Dictionary data = p_map.duplicate(true);
	_normalize_map(data);
	_strip_unused_conditions(data);
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return err;
	}
	if (!file->store_string(_map_to_text(data))) {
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

void StudioMapsPage::_fill_all() {
	inspector->set_visible(map_open);
	layers_button->set_disabled(!map_open);
	if (!map_open) {
		layers_dialog->hide();
		entity_dialog->hide();
	}
	for (int kind = 0; kind < KIND_MAX; kind++) {
		current_entity[kind] = -1;
	}
	if (map_open) {
		_fill_settings();
		_reload_tileset();
		_reload_prop_textures();
		current_layer = CLAMP(current_layer, 0, _get_layers().size() - 1);
		_rebuild_layer_list();
		_select_layer(current_layer);
		for (int kind = 0; kind < KIND_MAX; kind++) {
			_rebuild_entity_list(kind);
			_select_entity(kind, kind == KIND_SPAWN ? 0 : -1); // The Player is preselected, so a click moves it.
		}
	} else {
		tileset_texture.unref();
		prop_textures.clear();
		palette->set_custom_minimum_size(Size2());
	}
	_update_undo_buttons();
	_update_canvas_size();
	palette->queue_redraw();
	canvas->queue_redraw();
}

void StudioMapsPage::_fill_settings() {
	updating_fields = true;
	id_edit->set_text(map["id"]);
	title_edit->set_text(map["title"]);
	chapter_spin->set_value_no_signal(map["chapter"]);
	width_spin->set_value_no_signal(map["width"]);
	height_spin->set_value_no_signal(map["height"]);
	tile_size_spin->set_value_no_signal(map["tile_size"]);
	tileset_edit->set_text(map["tileset"]);
	music_edit->set_text(map["music"]);
	camera_zoom_spin->set_value_no_signal(map["camera_zoom"]);
	camera_offset_x_spin->set_value_no_signal(map["camera_offset_x"]);
	camera_offset_y_spin->set_value_no_signal(map["camera_offset_y"]);
	updating_fields = false;
	_fill_ambience_fields();
	_fill_atmosphere_fields();
}

// ---------------------------------------------------------------------------
// Ambience Crowd (Stage 4C.5): the pool and Switch dropdowns are rebuilt each time, keeping an ID that's
// no longer there so it isn't lost.

void StudioMapsPage::_fill_ambience_fields() {
	const String pool = _get_string(map, "ambience_pool");
	const String condition = _get_string(map, "ambience_switch");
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
	const int legacy_density = CLAMP(_get_int(map, "ambience_density", DEFAULT_AMBIENCE_DENSITY), 0, MAX_AMBIENCE_DENSITY);
	ambience_density_min_spin->set_value_no_signal(CLAMP(_get_int(map, "ambience_density_min", legacy_density), 0, MAX_AMBIENCE_DENSITY));
	ambience_density_max_spin->set_value_no_signal(CLAMP(_get_int(map, "ambience_density_max", legacy_density), 0, MAX_AMBIENCE_DENSITY));
	ambience_spawn_min_spin->set_value_no_signal(CLAMP(_get_float(map, "ambience_spawn_min", DEFAULT_AMBIENCE_SPAWN_MIN), 0.5, 30.0));
	ambience_spawn_max_spin->set_value_no_signal(CLAMP(_get_float(map, "ambience_spawn_max", DEFAULT_AMBIENCE_SPAWN_MAX), 0.5, 30.0));
	const String behavior = _get_string(map, "ambience_behavior");
	int behavior_index = 0;
	for (int b = 0; b < int(std_size(AMBIENCE_BEHAVIORS)); b++) {
		if (behavior == AMBIENCE_BEHAVIORS[b]) {
			behavior_index = b;
		}
	}
	ambience_behavior_option->select(behavior_index);
	ambience_state_option->select(_get_string(map, "ambience_state") == "off" ? 1 : 0);
	updating_fields = false;
	SpinBox *range_spins[] = { ambience_density_min_spin, ambience_density_max_spin, ambience_spawn_min_spin, ambience_spawn_max_spin };
	for (SpinBox *spin : range_spins) {
		spin->set_editable(!pool.is_empty());
	}
	ambience_behavior_option->set_disabled(pool.is_empty());
	ambience_switch_option->set_disabled(pool.is_empty());
	ambience_state_option->set_disabled(pool.is_empty() || condition.is_empty());
}

void StudioMapsPage::_ambience_changed() {
	if (updating_fields || !map_open) {
		return;
	}
	const int pool_index = ambience_pool_option->get_selected();
	const String pool = pool_index >= 0 ? String(ambience_pool_option->get_item_metadata(pool_index)) : String();
	if (pool.is_empty()) {
		map.erase("ambience_pool");
		const char *range_keys[] = { "ambience_density", "ambience_density_min", "ambience_density_max", "ambience_spawn_min", "ambience_spawn_max", "ambience_behavior" };
		for (const char *key : range_keys) {
			map.erase(key);
		}
		map.erase("ambience_switch");
		map.erase("ambience_state");
	} else {
		const int switch_index = ambience_switch_option->get_selected();
		map["ambience_pool"] = pool;
		map.erase("ambience_density"); // Older single density: replaced by the range.
		int density_min = int(ambience_density_min_spin->get_value());
		int density_max = int(ambience_density_max_spin->get_value());
		double spawn_min = ambience_spawn_min_spin->get_value();
		double spawn_max = ambience_spawn_max_spin->get_value();
		// Keep min <= max: moving one end past the other drags the other end along.
		const int old_density_min = _get_int(map, "ambience_density_min", -1);
		const double old_spawn_min = _get_float(map, "ambience_spawn_min", -1.0);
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
		map["ambience_density_min"] = density_min;
		map["ambience_density_max"] = density_max;
		map["ambience_spawn_min"] = spawn_min;
		map["ambience_spawn_max"] = spawn_max;
		const int behavior_index = ambience_behavior_option->get_selected();
		if (behavior_index > 0 && behavior_index < int(std_size(AMBIENCE_BEHAVIORS))) {
			map["ambience_behavior"] = AMBIENCE_BEHAVIORS[behavior_index];
		} else {
			map.erase("ambience_behavior");
		}
		map["ambience_switch"] = switch_index >= 0 ? String(ambience_switch_option->get_item_metadata(switch_index)) : String();
		map["ambience_state"] = ambience_state_option->get_selected() == 1 ? "off" : "on";
	}
	_fill_ambience_fields(); // Enables the fields that apply.
	_set_dirty(true);
}

// Resizes ground and collision to the current width and height, keeping the cells that still fit.
void StudioMapsPage::_resize_grids() {
	Array layers = _get_layers();
	for (int i = 0; i < layers.size(); i++) {
		Dictionary layer = layers[i];
		layer["tiles"] = _normalize_grid(layer["tiles"], _get_width(), _get_height(), -1, -1, 1 << 20);
	}
	map["collision"] = _normalize_grid(map["collision"], _get_width(), _get_height(), 0, 0, 1);
}

// ---------------------------------------------------------------------------
// Layers popup. Index 0 is drawn first (the bottom layer). Paint Tile and Erase Tile work on the
// layer selected here.

void StudioMapsPage::_open_layers_popup() {
	if (!map_open) {
		return;
	}
	_rebuild_layer_list();
	_select_layer(current_layer);
	layers_dialog->set_title(vformat(TTR("Tile Layers - %s"), String(map["id"])));
	if (!layers_dialog->is_visible()) {
		layers_dialog->popup_centered_clamped(Size2(380, 420) * EDSCALE, 0.8);
	}
}

void StudioMapsPage::_rebuild_layer_list() {
	layer_list->clear();
	const Array layers = _get_layers();
	for (int i = 0; i < layers.size(); i++) {
		const Dictionary layer = layers[i];
		layer_list->add_item(bool(layer["visible"]) ? String(layer["name"]) : vformat(TTR("%s (hidden)"), String(layer["name"])));
	}
}

void StudioMapsPage::_select_layer(int p_index) {
	const int count = _get_layers().size();
	current_layer = CLAMP(p_index, 0, count - 1);
	if (count > 0) {
		layer_list->select(current_layer);
		layer_list->ensure_current_is_visible();
	}
	remove_layer_button->set_disabled(count <= 1); // A map always keeps one layer.
	layer_up_button->set_disabled(current_layer >= count - 1);
	layer_down_button->set_disabled(current_layer <= 0);
	const Dictionary layer = _get_current_layer();
	updating_fields = true;
	layer_name_edit->set_text(layer.get("name", String()));
	layer_visible_check->set_pressed_no_signal(layer.get("visible", true));
	updating_fields = false;
	current_layer_label->set_text(layer.is_empty() ? String() : vformat(TTR("Painting on: %s"), String(layer["name"])));
}

void StudioMapsPage::_layer_selected(int p_index) {
	_select_layer(p_index);
}

void StudioMapsPage::_add_layer() {
	if (!map_open) {
		return;
	}
	_record_undo();
	Array layers = _get_layers();
	layers.push_back(_make_layer(vformat("Layer %d", layers.size() + 1), _get_width(), _get_height()));
	_rebuild_layer_list();
	_select_layer(layers.size() - 1);
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioMapsPage::_remove_layer_pressed() {
	const Dictionary layer = _get_current_layer();
	if (layer.is_empty()) {
		return;
	}
	if (_get_layers().size() <= 1) {
		_set_status(TTR("A map needs at least one tile layer."));
		return;
	}
	_popup_delete(DELETE_LAYER, vformat(TTR("Remove the tile layer \"%s\" and every tile painted on it?"), String(layer["name"])));
}

void StudioMapsPage::_remove_layer() {
	Array layers = _get_layers();
	if (layers.size() <= 1) {
		_set_status(TTR("A map needs at least one tile layer."));
		return;
	}
	_record_undo();
	layers.remove_at(current_layer);
	_rebuild_layer_list();
	_select_layer(MIN(current_layer, layers.size() - 1));
	canvas->queue_redraw();
	_set_dirty(true);
}

// "Up" moves the layer toward the top (drawn later); "Down" toward the bottom.
void StudioMapsPage::_move_layer(int p_direction) {
	Array layers = _get_layers();
	const int target = current_layer + p_direction;
	if (target < 0 || target >= layers.size()) {
		return;
	}
	_record_undo();
	const Variant moved = layers[current_layer];
	layers[current_layer] = layers[target];
	layers[target] = moved;
	_rebuild_layer_list();
	_select_layer(target);
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioMapsPage::_layer_name_changed(const String &p_text) {
	Dictionary layer = _get_current_layer();
	if (updating_fields || layer.is_empty()) {
		return;
	}
	layer["name"] = p_text.strip_edges();
	layer_list->set_item_text(current_layer, bool(layer["visible"]) ? String(layer["name"]) : vformat(TTR("%s (hidden)"), String(layer["name"])));
	current_layer_label->set_text(vformat(TTR("Painting on: %s"), String(layer["name"])));
	_set_dirty(true);
}

void StudioMapsPage::_layer_visible_toggled(bool p_pressed) {
	Dictionary layer = _get_current_layer();
	if (updating_fields || layer.is_empty()) {
		return;
	}
	_record_undo();
	layer["visible"] = p_pressed;
	_rebuild_layer_list();
	_select_layer(current_layer);
	canvas->queue_redraw();
	_set_dirty(true);
}

// ---------------------------------------------------------------------------
// Undo / redo: snapshots of the tile layers, collision and map size.

Dictionary StudioMapsPage::_make_snapshot() const {
	Dictionary snapshot;
	snapshot["layers"] = _get_layers().duplicate(true);
	snapshot["collision"] = Array(map.get("collision", Array())).duplicate(true);
	snapshot["width"] = _get_width();
	snapshot["height"] = _get_height();
	return snapshot;
}

void StudioMapsPage::_push_undo(const Dictionary &p_snapshot) {
	undo_stack.push_back(p_snapshot);
	if (undo_stack.size() > MAX_UNDO) {
		undo_stack.remove_at(0);
	}
	redo_stack.clear();
	_update_undo_buttons();
}

void StudioMapsPage::_record_undo() {
	_push_undo(_make_snapshot());
}

void StudioMapsPage::_restore_snapshot(const Dictionary &p_snapshot) {
	map["layers"] = Array(p_snapshot["layers"]).duplicate(true); // Copies, so later edits leave the stacks alone.
	map["collision"] = Array(p_snapshot["collision"]).duplicate(true);
	map["width"] = p_snapshot["width"];
	map["height"] = p_snapshot["height"];
	_fill_settings();
	_rebuild_layer_list();
	_select_layer(current_layer);
	_update_canvas_size();
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioMapsPage::_undo() {
	if (!map_open || undo_stack.is_empty()) {
		return;
	}
	redo_stack.push_back(_make_snapshot());
	const Dictionary snapshot = undo_stack[undo_stack.size() - 1];
	undo_stack.remove_at(undo_stack.size() - 1);
	_restore_snapshot(snapshot);
	_update_undo_buttons();
}

void StudioMapsPage::_redo() {
	if (!map_open || redo_stack.is_empty()) {
		return;
	}
	undo_stack.push_back(_make_snapshot());
	const Dictionary snapshot = redo_stack[redo_stack.size() - 1];
	redo_stack.remove_at(redo_stack.size() - 1);
	_restore_snapshot(snapshot);
	_update_undo_buttons();
}

void StudioMapsPage::_update_undo_buttons() {
	undo_button->set_disabled(!map_open || undo_stack.is_empty());
	redo_button->set_disabled(!map_open || redo_stack.is_empty());
}

void StudioMapsPage::_update_canvas_size() {
	const Size2 size = map_open ? Size2(_get_width(), _get_height()) * _get_tile_size() * zoom : Size2();
	canvas->set_custom_minimum_size(size);
}

void StudioMapsPage::_reload_tileset() {
	tileset_texture = _load_texture(map.get("tileset", String()));
	const int tile = _get_tile_size();
	if (tileset_texture.is_valid()) {
		palette->set_custom_minimum_size(tileset_texture->get_size());
		const int columns = _get_tileset_columns();
		const int rows = tileset_texture->get_height() / tile;
		palette_label->set_text(vformat(TTR("%d x %d tiles of %d px. Click a tile to paint with it."), columns, rows, tile));
		if (tileset_texture->get_width() % tile != 0 || tileset_texture->get_height() % tile != 0) {
			palette_label->set_text(palette_label->get_text() + "\n" + TTR("The tileset doesn't divide evenly by the tile size."));
		}
	} else {
		palette->set_custom_minimum_size(Size2());
		const String path = map.get("tileset", String());
		palette_label->set_text(path.is_empty() ? TTR("Choose a tileset PNG in Map Settings.") : vformat(TTR("Can't load %s. Check that the file exists and has been imported."), path));
	}
	palette->queue_redraw();
	canvas->queue_redraw();
}

void StudioMapsPage::_reload_prop_textures() {
	npc_presets = StudioNpc::load_presets();
	switch_defaults = StudioPropPages::load_switch_defaults();
	prop_textures.clear();
	const Array props = _get_entities(KIND_PROP);
	for (int i = 0; i < props.size(); i++) {
		prop_textures.push_back(_make_prop_texture(props[i]));
	}
}

void StudioMapsPage::_rebuild_entity_list(int p_kind) {
	entity_lists[p_kind]->clear();
	const Array entities = _get_entities(p_kind);
	for (int i = 0; i < entities.size(); i++) {
		entity_lists[p_kind]->add_item(_entity_label(entities[i], p_kind));
	}
}

void StudioMapsPage::_select_entity(int p_kind, int p_index) {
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

void StudioMapsPage::_fill_entity_fields(int p_kind) {
	const Dictionary entity = _get_entity(p_kind, current_entity[p_kind]);
	if (entity.is_empty()) {
		return;
	}
	const MapFieldList list = _get_fields(p_kind);
	updating_fields = true;
	for (int i = 0; i < list.count; i++) {
		const MapFieldSpec &field = list.fields[i];
		if (i >= entity_widgets[p_kind].size()) {
			break; // Widgets are built from the same spec, so this only guards against a mismatch.
		}
		Control *widget = entity_widgets[p_kind][i];
		if (!widget && field.type != FIELD_DOOR) {
			continue;
		}
		switch (field.type) {
			case FIELD_TEXT:
			case FIELD_PATH:
				if (LineEdit *edit = Object::cast_to<LineEdit>(widget)) {
					edit->set_text(entity[field.key]);
				}
				break;
			case FIELD_DOOR:
				// An older exit's target_id preselects the Target Area until a Target Door is set.
				door_picker->set_target(door_areas, entity[field.key], _get_string(entity, "id"), loaded_path, _get_string(entity, "target_id"));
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
Ref<Texture2D> StudioMapsPage::_make_prop_texture(const Dictionary &p_prop) const {
	const Dictionary state = StudioPropPages::resolve(p_prop, switch_defaults);
	const String preset_id = state["npc_preset"];
	if (!preset_id.is_empty()) {
		const String facing = String(state["facing"]).is_empty() ? String("down") : String(state["facing"]);
		const Ref<Texture2D> idle = StudioNpc::make_idle_texture(StudioNpc::find_preset(npc_presets, preset_id), true, facing);
		if (idle.is_valid()) {
			return idle;
		}
	}
	return _load_texture(_get_string(p_prop, "texture"));
}

// Facing and Passable show only with an NPC preset, Texture only without one.
void StudioMapsPage::_update_prop_rows() {
	const Dictionary prop = _get_entity(KIND_PROP, current_entity[KIND_PROP]);
	const bool npc = !_get_string(prop, "npc_preset").is_empty();
	const MapFieldList list = _get_fields(KIND_PROP);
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

void StudioMapsPage::_edit_prop_pages() {
	const Dictionary prop = _get_entity(KIND_PROP, current_entity[KIND_PROP]);
	if (prop.is_empty()) {
		return;
	}
	prop_pages_dialog->edit(prop.get("pages", Array()), true, vformat(TTR("State Pages - %s"), _get_string(prop, "id")), callable_mp(this, &StudioMapsPage::_prop_pages_done));
}

void StudioMapsPage::_prop_pages_done(const Array &p_pages) {
	const int index = current_entity[KIND_PROP];
	Dictionary prop = _get_entity(KIND_PROP, index);
	if (!map_open || prop.is_empty()) {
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
	_set_dirty(true);
}

// ---------------------------------------------------------------------------
// Stage 4D Part 1: hover nameplates, atmosphere, lights and god rays.

// Where an entity is drawn, in canvas pixels (empty for kinds without nameplates).
Rect2 StudioMapsPage::_get_entity_canvas_rect(int p_kind, int p_index) const {
	const Dictionary entity = _get_entity(p_kind, p_index);
	if (entity.is_empty()) {
		return Rect2();
	}
	const Vector2 position(_get_int(entity, "x", 0), _get_int(entity, "y", 0));
	const real_t cell = _get_tile_size() * zoom;
	switch (p_kind) {
		case KIND_PROP: {
			const Vector2 bottom_center = position * zoom;
			const Size2 size = (p_index < prop_textures.size() && prop_textures[p_index].is_valid()) ? prop_textures[p_index]->get_size() * real_t(_get_float(entity, "scale", 1.0)) * zoom : Size2(cell, cell);
			return Rect2(bottom_center - Vector2(size.x * 0.5, size.y), size);
		}
		case KIND_CHARACTER:
			return Rect2(position * cell, Vector2(cell, cell));
		case KIND_EXIT:
		case KIND_TRIGGER:
			return Rect2(position * cell, Vector2(_get_int(entity, "width", 1), _get_int(entity, "height", 1)) * cell);
		case KIND_LIGHT:
		case KIND_RAY: {
			const real_t half = 12 * EDSCALE;
			return Rect2(position * zoom - Vector2(half, half), Vector2(half, half) * 2);
		}
		default:
			return Rect2();
	}
}

// Cast: the character's Display Name. Props: display_name, else the active State Page's speaker, else
// the NPC preset, else the ID. Doors and triggers: display_name, else the ID.
String StudioMapsPage::_entity_display_name(int p_kind, const Dictionary &p_entity) const {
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
void StudioMapsPage::_draw_nameplates() {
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
		StudioFx::draw_nameplate(canvas, hover_point, _entity_display_name(hovered_kind, _get_entity(hovered_kind, hovered_index)), 1.0, Rect2(Vector2(canvas_scroll->get_h_scroll(), canvas_scroll->get_v_scroll()), canvas_scroll->get_size()));
	}
}

// Lights and god rays are drawn per pixel by the shader layers over the canvas (_draw_fx_layer). Here the
// layers are asked to follow the canvas, and with p_markers a small handle and the ID mark each one.
void StudioMapsPage::_draw_lights_and_rays(bool p_markers) {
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
void StudioMapsPage::_draw_fx_layer(bool p_rays) {
	if (!map_open) {
		return;
	}
	CanvasItem *layer = p_rays ? ray_fx_layer : light_fx_layer;
	const real_t world_scale = zoom;
	const auto to_canvas = [&](const Vector2 &p_world) {
		return p_world * zoom;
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

void StudioMapsPage::_fill_atmosphere_fields() {
	const char *keys[] = { "atmo_blur", "atmo_heat", "atmo_grain" };
	updating_fields = true;
	for (int i = 0; i < 3; i++) {
		atmosphere_spins[i]->set_value_no_signal(CLAMP(_get_float(map, keys[i], 0.0), 0.0, 1.0));
	}
	updating_fields = false;
}

// Blur, Heat Shimmer and Film Grain: kept only while above 0.
void StudioMapsPage::_atmosphere_changed(double p_value) {
	if (updating_fields || !map_open) {
		return;
	}
	const char *keys[] = { "atmo_blur", "atmo_heat", "atmo_grain" };
	for (int i = 0; i < 3; i++) {
		const double value = atmosphere_spins[i]->get_value();
		if (value > 0) {
			map[keys[i]] = value;
		} else {
			map.erase(keys[i]);
		}
	}
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioMapsPage::_entity_color_changed(const Color &p_color, int p_kind, int p_field) {
	_set_entity_field(p_kind, p_field, p_color.to_html(false));
}

// ---------------------------------------------------------------------------
// Map settings.

void StudioMapsPage::_id_changed(const String &p_text) {
	if (updating_fields || !map_open) {
		return;
	}
	map["id"] = p_text.strip_edges();
	_set_dirty(true);
}

void StudioMapsPage::_title_changed(const String &p_text) {
	if (updating_fields || !map_open) {
		return;
	}
	map["title"] = p_text.strip_edges();
	_set_dirty(true);
}

void StudioMapsPage::_tileset_changed(const String &p_text) {
	if (updating_fields || !map_open) {
		return;
	}
	map["tileset"] = p_text.strip_edges();
	_reload_tileset();
	_set_dirty(true);
}

void StudioMapsPage::_music_changed(const String &p_text) {
	if (updating_fields || !map_open) {
		return;
	}
	map["music"] = p_text.strip_edges();
	_set_dirty(true);
}

void StudioMapsPage::_settings_value_changed(double p_value) {
	if (updating_fields || !map_open) {
		return;
	}
	const bool size_changed = int(width_spin->get_value()) != _get_width() || int(height_spin->get_value()) != _get_height();
	const bool tile_changed = int(tile_size_spin->get_value()) != _get_tile_size();
	if (size_changed) {
		_record_undo(); // Undo brings back cells a shrink drops.
	}
	map["chapter"] = int(chapter_spin->get_value());
	map["width"] = int(width_spin->get_value());
	map["height"] = int(height_spin->get_value());
	map["tile_size"] = int(tile_size_spin->get_value());
	map["camera_zoom"] = camera_zoom_spin->get_value();
	map["camera_offset_x"] = int(camera_offset_x_spin->get_value());
	map["camera_offset_y"] = int(camera_offset_y_spin->get_value());
	if (size_changed) {
		_resize_grids(); // Shrinking drops the cells outside the new size.
	}
	if (tile_changed) {
		_reload_tileset();
	}
	_update_canvas_size();
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioMapsPage::_tool_selected(int p_tool) {
	tool = CLAMP(p_tool, 0, TOOL_MAX - 1);
	for (int i = 0; i < TOOL_MAX; i++) {
		tool_buttons[i]->set_pressed_no_signal(i == tool);
	}
}

void StudioMapsPage::_zoom_selected(int p_index) {
	// Keep the center of the view in place.
	const Vector2 center = Vector2(canvas_scroll->get_h_scroll(), canvas_scroll->get_v_scroll()) + canvas_scroll->get_size() * 0.5;
	_set_zoom(p_index, center, true);
}

// Changes zoom so that p_anchor (a canvas point) stays under the same spot in the view.
void StudioMapsPage::_set_zoom(int p_index, const Vector2 &p_anchor, bool p_keep_anchor) {
	const int index = CLAMP(p_index, 0, int(std_size(ZOOM_LEVELS)) - 1);
	if (index == zoom_index) {
		return;
	}
	const real_t ratio = ZOOM_LEVELS[index] / zoom;
	const Vector2 view_offset = p_anchor - Vector2(canvas_scroll->get_h_scroll(), canvas_scroll->get_v_scroll());
	zoom_index = index;
	zoom = ZOOM_LEVELS[index];
	zoom_option->select(index);
	_update_canvas_size();
	canvas->queue_redraw();
	if (p_keep_anchor) {
		// Deferred: the ScrollContainer picks up the new canvas size first.
		const Vector2 scroll = p_anchor * ratio - view_offset;
		callable_mp(canvas_scroll, &ScrollContainer::set_h_scroll).call_deferred(int(scroll.x));
		callable_mp(canvas_scroll, &ScrollContainer::set_v_scroll).call_deferred(int(scroll.y));
	}
}

// ---------------------------------------------------------------------------
// Cast, props, spawns, exits and triggers.

void StudioMapsPage::_entity_tab_changed(int p_tab) {
	active_kind = CLAMP(p_tab, 0, KIND_MAX - 1);
	canvas->queue_redraw();
}

void StudioMapsPage::_entity_selected(int p_index, int p_kind) {
	_select_entity(p_kind, p_index);
}

void StudioMapsPage::_add_entity(int p_kind) {
	if (!map_open || p_kind == KIND_SPAWN) {
		return; // The Player is the only spawn, so there's nothing to insert.
	}
	Array entities = _get_entities(p_kind);
	Dictionary entity;
	_normalize_entity(entity, p_kind);

	// New items appear in the middle of the visible part of the canvas.
	const int tile = _get_tile_size();
	const Vector2 center = (Vector2(canvas_scroll->get_h_scroll(), canvas_scroll->get_v_scroll()) + canvas_scroll->get_size() * 0.5) / zoom;
	if (p_kind == KIND_PROP || p_kind == KIND_LIGHT || p_kind == KIND_RAY) {
		entity["x"] = CLAMP(int(center.x), 0, _get_width() * tile);
		entity["y"] = CLAMP(int(center.y), 0, _get_height() * tile);
	} else {
		entity["x"] = CLAMP(int(center.x / tile), 0, _get_width() - 1);
		entity["y"] = CLAMP(int(center.y / tile), 0, _get_height() - 1);
	}
	if (p_kind == KIND_CHARACTER) {
		entity["character_id"] = character_ids.is_empty() ? String() : character_ids[0];
	} else {
		// Doors get <installment>_ch<NN>_door_<map slug>_<n>, unique across every scene and map.
		const String map_id = _get_string(map, "id");
		const int slug_at = map_id.find("_map_");
		const String slug = slug_at >= 0 ? map_id.substr(slug_at + 5) : map_id;
		const String door_prefix = vformat("%s_ch%s_door_%s", installment_id.is_empty() ? String("map") : installment_id, String::num_int64(int(map["chapter"])).pad_zeros(2), slug);
		const Array areas = p_kind == KIND_EXIT ? StudioDoors::list_areas(loaded_path, "map", map) : Array();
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
	_set_dirty(true);
}

// Area music from Database > Music (Stage 4D Part 2). Item metadata: the track's path.
void StudioMapsPage::_fill_music_picker() {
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

void StudioMapsPage::_music_picked(int p_index) {
	const String path = p_index > 0 ? String(music_pick_option->get_item_metadata(p_index)) : String();
	music_pick_option->select(0);
	if (path.is_empty()) {
		return;
	}
	music_edit->set_text(path);
	_music_changed(path);
}

// Prop Library (Stage 4D Part 2): lists Database > Prop Library under the button.
void StudioMapsPage::_open_prop_library() {
	if (!map_open || !library_menu) {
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
void StudioMapsPage::_library_prop_picked(int p_id) {
	if (!map_open || p_id < 0 || p_id >= library_props.size()) {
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
	_set_dirty(true);
	_set_status(vformat(TTR("Placed %s from the Prop Library."), _get_string(preset, "id")));
}

// Delete key, or Delete in the entry's popup: asks first. The Player can't be deleted.
void StudioMapsPage::_request_remove_entity(int p_kind) {
	if (p_kind == KIND_SPAWN) {
		_set_status(TTR("The Player start can't be deleted. Use Place Entity to move it."));
		return;
	}
	const int index = current_entity[p_kind];
	if (_get_entity(p_kind, index).is_empty()) {
		return;
	}
	delete_kind = p_kind;
	_popup_delete(DELETE_ENTITY, vformat(TTR("Delete %s \"%s\"?"), TTRGET(KIND_TITLES[p_kind]), entity_lists[p_kind]->get_item_text(index)));
}

void StudioMapsPage::_remove_entity(int p_kind) {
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
	_set_dirty(true);
}

void StudioMapsPage::_set_entity_field(int p_kind, int p_field, const Variant &p_value) {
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
	_set_dirty(true);
}

void StudioMapsPage::_entity_text_changed(const String &p_text, int p_kind, int p_field) {
	_set_entity_field(p_kind, p_field, p_text.strip_edges());
}

void StudioMapsPage::_entity_value_changed(double p_value, int p_kind, int p_field) {
	const bool is_float = _get_fields(p_kind).fields[p_field].type == FIELD_FLOAT;
	_set_entity_field(p_kind, p_field, is_float ? Variant(p_value) : Variant(int(p_value)));
}

void StudioMapsPage::_entity_toggled(bool p_pressed, int p_kind, int p_field) {
	_set_entity_field(p_kind, p_field, p_pressed);
}

void StudioMapsPage::_entity_option_selected(int p_index, int p_kind, int p_field) {
	const MapFieldSpec &field = _get_fields(p_kind).fields[p_field];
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
void StudioMapsPage::_entity_activated(int p_index, int p_kind) {
	_select_entity(p_kind, p_index);
	if (_get_entity(p_kind, p_index).is_empty()) {
		return;
	}
	dialog_kind = p_kind;
	if (p_kind == KIND_EXIT) {
		door_areas = StudioDoors::list_areas(loaded_path, "map", map); // Fresh, for the Target pickers.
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

void StudioMapsPage::_entity_dialog_action(const StringName &p_action) {
	if (p_action == SNAME("delete")) {
		_request_remove_entity(dialog_kind);
	}
}

// Delete asks before removing the selected entry. It does nothing on the Player.
void StudioMapsPage::_entity_list_gui_input(const Ref<InputEvent> &p_event, int p_kind) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->get_keycode() == Key::KEY_DELETE && current_entity[p_kind] >= 0 && p_kind != KIND_SPAWN) {
		_request_remove_entity(p_kind);
		entity_lists[p_kind]->accept_event();
	}
}

// Shows the delete confirmation over whichever window is open, so it never fails to appear.
void StudioMapsPage::_popup_delete(DeleteTarget p_target, const String &p_text) {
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

void StudioMapsPage::_delete_confirmed() {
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
void StudioMapsPage::_door_target_changed(const String &p_door_id) {
	Dictionary exit = _get_entity(KIND_EXIT, current_entity[KIND_EXIT]);
	if (exit.is_empty()) {
		return;
	}
	exit["target_door"] = p_door_id;
	if (!p_door_id.is_empty()) {
		exit.erase("target_type");
		exit.erase("target_id");
		exit.erase("target_spawn");
	}
	entity_lists[KIND_EXIT]->set_item_text(current_entity[KIND_EXIT], _entity_label(exit, KIND_EXIT));
	canvas->queue_redraw();
	_set_dirty(true);
}

// Create Return Door: adds p_new_id to p_area at its Player start, leading back to this exit, links this
// exit to it, and saves that area (or, for this same map, adds it here as an unsaved edit).
void StudioMapsPage::_create_return_door(const Dictionary &p_area, const String &p_new_id) {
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
	door_areas = StudioDoors::list_areas(loaded_path, "map", map);
	if (StudioDoors::find_area_of_door(door_areas, p_new_id) >= 0) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("The Door ID \"%s\" is already used. Choose another."), p_new_id));
		return;
	}
	const String area_path = p_area.get("path", String());
	const bool same_map = area_path == loaded_path && String(p_area.get("kind", "")) == "map";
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
		door["x"] = _get_int(start, "x", 240); // Scene pixels, bottom-center.
		door["y"] = _get_int(start, "y", 860);
		door["width"] = 120;
		door["height"] = 240;
	}
	door["target_door"] = own_id;
	door["locked_message"] = "";
	door["transition"] = "fade";
	door["transition_video"] = "";

	if (same_map) {
		Array exits = _get_entities(KIND_EXIT);
		_normalize_entity(door, KIND_EXIT);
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
	exit.erase("target_type");
	exit.erase("target_id");
	exit.erase("target_spawn");
	door_areas = StudioDoors::list_areas(loaded_path, "map", map);
	const int exit_index = current_entity[KIND_EXIT];
	_rebuild_entity_list(KIND_EXIT);
	_select_entity(KIND_EXIT, exit_index);
	_set_dirty(true);
	_set_status(same_map ? vformat(TTR("Added the return door %s to this map and linked both doors. Save the map to keep them."), p_new_id) : vformat(TTR("Created %s in %s and linked both doors. Save this map to keep this door's link."), p_new_id, area_path));
}

// Edit Event: shows the trigger's event on the Events tab, or prepares a new one. An empty event_id gets
// <installment>_ch<NN>_evt_<map slug>_<trigger id>, which marks the map unsaved. An older trigger's
// dialogue_id is passed along, so a new event starts with a Text command for it.
void StudioMapsPage::_edit_trigger_event() {
	Dictionary trigger = _get_entity(KIND_TRIGGER, current_entity[KIND_TRIGGER]);
	if (!map_open || trigger.is_empty()) {
		return;
	}
	entity_dialog->hide(); // The Events tab is about to open.
	String event_id = _get_string(trigger, "event_id");
	if (event_id.is_empty()) {
		const String chapter = String::num_int64(int(map["chapter"])).pad_zeros(2);
		const String map_id = _get_string(map, "id");
		const int slug_at = map_id.find("_map_");
		const String slug = slug_at >= 0 ? map_id.substr(slug_at + 5) : map_id;
		event_id = vformat("%s_ch%s_evt_%s_%s", installment_id.is_empty() ? String("story") : installment_id, chapter, slug, _get_string(trigger, "id"));
		trigger["event_id"] = event_id;
		_fill_entity_fields(KIND_TRIGGER);
		entity_lists[KIND_TRIGGER]->set_item_text(current_entity[KIND_TRIGGER], _entity_label(trigger, KIND_TRIGGER));
		_set_dirty(true);
		_set_status(vformat(TTR("Linked the trigger to the event %s. Save the map to keep the link."), event_id));
	}
	if (edit_event_callback.is_valid()) {
		edit_event_callback.call(event_id, _get_string(trigger, "dialogue_id"));
	}
}

// ---------------------------------------------------------------------------
// Files.

void StudioMapsPage::_browse(int p_target) {
	browse_target = BrowseTarget(p_target);
	file_dialog->clear_filters();
	String current;
	if (browse_target == BROWSE_MUSIC) {
		file_dialog->set_title(TTRC("Choose Map Music"));
		file_dialog->add_filter("*.ogg, *.mp3, *.wav", TTRC("Audio Files"));
		file_dialog->set_current_dir("res://music");
		current = music_edit->get_text().strip_edges();
	} else if (browse_target == BROWSE_TILESET) {
		file_dialog->set_title(TTRC("Choose a Tileset PNG"));
		file_dialog->add_filter("*.png", TTRC("PNG Images"));
		file_dialog->set_current_dir("res://maps");
		current = tileset_edit->get_text().strip_edges();
	} else {
		// Prop textures are browsed from inside the entity popup, so they use the popup's own file dialog.
		const Dictionary prop = _get_entity(KIND_PROP, current_entity[KIND_PROP]);
		if (prop.is_empty()) {
			return;
		}
		prop_file_dialog->set_current_dir("res://maps");
		current = _get_string(prop, "texture");
		if (!current.is_empty()) {
			prop_file_dialog->set_current_path(current);
		}
		prop_file_dialog->popup_file_dialog();
		return;
	}
	if (!current.is_empty()) {
		file_dialog->set_current_path(current);
	}
	file_dialog->popup_file_dialog();
}

void StudioMapsPage::_file_selected(const String &p_path) {
	if (browse_target == BROWSE_MUSIC) {
		music_edit->set_text(p_path);
		_music_changed(p_path);
	} else if (browse_target == BROWSE_TILESET) {
		tileset_edit->set_text(p_path);
		_tileset_changed(p_path);
	} else {
		// The prop's texture field is a LineEdit inside the Props tab.
		const MapFieldList list = _get_fields(KIND_PROP);
		for (int i = 0; i < list.count; i++) {
			if (list.fields[i].type == FIELD_PATH) {
				Object::cast_to<LineEdit>(entity_widgets[KIND_PROP][i])->set_text(p_path);
				_set_entity_field(KIND_PROP, i, p_path);
			}
		}
	}
}

// ---------------------------------------------------------------------------
// Palette and canvas.

void StudioMapsPage::_palette_draw() {
	if (tileset_texture.is_null()) {
		return;
	}
	const int tile = _get_tile_size();
	const Size2 size = tileset_texture->get_size();
	palette->draw_texture(tileset_texture, Point2());
	const Color grid_color(1, 1, 1, 0.25);
	for (int x = 0; x <= int(size.x) / tile; x++) {
		palette->draw_line(Vector2(x * tile, 0), Vector2(x * tile, size.y), grid_color);
	}
	for (int y = 0; y <= int(size.y) / tile; y++) {
		palette->draw_line(Vector2(0, y * tile), Vector2(size.x, y * tile), grid_color);
	}
	const int columns = _get_tileset_columns();
	if (selected_tile >= 0 && columns > 0) {
		const Rect2 rect(Vector2(selected_tile % columns, selected_tile / columns) * tile, Size2(tile, tile));
		palette->draw_rect(rect, Color(1.0, 0.85, 0.2), false, 2 * EDSCALE);
	}
}

void StudioMapsPage::_palette_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_null() || !mb->is_pressed() || mb->get_button_index() != MouseButton::LEFT || tileset_texture.is_null()) {
		return;
	}
	const int tile = _get_tile_size();
	const int columns = _get_tileset_columns();
	const int rows = tileset_texture->get_height() / tile;
	const int col = int(mb->get_position().x) / tile;
	const int row = int(mb->get_position().y) / tile;
	if (col < 0 || col >= columns || row < 0 || row >= rows) {
		return;
	}
	selected_tile = row * columns + col;
	palette->accept_event();
	palette->queue_redraw();
	_tool_selected(TOOL_PAINT); // Picking a tile means you want to paint with it.
	_set_status(vformat(TTR("Tile %d selected. Paint Tile is on."), selected_tile));
}

Vector2i StudioMapsPage::_cell_at(const Vector2 &p_canvas_point) const {
	const real_t cell = _get_tile_size() * zoom;
	return Vector2i(Math::floor(p_canvas_point.x / cell), Math::floor(p_canvas_point.y / cell));
}

// Applies the current tool at a canvas point. p_first is true for the click that starts a drag.
void StudioMapsPage::_apply_tool(const Vector2 &p_canvas_point, bool p_first) {
	const Vector2i cell = _cell_at(p_canvas_point);
	const bool inside = cell.x >= 0 && cell.y >= 0 && cell.x < _get_width() && cell.y < _get_height();

	if (tool == TOOL_PLACE) {
		if (!p_first) {
			return; // Placing is one click, not a drag.
		}
		Dictionary entity = _get_entity(active_kind, current_entity[active_kind]);
		if (entity.is_empty()) {
			_set_status(vformat(TTR("Select an item in the %s tab, then click the map to place it."), KIND_TITLES[active_kind]));
			return;
		}
		if (active_kind == KIND_PROP || active_kind == KIND_LIGHT || active_kind == KIND_RAY) {
			const Vector2 pixel = p_canvas_point / zoom;
			entity["x"] = CLAMP(int(Math::round(pixel.x)), 0, _get_width() * _get_tile_size());
			entity["y"] = CLAMP(int(Math::round(pixel.y)), 0, _get_height() * _get_tile_size());
		} else if (inside) {
			entity["x"] = cell.x;
			entity["y"] = cell.y;
		} else {
			return;
		}
		entity_lists[active_kind]->set_item_text(current_entity[active_kind], _entity_label(entity, active_kind));
		_fill_entity_fields(active_kind);
		canvas->queue_redraw();
		_set_dirty(true);
		return;
	}

	if (!inside || (!p_first && cell == last_painted_cell)) {
		return;
	}
	last_painted_cell = cell;

	Array row;
	int value = 0;
	if (tool == TOOL_COLLISION) {
		row = Array(map["collision"])[cell.y];
		if (p_first) {
			paint_collision_value = int(row[cell.x]) == 0 ? 1 : 0;
		}
		value = paint_collision_value;
	} else {
		if (tool == TOOL_PAINT && selected_tile < 0) {
			_set_status(TTR("Pick a tile in the palette first."));
			return;
		}
		const Dictionary layer = _get_current_layer();
		if (!bool(layer.get("visible", true))) {
			_set_status(vformat(TTR("The layer \"%s\" is hidden. Show it before painting on it."), String(layer["name"])));
			return;
		}
		row = Array(layer["tiles"])[cell.y];
		value = tool == TOOL_PAINT ? selected_tile : -1;
	}
	if (int(row[cell.x]) == value) {
		return;
	}
	if (!stroke_recorded) {
		_push_undo(stroke_snapshot); // One undo step per stroke, recorded on its first real change.
		stroke_recorded = true;
	}
	row[cell.x] = value;
	canvas->queue_redraw();
	_set_dirty(true);
}

void StudioMapsPage::_canvas_draw() {
	// Blur / Heat Shimmer / Film Grain preview (Stage 4D), drawn by the overlay over this canvas.
	StudioFx::set_atmosphere(atmosphere_overlay, map_open ? _get_float(map, "atmo_blur", 0) : 0, map_open ? _get_float(map, "atmo_heat", 0) : 0, map_open ? _get_float(map, "atmo_grain", 0) : 0);
	if (!map_open) {
		return;
	}
	const int tile = _get_tile_size();
	const real_t cell = tile * zoom;
	const int width = _get_width();
	const int height = _get_height();
	const Ref<Font> font = canvas->get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = canvas->get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	const auto draw_label = [&](const Vector2 &p_position, const String &p_text, const Color &p_color) {
		if (font.is_valid()) {
			canvas->draw_string(font, p_position, p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, p_color);
		}
	};
	const auto tile_rect = [&](const Dictionary &p_entity, int p_width, int p_height) {
		return Rect2(Vector2(_get_int(p_entity, "x", 0), _get_int(p_entity, "y", 0)) * cell, Vector2(p_width, p_height) * cell);
	};

	// Only draw the cells in view; large maps have up to 40,000 of them.
	const Rect2 view(Vector2(canvas_scroll->get_h_scroll(), canvas_scroll->get_v_scroll()), canvas_scroll->get_size());
	const int x0 = CLAMP(int(view.position.x / cell), 0, width);
	const int y0 = CLAMP(int(view.position.y / cell), 0, height);
	const int x1 = CLAMP(int(view.get_end().x / cell) + 1, 0, width);
	const int y1 = CLAMP(int(view.get_end().y / cell) + 1, 0, height);

	canvas->draw_rect(Rect2(Vector2(), Vector2(width, height) * cell), Color(0.08, 0.08, 0.1));

	// 1. Tile layers, bottom to top; hidden layers are skipped.
	const Array layers = _get_layers();
	const int columns = _get_tileset_columns();
	const int tile_count = columns > 0 ? columns * (tileset_texture->get_height() / tile) : 0;
	for (int l = 0; l < layers.size(); l++) {
		const Dictionary layer = layers[l];
		if (!bool(layer["visible"])) {
			continue;
		}
		const Array tiles = layer["tiles"];
		for (int y = y0; y < y1; y++) {
			const Array row = tiles[y];
			for (int x = x0; x < x1; x++) {
				const int index = row[x];
				if (index < 0) {
					continue;
				}
				const Rect2 dest(Vector2(x, y) * cell, Vector2(cell, cell));
				if (index < tile_count) {
					canvas->draw_texture_rect_region(tileset_texture, dest, Rect2(Vector2(index % columns, index / columns) * tile, Vector2(tile, tile)));
				} else {
					canvas->draw_rect(dest, Color(0.6, 0.1, 0.3, 0.6)); // Index outside the tileset.
				}
			}
		}
	}

	// 2. Props below the player, 3. cast and spawns, 4. props above the player ("walk behind").
	const Array props = _get_entities(KIND_PROP);
	const auto draw_props = [&](bool p_above) {
		for (int i = 0; i < props.size() && i < prop_textures.size(); i++) {
			const Dictionary prop = props[i];
			if (bool(prop["above_player"]) != p_above) {
				continue;
			}
			const Vector2 bottom_center = Vector2(_get_int(prop, "x", 0), _get_int(prop, "y", 0)) * zoom;
			if (prop_textures[i].is_valid()) {
				const Size2 size = prop_textures[i]->get_size() * real_t(prop["scale"]) * zoom;
				// A prop hidden by its active State Page (by the Switches' defaults) is drawn faint.
				const bool shown = StudioPropPages::resolve(prop, switch_defaults)["visible"];
				canvas->draw_texture_rect(prop_textures[i], Rect2(bottom_center - Vector2(size.x * 0.5, size.y), size), false, Color(1, 1, 1, shown ? 1.0 : 0.35));
			} else {
				canvas->draw_rect(Rect2(bottom_center - Vector2(cell * 0.5, cell), Vector2(cell, cell)), KIND_COLORS[KIND_PROP], false, 2 * EDSCALE);
			}
		}
	};
	draw_props(false);

	const Array cast = _get_entities(KIND_CHARACTER);
	for (int i = 0; i < cast.size(); i++) {
		const Dictionary member = cast[i];
		const Rect2 rect = tile_rect(member, 1, 1);
		const String character_id = _get_string(member, "character_id");
		const RpgSprite *sprite = rpg_sprites.getptr(character_id);
		if (sprite && sprite->texture.is_valid()) {
			// Frame 0 of the facing's row (MZ order: down, left, right, up), standing on the tile's bottom-center.
			const Size2 frame = Size2(sprite->texture->get_width() / sprite->columns, sprite->texture->get_height() / sprite->rows);
			int row = 0;
			for (int r = 0; r < int(std_size(FACING_ROWS)); r++) {
				if (_get_string(member, "facing") == FACING_ROWS[r]) {
					row = MIN(r, sprite->rows - 1);
				}
			}
			const Size2 size = frame * zoom;
			const Vector2 bottom_center(rect.get_center().x, rect.get_end().y);
			canvas->draw_texture_rect_region(sprite->texture, Rect2(bottom_center - Vector2(size.x * 0.5, size.y), size), Rect2(Vector2(0, row * frame.y), frame));
		} else {
			canvas->draw_rect(rect, Color(KIND_COLORS[KIND_CHARACTER], 0.45));
		}
		draw_label(rect.position + Vector2(0, -2 * EDSCALE), character_id, KIND_COLORS[KIND_CHARACTER]);
	}
	// The Player marker: a green tile with the label "Player".
	const Dictionary start = map.get("start", Dictionary());
	if (!start.is_empty()) {
		const Rect2 rect = tile_rect(start, 1, 1);
		canvas->draw_rect(rect, Color(KIND_COLORS[KIND_SPAWN], 0.35));
		canvas->draw_rect(rect, KIND_COLORS[KIND_SPAWN], false, 2 * EDSCALE);
		canvas->draw_circle(rect.get_center(), cell * 0.25, KIND_COLORS[KIND_SPAWN]);
		draw_label(rect.position + Vector2(0, -2 * EDSCALE), TTR("Player"), KIND_COLORS[KIND_SPAWN]);
	}
	draw_props(true);
	_draw_lights_and_rays(false); // Stage 4D: light glows and god rays (handles after the grid).

	// 5. Collision tint over blocked cells.
	const Array collision = map["collision"];
	for (int y = y0; y < y1; y++) {
		const Array row = collision[y];
		for (int x = x0; x < x1; x++) {
			if (int(row[x]) != 0) {
				canvas->draw_rect(Rect2(Vector2(x, y) * cell, Vector2(cell, cell)), Color(1.0, 0.15, 0.15, 0.35));
			}
		}
	}

	// 6. Exit and trigger zones.
	for (int kind = KIND_EXIT; kind <= KIND_TRIGGER; kind++) {
		const Array zones = _get_entities(kind);
		for (int i = 0; i < zones.size(); i++) {
			const Rect2 rect = tile_rect(zones[i], _get_int(zones[i], "width", 1), _get_int(zones[i], "height", 1));
			canvas->draw_rect(rect, Color(KIND_COLORS[kind], 0.2));
			canvas->draw_rect(rect, KIND_COLORS[kind], false, 2 * EDSCALE);
			draw_label(rect.position + Vector2(2 * EDSCALE, font_size + 2 * EDSCALE), _entity_label(zones[i], kind), KIND_COLORS[kind]);
		}
	}

	// 7. Grid lines over the visible cells.
	const Color grid_color(1, 1, 1, 0.12);
	for (int x = x0; x <= x1; x++) {
		canvas->draw_line(Vector2(x * cell, y0 * cell), Vector2(x * cell, y1 * cell), grid_color);
	}
	for (int y = y0; y <= y1; y++) {
		canvas->draw_line(Vector2(x0 * cell, y * cell), Vector2(x1 * cell, y * cell), grid_color);
	}

	// 8. White outline around the selected item of the active tab.
	const Dictionary selected = _get_entity(active_kind, current_entity[active_kind]);
	if (!selected.is_empty()) {
		Rect2 rect;
		if (active_kind == KIND_PROP) {
			const int index = current_entity[KIND_PROP];
			const Vector2 bottom_center = Vector2(_get_int(selected, "x", 0), _get_int(selected, "y", 0)) * zoom;
			const Size2 size = (index < prop_textures.size() && prop_textures[index].is_valid()) ? prop_textures[index]->get_size() * real_t(selected["scale"]) * zoom : Size2(cell, cell);
			rect = Rect2(bottom_center - Vector2(size.x * 0.5, size.y), size);
		} else if (active_kind == KIND_EXIT || active_kind == KIND_TRIGGER) {
			rect = tile_rect(selected, _get_int(selected, "width", 1), _get_int(selected, "height", 1));
		} else if (active_kind == KIND_LIGHT || active_kind == KIND_RAY) {
			rect = _get_entity_canvas_rect(active_kind, current_entity[active_kind]);
		} else {
			rect = tile_rect(selected, 1, 1);
		}
		canvas->draw_rect(rect.grow(2 * EDSCALE), Color(1, 1, 1), false, 2 * EDSCALE);
	}

	// 9. Light and god ray handles, then hover nameplates (Stage 4D), over everything.
	const int marker_kinds[] = { KIND_LIGHT, KIND_RAY };
	for (int kind : marker_kinds) {
		const Array markers = _get_entities(kind);
		for (int i = 0; i < markers.size(); i++) {
			const Rect2 marker = _get_entity_canvas_rect(kind, i);
			canvas->draw_circle(marker.get_center(), marker.size.x * 0.35, Color(KIND_COLORS[kind], 0.85));
			canvas->draw_arc(marker.get_center(), marker.size.x * 0.5, 0, Math::TAU, 24, Color(0, 0, 0, 0.8), 1.5 * EDSCALE);
			draw_label(marker.get_end() + Vector2(2, 0) * EDSCALE, _get_string(markers[i], "id"), KIND_COLORS[kind]);
		}
	}
	_draw_nameplates();
}

void StudioMapsPage::_canvas_gui_input(const Ref<InputEvent> &p_event) {
	if (!map_open) {
		return;
	}

	// Ctrl+Z undo, Ctrl+Y / Ctrl+Shift+Z redo (the canvas takes focus when clicked).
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
	const Vector2 point = mouse->get_position();
	const Vector2i cell = _cell_at(point);
	const Vector2 pixel = point / zoom;
	if (cell.x >= 0 && cell.y >= 0 && cell.x < _get_width() && cell.y < _get_height()) {
		readout_label->set_text(vformat(TTR("Tile (%d, %d)  |  Pixel (%d, %d)"), cell.x, cell.y, int(pixel.x), int(pixel.y)));
	} else {
		readout_label->set_text(TTR("Cursor: outside the map"));
	}

	const Ref<InputEventMouseButton> mb = p_event;
	// Ctrl + mouse wheel zooms around the cursor.
	if (mb.is_valid() && mb->is_pressed() && mb->is_command_or_control_pressed() && (mb->get_button_index() == MouseButton::WHEEL_UP || mb->get_button_index() == MouseButton::WHEEL_DOWN)) {
		_set_zoom(zoom_index + (mb->get_button_index() == MouseButton::WHEEL_UP ? 1 : -1), point, true);
		canvas->accept_event();
		return;
	}
	if (mb.is_valid() && mb->get_button_index() == MouseButton::LEFT) {
		canvas->accept_event();
		canvas->grab_focus();
		// Space + left-drag pans with any tool.
		if (mb->is_pressed() && Input::get_singleton()->is_key_pressed(Key::SPACE)) {
			panning = true;
			pan_start_mouse = mb->get_global_position();
			pan_start_scroll = Vector2(canvas_scroll->get_h_scroll(), canvas_scroll->get_v_scroll());
			canvas->set_default_cursor_shape(CURSOR_DRAG);
			return;
		}
		if (!mb->is_pressed() && panning) {
			panning = false;
			canvas->set_default_cursor_shape(CURSOR_CROSS);
			return;
		}
		painting = mb->is_pressed();
		if (painting) {
			last_painted_cell = Vector2i(-1, -1);
			stroke_snapshot = _make_snapshot();
			stroke_recorded = false;
			_apply_tool(point, true);
		}
		return;
	}

	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && panning) {
		const Vector2 scroll = pan_start_scroll - (motion->get_global_position() - pan_start_mouse);
		canvas_scroll->set_h_scroll(int(scroll.x));
		canvas_scroll->set_v_scroll(int(scroll.y));
		return;
	}
	if (motion.is_valid() && painting && motion->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
		_apply_tool(point, false); // Click-and-drag painting.
	}
}

void StudioMapsPage::_canvas_mouse_exited() {
	readout_label->set_text(TTR("Cursor: outside the map"));
	hover_inside = false;
	canvas->queue_redraw();
}

// ---------------------------------------------------------------------------

void StudioMapsPage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		// Reload characters every time the tab is shown, so RPG sheets edited on the Characters tab
		// appear on the map straight away, even when this map has unsaved edits.
		_load_characters();
		_refresh_map_list();
		if (map_open && !dirty && !loaded_path.is_empty()) {
			if (FileAccess::exists(loaded_path)) {
				_open_map_file(loaded_path); // Pick up edits made outside Studio. Unsaved edits are kept.
			} else {
				_close_map();
			}
		} else if (map_open) {
			_fill_entity_fields(KIND_CHARACTER); // Refresh the Cast picker from characters.json.
		}
		canvas->queue_redraw(); // Draw placed cast with the reloaded RPG sheets.
	}
}

// Problem Checker: show a file and, when given, select one of its entities.
void StudioMapsPage::reveal(const String &p_path, const String &p_kind_key, const String &p_entity_id) {
	if (StudioScene3D::is_3d(StudioAreas::read(p_path))) {
		world_option->select(1);
		_world_changed(1);
		editor_3d->reveal(p_path, p_kind_key, p_entity_id); // Selects the object or marker (Milestone 3).
		return;
	}
	world_option->select(0);
	_world_changed(0);
	if (!(map_open && loaded_path == p_path)) {
		if (dirty) {
			_set_status(vformat(TTR("Save or discard this tab's unsaved edits, then show %s again."), p_path.get_file()));
			return;
		}
		_open_map_file(p_path);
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

void StudioMapsPage::set_installment_id(const String &p_installment_id) {
	if (installment_id == p_installment_id) {
		return;
	}
	installment_id = p_installment_id;
	editor_3d->set_installment_id(p_installment_id);
	if (is_visible_in_tree()) {
		_refresh_map_list(); // For example, right after "Initialize Installment" creates res://maps.
	}
}

void StudioMapsPage::set_open_prop_callback(const Callable &p_callback) {
	editor_3d->set_open_prop_callback(p_callback);
}

void StudioMapsPage::set_edit_event_callback(const Callable &p_callback) {
	edit_event_callback = p_callback;
	editor_3d->set_edit_event_callback(p_callback); // The 3D event picker's Open in Events.
}

void StudioMapsPage::set_area_unsaved_callback(const Callable &p_callback) {
	area_unsaved_callback = p_callback;
}

StudioMapsPage::StudioMapsPage() {
	// Milestone 3 Part 2: the 2D Tile Map / 3D Map switch, over either the tile editor or the 3D map editor.
	page_box = memnew(VBoxContainer);
	page_box->set_h_size_flags(SIZE_EXPAND_FILL);
	page_box->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(page_box);
	HBoxContainer *world_bar = memnew(HBoxContainer);
	page_box->add_child(world_bar);
	Label *world_label = memnew(Label);
	world_label->set_text(TTRC("Maps"));
	world_bar->add_child(world_label);
	world_option = memnew(OptionButton);
	world_option->add_item(TTRC("2D Tile Map"));
	world_option->add_item(TTRC("3D Map"));
	world_option->set_tooltip_text(TTRC("2D maps use the tile editor. 3D maps (\"world\": \"3d\") are Node3D maps with 3D props, trigger volumes and a placeable camera."));
	world_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioMapsPage::_world_changed));
	world_bar->add_child(world_option);

	// Three framed columns with draggable splits, so the side panels can be narrowed for the map.
	HSplitContainer *columns = StudioUI::make_columns();
	page_box->add_child(columns);
	tile_columns = columns;
	editor_3d = memnew(StudioScene3DEditor);
	editor_3d->set_v_size_flags(SIZE_EXPAND_FILL);
	editor_3d->hide();
	page_box->add_child(editor_3d);
	editor_3d->set_area_folder(MAPS_DIR, "map");

	// Left column: map browser and tileset palette.
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	// The map list over the tileset palette, with a draggable split.
	VSplitContainer *left_split = memnew(VSplitContainer);
	left_split->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	columns->add_child(StudioUI::frame(left_split));
	left_split->add_child(left);
	VBoxContainer *palette_box = memnew(VBoxContainer);
	palette_box->set_v_size_flags(SIZE_EXPAND_FILL);
	left_split->add_child(palette_box);

	Label *maps_heading = memnew(Label);
	maps_heading->set_text(TTRC("Maps"));
	left->add_child(maps_heading);

	map_tree = memnew(StudioFolderTree);
	map_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	map_tree->set_tooltip_text(TTRC("Double-click the open map to edit its tile layers. Ctrl+Click or Shift+Click selects several; drag them onto a folder."));
	map_tree->add_menu_item(MAP_MENU_RENAME, TTRC("Rename..."), SNAME("Rename"), false, true);
	// Duplicate, Cut, Paste and Delete are the tree's built-in items; Delete asks with the link check.
	map_tree->set_delete_confirmation(false);
	map_tree->connect("duplicate_requested", callable_mp(this, &StudioMapsPage::_map_tree_request).bind(int(MAP_MENU_DUPLICATE)));
	map_tree->connect("delete_requested", callable_mp(this, &StudioMapsPage::_map_tree_request).bind(int(MAP_MENU_DELETE)));
	map_tree->connect("entry_selected", callable_mp(this, &StudioMapsPage::_map_list_selected));
	map_tree->connect("entry_activated", callable_mp(this, &StudioMapsPage::_map_list_activated));
	map_tree->connect("move_requested", callable_mp(this, &StudioMapsPage::_move_maps));
	map_tree->connect("menu_action", callable_mp(this, &StudioMapsPage::_map_menu_action));
	map_tree->set_list_key("maps");
	left->add_child(map_tree);

	area_actions = memnew(StudioAreaActions);
	area_actions->setup(TTR("map"), callable_mp(this, &StudioMapsPage::_is_map_unsaved), callable_mp(this, &StudioMapsPage::_area_action_done));
	add_child(area_actions);

	HBoxContainer *manage_row = memnew(HBoxContainer);
	left->add_child(manage_row);
	Button *rename_button = memnew(Button);
	rename_button->set_text(TTRC("Rename..."));
	rename_button->set_tooltip_text(TTRC("Rename the selected map: its file and ID change together."));
	rename_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_map_button_pressed).bind(int(MAP_MENU_RENAME)));
	manage_row->add_child(rename_button);
	Button *duplicate_button = memnew(Button);
	duplicate_button->set_text(TTRC("Duplicate"));
	duplicate_button->set_tooltip_text(TTRC("Copy the selected map to a new ID, with new Door and Trigger IDs."));
	duplicate_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_map_button_pressed).bind(int(MAP_MENU_DUPLICATE)));
	manage_row->add_child(duplicate_button);
	Button *delete_button = memnew(Button);
	delete_button->set_text(TTRC("Delete"));
	delete_button->set_tooltip_text(TTRC("Delete the selected map(s), after asking."));
	StudioUI::style_delete_button(delete_button);
	delete_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_map_button_pressed).bind(int(MAP_MENU_DELETE)));
	manage_row->add_child(delete_button);

	new_map_button = memnew(Button);
	new_map_button->set_text(TTRC("+ New Map"));
	new_map_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_new_map_pressed));
	left->add_child(new_map_button);


	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	Label *palette_heading = memnew(Label);
	palette_heading->set_text(TTRC("Tileset Palette"));
	palette_box->add_child(palette_heading);
	palette_label = memnew(Label);
	palette_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	palette_box->add_child(palette_label);

	ScrollContainer *palette_scroll = memnew(ScrollContainer);
	palette_scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	palette_box->add_child(StudioUI::frame(palette_scroll));
	palette = memnew(Control);
	palette->set_texture_filter(TEXTURE_FILTER_NEAREST);
	palette->set_default_cursor_shape(CURSOR_POINTING_HAND);
	palette->connect(SceneStringName(draw), callable_mp(this, &StudioMapsPage::_palette_draw));
	palette->connect(SceneStringName(gui_input), callable_mp(this, &StudioMapsPage::_palette_gui_input));
	palette_scroll->add_child(palette);

	// Center column: tool bar, zoom, grid canvas and readout.
	VBoxContainer *center = memnew(VBoxContainer);
	center->set_h_size_flags(SIZE_EXPAND_FILL);
	center->set_stretch_ratio(2);
	columns->add_child(StudioUI::frame(center));

	HBoxContainer *tool_bar = memnew(HBoxContainer);
	center->add_child(StudioUI::frame(tool_bar));
	Ref<ButtonGroup> tool_group;
	tool_group.instantiate();
	for (int i = 0; i < TOOL_MAX; i++) {
		tool_buttons[i] = memnew(Button);
		tool_buttons[i]->set_text(TOOL_LABELS[i]);
		tool_buttons[i]->set_tooltip_text(TOOL_TOOLTIPS[i]);
		tool_buttons[i]->set_toggle_mode(true);
		tool_buttons[i]->set_button_group(tool_group);
		tool_buttons[i]->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_tool_selected).bind(i));
		tool_bar->add_child(tool_buttons[i]);
	}
	tool_bar->add_child(memnew(VSeparator));
	Label *zoom_label = memnew(Label);
	zoom_label->set_text(TTRC("Zoom"));
	tool_bar->add_child(zoom_label);
	zoom_option = memnew(OptionButton);
	for (const double level : ZOOM_LEVELS) {
		zoom_option->add_item(itos(int(level * 100)) + "%");
	}
	zoom_option->select(DEFAULT_ZOOM_INDEX);
	zoom_option->set_tooltip_text(TTRC("Ctrl + mouse wheel also zooms. Hold Space and drag to pan."));
	zoom_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioMapsPage::_zoom_selected));
	tool_bar->add_child(zoom_option);
	tool_bar->add_child(memnew(VSeparator));
	undo_button = memnew(Button);
	undo_button->set_text(TTRC("Undo"));
	undo_button->set_tooltip_text(TTRC("Undo the last paint, collision, layer or resize change (Ctrl+Z on the map)."));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_undo));
	tool_bar->add_child(undo_button);
	redo_button = memnew(Button);
	redo_button->set_text(TTRC("Redo"));
	redo_button->set_tooltip_text(TTRC("Redo (Ctrl+Y or Ctrl+Shift+Z on the map)."));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_redo));
	tool_bar->add_child(redo_button);
	tool_bar->add_child(memnew(VSeparator));
	layers_button = memnew(Button);
	layers_button->set_text(TTRC("Layers..."));
	layers_button->set_tooltip_text(TTRC("Add, remove, reorder, rename and hide tile layers, and pick the one to paint on."));
	layers_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_open_layers_popup));
	tool_bar->add_child(layers_button);
	current_layer_label = memnew(Label);
	tool_bar->add_child(current_layer_label);

	canvas_scroll = memnew(ScrollContainer);
	canvas_scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	center->add_child(StudioUI::frame(canvas_scroll)); // Canvas frame.
	canvas = memnew(Control);
	canvas->set_focus_mode(FOCUS_ALL); // Receives Ctrl+Z / Ctrl+Y before the editor's own shortcuts.
	canvas->set_texture_filter(TEXTURE_FILTER_NEAREST); // Keep pixel-art tiles crisp when zoomed in.
	canvas->set_default_cursor_shape(CURSOR_CROSS);
	canvas->connect(SceneStringName(draw), callable_mp(this, &StudioMapsPage::_canvas_draw));
	canvas->connect(SceneStringName(gui_input), callable_mp(this, &StudioMapsPage::_canvas_gui_input));
	canvas->connect(SceneStringName(mouse_exited), callable_mp(this, &StudioMapsPage::_canvas_mouse_exited));
	canvas_scroll->add_child(canvas);
	// Stage 4D: shader-drawn god rays and lights, then the atmosphere preview, over the canvas.
	ray_fx_layer = StudioFx::add_light_layer(canvas, true);
	ray_fx_layer->connect(SceneStringName(draw), callable_mp(this, &StudioMapsPage::_draw_fx_layer).bind(true));
	light_fx_layer = StudioFx::add_light_layer(canvas, false);
	light_fx_layer->connect(SceneStringName(draw), callable_mp(this, &StudioMapsPage::_draw_fx_layer).bind(false));
	atmosphere_overlay = StudioFx::add_atmosphere_overlay(canvas);
	// The canvas only draws the cells in view, so redraw when the view scrolls.
	canvas_scroll->get_h_scroll_bar()->connect(SceneStringName(value_changed), callable_mp((CanvasItem *)canvas, &CanvasItem::queue_redraw).unbind(1));
	canvas_scroll->get_v_scroll_bar()->connect(SceneStringName(value_changed), callable_mp((CanvasItem *)canvas, &CanvasItem::queue_redraw).unbind(1));
	canvas_scroll->connect(SceneStringName(resized), callable_mp((CanvasItem *)canvas, &CanvasItem::queue_redraw));

	readout_label = memnew(Label);
	readout_label->set_text(TTRC("Cursor: outside the map"));
	center->add_child(readout_label);

	// Right column: scrollable map and entity inspector.
	ScrollContainer *right_scroll = memnew(ScrollContainer);
	right_scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	right_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	columns->add_child(StudioUI::frame(right_scroll));

	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(SIZE_EXPAND_FILL);
	right_scroll->add_child(right);
	inspector = right;

	VBoxContainer *settings_section = _make_section(right, TTRC("Map Settings"));
	GridContainer *settings_grid = _make_grid(settings_section);

	id_edit = memnew(LineEdit);
	id_edit->set_placeholder("rm_ch01_map_dorm_hall");
	id_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioMapsPage::_id_changed));
	_add_field_row(settings_grid, TTRC("Map ID"), id_edit);

	title_edit = memnew(LineEdit);
	title_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioMapsPage::_title_changed));
	_add_field_row(settings_grid, TTRC("Title"), title_edit);

	chapter_spin = _make_spin(1, 99, 1);
	chapter_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_settings_value_changed));
	_add_field_row(settings_grid, TTRC("Chapter"), chapter_spin);

	width_spin = _make_spin(MIN_MAP_SIZE, MAX_MAP_SIZE, 1);
	width_spin->set_suffix(TTRC("tiles"));
	width_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_settings_value_changed));
	_add_field_row(settings_grid, TTRC("Width"), _with_slider(width_spin));

	height_spin = _make_spin(MIN_MAP_SIZE, MAX_MAP_SIZE, 1);
	height_spin->set_suffix(TTRC("tiles"));
	height_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_settings_value_changed));
	_add_field_row(settings_grid, TTRC("Height"), _with_slider(height_spin));

	tile_size_spin = _make_spin(MIN_TILE_SIZE, MAX_TILE_SIZE, 1);
	tile_size_spin->set_suffix("px");
	tile_size_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_settings_value_changed));
	_add_field_row(settings_grid, TTRC("Tile Size"), _with_slider(tile_size_spin));

	camera_zoom_spin = _make_spin(MIN_CAMERA_ZOOM, MAX_CAMERA_ZOOM, 0.05);
	camera_zoom_spin->set_suffix("x");
	camera_zoom_spin->set_tooltip_text(TTRC("Scales the Play tab's 16 x 9 tile view. [CAMERA: zoom N] multiplies it."));
	camera_zoom_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_settings_value_changed));
	_add_field_row(settings_grid, TTRC("Camera Zoom"), _with_slider(camera_zoom_spin));

	camera_offset_x_spin = _make_spin(-MAX_PIXEL, MAX_PIXEL, 1);
	camera_offset_x_spin->set_suffix("px");
	camera_offset_x_spin->set_tooltip_text(TTRC("Shifts where the Play tab camera centers, relative to the player."));
	camera_offset_x_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_settings_value_changed));
	_add_field_row(settings_grid, TTRC("Camera Offset X"), _with_slider(camera_offset_x_spin));

	camera_offset_y_spin = _make_spin(-MAX_PIXEL, MAX_PIXEL, 1);
	camera_offset_y_spin->set_suffix("px");
	camera_offset_y_spin->set_tooltip_text(TTRC("Shifts where the Play tab camera centers, relative to the player (negative is up)."));
	camera_offset_y_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_settings_value_changed));
	_add_field_row(settings_grid, TTRC("Camera Offset Y"), _with_slider(camera_offset_y_spin));

	HBoxContainer *tileset_row = memnew(HBoxContainer);
	tileset_edit = memnew(LineEdit);
	tileset_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	tileset_edit->set_placeholder("res://maps/dorm_tiles.png");
	tileset_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioMapsPage::_tileset_changed));
	tileset_row->add_child(tileset_edit);
	Button *tileset_browse = memnew(Button);
	tileset_browse->set_text(TTRC("Browse..."));
	tileset_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_browse).bind(int(BROWSE_TILESET)));
	tileset_row->add_child(tileset_browse);
	_add_field_row(settings_grid, TTRC("Tileset PNG"), tileset_row);

	HBoxContainer *music_row = memnew(HBoxContainer);
	music_edit = memnew(LineEdit);
	music_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	music_edit->set_placeholder(TTRC("Empty: keep the previous area's music"));
	music_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioMapsPage::_music_changed));
	music_row->add_child(music_edit);
	Button *music_browse = memnew(Button);
	music_browse->set_text(TTRC("Browse..."));
	music_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_browse).bind(int(BROWSE_MUSIC)));
	music_row->add_child(music_browse);
	music_pick_option = memnew(OptionButton);
	music_pick_option->set_tooltip_text(TTRC("Pick a track from Database > Music (type to jump in the list)."));
	music_pick_option->get_popup()->connect("about_to_popup", callable_mp(this, &StudioMapsPage::_fill_music_picker));
	music_pick_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioMapsPage::_music_picked));
	music_row->add_child(music_pick_option);
	_fill_music_picker();
	_add_field_row(settings_grid, TTRC("Music"), music_row);

	// Layers popup: the tile layer list with + Layer, Remove, Up and Down, then the selected layer's
	// fields. Not exclusive, so the map can still be painted while it's open.
	layers_dialog = memnew(AcceptDialog);
	layers_dialog->set_title(TTRC("Tile Layers"));
	layers_dialog->set_ok_button_text(TTRC("Close"));
	layers_dialog->set_exclusive(false);
	add_child(layers_dialog);
	VBoxContainer *layers_body = memnew(VBoxContainer);
	layers_dialog->add_child(layers_body);
	Label *layers_heading = memnew(Label);
	layers_heading->set_text(TTRC("Tile Layers (bottom first). Paint Tile and Erase Tile use the selected one."));
	layers_heading->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	layers_body->add_child(layers_heading);
	layer_list = memnew(ItemList);
	layer_list->set_custom_minimum_size(Size2(0, 120) * EDSCALE);
	layer_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioMapsPage::_layer_selected));
	layers_body->add_child(StudioUI::frame(layer_list));

	HBoxContainer *layer_buttons = memnew(HBoxContainer);
	layers_body->add_child(layer_buttons);
	Button *add_layer_button = memnew(Button);
	add_layer_button->set_text(TTRC("+ Layer"));
	add_layer_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_add_layer));
	layer_buttons->add_child(add_layer_button);
	remove_layer_button = memnew(Button);
	remove_layer_button->set_text(TTRC("Remove"));
	StudioUI::style_delete_button(remove_layer_button);
	remove_layer_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_remove_layer_pressed));
	layer_buttons->add_child(remove_layer_button);
	layer_up_button = memnew(Button);
	layer_up_button->set_text(TTRC("Up"));
	layer_up_button->set_tooltip_text(TTRC("Move the layer toward the top (drawn later)."));
	layer_up_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_move_layer).bind(1));
	layer_buttons->add_child(layer_up_button);
	layer_down_button = memnew(Button);
	layer_down_button->set_text(TTRC("Down"));
	layer_down_button->set_tooltip_text(TTRC("Move the layer toward the bottom (drawn earlier)."));
	layer_down_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_move_layer).bind(-1));
	layer_buttons->add_child(layer_down_button);

	VBoxContainer *layer_box = memnew(VBoxContainer);
	layers_body->add_child(StudioUI::frame(layer_box));
	GridContainer *layer_grid = _make_grid(layer_box);
	layer_name_edit = memnew(LineEdit);
	layer_name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioMapsPage::_layer_name_changed));
	_add_field_row(layer_grid, TTRC("Name"), layer_name_edit);
	layer_visible_check = memnew(CheckBox);
	layer_visible_check->set_text(TTRC("Shown on the canvas"));
	layer_visible_check->connect(SceneStringName(toggled), callable_mp(this, &StudioMapsPage::_layer_visible_toggled));
	_add_field_row(layer_grid, TTRC("Visible"), layer_visible_check);
	layer_delete_dialog = memnew(ConfirmationDialog);
	layers_dialog->add_child(layer_delete_dialog);

	// Cast, props, the Player, doors and triggers: one tab each, built from the field specs.
	// Atmosphere (Stage 4D): screen effects over the whole view, also shown in this preview.
	VBoxContainer *atmosphere_section = _make_section(right, TTRC("Atmosphere"));
	GridContainer *atmosphere_grid = _make_grid(atmosphere_section);
	const char *atmosphere_labels[] = { TTRC("Blur"), TTRC("Heat Shimmer"), TTRC("Film Grain") };
	const char *atmosphere_tips[] = { TTRC("Softens the whole view (0: sharp)."), TTRC("Wavy, rising air over the whole view."), TTRC("Moving film-grain noise.") };
	for (int i = 0; i < 3; i++) {
		atmosphere_spins[i] = _make_spin(0.0, 1.0, 0.05);
		atmosphere_spins[i]->set_tooltip_text(atmosphere_tips[i]);
		atmosphere_spins[i]->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_atmosphere_changed));
		_add_field_row(atmosphere_grid, atmosphere_labels[i], _with_slider(atmosphere_spins[i]));
	}

	// Ambience Crowd (Stage 4C.5): Tier 3 background walkers in the Play tab.
	VBoxContainer *ambience_section = _make_section(right, TTRC("Ambience Crowd"));
	GridContainer *ambience_grid = _make_grid(ambience_section);
	ambience_pool_option = memnew(OptionButton);
	ambience_pool_option->set_tooltip_text(TTRC("Play spawns walkers picked at random from this pool of NPC presets (Characters > NPC Generator). They can't be talked to and never block anyone."));
	ambience_pool_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioMapsPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Pool"), ambience_pool_option);
	// Stage 4D Part 2: density and spawn-timer ranges, and the walkers' behavior.
	ambience_density_min_spin = _make_spin(0, MAX_AMBIENCE_DENSITY, 1);
	ambience_density_min_spin->set_tooltip_text(TTRC("The fewest walkers Play aims for at once (0-20)."));
	ambience_density_min_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Density Min"), _with_slider(ambience_density_min_spin));
	ambience_density_max_spin = _make_spin(0, MAX_AMBIENCE_DENSITY, 1);
	ambience_density_max_spin->set_tooltip_text(TTRC("The most walkers at once (0-20). Play re-rolls its target inside the range after each spawn."));
	ambience_density_max_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Density Max"), _with_slider(ambience_density_max_spin));
	ambience_spawn_min_spin = _make_spin(0.5, 30.0, 0.5);
	ambience_spawn_min_spin->set_tooltip_text(TTRC("Shortest wait (seconds) before another walker enters from off-screen while the crowd is below its target."));
	ambience_spawn_min_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Spawn Every Min (s)"), _with_slider(ambience_spawn_min_spin));
	ambience_spawn_max_spin = _make_spin(0.5, 30.0, 0.5);
	ambience_spawn_max_spin->set_tooltip_text(TTRC("Longest wait (seconds) between off-screen spawns."));
	ambience_spawn_max_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Spawn Every Max (s)"), _with_slider(ambience_spawn_max_spin));
	ambience_behavior_option = memnew(OptionButton);
	ambience_behavior_option->add_item(TTRC("Mixed"));
	ambience_behavior_option->add_item(TTRC("Pass Through"));
	ambience_behavior_option->add_item(TTRC("Stroll & Pause"));
	ambience_behavior_option->add_item(TTRC("Door to Door"));
	ambience_behavior_option->set_tooltip_text(TTRC("Pass Through: crosses the view edge to edge. Stroll & Pause: walks in, stands 1-3 s looking around, walks out. Door to Door: between an off-screen edge and a door, fading at the doorway. Mixed rolls one per walker."));
	ambience_behavior_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioMapsPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Behavior"), ambience_behavior_option);
	ambience_switch_option = memnew(OptionButton);
	ambience_switch_option->set_tooltip_text(TTRC("The crowd walks only while this Switch matches Switch Is. (always): whenever the pool is set."));
	ambience_switch_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioMapsPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Only When Switch"), ambience_switch_option);
	ambience_state_option = memnew(OptionButton);
	ambience_state_option->add_item("on");
	ambience_state_option->add_item("off");
	ambience_state_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioMapsPage::_ambience_changed).unbind(1));
	_add_field_row(ambience_grid, TTRC("Switch Is"), ambience_state_option);

	VBoxContainer *entity_section = _make_section(right, TTRC("Cast, Props, Spawns, Exits & Triggers"));
	entity_tabs = memnew(TabContainer);
	entity_tabs->connect("tab_changed", callable_mp(this, &StudioMapsPage::_entity_tab_changed));
	entity_section->add_child(entity_tabs);

	// One popup holds every kind's fields; double-clicking an entry shows that kind's box.
	entity_dialog = memnew(AcceptDialog);
	entity_dialog->set_ok_button_text(TTRC("OK"));
	entity_delete_button = entity_dialog->add_button(TTRC("Delete"), true, "delete");
	StudioUI::style_delete_button(entity_delete_button);
	entity_dialog->connect("custom_action", callable_mp(this, &StudioMapsPage::_entity_dialog_action));
	add_child(entity_dialog);
	VBoxContainer *dialog_body = memnew(VBoxContainer);
	entity_dialog->add_child(dialog_body);

	prop_file_dialog = memnew(EditorFileDialog);
	prop_file_dialog->set_title(TTRC("Choose a Prop PNG"));
	prop_file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	prop_file_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	prop_file_dialog->add_filter("*.png", TTRC("PNG Images"));
	prop_file_dialog->connect("file_selected", callable_mp(this, &StudioMapsPage::_file_selected));
	entity_dialog->add_child(prop_file_dialog);
	prop_pages_dialog = memnew(StudioPropPagesDialog);
	entity_dialog->add_child(prop_pages_dialog); // Over the prop popup, like its file dialog.
	entity_delete_dialog = memnew(ConfirmationDialog);
	entity_dialog->add_child(entity_delete_dialog);

	for (int kind = 0; kind < KIND_MAX; kind++) {
		VBoxContainer *tab = memnew(VBoxContainer);
		entity_tabs->add_child(tab);
		entity_tabs->set_tab_title(kind, KIND_TITLES[kind]);

		entity_lists[kind] = memnew(ItemList);
		entity_lists[kind]->set_custom_minimum_size(Size2(0, kind == KIND_SPAWN ? 40 : 100) * EDSCALE);
		entity_lists[kind]->set_tooltip_text(kind == KIND_SPAWN ? TTRC("The Player's start on this map. Double-click to edit it; it can't be deleted.") : TTRC("Double-click an entry to edit it. Delete removes the selected entry (after asking)."));
		entity_lists[kind]->connect(SceneStringName(item_selected), callable_mp(this, &StudioMapsPage::_entity_selected).bind(kind));
		entity_lists[kind]->connect("item_activated", callable_mp(this, &StudioMapsPage::_entity_activated).bind(kind));
		entity_lists[kind]->connect(SceneStringName(gui_input), callable_mp(this, &StudioMapsPage::_entity_list_gui_input).bind(kind));
		tab->add_child(entity_lists[kind]);

		// A list-row style button right under the entries. The Spawns tab only ever holds the Player.
		if (kind != KIND_SPAWN) {
			Button *insert_button = memnew(Button);
			insert_button->set_text(TTRC("Insert +"));
			insert_button->set_flat(true);
			insert_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
			insert_button->set_h_size_flags(SIZE_EXPAND_FILL);
			insert_button->set_tooltip_text(vformat(TTR("Insert a new %s entry and select it."), TTRGET(KIND_TITLES[kind])));
			insert_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_add_entity).bind(kind));
			tab->add_child(insert_button);
			if (kind == KIND_PROP) {
				// Stage 4D Part 2: reusable presets from Database > Prop Library.
				library_button = memnew(Button);
				library_button->set_text(TTRC("Place from Library..."));
				library_button->set_flat(true);
				library_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
				library_button->set_h_size_flags(SIZE_EXPAND_FILL);
				library_button->set_tooltip_text(TTRC("Insert a prop from Database > Prop Library, with its texture, display name, NPC preset, scale and passable setting."));
				library_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_open_prop_library));
				tab->add_child(library_button);
				library_menu = memnew(PopupMenu);
				library_menu->connect(SceneStringName(id_pressed), callable_mp(this, &StudioMapsPage::_library_prop_picked));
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
			prop_pages_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_edit_prop_pages));
			field_box->add_child(prop_pages_button);
		}
		if (kind == KIND_TRIGGER) {
			edit_event_button = memnew(Button);
			edit_event_button->set_text(TTRC("Edit Event"));
			edit_event_button->set_tooltip_text(TTRC("Show this trigger's event on the Events tab, or start a new one."));
			edit_event_button->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_edit_trigger_event));
			field_box->add_child(edit_event_button);
		}
		GridContainer *grid = _make_grid(field_box);

		const MapFieldList list = _get_fields(kind);
		for (int i = 0; i < list.count; i++) {
			const MapFieldSpec &field = list.fields[i];
			Control *widget = nullptr;
			Control *row = nullptr;
			switch (field.type) {
				case FIELD_TEXT:
				case FIELD_PATH: {
					LineEdit *edit = memnew(LineEdit);
					edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioMapsPage::_entity_text_changed).bind(kind, i));
					widget = edit;
					if (field.type == FIELD_PATH) {
						HBoxContainer *path_row = memnew(HBoxContainer);
						edit->set_h_size_flags(SIZE_EXPAND_FILL);
						path_row->add_child(edit);
						Button *browse = memnew(Button);
						browse->set_text(TTRC("Browse..."));
						browse->connect(SceneStringName(pressed), callable_mp(this, &StudioMapsPage::_browse).bind(int(BROWSE_PROP_TEXTURE)));
						path_row->add_child(browse);
						row = path_row;
					}
				} break;
				case FIELD_DOOR: {
					// Target Area + Target Door + Create Return Door, after the box's grid.
					door_picker = memnew(StudioDoorPicker);
					door_picker->set_callbacks(callable_mp(this, &StudioMapsPage::_door_target_changed), callable_mp(this, &StudioMapsPage::_create_return_door));
				} break;
				case FIELD_INT:
				case FIELD_FLOAT: {
					SpinBox *spin = _make_spin(field.min_value, field.max_value, field.type == FIELD_FLOAT ? 0.05 : 1.0);
					spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioMapsPage::_entity_value_changed).bind(kind, i));
					widget = spin;
					row = _with_slider(spin);
				} break;
				case FIELD_BOOL: {
					CheckBox *check = memnew(CheckBox);
					check->connect(SceneStringName(toggled), callable_mp(this, &StudioMapsPage::_entity_toggled).bind(kind, i));
					widget = check;
				} break;
				case FIELD_COLOR: {
					ColorPickerButton *picker = memnew(ColorPickerButton);
					picker->set_edit_alpha(false);
					picker->set_custom_minimum_size(Size2(80, 24) * EDSCALE);
					picker->connect("color_changed", callable_mp(this, &StudioMapsPage::_entity_color_changed).bind(kind, i));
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
					option->connect(SceneStringName(item_selected), callable_mp(this, &StudioMapsPage::_entity_option_selected).bind(kind, i));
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

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	file_dialog->connect("file_selected", callable_mp(this, &StudioMapsPage::_file_selected));
	add_child(file_dialog);

	discard_dialog = memnew(ConfirmationDialog);
	discard_dialog->set_title(TTRC("Unsaved Map"));
	discard_dialog->set_text(TTRC("This map has unsaved changes. Discard them?"));
	discard_dialog->set_ok_button_text(TTRC("Discard"));
	discard_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioMapsPage::_discard_confirmed));
	add_child(discard_dialog);

	delete_dialog = memnew(ConfirmationDialog);
	add_child(delete_dialog);
	for (ConfirmationDialog *dialog : { delete_dialog, entity_delete_dialog, layer_delete_dialog }) {
		dialog->set_title(TTRC("Delete"));
		dialog->set_ok_button_text(TTRC("Delete"));
		StudioUI::style_delete_button(dialog->get_ok_button());
		dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioMapsPage::_delete_confirmed));
	}

	_tool_selected(TOOL_PAINT);
	_set_dirty(false);
	_fill_all();
}
