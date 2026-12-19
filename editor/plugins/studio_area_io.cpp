/**************************************************************************/
/*  studio_area_io.cpp                                                    */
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

// Writing scene and map files (StudioAreas::write), used by Rename, Duplicate, folders and doors.

#include "studio_editor_plugin.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_interchange.h"
#include "editor/plugins/studio_scene3d_builder.h"

// JSON numbers parse as floats; whole ones go back to ints, so older 2D files keep their look.
static Variant _whole_numbers(const Variant &p_value) {
	if (p_value.get_type() == Variant::FLOAT) {
		const double number = p_value;
		if (Math::floor(number) == number && Math::abs(number) < 1.0e15) {
			return int64_t(number);
		}
		return p_value;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array source = p_value;
		Array out;
		for (int i = 0; i < source.size(); i++) {
			out.push_back(_whole_numbers(source[i]));
		}
		return out;
	}
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary source = p_value;
		Dictionary out;
		const Array keys = source.keys();
		for (const Variant &key : keys) {
			out[key] = _whole_numbers(source[key]);
		}
		return out;
	}
	return p_value;
}

static String _grid_text(const Array &p_rows, const String &p_indent) {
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

// A tile map as file text: tab-indented JSON, with each grid one row per line. Layer tiles sit three
// levels deep (map -> layers -> layer), collision one level deep.
static String _tile_map_text(const Dictionary &p_map) {
	Dictionary out = p_map.duplicate();
	const Array layers = p_map["layers"];
	Array out_layers;
	for (int i = 0; i < layers.size(); i++) {
		Dictionary layer = Dictionary(layers[i]).duplicate();
		if (layer.get("tiles", Variant()).get_type() == Variant::ARRAY) {
			layer["tiles"] = vformat("__STUDIO_LAYER_%d__", i);
		}
		out_layers.push_back(layer);
	}
	out["layers"] = out_layers;
	out["collision"] = "__STUDIO_COLLISION__";
	String text = JSON::stringify(out, "\t", false);
	for (int i = 0; i < layers.size(); i++) {
		const Variant tiles = Dictionary(layers[i]).get("tiles", Variant());
		if (tiles.get_type() == Variant::ARRAY) {
			text = text.replace(vformat("\"__STUDIO_LAYER_%d__\"", i), _grid_text(tiles, "\t\t\t"));
		}
	}
	return text.replace("\"__STUDIO_COLLISION__\"", _grid_text(p_map["collision"], "\t")) + "\n";
}

static constexpr const char *CONFIG_PATH = "res://data/config.json";

static String _start_string(const Dictionary &p_start, const char *p_key, const char *p_other = nullptr) {
	Variant value = p_start.get(p_key, Variant());
	if (value.get_type() != Variant::STRING && p_other) {
		value = p_start.get(p_other, Variant());
	}
	return value.get_type() == Variant::STRING ? String(value).strip_edges() : String();
}

// False when config.json exists but isn't a JSON object, so it is never overwritten.
static bool _read_config(Dictionary &r_config) {
	if (!FileAccess::exists(CONFIG_PATH)) {
		return true;
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(CONFIG_PATH)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return false;
	}
	r_config = json->get_data();
	return true;
}

String StudioAreas::get_start() {
	Dictionary config;
	if (!_read_config(config) || config.get("start", Variant()).get_type() != Variant::DICTIONARY) {
		return String();
	}
	const Dictionary start = config["start"];
	const String path = _start_string(start, "path");
	if (!path.is_empty()) {
		return path;
	}
	// Written by hand: a kind (or type) and an ID.
	String id = _start_string(start, "id", "area_id");
	if (id.is_empty()) {
		id = _start_string(start, "area");
	}
	if (id.is_empty()) {
		return String();
	}
	const String kind = _start_string(start, "kind", "type");
	const String scene_path = String("res://scenes").path_join(id + ".json");
	const String map_path = String("res://maps").path_join(id + ".json");
	if (kind == "map" || (kind.is_empty() && !FileAccess::exists(scene_path) && FileAccess::exists(map_path))) {
		return map_path;
	}
	return scene_path;
}

String StudioAreas::set_start(const String &p_path, bool p_keep_door) {
	Dictionary config;
	if (!_read_config(config)) {
		return vformat(TTR("%s can't be read; fix it first."), CONFIG_PATH);
	}
	Dictionary start;
	if (config.get("start", Variant()).get_type() == Variant::DICTIONARY) {
		start = config["start"];
	}
	start.erase("area_id");
	start.erase("area");
	if (!p_keep_door) {
		start.erase("door");
		start.erase("door_id"); // It belonged to the old start.
	}
	const String kind = p_path.begins_with("res://maps/") ? "map" : "scene";
	start["type"] = kind;
	start["kind"] = kind;
	start["id"] = p_path.get_file().get_basename();
	start["path"] = p_path;
	config["start"] = start;
	DirAccess::make_dir_recursive_absolute(String(CONFIG_PATH).get_base_dir());
	Ref<FileAccess> file = FileAccess::open(CONFIG_PATH, FileAccess::WRITE);
	if (file.is_null() || !file->store_string(JSON::stringify(_whole_numbers(config), "\t", false) + "\n")) {
		return vformat(TTR("Couldn't write %s."), CONFIG_PATH);
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(CONFIG_PATH);
	}
	return String();
}

Error StudioAreas::write(const String &p_path, const Dictionary &p_data) {
	String text;
	if (StudioScene3D::is_3d(p_data)) {
		Dictionary data = p_data.duplicate();
		StudioInterchange::stamp_requires(data);
		text = JSON::stringify(data, "\t", false) + "\n"; // As the 3D editor saves.
	} else {
		const Dictionary data = _whole_numbers(p_data);
		const bool tile_map = data.get("layers", Variant()).get_type() == Variant::ARRAY && data.get("collision", Variant()).get_type() == Variant::ARRAY;
		text = tile_map ? _tile_map_text(data) : JSON::stringify(data, "\t", false) + "\n";
	}
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return err != OK ? err : ERR_CANT_CREATE;
	}
	if (!file->store_string(text)) {
		return ERR_FILE_CANT_WRITE;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
	return OK;
}
