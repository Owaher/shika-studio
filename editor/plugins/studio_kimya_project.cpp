/**************************************************************************/
/*  studio_kimya_project.cpp                                              */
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

#include "studio_kimya_project.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"

static constexpr int KIMYA_SCHEMA_VERSION = 1;
static constexpr int MIN_SIZE = 16;
static constexpr int MAX_SIZE = 7680;

struct KimyaPreset {
	const char *id;
	const char *format;
	int fps;
	const char *label;
};

// Built in, not user-editable. The first is the default.
static const KimyaPreset PRESETS[] = {
	{ "cutscene", "ogv", 12, TTRC("Cutscene (.ogv, 12 fps)") },
	{ "mv_24", "mp4", 24, TTRC("Music video (.mp4, 24 fps)") },
	{ "mv_30", "mp4", 30, TTRC("Music video (.mp4, 30 fps)") },
};

static constexpr const char *KIMYA_FOLDERS[] = { "res://shots", "res://puppets", "res://renders", "res://data" };

int StudioKimyaProject::get_preset_count() {
	return int(std_size(PRESETS));
}

String StudioKimyaProject::get_preset_id(int p_index) {
	ERR_FAIL_INDEX_V(p_index, get_preset_count(), String());
	return PRESETS[p_index].id;
}

String StudioKimyaProject::get_preset_label(int p_index) {
	ERR_FAIL_INDEX_V(p_index, get_preset_count(), String());
	return TTRGET(PRESETS[p_index].label);
}

int StudioKimyaProject::find_preset(const String &p_id) {
	for (int i = 0; i < get_preset_count(); i++) {
		if (p_id == PRESETS[i].id) {
			return i;
		}
	}
	return -1;
}

Dictionary StudioKimyaProject::get_default_output() {
	Dictionary output;
	output["preset"] = PRESETS[0].id;
	output["format"] = PRESETS[0].format;
	output["fps"] = PRESETS[0].fps;
	output["width"] = 1920;
	output["height"] = 1080;
	return output;
}

bool StudioKimyaProject::is_valid_size(int p_size) {
	return p_size >= MIN_SIZE && p_size <= MAX_SIZE && p_size % 2 == 0;
}

Dictionary StudioKimyaProject::apply_preset(const Dictionary &p_output, const String &p_preset) {
	Dictionary output = p_output.duplicate();
	const int index = find_preset(p_preset);
	ERR_FAIL_COND_V(index < 0, output);
	output["preset"] = PRESETS[index].id;
	output["format"] = PRESETS[index].format;
	output["fps"] = PRESETS[index].fps;
	return output;
}

bool StudioKimyaProject::exists() {
	return FileAccess::exists(PATH);
}

// JSON numbers come back as floats; only whole numbers count.
static bool _whole_number(const Variant &p_value, int &r_number) {
	if (p_value.get_type() != Variant::INT && p_value.get_type() != Variant::FLOAT) {
		return false;
	}
	const double number = p_value;
	if (number != Math::floor(number) || Math::abs(number) > 1e9) {
		return false;
	}
	r_number = int(number);
	return true;
}

// p_output's values that are valid, over the defaults.
static Dictionary _clean_output(const Variant &p_output) {
	Dictionary output = StudioKimyaProject::get_default_output();
	if (p_output.get_type() != Variant::DICTIONARY) {
		return output;
	}
	const Dictionary source = p_output;
	const Variant preset = source.get("preset", Variant());
	if (preset.get_type() == Variant::STRING && StudioKimyaProject::find_preset(preset) >= 0) {
		output["preset"] = preset;
	}
	const Variant format = source.get("format", Variant());
	if (format.get_type() == Variant::STRING && (String(format) == "ogv" || String(format) == "mp4")) {
		output["format"] = format;
	}
	int number = 0;
	if (_whole_number(source.get("fps", Variant()), number) && number >= 1 && number <= 240) {
		output["fps"] = number;
	}
	for (const char *key : { "width", "height" }) {
		if (_whole_number(source.get(key, Variant()), number) && StudioKimyaProject::is_valid_size(number)) {
			output[key] = number;
		}
	}
	return output;
}

// The parsed file, or an empty Dictionary with r_error set when it can't be read.
static Dictionary _read_file(String &r_error) {
	Error err = OK;
	const String text = FileAccess::get_file_as_string(StudioKimyaProject::PATH, &err);
	if (err != OK) {
		r_error = vformat(TTR("%s can't be opened (error %d)."), StudioKimyaProject::PATH, err);
		return Dictionary();
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(text) != OK) {
		r_error = vformat(TTR("%s can't be read (line %d: %s). The defaults are used; the file is left alone until a value is changed."), StudioKimyaProject::PATH, json->get_error_line(), json->get_error_message());
		return Dictionary();
	}
	if (json->get_data().get_type() != Variant::DICTIONARY) {
		r_error = vformat(TTR("%s isn't a JSON object. The defaults are used; the file is left alone until a value is changed."), StudioKimyaProject::PATH);
		return Dictionary();
	}
	return json->get_data();
}

static String _store(const Dictionary &p_data) {
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(StudioKimyaProject::PATH, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return vformat(TTR("Couldn't write %s (error %d)."), StudioKimyaProject::PATH, err != OK ? err : ERR_CANT_CREATE);
	}
	if (!file->store_string(JSON::stringify(p_data, "\t", false) + "\n")) {
		return vformat(TTR("Couldn't write %s (error %d)."), StudioKimyaProject::PATH, ERR_FILE_CANT_WRITE);
	}
	return String();
}

Dictionary StudioKimyaProject::read_output(String &r_error) {
	r_error = String();
	if (!exists()) {
		return get_default_output();
	}
	const Dictionary data = _read_file(r_error);
	return _clean_output(data.get("output", Variant()));
}

String StudioKimyaProject::write_output(const Dictionary &p_output) {
	int width = 0;
	int height = 0;
	if (!_whole_number(p_output.get("width", Variant()), width) || !_whole_number(p_output.get("height", Variant()), height) || !is_valid_size(width) || !is_valid_size(height)) {
		return vformat(TTR("The output size must be even and %d to %d pixels on each side."), MIN_SIZE, MAX_SIZE);
	}
	// Keep any other keys of a readable file; an unreadable one is replaced (only on a changed value, per the spec).
	String read_error;
	Dictionary data = exists() ? _read_file(read_error) : Dictionary();
	data["schema_version"] = KIMYA_SCHEMA_VERSION;
	data["output"] = _clean_output(p_output);
	return _store(data);
}

String StudioKimyaProject::initialize() {
	for (const char *folder : KIMYA_FOLDERS) {
		const Error err = DirAccess::make_dir_recursive_absolute(folder);
		if (err != OK && err != ERR_ALREADY_EXISTS) {
			return vformat(TTR("Couldn't create the folder %s (error %d)."), folder, err);
		}
	}
	if (exists()) {
		return String(); // Never overwrite, even an unreadable file.
	}
	Dictionary data;
	data["schema_version"] = KIMYA_SCHEMA_VERSION;
	data["output"] = get_default_output();
	return _store(data);
}
