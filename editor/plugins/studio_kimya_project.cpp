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
#include "core/config/project_settings.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/os/time.h"
#include "core/templates/hash_map.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_scene3d_builder.h"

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
	{ "cutscene", "ogv", 12, TTRC("Cutscene (.ogv)") },
	{ "mv_24", "mp4", 24, TTRC("Music video 24 (.mp4)") },
	{ "mv_30", "mp4", 30, TTRC("Music video 30 (.mp4)") },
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
	if (_whole_number(source.get("fps", Variant()), number) && number >= 1) {
		output["fps"] = MIN(number, 120);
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

// ---------------------------------------------------------------------------------------------
// Import from Project.

static constexpr const char *CHARACTERS_FILE = "res://data/characters.json";

bool StudioKimyaProject::is_project_folder(const String &p_dir) {
	return !p_dir.is_empty() && FileAccess::exists(p_dir.path_join("project.godot"));
}

static Variant _parse_file(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return Variant();
	}
	return JSON::parse_string(FileAccess::get_file_as_string(p_path));
}

// Every string under p_key anywhere in p_value.
static void _collect_ids(const Variant &p_value, const String &p_key, const String &p_kind, Array &r_needs) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dict = p_value;
		const Array keys = dict.keys();
		for (int i = 0; i < keys.size(); i++) {
			const Variant value = dict[keys[i]];
			if (String(keys[i]) == p_key && value.get_type() == Variant::STRING && !String(value).is_empty()) {
				const String need = p_kind + ":" + String(value);
				if (!r_needs.has(need)) {
					r_needs.push_back(need);
				}
			} else {
				_collect_ids(value, p_key, p_kind, r_needs);
			}
		}
	} else if (p_value.get_type() == Variant::ARRAY) {
		const Array array = p_value;
		for (int i = 0; i < array.size(); i++) {
			_collect_ids(array[i], p_key, p_kind, r_needs);
		}
	}
}

static Dictionary _item(const String &p_kind, const String &p_id, const String &p_name, const String &p_file, bool p_exists) {
	Dictionary item;
	item["kind"] = p_kind;
	item["id"] = p_id;
	item["name"] = p_name.is_empty() ? p_id : p_name;
	item["file"] = p_file;
	item["needs"] = Array();
	item["exists"] = p_exists;
	return item;
}

static void _find_glbs(const String &p_dir, PackedStringArray &r_files) {
	for (const String &file : DirAccess::get_files_at(p_dir)) {
		if (file.get_extension().to_lower() == "glb") {
			r_files.push_back(p_dir.path_join(file));
		}
	}
	for (const String &folder : DirAccess::get_directories_at(p_dir)) {
		if (!folder.begins_with(".")) {
			_find_glbs(p_dir.path_join(folder), r_files);
		}
	}
}

Array StudioKimyaProject::scan_project(const String &p_dir, String &r_error) {
	r_error = String();
	Array items;
	if (!is_project_folder(p_dir)) {
		r_error = vformat(TTR("%s isn't a Godot project (no project.godot)."), p_dir);
		return items;
	}
	if (ProjectSettings::get_singleton()->globalize_path("res://").simplify_path().trim_suffix("/") == p_dir.simplify_path().trim_suffix("/")) {
		r_error = TTR("That's this project. Choose another one.");
		return items;
	}

	const Dictionary local_characters = StudioScene3D::load_characters();
	const Variant characters = _parse_file(p_dir.path_join("data/characters.json"));
	if (characters.get_type() == Variant::DICTIONARY) {
		const Array list = Dictionary(characters).get("characters", Array());
		for (int i = 0; i < list.size(); i++) {
			if (list[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary record = list[i];
			const String id = record.get("id", String());
			if (!id.is_empty()) {
				items.push_back(_item("character", id, record.get("name", String()), p_dir.path_join("data/characters.json"), local_characters.has(id)));
			}
		}
	}

	const String props_dir = p_dir.path_join("props");
	if (DirAccess::dir_exists_absolute(props_dir)) {
		PackedStringArray files = DirAccess::get_files_at(props_dir);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() != "json") {
				continue;
			}
			const Variant prop = _parse_file(props_dir.path_join(file));
			if (prop.get_type() != Variant::DICTIONARY || Dictionary(prop).get("parts", Variant()).get_type() != Variant::ARRAY) {
				continue; // Not a prop.
			}
			const String id = file.get_basename();
			items.push_back(_item("prop", id, Dictionary(prop).get("name", String()), props_dir.path_join(file), !StudioPropBuilder::resolve_prop_id(id).is_empty()));
		}
		PackedStringArray glbs;
		_find_glbs(props_dir, glbs);
		glbs.sort();
		for (const String &file : glbs) {
			const String id = file.get_file().get_basename();
			items.push_back(_item("prop", id, file.get_file(), file, !StudioPropBuilder::resolve_prop_id(id).is_empty()));
		}
	}

	const String scenes_dir = p_dir.path_join("scenes");
	if (DirAccess::dir_exists_absolute(scenes_dir)) {
		PackedStringArray files = DirAccess::get_files_at(scenes_dir);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() != "json") {
				continue;
			}
			const Variant scene = _parse_file(scenes_dir.path_join(file));
			if (scene.get_type() != Variant::DICTIONARY) {
				continue;
			}
			const String id = file.get_basename();
			Dictionary item = _item("set", id, Dictionary(scene).get("title", String()), scenes_dir.path_join(file), FileAccess::exists(String("res://scenes").path_join(file)));
			Array needs;
			_collect_ids(scene, "prop_id", "prop", needs);
			_collect_ids(scene, "character_id", "character", needs);
			item["needs"] = needs;
			items.push_back(item);
		}
	}
	if (items.is_empty()) {
		r_error = TTR("No characters, props or sets found (data/characters.json, props/, scenes/).");
	}
	return items;
}

