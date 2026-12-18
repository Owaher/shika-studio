#include "studio_lighting_presets.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_scene3d_builder.h"

namespace StudioLightingPresets {

static const char *ENVIRONMENT_KEYS[] = { "background_color", "ambient_color", "ambient_energy", "fog", "sky", "glow", "tonemap_mode", "tonemap_exposure", "ssao", "ssil", "sky_radiance" };
static const char *SUN_KEYS[] = { "rotation_deg", "color", "energy", "shadow_enabled", "shadow_blur" };

static Array _vec(double p_x, double p_y, double p_z) {
	Array v;
	v.push_back(p_x);
	v.push_back(p_y);
	v.push_back(p_z);
	return v;
}

// One built-in preset. fog / sky / glow: nullptr colour means that block is off (its other values are the
// defaults).
struct BuiltinSpec {
	const char *id;
	const char *name;
	const char *background;
	const char *ambient;
	double ambient_energy;
	const char *fog_color;
	double fog_density;
	const char *sky_top;
	const char *sky_horizon;
	const char *sky_ground;
	double sky_energy;
	double glow_intensity; // 0: off.
	double glow_bloom;
	double sun_pitch;
	double sun_yaw;
	const char *sun_color;
	double sun_energy;
	bool sun_shadows;
};

static const BuiltinSpec BUILTINS[] = {
	{ "daylight_clear", "Daylight Clear", "#8fb8e8", "#c8d4e8", 0.8, nullptr, 0.0, "#2f6fc0", "#bcd8f0", "#5a5a52", 1.0, 0.0, 0.0, -55, -30, "#fff6e8", 1.2, true },
	{ "golden_hour", "Golden Hour", "#e8a868", "#f0b080", 0.55, "#e8b088", 0.012, "#3a4a8a", "#f5a862", "#3a2a20", 1.0, 0.9, 0.1, -12, -60, "#ffb066", 1.3, true },
	{ "overcast_foggy", "Overcast / Foggy", "#9aa0a8", "#b4b8c0", 0.9, "#a8adb4", 0.045, "#7d848e", "#b0b5bc", "#50545a", 0.8, 0.0, 0.0, -70, -20, "#d8dde4", 0.4, false },
	{ "moonlit_night", "Moonlit Night", "#0a0f1e", "#2a3a60", 0.35, "#101a30", 0.015, "#02040c", "#18264a", "#05070d", 0.5, 0.6, 0.05, -40, 150, "#8fa8ff", 0.35, true },
	{ "indoor_warm", "Indoor Warm", "#1a120c", "#ffcf9a", 0.5, nullptr, 0.0, nullptr, nullptr, nullptr, 1.0, 0.7, 0.0, -60, -30, "#ffd8a8", 0.25, false },
};

static Dictionary _builtin(const BuiltinSpec &p_spec) {
	Dictionary environment = StudioScene3D::default_environment();
	environment["background_color"] = p_spec.background;
	environment["ambient_color"] = p_spec.ambient;
	environment["ambient_energy"] = p_spec.ambient_energy;
	Dictionary fog = environment["fog"];
	if (p_spec.fog_color) {
		fog["enabled"] = true;
		fog["color"] = p_spec.fog_color;
		fog["density"] = p_spec.fog_density;
	}
	Dictionary sky = environment["sky"];
	if (p_spec.sky_top) {
		sky["enabled"] = true;
		sky["top_color"] = p_spec.sky_top;
		sky["horizon_color"] = p_spec.sky_horizon;
		sky["ground_color"] = p_spec.sky_ground;
		sky["energy"] = p_spec.sky_energy;
	}
	Dictionary glow = environment["glow"];
	if (p_spec.glow_intensity > 0.0) {
		glow["enabled"] = true;
		glow["intensity"] = p_spec.glow_intensity;
		glow["bloom"] = p_spec.glow_bloom;
	}
	Dictionary sun;
	sun["rotation_deg"] = _vec(p_spec.sun_pitch, p_spec.sun_yaw, 0.0);
	sun["color"] = p_spec.sun_color;
	sun["energy"] = p_spec.sun_energy;
	sun["shadow_enabled"] = p_spec.sun_shadows;
	Dictionary preset;
	preset["id"] = p_spec.id;
	preset["name"] = p_spec.name;
	preset["builtin"] = true;
	preset["environment"] = environment;
	preset["sun"] = sun;
	return preset;
}

bool is_builtin(const String &p_id) {
	for (const BuiltinSpec &spec : BUILTINS) {
		if (p_id == spec.id) {
			return true;
		}
	}
	return false;
}

Array load_user(String *r_problem) {
	Array presets;
	if (!FileAccess::exists(PRESETS_PATH)) {
		return presets;
	}
	const String text = FileAccess::get_file_as_string(PRESETS_PATH);
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(text) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		if (r_problem) {
			*r_problem = vformat("%s isn't valid JSON (line %d: %s).", PRESETS_PATH, json->get_error_line(), json->get_error_message());
		}
		return presets;
	}
	const Variant list = Dictionary(json->get_data()).get("presets", Array());
	if (list.get_type() != Variant::ARRAY) {
		return presets;
	}
	const Array entries = list;
	for (int i = 0; i < entries.size(); i++) {
		if (entries[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary preset = Dictionary(entries[i]).duplicate(true);
		const String id = String(preset.get("id", ""));
		if (id.is_empty() || is_builtin(id) || preset.get("environment", Variant()).get_type() != Variant::DICTIONARY) {
			continue; // Built-in IDs are reserved.
		}
		if (String(preset.get("name", "")).is_empty()) {
			preset["name"] = id;
		}
		preset.erase("builtin");
		presets.push_back(preset);
	}
	return presets;
}

String write_user(const Array &p_presets) {
	const String dir = String(PRESETS_PATH).get_base_dir();
	if (!DirAccess::dir_exists_absolute(dir)) {
		const Error dir_err = DirAccess::make_dir_recursive_absolute(dir);
		if (dir_err != OK) {
			return vformat("Couldn't create the folder %s (error %d).", dir, dir_err);
		}
	}
	Array presets;
	for (int i = 0; i < p_presets.size(); i++) {
		Dictionary preset = Dictionary(p_presets[i]).duplicate(true);
		preset.erase("builtin");
		presets.push_back(preset);
	}
	Dictionary data;
	data["schema_version"] = 1;
	data["presets"] = presets;
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(PRESETS_PATH, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(data, "\t", false) + "\n")) {
		return vformat("Couldn't write %s (error %d).", PRESETS_PATH, file.is_null() ? err : ERR_FILE_CANT_WRITE);
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(PRESETS_PATH);
	}
	return String();
}

Array list(String *r_problem) {
	Array presets;
	for (const BuiltinSpec &spec : BUILTINS) {
		presets.push_back(_builtin(spec));
	}
	presets.append_array(load_user(r_problem));
	return presets;
}

Dictionary find(const String &p_id) {
	const Array presets = list();
	for (int i = 0; i < presets.size(); i++) {
		if (String(Dictionary(presets[i]).get("id", "")) == p_id) {
			return presets[i];
		}
	}
	return Dictionary();
}

static int _first_sun(const Array &p_lights) {
	for (int i = 0; i < p_lights.size(); i++) {
		if (p_lights[i].get_type() == Variant::DICTIONARY && String(Dictionary(p_lights[i]).get("type", "")) == "directional") {
			return i;
		}
	}
	return -1;
}

Dictionary capture(const Dictionary &p_scene, const String &p_id, const String &p_name) {
	const Dictionary scene_environment = p_scene.get("environment", Dictionary());
	const Dictionary defaults = StudioScene3D::default_environment();
	Dictionary environment;
	for (const char *key : ENVIRONMENT_KEYS) {
		const Variant value = scene_environment.get(key, defaults[key]);
		environment[key] = value.get_type() == Variant::DICTIONARY ? Variant(Dictionary(value).duplicate(true)) : value;
	}
	Dictionary preset;
	preset["id"] = p_id;
	preset["name"] = p_name;
	preset["environment"] = environment;
	const Array lights = p_scene.get("lights", Array());
	const int sun_index = _first_sun(lights);
	if (sun_index >= 0) {
		const Dictionary light = lights[sun_index];
		const Dictionary light_defaults = StudioScene3D::default_light("directional");
		Dictionary sun;
		for (const char *key : SUN_KEYS) {
			const Variant value = light.get(key, light_defaults[key]);
			sun[key] = value.get_type() == Variant::ARRAY ? Variant(Array(value).duplicate()) : value;
		}
		preset["sun"] = sun;
	}
	return preset;
}

void apply(Dictionary &r_scene, const Dictionary &p_preset) {
	const Dictionary in = p_preset.get("environment", Dictionary());
	const Dictionary defaults = StudioScene3D::default_environment();
	Dictionary environment = r_scene.get("environment", Dictionary());
	for (const char *key : ENVIRONMENT_KEYS) {
		const Variant fallback = defaults[key];
		const Variant value = in.get(key, fallback);
		if (fallback.get_type() == Variant::DICTIONARY) {
			// Every key of the block, so a preset saved before a field existed still sets it.
			Dictionary block = Dictionary(fallback).duplicate(true);
			if (value.get_type() == Variant::DICTIONARY) {
				block.merge(Dictionary(value).duplicate(true), true);
			}
			environment[key] = block;
		} else {
			environment[key] = value;
		}
	}
	r_scene["environment"] = environment;

	const Variant sun_value = p_preset.get("sun", Variant());
	if (sun_value.get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary sun = sun_value;
	Array lights = r_scene.get("lights", Array());
	int sun_index = _first_sun(lights);
	if (sun_index < 0) {
		lights.push_back(StudioScene3D::default_light("directional"));
		sun_index = lights.size() - 1;
	}
	Dictionary light = lights[sun_index];
	for (const char *key : SUN_KEYS) {
		if (sun.has(key)) {
			const Variant value = sun[key];
			light[key] = value.get_type() == Variant::ARRAY ? Variant(Array(value).duplicate()) : value;
		}
	}
	lights[sun_index] = light;
	r_scene["lights"] = lights;
}

String make_id(const String &p_name, const Array &p_user_presets) {
	String base;
	const String lower = p_name.strip_edges().to_lower();
	for (int i = 0; i < lower.length(); i++) {
		const char32_t c = lower[i];
		const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
		if (ok) {
			base += c;
		} else if (!base.is_empty() && !base.ends_with("_")) {
			base += "_";
		}
	}
	while (base.ends_with("_")) {
		base = base.substr(0, base.length() - 1);
	}
	if (base.is_empty() || (base[0] >= '0' && base[0] <= '9')) {
		base = "preset_" + base;
		while (base.ends_with("_")) {
			base = base.substr(0, base.length() - 1);
		}
	}
	const auto taken = [&](const String &p_id) {
		if (is_builtin(p_id)) {
			return true;
		}
		for (int i = 0; i < p_user_presets.size(); i++) {
			if (String(Dictionary(p_user_presets[i]).get("id", "")) == p_id) {
				return true;
			}
		}
		return false;
	};
	String id = base;
	for (int n = 2; taken(id); n++) {
		id = vformat("%s_%d", base, n);
	}
	return id;
}

} // namespace StudioLightingPresets
