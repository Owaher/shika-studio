#include "studio_material_presets.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/templates/hash_map.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_prop_builder.h"

namespace StudioMaterialPresets {

static const char *KEYS[] = { "tint", "texture_path", "triplanar", "uv_scale", "roughness", "metallic", "alpha", "uv_offset",
	"emission_color", "emission_energy", "filter_nearest", "normal_texture_path", "normal_scale", "roughness_texture_path",
	"metallic_texture_path", "ao_texture_path", "ao_light_affect", "emission_texture_path", "transparency",
	"alpha_scissor_threshold", "cull_mode", "triplanar_sharpness", "foliage" };

// Texture-free surfaces. Keys left out (textures, mapping) stay the part's own.
struct BuiltinSpec {
	const char *id;
	const char *name;
	const char *tint;
	double roughness;
	double metallic;
	double alpha;
};

static const BuiltinSpec BUILTINS[] = {
	{ "matte_plaster", "Matte Plaster", "#e6e1d6", 0.95, 0.0, 1.0 },
	{ "warm_wood", "Warm Wood", "#8a5a33", 0.7, 0.0, 1.0 },
	{ "brushed_metal", "Brushed Metal", "#b8bcc2", 0.38, 1.0, 1.0 },
	{ "dark_rubber", "Dark Rubber", "#1c1c1f", 0.9, 0.0, 1.0 },
	{ "frosted_glass", "Frosted Glass", "#eef6fa", 0.65, 0.0, 0.55 },
	{ "rough_stone", "Rough Stone", "#8d867c", 0.95, 0.0, 1.0 },
};

struct _Entry {
	uint64_t modified = 0;
	uint64_t size = 0;
	Dictionary data; // Empty: unreadable.
};
static HashMap<String, _Entry> _files;

PackedStringArray get_keys() {
	PackedStringArray keys;
	for (const char *key : KEYS) {
		keys.push_back(key);
	}
	return keys;
}

bool is_valid_id(const String &p_id) {
	if (p_id.is_empty()) {
		return false;
	}
	for (int i = 0; i < p_id.length(); i++) {
		const char32_t c = p_id[i];
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
			return false;
		}
	}
	return true;
}

static const BuiltinSpec *_builtin_spec(const String &p_id) {
	for (const BuiltinSpec &spec : BUILTINS) {
		if (p_id == spec.id) {
			return &spec;
		}
	}
	return nullptr;
}

bool is_builtin(const String &p_id) {
	return _builtin_spec(p_id) != nullptr;
}

String path_for_id(const String &p_id) {
	return String(PRESETS_DIR).path_join(p_id + ".json");
}

static Dictionary _builtin_material(const BuiltinSpec &p_spec) {
	Dictionary material;
	material["tint"] = p_spec.tint;
	material["roughness"] = p_spec.roughness;
	material["metallic"] = p_spec.metallic;
	material["alpha"] = p_spec.alpha;
	material["emission_color"] = "#000000";
	material["emission_energy"] = 0.0;
	return material;
}

// The parsed preset file, or empty. Checked against the file's modified time and size on every call.
static Dictionary _read_file(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		_files.erase(p_path);
		return Dictionary();
	}
	const uint64_t modified = FileAccess::get_modified_time(p_path);
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return Dictionary();
	}
	const uint64_t size = file->get_length();
	const HashMap<String, _Entry>::Iterator cached = _files.find(p_path);
	if (cached && cached->value.modified == modified && cached->value.size == size) {
		return cached->value.data;
	}
	_Entry entry;
	entry.modified = modified;
	entry.size = size;
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(file->get_as_text()) == OK && json->get_data().get_type() == Variant::DICTIONARY) {
		const Dictionary data = json->get_data();
		if (data.get("material", Variant()).get_type() == Variant::DICTIONARY) {
			entry.data = data;
		}
	}
	_files[p_path] = entry;
	return entry.data;
}

Dictionary find(const String &p_id) {
	if (!is_valid_id(p_id)) {
		return Dictionary();
	}
	const BuiltinSpec *spec = _builtin_spec(p_id);
	const String path = path_for_id(p_id);
	const Dictionary data = _read_file(path);
	if (!spec && data.is_empty()) {
		return Dictionary();
	}
	Dictionary material = spec ? _builtin_material(*spec) : Dictionary();
	String name = spec ? String(spec->name) : p_id;
	if (!data.is_empty()) {
		const Dictionary source = data["material"];
		for (const char *key : KEYS) {
			if (source.has(key)) {
				material[key] = source[key];
			}
		}
		const Variant file_name = data.get("name", Variant());
		if (file_name.get_type() == Variant::STRING && !String(file_name).is_empty()) {
			name = file_name;
		}
	}
	Dictionary preset;
	preset["id"] = p_id;
	preset["name"] = name;
	preset["builtin"] = spec != nullptr;
	preset["material"] = material.duplicate(true);
	if (!data.is_empty()) {
		preset["path"] = path;
	}
	return preset;
}