// Copies the files p_value names and returns it with the new paths.
struct ImportCopier {
	String source_dir;
	String target_dir; // res://assets/imported/<project>
	HashMap<String, String> copied; // Old res:// path -> new.
	int unresolved_uids = 0;
	PackedStringArray failures;

	String copy_file(const String &p_path) {
		if (copied.has(p_path)) {
			return copied[p_path];
		}
		const String relative = p_path.trim_prefix("res://");
		const String source = source_dir.path_join(relative);
		if (!FileAccess::exists(source)) {
			return p_path; // Not a file of that project (or a folder): left as it is.
		}
		const String target = target_dir.path_join(relative);
		DirAccess::make_dir_recursive_absolute(target.get_base_dir());
		if (DirAccess::copy_absolute(source, ProjectSettings::get_singleton()->globalize_path(target)) != OK) {
			failures.push_back(vformat(TTR("Couldn't copy %s."), source));
			return p_path;
		}
		copied[p_path] = target;
		return target;
	}

	Variant rewrite(const Variant &p_value) {
		if (p_value.get_type() == Variant::STRING) {
			const String text = p_value;
			if (text.begins_with("uid://")) {
				unresolved_uids++;
			}
			return text.begins_with("res://") ? Variant(copy_file(text)) : p_value;
		}
		if (p_value.get_type() == Variant::DICTIONARY) {
			const Dictionary source = p_value;
			Dictionary result;
			const Array keys = source.keys();
			for (int i = 0; i < keys.size(); i++) {
				result[keys[i]] = rewrite(source[keys[i]]);
			}
			return result;
		}
		if (p_value.get_type() == Variant::ARRAY) {
			const Array source = p_value;
			Array result;
			for (int i = 0; i < source.size(); i++) {
				result.push_back(rewrite(source[i]));
			}
			return result;
		}
		return p_value;
	}
};

static bool _store_json(const String &p_path, const Variant &p_data) {
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	return file.is_valid() && file->store_string(JSON::stringify(p_data, "\t", false) + "\n");
}

int StudioKimyaProject::import_items(const String &p_dir, const Array &p_items, bool p_replace, PackedStringArray &r_report) {
	ImportCopier copier;
	copier.source_dir = p_dir;
	String slug = StudioPropBuilder::slugify(p_dir.simplify_path().trim_suffix("/").get_file());
	copier.target_dir = String(IMPORTED_DIR).path_join(slug.is_empty() ? String("project") : slug);
	int imported = 0;

	// Characters are merged into one file, written once at the end.
	Variant local = _parse_file(CHARACTERS_FILE);
	Dictionary characters_file = local.get_type() == Variant::DICTIONARY ? Dictionary(local) : Dictionary();
	Array local_characters = characters_file.get("characters", Array());
	bool characters_changed = false;
	const Variant other = _parse_file(p_dir.path_join("data/characters.json"));
	const Array other_characters = other.get_type() == Variant::DICTIONARY ? Array(Dictionary(other).get("characters", Array())) : Array();

	for (int i = 0; i < p_items.size(); i++) {
		const Dictionary item = p_items[i];
		const String kind = item.get("kind", String());
		const String id = item.get("id", String());
		const String file = item.get("file", String());
		if (bool(item.get("exists", false)) && !p_replace) {
			r_report.push_back(vformat(TTR("Skipped %s %s: already in this project."), kind, id));
			continue;
		}
		if (kind == "character") {
			Variant record;
			for (int c = 0; c < other_characters.size(); c++) {
				if (other_characters[c].get_type() == Variant::DICTIONARY && String(Dictionary(other_characters[c]).get("id", String())) == id) {
					record = copier.rewrite(other_characters[c]);
				}
			}
			if (record.get_type() != Variant::DICTIONARY) {
				r_report.push_back(vformat(TTR("Character %s wasn't found."), id));
				continue;
			}
			int at = -1;
			for (int c = 0; c < local_characters.size(); c++) {
				if (local_characters[c].get_type() == Variant::DICTIONARY && String(Dictionary(local_characters[c]).get("id", String())) == id) {
					at = c;
				}
			}
			if (at >= 0) {
				local_characters[at] = record;
			} else {
				local_characters.push_back(record);
			}
			characters_changed = true;
		} else if (kind == "prop" && file.get_extension().to_lower() == "glb") {
			// A model keeps its place under props/, with the files beside it that share its name.
			const String props_dir = p_dir.path_join("props");
			const String relative = file.trim_prefix(props_dir).trim_prefix("/");
			const String target = String("res://props").path_join(relative);
			DirAccess::make_dir_recursive_absolute(target.get_base_dir());
			bool ok = true;
			for (const String &sibling : DirAccess::get_files_at(file.get_base_dir())) {
				if (sibling.get_basename() == file.get_file().get_basename() && sibling.get_extension().to_lower() != "import") {
					ok = DirAccess::copy_absolute(file.get_base_dir().path_join(sibling), ProjectSettings::get_singleton()->globalize_path(target.get_base_dir().path_join(sibling))) == OK && ok;
				}
			}
			if (!ok) {
				r_report.push_back(vformat(TTR("Couldn't copy %s."), file));
				continue;
			}
		} else {
			const Variant data = _parse_file(file);
			if (data.get_type() != Variant::DICTIONARY) {
				r_report.push_back(vformat(TTR("%s can't be read."), file));
				continue;
			}
			const String target = String(kind == "prop" ? "res://props" : "res://scenes").path_join(id + ".json");
			if (!_store_json(target, copier.rewrite(data))) {
				r_report.push_back(vformat(TTR("Couldn't write %s."), target));
				continue;
			}
		}
		imported++;
		r_report.push_back(vformat(TTR("Imported %s %s."), kind, id));
	}

	if (characters_changed) {
		characters_file["characters"] = local_characters;
		if (!_store_json(CHARACTERS_FILE, characters_file)) {
			r_report.push_back(vformat(TTR("Couldn't write %s: the characters weren't added."), CHARACTERS_FILE));
		}
	}
	if (!copier.copied.is_empty()) {
		r_report.push_back(vformat(TTR("Copied %d file(s) into %s."), copier.copied.size(), copier.target_dir));
	}
	r_report.append_array(copier.failures);
	if (copier.unresolved_uids > 0) {
		r_report.push_back(vformat(TTR("%d uid:// reference(s) were left as they are: they point into the other project. Re-pick those files here."), copier.unresolved_uids));
	}
	return imported;
}

bool StudioKimyaProject::is_image_file(const String &p_file) {
	const String extension = p_file.get_extension().to_lower();
	return extension == "png" || extension == "jpg" || extension == "jpeg" || extension == "webp";
}

String StudioKimyaProject::import_media(const String &p_file, String &r_error, const String &p_subfolder) {
	r_error = String();
	const String source = p_file.replace_char('\\', '/');
	const String local = ProjectSettings::get_singleton()->localize_path(source);
	if (local.begins_with("res://") && FileAccess::exists(local)) {
		return local;
	}
	if (!FileAccess::exists(source)) {
		r_error = vformat(TTR("%s isn't a file."), source);
		return String();
	}
	const String folder = p_subfolder.is_empty() ? String(IMPORTED_DIR) : String(IMPORTED_DIR).path_join(p_subfolder);
	DirAccess::make_dir_recursive_absolute(folder);
	const String name = source.get_file();
	String target = folder.path_join(name);
	for (int n = 2; FileAccess::exists(target); n++) {
		if (FileAccess::get_md5(target) == FileAccess::get_md5(source)) {
			return target;
		}
		target = folder.path_join(name.get_basename() + "_" + itos(n) + "." + name.get_extension());
	}
	if (DirAccess::copy_absolute(source, ProjectSettings::get_singleton()->globalize_path(target)) != OK) {
		r_error = vformat(TTR("Couldn't copy %s into the project."), name);
		return String();
	}
	return target;
}

static constexpr const char *MANIFEST_NAME = "manifest.json";

// Written beside and renamed over, so a crash in the middle leaves the previous file.
static Error _write_whole(const String &p_path, const String &p_text) {
	const String part = p_path + ".tmp";
	{
		const Ref<FileAccess> file = FileAccess::open(part, FileAccess::WRITE);
		if (file.is_null() || !file->store_string(p_text)) {
			return ERR_FILE_CANT_WRITE;
		}
	}
	return DirAccess::rename_absolute(part, p_path);
}