Array list(String *r_problem) {
	Array presets;
	for (const BuiltinSpec &spec : BUILTINS) {
		presets.push_back(find(spec.id));
	}
	Ref<DirAccess> dir = DirAccess::open(PRESETS_DIR);
	if (dir.is_null()) {
		return presets;
	}
	PackedStringArray files = dir->get_files();
	files.sort();
	for (const String &file : files) {
		if (file.get_extension() != "json") {
			continue;
		}
		const String id = file.get_basename();
		const Dictionary preset = find(id);
		if (preset.is_empty() || (!is_builtin(id) && _read_file(path_for_id(id)).is_empty())) {
			if (r_problem && r_problem->is_empty()) {
				*r_problem = vformat("%s isn't a material preset (it needs a lowercase file name and a \"material\" object).", String(PRESETS_DIR).path_join(file));
			}
			continue;
		}
		if (!is_builtin(id)) {
			presets.push_back(preset);
		}
	}
	return presets;
}

// Copies the preset's values into r_material, except the keys in p_skip.
static void _apply(Dictionary &r_material, const String &p_id, const Array &p_skip) {
	const Dictionary preset = find(p_id);
	if (preset.is_empty()) {
		return;
	}
	const Dictionary values = preset["material"];
	for (const char *key : KEYS) {
		if (values.has(key) && !p_skip.has(String(key))) {
			const Variant value = values[key];
			r_material[key] = value.get_type() == Variant::ARRAY ? Variant(Array(value).duplicate()) : value;
		}
	}
}

static String _link(const Dictionary &p_material) {
	const Variant id = p_material.get("preset", Variant());
	return id.get_type() == Variant::STRING ? String(id) : String();
}

static Array _overrides(const Dictionary &p_material) {
	const Variant value = p_material.get("preset_overrides", Variant());
	return value.get_type() == Variant::ARRAY ? Array(value).duplicate() : Array();
}

Dictionary resolve(const Dictionary &p_material, const String &p_face) {
	Dictionary material = p_material.duplicate(true);
	const String id = _link(p_material);
	if (!id.is_empty()) {
		_apply(material, id, _overrides(p_material));
	}
	if (!p_face.is_empty()) {
		const Variant faces = p_material.get("face_presets", Variant());
		if (faces.get_type() == Variant::DICTIONARY) {
			const Variant face_id = Dictionary(faces).get(p_face, Variant());
			if (face_id.get_type() == Variant::STRING) {
				_apply(material, face_id, Array()); // Over the part's preset and its overrides.
			}
		}
	}
	return material;
}

void assign(Dictionary &r_material, const String &p_id) {
	if (find(p_id).is_empty()) {
		return;
	}
	_apply(r_material, p_id, Array());
	r_material["preset"] = p_id;
	r_material["preset_overrides"] = Array();
}

void detach(Dictionary &r_material) {
	refresh_snapshot(r_material);
	r_material.erase("preset");
	r_material.erase("preset_overrides");
}

void mark_override(Dictionary &r_material, const String &p_key) {
	if (_link(r_material).is_empty() || !get_keys().has(p_key)) {
		return;
	}
	Array overrides = _overrides(r_material);
	if (!overrides.has(p_key)) {
		overrides.push_back(p_key);
	}
	r_material["preset_overrides"] = overrides;
}

void reset_override(Dictionary &r_material, const String &p_key) {
	if (_link(r_material).is_empty()) {
		return;
	}
	Array overrides = _overrides(r_material);
	if (p_key.is_empty()) {
		overrides.clear();
	} else {
		overrides.erase(p_key);
	}
	r_material["preset_overrides"] = overrides;
	refresh_snapshot(r_material);
}

void refresh_snapshot(Dictionary &r_material) {
	const String id = _link(r_material);
	if (!id.is_empty()) {
		_apply(r_material, id, _overrides(r_material));
	}
}

String save(const String &p_id, const String &p_name, const Dictionary &p_material) {
	if (!is_valid_id(p_id)) {
		return vformat("\"%s\" isn't a valid preset ID.", p_id);
	}
	if (!DirAccess::dir_exists_absolute(PRESETS_DIR)) {
		const Error dir_err = DirAccess::make_dir_recursive_absolute(PRESETS_DIR);
		if (dir_err != OK) {
			return vformat("Couldn't create the folder %s (error %d).", PRESETS_DIR, dir_err);
		}
	}
	Dictionary material;
	for (const char *key : KEYS) {
		if (p_material.has(key)) {
			material[key] = p_material[key];
		}
	}
	Dictionary data;
	data["schema_version"] = 1;
	data["id"] = p_id;
	data["name"] = p_name;
	data["material"] = material;
	const String path = path_for_id(p_id);
	Error err = OK;
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE, &err);
		if (file.is_null() || !file->store_string(JSON::stringify(data, "\t", false) + "\n")) {
			return vformat("Couldn't write %s (error %d).", path, file.is_null() ? err : ERR_FILE_CANT_WRITE);
		}
	}
	_files.erase(path); // Two writes can share one modified time and size.
	// Views built on the prop cache rebuild when its generation grows.
	StudioPropBuilder::clear_prop_cache();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
	return String();
}

String make_id(const String &p_name) {
	String base = StudioPropBuilder::slugify(p_name);
	if (base.is_empty()) {
		base = "material";
	}
	String id = base;
	for (int n = 2; is_builtin(id) || FileAccess::exists(path_for_id(id)); n++) {
		id = vformat("%s_%d", base, n);
	}
	return id;
}

void clear_cache() {
	_files.clear();
}

} // namespace StudioMaterialPresets