// The manifest's entries, with only the paths this code could have written.
static Array _manifest_entries() {
	const String path = String(StudioKimyaProject::AUTOSAVE_DIR).path_join(MANIFEST_NAME);
	Array entries;
	if (!FileAccess::exists(path)) {
		return entries;
	}
	const Variant manifest = JSON::parse_string(FileAccess::get_file_as_string(path));
	if (manifest.get_type() != Variant::DICTIONARY) {
		return entries;
	}
	const Variant list = Dictionary(manifest).get("entries", Variant());
	if (list.get_type() != Variant::ARRAY) {
		return entries;
	}
	const Array all = list;
	for (int i = 0; i < all.size(); i++) {
		if (all[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary entry = all[i];
		const String source = entry.get("source", String());
		const String snapshot = entry.get("snapshot", String());
		if (source.begins_with("res://") && !source.contains("..") && snapshot.get_base_dir() == StudioKimyaProject::AUTOSAVE_DIR) {
			entries.push_back(entry);
		}
	}
	return entries;
}

String StudioKimyaProject::write_autosave(const Array &p_entries) {
	if (p_entries.is_empty()) {
		clear_autosave();
		return String();
	}
	if (DirAccess::make_dir_recursive_absolute(AUTOSAVE_DIR) != OK) {
		return vformat(TTR("Couldn't create %s."), AUTOSAVE_DIR);
	}
	const int64_t now = int64_t(Time::get_singleton()->get_unix_time_from_system());
	Array listed;
	Vector<String> kept;
	for (int i = 0; i < p_entries.size(); i++) {
		const Dictionary entry = p_entries[i];
		const String source = entry["source"];
		const String snapshot = String(AUTOSAVE_DIR).path_join(source.trim_prefix("res://").replace("/", "__"));
		if (_write_whole(snapshot, JSON::stringify(entry["data"], "\t", false) + "\n") != OK) {
			return vformat(TTR("Couldn't write %s."), snapshot);
		}
		Dictionary item;
		item["kind"] = entry["kind"];
		item["source"] = source;
		item["snapshot"] = snapshot;
		item["saved_at_unix"] = now;
		item["source_modified_unix"] = FileAccess::exists(source) ? int64_t(FileAccess::get_modified_time(source)) : int64_t(0);
		listed.push_back(item);
		kept.push_back(snapshot);
	}
	const Array old = _manifest_entries();
	Dictionary manifest;
	manifest["schema_version"] = 1;
	manifest["saved_at_unix"] = now;
	manifest["entries"] = listed;
	const String path = String(AUTOSAVE_DIR).path_join(MANIFEST_NAME);
	if (_write_whole(path, JSON::stringify(manifest, "\t", false) + "\n") != OK) {
		return vformat(TTR("Couldn't write %s."), path);
	}
	for (int i = 0; i < old.size(); i++) {
		const String snapshot = Dictionary(old[i])["snapshot"];
		if (!kept.has(snapshot)) {
			DirAccess::remove_absolute(snapshot);
		}
	}
	return String();
}

Array StudioKimyaProject::read_autosave() {
	const Array entries = _manifest_entries();
	Array newer;
	for (int i = 0; i < entries.size(); i++) {
		const Dictionary entry = entries[i];
		const String source = entry["source"];
		if (!FileAccess::exists(entry["snapshot"])) {
			continue;
		}
		if (!FileAccess::exists(source) || int64_t(entry.get("saved_at_unix", 0)) > int64_t(FileAccess::get_modified_time(source))) {
			newer.push_back(entry);
		}
	}
	return newer;
}

String StudioKimyaProject::restore_autosave(const Array &p_entries) {
	for (int i = 0; i < p_entries.size(); i++) {
		const Dictionary entry = p_entries[i];
		const String source = entry["source"];
		const String snapshot = entry["snapshot"];
		if (FileAccess::exists(source) && DirAccess::copy_absolute(source, snapshot + ".before_restore") != OK) {
			return vformat(TTR("Couldn't keep a copy of %s, so it wasn't replaced."), source);
		}
		DirAccess::make_dir_recursive_absolute(source.get_base_dir());
		if (DirAccess::copy_absolute(snapshot, source) != OK) {
			return vformat(TTR("Couldn't restore %s. The snapshot is %s."), source, snapshot);
		}
	}
	return String();
}

void StudioKimyaProject::clear_autosave() {
	const String manifest = String(AUTOSAVE_DIR).path_join(MANIFEST_NAME);
	if (!FileAccess::exists(manifest)) {
		return;
	}
	const Array entries = _manifest_entries();
	for (int i = 0; i < entries.size(); i++) {
		DirAccess::remove_absolute(Dictionary(entries[i])["snapshot"]);
	}
	DirAccess::remove_absolute(manifest);
}
