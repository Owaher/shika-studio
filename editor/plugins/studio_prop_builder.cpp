#include "studio_prop_builder.h"

#include "editor/plugins/studio_foliage.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/math/math_funcs.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "editor/plugins/studio_god_rays.h"
#include "editor/plugins/studio_interchange.h"
#include "editor/plugins/studio_material_presets.h"
#include "editor/plugins/studio_prop_shapes.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/3d/sprite_3d.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/convex_polygon_shape_3d.h"
#include "scene/resources/3d/cylinder_shape_3d.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/3d/shape_3d.h"
#include "scene/resources/3d/sphere_shape_3d.h"
#include "scene/resources/3d/world_boundary_shape_3d.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/physics_material.h"
#include "scene/resources/surface_tool.h"
#include "scene/resources/texture.h"

// The last five are procedural (studio_prop_shapes.h).
static constexpr const char *PROP_SHAPES[] = { "box", "wedge", "cylinder", "sphere", "cone", "quad", "frame", "tube", "elbow", "arch", "stairs", "railing", "path" };
static constexpr const char *PROP_PIVOTS[] = { "bottom_center", "center", "back_center" };
static constexpr const char *PROP_FOLDER = "res://props";
static constexpr double QUAD_THICKNESS = 0.02;
static constexpr double MIN_PART_SIZE = 0.01;

// ---------------------------------------------------------------------------------------------
// Reading helpers.

static bool _is_round(const String &p_shape) {
	return p_shape == "cylinder" || p_shape == "sphere" || p_shape == "cone" || StudioPropShapes::is_round(p_shape);
}

static double _num(const Variant &p_value, double p_default) {
	return (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) ? double(p_value) : p_default;
}

static String _str(const Variant &p_value, const String &p_default = String()) {
	return p_value.get_type() == Variant::STRING ? String(p_value) : p_default;
}

static Vector3 _read_vec3(const Variant &p_value, const Vector3 &p_default) {
	if (p_value.get_type() != Variant::ARRAY) {
		return p_default;
	}
	const Array array = p_value;
	if (array.size() < 3) {
		return p_default;
	}
	return Vector3(_num(array[0], p_default.x), _num(array[1], p_default.y), _num(array[2], p_default.z));
}

static Array _vec3_array(const Vector3 &p_value) {
	Array array;
	array.push_back(Math::snapped(p_value.x, 0.0001));
	array.push_back(Math::snapped(p_value.y, 0.0001));
	array.push_back(Math::snapped(p_value.z, 0.0001));
	return array;
}

static String _color_text(const Variant &p_value, const String &p_default) {
	const String text = _str(p_value);
	if (!text.is_empty() && Color::html_is_valid(text)) {
		return "#" + Color::html(text).to_html(false);
	}
	return p_default;
}

// ---------------------------------------------------------------------------------------------
// Vocabulary and data.

PackedStringArray StudioPropBuilder::get_shapes() {
	PackedStringArray shapes;
	for (const char *shape : PROP_SHAPES) {
		shapes.push_back(shape);
	}
	return shapes;
}

PackedStringArray StudioPropBuilder::get_pivot_presets() {
	PackedStringArray pivots;
	for (const char *pivot : PROP_PIVOTS) {
		pivots.push_back(pivot);
	}
	return pivots;
}

PackedStringArray StudioPropBuilder::get_faces(const String &p_shape) {
	PackedStringArray faces;
	if (p_shape == "box") {
		faces.push_back("top");
		faces.push_back("bottom");
		faces.push_back("front");
		faces.push_back("back");
		faces.push_back("left");
		faces.push_back("right");
	} else if (p_shape == "wedge") {
		faces.push_back("slope");
		faces.push_back("bottom");
		faces.push_back("back");
		faces.push_back("left");
		faces.push_back("right");
	}
	return faces;
}

PackedStringArray StudioPropBuilder::get_transparency_modes() {
	PackedStringArray modes;
	for (const char *mode : { "auto", "opaque", "alpha", "scissor", "hash" }) {
		modes.push_back(mode);
	}
	return modes;
}

PackedStringArray StudioPropBuilder::get_cull_modes() {
	PackedStringArray modes;
	for (const char *mode : { "auto", "back", "front", "disabled" }) {
		modes.push_back(mode);
	}
	return modes;
}

Dictionary StudioPropBuilder::effective_material(const Dictionary &p_material, const String &p_face) {
	const bool face_linked = !p_face.is_empty() && p_material.get("face_presets", Variant()).get_type() == Variant::DICTIONARY && Dictionary(p_material["face_presets"]).has(p_face);
	if (!p_material.has("preset") && !face_linked) {
		return p_material; // Unlinked materials are used exactly as stored.
	}
	return normalize_material(StudioMaterialPresets::resolve(p_material, p_face));
}

PackedStringArray StudioPropBuilder::part_texture_paths(const Dictionary &p_part) {
	PackedStringArray paths;
	const Variant value = p_part.get("material", Variant());
	if (value.get_type() != Variant::DICTIONARY) {
		return paths;
	}
	const Dictionary stored = value;
	const Variant face_textures = stored.get("face_textures", Variant());
	Array values = face_textures.get_type() == Variant::DICTIONARY ? Dictionary(face_textures).values() : Array();
	Array materials;
	materials.push_back(effective_material(stored));
	const Variant face_presets = stored.get("face_presets", Variant());
	if (face_presets.get_type() == Variant::DICTIONARY) {
		const Array faces = Dictionary(face_presets).keys();
		for (const Variant &face : faces) {
			materials.push_back(effective_material(stored, face));
		}
	}
	for (const Variant &entry : materials) {
		const Dictionary material = entry;
		for (const char *key : { "texture_path", "normal_texture_path", "roughness_texture_path", "metallic_texture_path", "ao_texture_path", "emission_texture_path" }) {
			values.push_back(material.get(key, Variant()));
		}
	}
	for (const Variant &path : values) {
		const String text = _str(path);
		if (!text.is_empty() && !paths.has(text)) {
			paths.push_back(text);
		}
	}
	return paths;
}

PackedStringArray StudioPropBuilder::material_preset_ids(const Dictionary &p_prop) {
	PackedStringArray ids;
	const Variant parts = p_prop.get("parts", Variant());
	if (parts.get_type() != Variant::ARRAY) {
		return ids;
	}
	const Array part_array = parts;
	for (const Variant &part : part_array) {
		if (part.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Variant value = Dictionary(part).get("material", Variant());
		if (value.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary material = value;
		Array links;
		links.push_back(material.get("preset", Variant()));
		const Variant faces = material.get("face_presets", Variant());
		if (faces.get_type() == Variant::DICTIONARY) {
			links.append_array(Dictionary(faces).values());
		}
		for (const Variant &link : links) {
			const String id = _str(link);
			if (!id.is_empty() && !ids.has(id)) {
				ids.push_back(id);
			}
		}
	}
	return ids;
}

Dictionary StudioPropBuilder::default_material() {
	Dictionary material;
	material["tint"] = "#ffffff";
	material["texture_path"] = "";
	material["triplanar"] = true;
	material["uv_scale"] = _vec3_array(Vector3(1, 1, 1));
	material["roughness"] = 0.8;
	material["metallic"] = 0.0;
	material["alpha"] = 1.0;
	Array uv_offset;
	uv_offset.push_back(0.0);
	uv_offset.push_back(0.0);
	uv_offset.push_back(0.0);
	material["uv_offset"] = uv_offset;
	material["emission_color"] = "#000000";
	material["emission_energy"] = 0.0;
	material["filter_nearest"] = true;
	material["face_textures"] = Dictionary();
	material["normal_texture_path"] = "";
	material["normal_scale"] = 1.0;
	material["roughness_texture_path"] = "";
	material["metallic_texture_path"] = "";
	material["ao_texture_path"] = "";
	material["ao_light_affect"] = 0.0;
	material["emission_texture_path"] = "";
	material["transparency"] = "auto";
	material["alpha_scissor_threshold"] = 0.5;
	material["cull_mode"] = "auto";
	material["triplanar_sharpness"] = 4.0;
	return material;
}

Dictionary StudioPropBuilder::default_part(const String &p_shape, const String &p_name) {
	Dictionary part;
	part["name"] = p_name;
	part["shape"] = p_shape;
	const Vector3 size = StudioPropShapes::default_size(p_shape);
	part["position"] = _vec3_array(Vector3(0, size.y * 0.5, 0));
	part["rotation_deg"] = _vec3_array(Vector3());
	part["scale"] = _vec3_array(size);
	part["material"] = default_material();
	part["opacity"] = 1.0;
	part["editor_locked"] = false;
	if (p_shape == "path") { // Its points, lying on the floor.
		part["position"] = _vec3_array(Vector3(0, 0.05, 0));
		part["shape_params"] = StudioPropShapes::normalize_params(p_shape, Dictionary());
	}
	return part;
}

Dictionary StudioPropBuilder::default_light(const String &p_type, const String &p_name) {
	const bool spot = p_type == "spot";
	Dictionary light;
	light["name"] = p_name;
	light["type"] = spot ? "spot" : "omni";
	light["position"] = _vec3_array(Vector3(0, 1.5, 0));
	light["rotation_deg"] = _vec3_array(spot ? Vector3(-90, 0, 0) : Vector3());
	light["color"] = "#ffffff";
	light["energy"] = 1.0;
	light["range"] = 5.0;
	light["spot_angle"] = 30.0;
	light["god_ray"] = false;
	light["ray_opacity"] = 0.25;
	light["shadow_enabled"] = false;
	light["shadow_blur"] = 1.0;
	light["editor_locked"] = false;
	return light;
}

// Every key present and in range; unknown keys are kept.
static Dictionary _normalize_light(const Variant &p_source) {
	if (p_source.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const Dictionary source = p_source;
	const String type = _str(source.get("type", Variant())) == "spot" ? "spot" : "omni";
	String name = _str(source.get("name", Variant())).strip_edges();
	if (name.is_empty()) {
		name = type == "spot" ? "Spot Light" : "Light";
	}
	Dictionary light;
	light["name"] = name;
	light["type"] = type;
	light["position"] = _vec3_array(_read_vec3(source.get("position", Variant()), Vector3()));
	light["rotation_deg"] = _vec3_array(_read_vec3(source.get("rotation_deg", Variant()), Vector3()));
	light["color"] = _color_text(source.get("color", Variant()), "#ffffff");
	light["energy"] = MAX(_num(source.get("energy", Variant()), 1.0), 0.0);
	light["range"] = MAX(_num(source.get("range", Variant()), 5.0), 0.05);
	light["spot_angle"] = CLAMP(_num(source.get("spot_angle", Variant()), 30.0), 1.0, 89.0);
	light["god_ray"] = source.get("god_ray", false).booleanize();
	light["ray_opacity"] = CLAMP(_num(source.get("ray_opacity", Variant()), 0.25), 0.0, 1.0);
	light["shadow_enabled"] = source.get("shadow_enabled", false).booleanize();
	light["shadow_blur"] = CLAMP(_num(source.get("shadow_blur", Variant()), 1.0), 0.0, 10.0);
	light["editor_locked"] = source.get("editor_locked", false).booleanize();
	const Array keys = source.keys();
	for (const Variant &key : keys) {
		if (!light.has(key)) {
			light[key] = source[key];
		}
	}
	return light;
}

Dictionary StudioPropBuilder::normalize_material(const Variant &p_source) {
	const Dictionary source = p_source.get_type() == Variant::DICTIONARY ? Dictionary(p_source) : Dictionary();
	Dictionary material;
	material["tint"] = _color_text(source.get("tint", Variant()), "#ffffff");
	material["texture_path"] = _str(source.get("texture_path", Variant()));
	material["triplanar"] = source.get("triplanar", true).booleanize();
	Vector3 uv = Vector3(1, 1, 1);
	const Variant uv_value = source.get("uv_scale", Variant());
	if (uv_value.get_type() == Variant::INT || uv_value.get_type() == Variant::FLOAT) {
		const double n = uv_value;
		uv = Vector3(n, n, n);
	} else {
		uv = _read_vec3(uv_value, uv);
	}
	uv = uv.maxf(0.001);
	material["uv_scale"] = _vec3_array(uv);
	material["roughness"] = CLAMP(_num(source.get("roughness", Variant()), 0.8), 0.0, 1.0);
	material["metallic"] = CLAMP(_num(source.get("metallic", Variant()), 0.0), 0.0, 1.0);
	material["alpha"] = CLAMP(_num(source.get("alpha", Variant()), 1.0), 0.0, 1.0);
	Vector3 offset;
	const Variant offset_value = source.get("uv_offset", Variant());
	if (offset_value.get_type() == Variant::INT || offset_value.get_type() == Variant::FLOAT) {
		const double n = offset_value;
		offset = Vector3(n, n, n);
	} else {
		offset = _read_vec3(offset_value, offset);
	}
	material["uv_offset"] = _vec3_array(offset);
	material["emission_color"] = _color_text(source.get("emission_color", Variant()), "#000000");
	material["emission_energy"] = MAX(_num(source.get("emission_energy", Variant()), 0.0), 0.0);
	material["filter_nearest"] = source.get("filter_nearest", true).booleanize();
	Dictionary faces;
	const Variant face_value = source.get("face_textures", Variant());
	if (face_value.get_type() == Variant::DICTIONARY) {
		const Dictionary face_source = face_value;
		const Array face_keys = face_source.keys();
		for (const Variant &key : face_keys) {
			const String path = _str(face_source[key]);
			if (key.get_type() == Variant::STRING && !path.is_empty()) {
				faces[key] = path;
			}
		}
	}
	material["face_textures"] = faces;
	material["normal_texture_path"] = _str(source.get("normal_texture_path", Variant()));
	material["normal_scale"] = CLAMP(_num(source.get("normal_scale", Variant()), 1.0), -4.0, 4.0);
	material["roughness_texture_path"] = _str(source.get("roughness_texture_path", Variant()));
	material["metallic_texture_path"] = _str(source.get("metallic_texture_path", Variant()));
	material["ao_texture_path"] = _str(source.get("ao_texture_path", Variant()));
	material["ao_light_affect"] = CLAMP(_num(source.get("ao_light_affect", Variant()), 0.0), 0.0, 1.0);
	material["emission_texture_path"] = _str(source.get("emission_texture_path", Variant()));
	const String transparency = _str(source.get("transparency", Variant()));
	material["transparency"] = get_transparency_modes().has(transparency) ? transparency : String("auto");
	material["alpha_scissor_threshold"] = CLAMP(_num(source.get("alpha_scissor_threshold", Variant()), 0.5), 0.0, 1.0);
	const String cull_mode = _str(source.get("cull_mode", Variant()));
	material["cull_mode"] = get_cull_modes().has(cull_mode) ? cull_mode : String("auto");
	material["triplanar_sharpness"] = CLAMP(_num(source.get("triplanar_sharpness", Variant()), 4.0), 0.1, 64.0);
	// The preset link keys are stored only when set, so unlinked materials don't carry them.
	const String preset = _str(source.get("preset", Variant()));
	if (!preset.is_empty()) {
		material["preset"] = preset;
		Array overrides;
		const Variant override_value = source.get("preset_overrides", Variant());
		if (override_value.get_type() == Variant::ARRAY) {
			const Array override_source = override_value;
			for (const Variant &key : override_source) {
				if (key.get_type() == Variant::STRING && !overrides.has(key)) {
					overrides.push_back(key);
				}
			}
		}
		material["preset_overrides"] = overrides;
	}
	// Stored only when set: a material without it stays a StandardMaterial3D.
	if (source.get("foliage", Variant()).get_type() == Variant::DICTIONARY) {
		Dictionary foliage = StudioFoliage::normalize_block(source["foliage"]);
		foliage.merge(Dictionary(source["foliage"])); // Adds only the keys Studio doesn't read.
		material["foliage"] = foliage;
	}
	const Variant face_preset_value = source.get("face_presets", Variant());
	if (face_preset_value.get_type() == Variant::DICTIONARY) {
		const Dictionary face_source = face_preset_value;
		Dictionary face_presets;
		const Array face_keys = face_source.keys();
		for (const Variant &key : face_keys) {
			const String id = _str(face_source[key]);
			if (key.get_type() == Variant::STRING && !id.is_empty()) {
				face_presets[key] = id;
			}
		}
		if (!face_presets.is_empty()) {
			material["face_presets"] = face_presets;
		}
	}
	// Keys Studio doesn't read survive a load and save.
	const Array source_keys = source.keys();
	for (const Variant &key : source_keys) {
		const String name = key;
		if (!material.has(key) && name != "preset" && name != "preset_overrides" && name != "foliage" && name != "face_presets") {
			material[key] = source[key];
		}
	}
	return material;
}

static Dictionary _normalize_part(const Variant &p_source) {
	if (p_source.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const Dictionary source = p_source;
	String shape = _str(source.get("shape", Variant()));
	if (!StudioPropBuilder::get_shapes().has(shape)) {
		shape = "box";
	}
	String name = _str(source.get("name", Variant())).strip_edges();
	if (name.is_empty()) {
		name = shape.capitalize();
	}
	Vector3 size = _read_vec3(source.get("scale", Variant()), Vector3(1, 1, 1)).maxf(MIN_PART_SIZE);
	if (_is_round(shape)) {
		size.z = size.x; // Diameter in x and z.
	}
	Dictionary part;
	part["name"] = name;
	part["shape"] = shape;
	part["position"] = _vec3_array(_read_vec3(source.get("position", Variant()), Vector3()));
	part["rotation_deg"] = _vec3_array(_read_vec3(source.get("rotation_deg", Variant()), Vector3()));
	part["scale"] = _vec3_array(size);
	part["material"] = StudioPropBuilder::normalize_material(source.get("material", Variant()));
	part["opacity"] = CLAMP(_num(source.get("opacity", Variant()), 1.0), 0.0, 1.0);
	part["editor_locked"] = source.get("editor_locked", false).booleanize();
	// Stored only when something differs from the shape's defaults.
	const Dictionary shape_params = StudioPropShapes::normalize_params(shape, source.get("shape_params", Variant()));
	if (!shape_params.is_empty()) {
		part["shape_params"] = shape_params;
	}
	// Keys Studio doesn't read survive a load and save.
	const Array source_keys = source.keys();
	for (const Variant &key : source_keys) {
		if (!part.has(key) && String(key) != "shape_params") {
			part[key] = source[key];
		}
	}
	return part;
}

String StudioPropBuilder::slugify(const String &p_text) {
	String out;
	bool last_underscore = true;
	const String lower = p_text.to_lower();
	for (int i = 0; i < lower.length(); i++) {
		const char32_t c = lower[i];
		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
			out += c;
			last_underscore = false;
		} else if (!last_underscore) {
			out += "_";
			last_underscore = true;
		}
	}
	while (out.ends_with("_")) {
		out = out.substr(0, out.length() - 1);
	}
	return out;
}

String StudioPropBuilder::path_for_id(const String &p_id) {
	return String(PROP_FOLDER).path_join(p_id + ".json");
}

Dictionary StudioPropBuilder::normalize(const Variant &p_data) {
	if (p_data.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const Dictionary source = p_data;
	const String model_path = _str(source.get("model_path", Variant())).strip_edges();
	if (source.get("parts", Variant()).get_type() != Variant::ARRAY && model_path.is_empty()) {
		return Dictionary();
	}
	const String id = slugify(_str(source.get("id", Variant())));
	String name = _str(source.get("name", Variant())).strip_edges();
	if (name.is_empty()) {
		name = id.is_empty() ? String("Untitled Prop") : id;
	}
	Array tags;
	Variant tag_value = source.get("tags", Variant());
	PackedStringArray tag_texts;
	if (tag_value.get_type() == Variant::STRING) {
		tag_texts = String(tag_value).split(",");
	} else if (tag_value.get_type() == Variant::ARRAY) {
		const Array tag_array = tag_value;
		for (const Variant &tag : tag_array) {
			if (tag.get_type() == Variant::STRING) {
				tag_texts.push_back(tag);
			}
		}
	}
	for (const String &raw : tag_texts) {
		const String tag = raw.strip_edges();
		if (!tag.is_empty() && !tags.has(tag)) {
			tags.push_back(tag);
		}
	}
	String pivot = _str(source.get("pivot_preset", Variant()));
	if (!get_pivot_presets().has(pivot)) {
		pivot = "bottom_center";
	}

	Dictionary prop;
	prop["id"] = id;
	prop["name"] = name;
	prop["tags"] = tags;
	prop["pivot_preset"] = pivot;
	prop["has_collision"] = source.get("has_collision", true).booleanize();
	prop["opacity"] = CLAMP(_num(source.get("opacity", Variant()), 1.0), 0.0, 1.0);
	Array parts;
	const Array source_parts = source.get("parts", Array());
	if (model_path.is_empty()) { // A model prop has no parts.
		for (const Variant &part : source_parts) {
			const Dictionary normalized = _normalize_part(part);
			if (!normalized.is_empty()) {
				parts.push_back(normalized);
			}
		}
	}
	prop["parts"] = parts;
	if (!model_path.is_empty()) {
		prop["model_path"] = model_path;
		Vector3 base_scale(1, 1, 1);
		const Variant scale_value = source.get("base_scale", Variant());
		if (scale_value.get_type() == Variant::INT || scale_value.get_type() == Variant::FLOAT) {
			base_scale = Vector3(1, 1, 1) * _num(scale_value, 1.0);
		} else {
			base_scale = _read_vec3(scale_value, base_scale);
		}
		prop["base_scale"] = _vec3_array(base_scale.maxf(MIN_PART_SIZE));
		prop["collision_mode"] = _str(source.get("collision_mode", Variant())) == "custom" ? String("custom") : String("auto");
		prop["collision_size"] = _vec3_array(_read_vec3(source.get("collision_size", Variant()), Vector3(1, 1, 1)).maxf(MIN_PART_SIZE));
		prop["collision_offset"] = _vec3_array(_read_vec3(source.get("collision_offset", Variant()), Vector3()));
		prop["tint"] = _color_text(source.get("tint", Variant()), "#ffffff");
		if (source.get("model_aabb", Variant()).get_type() == Variant::DICTIONARY) {
			const Dictionary box = source["model_aabb"];
			Dictionary stored;
			stored["position"] = _vec3_array(_read_vec3(box.get("position", Variant()), Vector3()));
			stored["size"] = _vec3_array(_read_vec3(box.get("size", Variant()), Vector3()));
			prop["model_aabb"] = stored;
		}
		// A path to one node inside the model: only that subtree is the prop. "" is the whole model.
		prop["node_path"] = _str(source.get("node_path", Variant())).strip_edges();
	}
	Array lights;
	const Variant light_value = source.get("lights", Variant());
	if (light_value.get_type() == Variant::ARRAY) {
		const Array source_lights = light_value;
		for (const Variant &light : source_lights) {
			const Dictionary normalized = _normalize_light(light);
			if (!normalized.is_empty()) {
				lights.push_back(normalized);
			}
		}
	}
	prop["lights"] = lights;
	// Physics keys are stored only when set, so props without physics keep their files as they are.
	for (const String &key : get_physics_keys()) {
		if (source.has(key)) {
			const Variant value = clamp_physics_value(key, source[key]);
			if (value.get_type() != Variant::NIL) {
				prop[key] = value;
			}
		}
	}
	// Keys Studio doesn't edit survive a load and save.
	const Array source_keys = source.keys();
	for (const Variant &key : source_keys) {
		if (!prop.has(key) && !get_physics_keys().has(String(key))) {
			prop[key] = source[key];
		}
	}
	return prop;
}

// Prop lookups are cached: a split model pack can leave thousands of files in props/, and a scene asks for
// the same few of them on every build. Parsed files are keyed by path and checked against their modified time;
// the ID index is filled by every list_prop_files() scan and extended by write_prop().
struct _PropFileEntry {
	uint64_t modified = 0;
	Dictionary prop; // Empty: the file isn't a prop.
};
static HashMap<String, _PropFileEntry> _prop_files;
static HashMap<String, String> _prop_index; // ID -> path.
static bool _prop_index_valid = false;
static uint64_t _prop_generation = 0;

uint64_t StudioPropBuilder::get_cache_generation() {
	return _prop_generation;
}

void StudioPropBuilder::clear_prop_cache() {
	_prop_files.clear();
	_prop_index.clear();
	_prop_index_valid = false;
	_prop_generation++;
	StudioPropShapes::clear_cache();
	StudioFoliage::clear_cache();
	StudioMaterialPresets::clear_cache(); // Also on shutdown, while the parsed Dictionaries can still be freed.
}

Dictionary StudioPropBuilder::read_prop(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		_prop_files.erase(p_path);
		return Dictionary();
	}
	const uint64_t modified = FileAccess::get_modified_time(p_path);
	const HashMap<String, _PropFileEntry>::Iterator cached = _prop_files.find(p_path);
	if (cached && cached->value.modified == modified) {
		return cached->value.prop.duplicate(true); // Callers edit what they get.
	}
	if (cached) {
		_prop_generation++; // Edited outside the Studio.
	}
	Ref<JSON> json;
	json.instantiate();
	_PropFileEntry entry;
	entry.modified = modified;
	if (json->parse(FileAccess::get_file_as_string(p_path)) == OK) {
		entry.prop = normalize(json->get_data());
	}
	_prop_files[p_path] = entry;
	return entry.prop.duplicate(true);
}

Error StudioPropBuilder::write_prop(const String &p_path, const Dictionary &p_prop) {
	const String folder = p_path.get_base_dir();
	if (!DirAccess::dir_exists_absolute(folder)) {
		DirAccess::make_dir_recursive_absolute(folder);
	}
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return err != OK ? err : ERR_CANT_CREATE;
	}
	_prop_files.erase(p_path); // Two writes can share one modified time.
	_prop_generation++;
	Dictionary prop = p_prop.duplicate();
	StudioInterchange::stamp_requires(prop);
	if (!file->store_string(JSON::stringify(prop, "\t", false) + "\n")) {
		return ERR_FILE_CANT_WRITE;
	}
	if (_prop_index_valid && p_path.begins_with(String(PROP_FOLDER)) && !_prop_index.has(p_path.get_file().get_basename())) {
		_prop_index[p_path.get_file().get_basename()] = p_path;
	}
	return OK;
}

static void _list_props_in(const String &p_dir, PackedStringArray &r_files, HashSet<String> &r_models, int p_depth) {
	if (p_depth > 3 || !DirAccess::dir_exists_absolute(p_dir)) {
		return;
	}
	PackedStringArray files = DirAccess::get_files_at(p_dir);
	files.sort();
	for (const String &file : files) {
		const String extension = file.get_extension().to_lower();
		const String path = p_dir.path_join(file);
		if (extension == "glb") {
			r_files.push_back(path);
		} else if (extension == "json") {
			const Dictionary prop = StudioPropBuilder::read_prop(path);
			if (!prop.is_empty()) {
				r_files.push_back(path);
				if (StudioPropBuilder::is_model_prop(prop)) {
					r_models.insert(String(prop["model_path"]));
				}
			}
		}
	}
	PackedStringArray dirs = DirAccess::get_directories_at(p_dir);
	dirs.sort();
	for (const String &dir : dirs) {
		if (!dir.begins_with(".")) {
			_list_props_in(p_dir.path_join(dir), r_files, r_models, p_depth + 1);
		}
	}
}

PackedStringArray StudioPropBuilder::list_prop_files() {
	PackedStringArray all;
	HashSet<String> models;
	_list_props_in(PROP_FOLDER, all, models, 0);
	// A .glb that a blueprint wraps is listed through the blueprint only, so the two never share an ID.
	PackedStringArray files;
	for (const String &path : all) {
		if (path.get_extension().to_lower() != "glb" || !models.has(path)) {
			files.push_back(path);
		}
	}
	_prop_index.clear();
	for (const String &path : files) {
		const String id = path.get_file().get_basename();
		if (!_prop_index.has(id)) {
			_prop_index[id] = path;
		}
	}
	_prop_index_valid = true;
	return files;
}

// ---------------------------------------------------------------------------------------------
// Geometry.

Transform3D StudioPropBuilder::part_transform(const Dictionary &p_part) {
	const Vector3 rotation = _read_vec3(p_part.get("rotation_deg", Variant()), Vector3());
	const Basis basis = Basis::from_euler(Vector3(Math::deg_to_rad(rotation.x), Math::deg_to_rad(rotation.y), Math::deg_to_rad(rotation.z)));
	return Transform3D(basis, _read_vec3(p_part.get("position", Variant()), Vector3()));
}

Vector3 StudioPropBuilder::part_size(const Dictionary &p_part) {
	Vector3 size = _read_vec3(p_part.get("scale", Variant()), Vector3(1, 1, 1)).maxf(MIN_PART_SIZE);
	const String shape = _str(p_part.get("shape", Variant()), "box");
	if (_is_round(shape)) {
		size.z = size.x;
	} else if (shape == "quad") {
		size.z = QUAD_THICKNESS;
	}
	return size;
}

AABB StudioPropBuilder::part_local_aabb(const Dictionary &p_part) {
	return StudioPropShapes::local_aabb(_str(p_part.get("shape", Variant()), "box"), part_size(p_part), p_part.get("shape_params", Variant()));
}

bool StudioPropBuilder::is_model_prop(const Dictionary &p_prop) {
	return !_str(p_prop.get("model_path", Variant())).is_empty();
}

struct _ModelBoundsEntry {
	uint64_t modified = 0;
	AABB bounds;
};
static HashMap<String, _ModelBoundsEntry> _model_cache;

// What a model prop instantiates: the model's own scene, or (with a node_path) just that piece packed into a
// scene of its own, so a split pack isn't instantiated whole once per placed piece.
struct _ModelSceneEntry {
	uint64_t modified = 0;
	Ref<PackedScene> scene;
};
static HashMap<String, _ModelSceneEntry> _model_scenes;

void StudioPropBuilder::clear_model_cache() {
	_model_cache.clear();
	_model_scenes.clear();
}

static void _own_subtree(Node *p_node, Node *p_owner) {
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Node *child = p_node->get_child(i);
		child->set_scene_file_path(String());
		child->set_owner(p_owner);
		_own_subtree(child, p_owner);
	}
}

// Only the node at p_node_path survives, as the only child of a new Node3D root. Its transform within the model
// is kept (rotation and scale) but its origin is reset, so the prop's pivot and base_scale apply to the piece
// itself. nullptr (with a warning) when the path isn't a Node3D inside the model; the caller keeps the whole model.
static Node3D *_extract_subtree(Node *p_instance, const String &p_node_path, const String &p_model_path) {
	Node *target = p_instance->get_node_or_null(NodePath(p_node_path));
	Node3D *target_3d = Object::cast_to<Node3D>(target);
	if (!target_3d || target == p_instance) {
		WARN_PRINT(vformat("Prop node_path \"%s\" was not found as a 3D node inside %s; using the whole model.", p_node_path, p_model_path));
		return nullptr;
	}
	Transform3D within_model;
	for (Node *node = target; node; node = node->get_parent()) {
		if (Node3D *node_3d = Object::cast_to<Node3D>(node)) {
			within_model = node_3d->get_transform() * within_model;
		}
	}
	target->get_parent()->remove_child(target);
	target_3d->set_transform(Transform3D(within_model.basis, Vector3()));
	Node3D *root = memnew(Node3D);
	root->set_name("Model"); // It is packed below: an unnamed root can't be re-instantiated cleanly.
	root->add_child(target_3d);
	memdelete(p_instance); // The siblings go with the rest of the model.
	return root;
}

// The model's scene as a Node3D, narrowed to p_node_path when it isn't empty. nullptr when it can't be loaded.
static Node3D *_instantiate_model(const String &p_model_path, const String &p_node_path) {
	if (!ResourceLoader::exists(p_model_path)) {
		return nullptr;
	}
	const uint64_t modified = FileAccess::get_modified_time(p_model_path);
	const String key = p_model_path + "#" + p_node_path;
	const HashMap<String, _ModelSceneEntry>::Iterator cached = _model_scenes.find(key);
	const bool hit = cached && cached->value.modified == modified && cached->value.scene.is_valid();
	Ref<PackedScene> scene = hit ? cached->value.scene : Ref<PackedScene>(ResourceLoader::load(p_model_path));
	if (scene.is_null()) {
		return nullptr;
	}
	Node *instance = scene->instantiate();
	if (!instance) {
		return nullptr;
	}
	if (!hit) {
		_ModelSceneEntry entry;
		entry.modified = modified;
		entry.scene = scene;
		if (!p_node_path.is_empty()) {
			if (Node3D *narrowed = _extract_subtree(instance, p_node_path, p_model_path)) {
				_own_subtree(narrowed, narrowed);
				Ref<PackedScene> piece;
				piece.instantiate();
				if (piece->pack(narrowed) == OK) {
					entry.scene = piece;
					_model_scenes[key] = entry;
				}
				return narrowed;
			}
		}
		_model_scenes[key] = entry;
	}
	Node3D *root = Object::cast_to<Node3D>(instance);
	if (!root) {
		root = memnew(Node3D);
		root->add_child(instance);
	}
	return root;
}

bool StudioPropBuilder::model_has_node(const String &p_model_path, const String &p_node_path) {
	Ref<PackedScene> scene = ResourceLoader::exists(p_model_path) ? Ref<PackedScene>(ResourceLoader::load(p_model_path)) : Ref<PackedScene>();
	if (scene.is_null()) {
		return false;
	}
	Node *instance = scene->instantiate();
	if (!instance) {
		return false;
	}
	Node *target = instance->get_node_or_null(NodePath(p_node_path));
	const bool found = Object::cast_to<Node3D>(target) != nullptr && target != instance;
	memdelete(instance);
	return found;
}

PackedStringArray StudioPropBuilder::model_node_paths(const String &p_model_path, bool p_meshes_only) {
	PackedStringArray paths;
	Ref<PackedScene> scene = ResourceLoader::exists(p_model_path) ? Ref<PackedScene>(ResourceLoader::load(p_model_path)) : Ref<PackedScene>();
	Node *instance = scene.is_valid() ? scene->instantiate() : nullptr;
	if (!instance) {
		return paths;
	}
	Vector<Node *> stack;
	if (p_meshes_only) {
		// Every MeshInstance3D at any depth.
		stack.push_back(instance);
		while (!stack.is_empty()) {
			Node *node = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			if (node != instance && Object::cast_to<MeshInstance3D>(node)) {
				paths.push_back(String(instance->get_path_to(node)));
			}
			for (int i = node->get_child_count() - 1; i >= 0; i--) {
				stack.push_back(node->get_child(i));
			}
		}
	} else {
		// The top-level children that are 3D nodes.
		for (int i = 0; i < instance->get_child_count(); i++) {
			if (Object::cast_to<Node3D>(instance->get_child(i))) {
				paths.push_back(String(instance->get_path_to(instance->get_child(i))));
			}
		}
	}
	memdelete(instance);
	return paths;
}

AABB StudioPropBuilder::model_bounds(const String &p_model_path, const Dictionary &p_fallback, const String &p_node_path) {
	AABB bounds;
	if (!p_model_path.is_empty() && ResourceLoader::exists(p_model_path)) {
		const uint64_t modified = FileAccess::get_modified_time(p_model_path);
		const String cache_key = p_node_path.is_empty() ? p_model_path : p_model_path + "#" + p_node_path;
		const HashMap<String, _ModelBoundsEntry>::Iterator cached = _model_cache.find(cache_key);
		if (cached && cached->value.modified == modified) {
			return cached->value.bounds;
		}
		Node3D *root = _instantiate_model(p_model_path, p_node_path);
		if (root) {
			bounds = node_bounds(root);
			memdelete(root);
			if (bounds.size != Vector3()) {
				_ModelBoundsEntry entry;
				entry.modified = modified;
				entry.bounds = bounds;
				_model_cache[cache_key] = entry;
				return bounds;
			}
		}
	}
	if (!p_fallback.is_empty()) {
		return AABB(_read_vec3(p_fallback.get("position", Variant()), Vector3()), _read_vec3(p_fallback.get("size", Variant()), Vector3()));
	}
	return AABB();
}

static AABB _scaled_model_bounds(const Dictionary &p_prop) {
	AABB bounds = StudioPropBuilder::model_bounds(_str(p_prop.get("model_path", Variant())), p_prop.get("model_aabb", Dictionary()), _str(p_prop.get("node_path", Variant())));
	const Vector3 scale = _read_vec3(p_prop.get("base_scale", Variant()), Vector3(1, 1, 1));
	bounds.position *= scale;
	bounds.size *= scale;
	return bounds;
}

AABB StudioPropBuilder::model_collision_box(const Dictionary &p_prop) {
	if (_str(p_prop.get("collision_mode", Variant())) == "custom") {
		const Vector3 size = _read_vec3(p_prop.get("collision_size", Variant()), Vector3(1, 1, 1)).maxf(MIN_PART_SIZE);
		return AABB(_read_vec3(p_prop.get("collision_offset", Variant()), Vector3()) - size * 0.5, size);
	}
	AABB box = _scaled_model_bounds(p_prop);
	box.position -= pivot_point(p_prop);
	return box;
}

Dictionary StudioPropBuilder::make_model_prop(const String &p_id, const String &p_name, const String &p_model_path) {
	Dictionary source;
	source["id"] = p_id;
	source["name"] = p_name;
	source["model_path"] = p_model_path;
	source["parts"] = Array();
	const AABB bounds = model_bounds(p_model_path);
	Dictionary box;
	box["position"] = _vec3_array(bounds.position);
	box["size"] = _vec3_array(bounds.size);
	source["model_aabb"] = box;
	return normalize(source);
}

void StudioPropBuilder::apply_tint(Node *p_root, const Color &p_tint) {
	if (!p_root || p_tint.is_equal_approx(Color(1, 1, 1, 1))) {
		return;
	}
	if (MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(p_root)) {
		const Ref<Mesh> mesh = instance->get_mesh();
		if (mesh.is_valid()) {
			for (int s = 0; s < mesh->get_surface_count(); s++) {
				const Ref<Material> active = instance->get_active_material(s);
				Ref<BaseMaterial3D> copy;
				if (active.is_null()) {
					Ref<StandardMaterial3D> plain; // A mesh with no material shows white; the tint colours it.
					plain.instantiate();
					copy = plain;
				} else if (Object::cast_to<BaseMaterial3D>(active.ptr())) {
					copy = Ref<BaseMaterial3D>(active)->duplicate();
				}
				if (copy.is_valid()) {
					copy->set_albedo(copy->get_albedo() * p_tint);
					instance->set_surface_override_material(s, copy);
				}
			}
		}
	}
	for (int i = 0; i < p_root->get_child_count(); i++) {
		apply_tint(p_root->get_child(i), p_tint);
	}
}

AABB StudioPropBuilder::prop_bounds(const Dictionary &p_prop) {
	if (is_model_prop(p_prop)) {
		return _scaled_model_bounds(p_prop);
	}
	AABB bounds;
	bool any = false;
	const Variant parts = p_prop.get("parts", Variant());
	if (parts.get_type() != Variant::ARRAY) {
		return bounds;
	}
	const Array part_array = parts;
	for (const Variant &part_value : part_array) {
		if (part_value.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary part = part_value;
		const AABB box = part_transform(part).xform(part_local_aabb(part));
		if (any) {
			bounds.merge_with(box);
		} else {
			bounds = box;
			any = true;
		}
	}
	return bounds;
}

Vector3 StudioPropBuilder::pivot_point(const Dictionary &p_prop) {
	const AABB bounds = prop_bounds(p_prop);
	const Vector3 center = bounds.get_center();
	const String pivot = _str(p_prop.get("pivot_preset", Variant()), "bottom_center");
	if (pivot == "center") {
		return center;
	}
	if (pivot == "back_center") {
		return Vector3(center.x, center.y, bounds.position.z + bounds.size.z); // The +Z face; props face -Z.
	}
	return Vector3(center.x, bounds.position.y, center.z);
}

// ---------------------------------------------------------------------------------------------
// Meshes, materials and collision shapes.

static Ref<Texture2D> _load_texture(const Dictionary &p_material, const char *p_key) {
	const String path = _str(p_material.get(p_key, Variant()));
	if (path.is_empty() || !ResourceLoader::exists(path)) {
		return Ref<Texture2D>();
	}
	return ResourceLoader::load(path);
}

static Ref<StandardMaterial3D> _make_material(const Dictionary &p_material, const String &p_texture_override, bool p_double_sided) {
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	Color tint = Color::html(_str(p_material.get("tint", Variant()), "#ffffff"));
	tint.a = CLAMP(_num(p_material.get("alpha", Variant()), 1.0), 0.0, 1.0);
	mat->set_albedo(tint);
	const String transparency = _str(p_material.get("transparency", Variant()), "auto");
	if (transparency == "alpha" || (transparency == "auto" && tint.a < 0.999)) {
		mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	} else if (transparency == "scissor") {
		mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR);
		mat->set_alpha_scissor_threshold(CLAMP(_num(p_material.get("alpha_scissor_threshold", Variant()), 0.5), 0.0, 1.0));
	} else if (transparency == "hash") {
		mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA_HASH);
	}
	mat->set_metallic(_num(p_material.get("metallic", Variant()), 0.0));
	mat->set_uv1_offset(_read_vec3(p_material.get("uv_offset", Variant()), Vector3()));
	const String texture_path = p_texture_override.is_empty() ? _str(p_material.get("texture_path", Variant())) : p_texture_override;
	if (!texture_path.is_empty() && ResourceLoader::exists(texture_path)) {
		Ref<Texture2D> texture = ResourceLoader::load(texture_path);
		if (texture.is_valid()) {
			mat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
		}
	}
	if (p_material.get("triplanar", true).booleanize()) {
		mat->set_flag(BaseMaterial3D::FLAG_UV1_USE_TRIPLANAR, true);
		mat->set_uv1_triplanar_blend_sharpness(CLAMP(_num(p_material.get("triplanar_sharpness", Variant()), 4.0), 0.1, 64.0));
	}
	mat->set_uv1_scale(_read_vec3(p_material.get("uv_scale", Variant()), Vector3(1, 1, 1)));
	mat->set_roughness(_num(p_material.get("roughness", Variant()), 0.8));
	const String normal_path = _str(p_material.get("normal_texture_path", Variant()));
	if (!normal_path.is_empty() && ResourceLoader::exists(normal_path)) {
		Ref<Texture2D> normal_texture = ResourceLoader::load(normal_path);
		if (normal_texture.is_valid()) {
			mat->set_feature(BaseMaterial3D::FEATURE_NORMAL_MAPPING, true);
			mat->set_texture(BaseMaterial3D::TEXTURE_NORMAL, normal_texture);
			mat->set_normal_scale(CLAMP(_num(p_material.get("normal_scale", Variant()), 1.0), -4.0, 4.0));
		}
	}
	const String roughness_path = _str(p_material.get("roughness_texture_path", Variant()));
	if (!roughness_path.is_empty() && ResourceLoader::exists(roughness_path)) {
		Ref<Texture2D> roughness_texture = ResourceLoader::load(roughness_path);
		if (roughness_texture.is_valid()) {
			mat->set_texture(BaseMaterial3D::TEXTURE_ROUGHNESS, roughness_texture);
		}
	}
	// Each map is set only when it has a path, so other materials keep their shader as it was.
	const Ref<Texture2D> metallic_texture = _load_texture(p_material, "metallic_texture_path");
	if (metallic_texture.is_valid()) {
		mat->set_texture(BaseMaterial3D::TEXTURE_METALLIC, metallic_texture);
	}
	const Ref<Texture2D> ao_texture = _load_texture(p_material, "ao_texture_path");
	if (ao_texture.is_valid()) {
		mat->set_feature(BaseMaterial3D::FEATURE_AMBIENT_OCCLUSION, true);
		mat->set_texture(BaseMaterial3D::TEXTURE_AMBIENT_OCCLUSION, ao_texture);
		mat->set_ao_light_affect(CLAMP(_num(p_material.get("ao_light_affect", Variant()), 0.0), 0.0, 1.0));
	}
	const double energy = _num(p_material.get("emission_energy", Variant()), 0.0);
	if (energy > 0.0) {
		mat->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
		mat->set_emission(Color::html(_str(p_material.get("emission_color", Variant()), "#000000")));
		mat->set_emission_energy_multiplier(energy);
		const Ref<Texture2D> emission_texture = _load_texture(p_material, "emission_texture_path");
		if (emission_texture.is_valid()) {
			mat->set_texture(BaseMaterial3D::TEXTURE_EMISSION, emission_texture);
		}
	}
	mat->set_texture_filter(p_material.get("filter_nearest", true).booleanize() ? BaseMaterial3D::TEXTURE_FILTER_NEAREST_WITH_MIPMAPS : BaseMaterial3D::TEXTURE_FILTER_LINEAR_WITH_MIPMAPS);
	const String cull_mode = _str(p_material.get("cull_mode", Variant()), "auto");
	if (cull_mode == "disabled" || (cull_mode == "auto" && p_double_sided)) {
		mat->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	} else if (cull_mode == "front") {
		mat->set_cull_mode(BaseMaterial3D::CULL_FRONT);
	}
	return mat;
}

static Ref<StandardMaterial3D> _make_debug_material(const Color &p_color) {
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	mat->set_albedo(p_color);
	mat->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	return mat;
}

static Ref<Mesh> _make_simple_mesh(const String &p_shape, const Vector3 &p_size) {
	if (p_shape == "cylinder" || p_shape == "cone") {
		Ref<CylinderMesh> cylinder;
		cylinder.instantiate();
		cylinder->set_top_radius(p_shape == "cone" ? 0.0 : p_size.x * 0.5);
		cylinder->set_bottom_radius(p_size.x * 0.5);
		cylinder->set_height(p_size.y);
		cylinder->set_radial_segments(24);
		cylinder->set_rings(1);
		return cylinder;
	}
	if (p_shape == "sphere") {
		Ref<SphereMesh> sphere;
		sphere.instantiate();
		sphere->set_radius(p_size.x * 0.5);
		sphere->set_height(p_size.y);
		sphere->set_radial_segments(24);
		sphere->set_rings(12);
		return sphere;
	}
	if (p_shape == "quad") {
		Ref<QuadMesh> quad;
		quad.instantiate();
		quad->set_size(Vector2(p_size.x, p_size.y));
		return quad;
	}
	Ref<BoxMesh> box;
	box.instantiate();
	box->set_size(p_size);
	return box;
}

// One surface for the face p_verts (3 or 4 corners, any winding; the winding is fixed to face p_normal).
// UVs are in metres across the face, so UV Scale means tiles per metre like the triplanar mapping does.
static void _add_face(const Ref<ArrayMesh> &p_mesh, const Vector<Vector3> &p_verts, const Vector3 &p_normal) {
	const Vector3 normal = p_normal.normalized();
	const int drop = normal.abs().max_axis_index();
	const real_t sign = normal[drop] > 0 ? 1.0 : -1.0;
	Ref<SurfaceTool> tool;
	tool.instantiate();
	tool->begin(Mesh::PRIMITIVE_TRIANGLES);
	for (int i = 1; i + 1 < p_verts.size(); i++) {
		Vector3 tri[3] = { p_verts[0], p_verts[i], p_verts[i + 1] };
		if ((tri[2] - tri[0]).cross(tri[1] - tri[0]).dot(normal) < 0) {
			SWAP(tri[1], tri[2]);
		}
		for (int k = 0; k < 3; k++) {
			Vector2 uv;
			if (drop == 0) {
				uv = Vector2(-sign * tri[k].z, -tri[k].y);
			} else if (drop == 1) {
				uv = Vector2(tri[k].x, sign * tri[k].z);
			} else {
				uv = Vector2(sign * tri[k].x, -tri[k].y);
			}
			tool->set_normal(normal);
			tool->set_uv(uv);
			tool->add_vertex(tri[k]);
		}
	}
	tool->commit(p_mesh);
}

// A box or wedge with one surface per face, in get_faces() order, so each face can have its own texture.
static Ref<ArrayMesh> _make_faceted_mesh(const String &p_shape, const Vector3 &p_size) {
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	const Vector3 h = p_size * 0.5;
	if (p_shape == "box") {
		struct BoxFace {
			int axis;
			int sign;
		};
		// top, bottom, front (-Z), back (+Z), left (-X), right (+X): same order as get_faces("box").
		const BoxFace box_faces[6] = { { 1, 1 }, { 1, -1 }, { 2, -1 }, { 2, 1 }, { 0, -1 }, { 0, 1 } };
		for (const BoxFace &face : box_faces) {
			const int b = (face.axis + 1) % 3;
			const int c = (face.axis + 2) % 3;
			Vector3 normal;
			normal[face.axis] = face.sign;
			Vector<Vector3> verts;
			const int corners[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
			for (const int(&corner)[2] : corners) {
				Vector3 v;
				v[face.axis] = face.sign * h[face.axis];
				v[b] = corner[0] * h[b];
				v[c] = corner[1] * h[c];
				verts.push_back(v);
			}
			_add_face(mesh, verts, normal);
		}
		return mesh;
	}
	// Wedge: a ramp rising toward +Z. Order: slope, bottom, back, left, right.
	Vector<Vector3> slope = { Vector3(-h.x, -h.y, -h.z), Vector3(h.x, -h.y, -h.z), Vector3(h.x, h.y, h.z), Vector3(-h.x, h.y, h.z) };
	_add_face(mesh, slope, Vector3(0, p_size.z, -p_size.y));
	Vector<Vector3> bottom = { Vector3(-h.x, -h.y, -h.z), Vector3(h.x, -h.y, -h.z), Vector3(h.x, -h.y, h.z), Vector3(-h.x, -h.y, h.z) };
	_add_face(mesh, bottom, Vector3(0, -1, 0));
	Vector<Vector3> back = { Vector3(-h.x, -h.y, h.z), Vector3(h.x, -h.y, h.z), Vector3(h.x, h.y, h.z), Vector3(-h.x, h.y, h.z) };
	_add_face(mesh, back, Vector3(0, 0, 1));
	Vector<Vector3> left = { Vector3(-h.x, -h.y, -h.z), Vector3(-h.x, -h.y, h.z), Vector3(-h.x, h.y, h.z) };
	_add_face(mesh, left, Vector3(-1, 0, 0));
	Vector<Vector3> right = { Vector3(h.x, -h.y, -h.z), Vector3(h.x, -h.y, h.z), Vector3(h.x, h.y, h.z) };
	_add_face(mesh, right, Vector3(1, 0, 0));
	return mesh;
}

static Ref<Shape3D> _make_shape(const String &p_shape, const Vector3 &p_size, const Ref<Mesh> &p_mesh) {
	if (p_shape == "box" || p_shape == "quad") {
		Ref<BoxShape3D> box;
		box.instantiate();
		box->set_size(p_size);
		return box;
	}
	if (p_shape == "cylinder") {
		Ref<CylinderShape3D> cylinder;
		cylinder.instantiate();
		cylinder->set_radius(p_size.x * 0.5);
		cylinder->set_height(p_size.y);
		return cylinder;
	}
	if (p_shape == "sphere" && Math::abs(p_size.x - p_size.y) < 0.001) {
		Ref<SphereShape3D> sphere;
		sphere.instantiate();
		sphere->set_radius(p_size.x * 0.5);
		return sphere;
	}
	return p_mesh->create_convex_shape(true, false); // Wedge, cone, squashed sphere.
}

// ---------------------------------------------------------------------------------------------
// Opacity.

static constexpr real_t FULL_OPACITY = real_t(0.999);

real_t StudioPropBuilder::read_opacity(const Dictionary &p_item) {
	return CLAMP(real_t(_num(p_item.get("opacity", Variant()), 1.0)), real_t(0), real_t(1));
}

void StudioPropBuilder::apply_sprite_opacity(Sprite3D *p_sprite, real_t p_opacity) {
	Color modulate = p_sprite->get_modulate();
	modulate.a = CLAMP(p_opacity, real_t(0), real_t(1));
	p_sprite->set_modulate(modulate);
	// A see-through sprite blends; back at full opacity it gets its configured "alpha_cut" again.
	const int configured = p_sprite->get_meta("studio_alpha_cut", int(SpriteBase3D::ALPHA_CUT_DISCARD));
	p_sprite->set_alpha_cut_mode(p_opacity >= FULL_OPACITY ? SpriteBase3D::AlphaCutMode(configured) : SpriteBase3D::ALPHA_CUT_DISABLED);
}

// A see-through copy of p_material (a plain white one when there is none), so the shared original stays opaque.
static Ref<BaseMaterial3D> _faded_material(const Ref<Material> &p_material, real_t p_opacity) {
	Ref<BaseMaterial3D> source = p_material;
	Ref<BaseMaterial3D> faded;
	if (source.is_valid()) {
		faded = source->duplicate();
	} else {
		Ref<StandardMaterial3D> plain;
		plain.instantiate();
		faded = plain;
	}
	faded->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	Color albedo = faded->get_albedo();
	albedo.a *= p_opacity;
	faded->set_albedo(albedo);
	return faded;
}

static void _apply_mesh_opacity(MeshInstance3D *p_instance, real_t p_opacity) {
	const Ref<Material> whole = p_instance->get_material_override();
	if (whole.is_valid()) {
		if (Object::cast_to<BaseMaterial3D>(whole.ptr())) {
			p_instance->set_material_override(_faded_material(whole, p_opacity));
		} else {
			p_instance->set_transparency(1.0 - p_opacity); // A shader's alpha can't be edited here.
		}
		return;
	}
	const Ref<Mesh> mesh = p_instance->get_mesh();
	if (mesh.is_null()) {
		return;
	}
	bool shaded = false;
	for (int s = 0; s < mesh->get_surface_count(); s++) {
		const Ref<Material> material = p_instance->get_active_material(s);
		if (material.is_null() || Object::cast_to<BaseMaterial3D>(material.ptr())) {
			p_instance->set_surface_override_material(s, _faded_material(material, p_opacity));
		} else {
			shaded = true;
		}
	}
	if (shaded) {
		p_instance->set_transparency(1.0 - p_opacity);
	}
}

void StudioPropBuilder::apply_opacity(Node *p_root, real_t p_opacity) {
	if (!p_root || p_opacity >= FULL_OPACITY) {
		return;
	}
	const String node_name = p_root->get_name();
	if (node_name == "Shadow" || node_name == "GodRay" || node_name == "CollisionDebug") {
		return;
	}
	if (Sprite3D *sprite = Object::cast_to<Sprite3D>(p_root)) {
		apply_sprite_opacity(sprite, sprite->get_modulate().a * p_opacity);
	} else if (MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(p_root)) {
		_apply_mesh_opacity(instance, MAX(p_opacity, real_t(0)));
	}
	for (int i = 0; i < p_root->get_child_count(); i++) {
		apply_opacity(p_root->get_child(i), p_opacity);
	}
}

// ---------------------------------------------------------------------------------------------
// Lights.

Light3D *StudioPropBuilder::make_light(const Dictionary &p_light) {
	const Dictionary data = _normalize_light(p_light);
	const bool spot = _str(data.get("type", Variant())) == "spot";
	const double range = _num(data.get("range", Variant()), 5.0);
	const double angle = _num(data.get("spot_angle", Variant()), 30.0);
	const Color color = Color::html(_str(data.get("color", Variant()), "#ffffff"));
	Light3D *light = nullptr;
	if (spot) {
		light = memnew(SpotLight3D);
		light->set_param(Light3D::PARAM_SPOT_ANGLE, angle);
	} else {
		light = memnew(OmniLight3D);
	}
	light->set_name(_str(data.get("name", Variant()), "Light"));
	light->set_param(Light3D::PARAM_RANGE, range);
	light->set_param(Light3D::PARAM_ENERGY, _num(data.get("energy", Variant()), 1.0));
	light->set_color(color);
	light->set_shadow(data.get("shadow_enabled", false).booleanize());
	light->set_param(Light3D::PARAM_SHADOW_BLUR, CLAMP(_num(data.get("shadow_blur", Variant()), 1.0), 0.0, 10.0));
	// Bias: only when the prop sets it, so each light type keeps the engine's default.
	const Variant bias = data.get("shadow_bias", Variant());
	if (bias.get_type() == Variant::INT || bias.get_type() == Variant::FLOAT) {
		light->set_param(Light3D::PARAM_SHADOW_BIAS, CLAMP(double(bias), 0.0, 10.0));
	}
	const Variant normal_bias = data.get("shadow_normal_bias", Variant());
	if (normal_bias.get_type() == Variant::INT || normal_bias.get_type() == Variant::FLOAT) {
		light->set_param(Light3D::PARAM_SHADOW_NORMAL_BIAS, CLAMP(double(normal_bias), 0.0, 10.0));
	}
	light->set_transform(part_transform(data));
	const double opacity = _num(data.get("ray_opacity", Variant()), 0.25);
	light->set_meta("studio_ray_opacity", opacity);
	if (data.get("god_ray", false).booleanize()) {
		StudioGodRays::set_ray(light, true, opacity); // Also turns shadows on.
	}
	return light;
}

// ---------------------------------------------------------------------------------------------
// Physics.

PackedStringArray StudioPropBuilder::get_physics_modes() {
	return PackedStringArray({ "static", "dynamic", "pushable" });
}

PackedStringArray StudioPropBuilder::get_physics_keys() {
	return PackedStringArray({ "physics_mode", "mass", "friction", "bounce", "gravity_scale", "push_impulse" });
}

Dictionary StudioPropBuilder::physics_defaults() {
	Dictionary physics;
	physics["physics_mode"] = "static";
	physics["mass"] = 1.0;
	physics["friction"] = 0.8;
	physics["bounce"] = 0.1;
	physics["gravity_scale"] = 1.0;
	physics["push_impulse"] = 2.5;
	return physics;
}

Variant StudioPropBuilder::clamp_physics_value(const String &p_key, const Variant &p_value) {
	if (p_key == "physics_mode") {
		const String mode = _str(p_value);
		return get_physics_modes().has(mode) ? Variant(mode) : Variant();
	}
	if (p_value.get_type() != Variant::INT && p_value.get_type() != Variant::FLOAT) {
		return Variant();
	}
	const double value = p_value;
	if (p_key == "mass") {
		return CLAMP(value, 0.01, 10000.0);
	}
	if (p_key == "friction" || p_key == "bounce") {
		return CLAMP(value, 0.0, 1.0);
	}
	if (p_key == "gravity_scale") {
		return CLAMP(value, -10.0, 10.0);
	}
	if (p_key == "push_impulse") {
		return CLAMP(value, 0.0, 100.0);
	}
	return Variant();
}

Dictionary StudioPropBuilder::resolve_physics(const Dictionary &p_prop, const Dictionary &p_override) {
	Dictionary physics = physics_defaults();
	for (const String &key : get_physics_keys()) {
		for (const Dictionary &source : { p_prop, p_override }) {
			if (source.has(key)) {
				const Variant value = clamp_physics_value(key, source[key]);
				if (value.get_type() != Variant::NIL) {
					physics[key] = value;
				}
			}
		}
	}
	return physics;
}

bool StudioPropBuilder::physics_moves(const Dictionary &p_physics) {
	return String(p_physics.get("physics_mode", "static")) != "static";
}

RigidBody3D *StudioPropBuilder::find_body(Node *p_node) {
	if (!p_node) {
		return nullptr;
	}
	if (RigidBody3D *body = Object::cast_to<RigidBody3D>(p_node)) {
		return body;
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		if (RigidBody3D *body = Object::cast_to<RigidBody3D>(p_node->get_child(i))) {
			return body;
		}
	}
	return nullptr;
}

StaticBody3D *StudioPropBuilder::make_physics_floor(real_t p_y) {
	StaticBody3D *floor = memnew(StaticBody3D);
	floor->set_name("PhysicsFloor");
	Ref<WorldBoundaryShape3D> plane;
	plane.instantiate();
	plane->set_plane(Plane(Vector3(0, 1, 0), p_y));
	CollisionShape3D *shape = memnew(CollisionShape3D);
	shape->set_shape(plane);
	floor->add_child(shape);
	return floor;
}

bool StudioPropBuilder::push_body(RigidBody3D *p_body, const Vector3 &p_direction) {
	if (!p_body || String(p_body->get_meta("studio_physics_mode", "")) != "pushable" || p_body->is_freeze_enabled()) {
		return false;
	}
	const Vector3 flat(p_direction.x, 0, p_direction.z);
	if (flat.length() < 0.0001) {
		return false;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	const uint64_t ready = uint64_t(int64_t(p_body->get_meta("studio_push_ready_msec", 0)));
	if (now < ready) {
		return false;
	}
	p_body->set_meta("studio_push_ready_msec", int64_t(now + PUSH_INTERVAL_MSEC));
	p_body->set_sleeping(false);
	p_body->apply_central_impulse(flat.normalized() * real_t(double(p_body->get_meta("studio_push_impulse", 2.5))));
	return true;
}

// A collision shape for a part of a moving prop, its size scaled like the "Parts" node (exact for parts
// that aren't rotated; a rotated part gets the scale of the axes it lines up with most).
static Vector3 _scaled_part_size(const Vector3 &p_size, const Basis &p_rotation, const Vector3 &p_scale) {
	Vector3 result;
	for (int axis = 0; axis < 3; axis++) {
		const Vector3 dir = p_rotation.get_column(axis).abs();
		result[axis] = p_size[axis] * (dir.x * Math::abs(p_scale.x) + dir.y * Math::abs(p_scale.y) + dir.z * Math::abs(p_scale.z));
	}
	return result;
}

// ---------------------------------------------------------------------------------------------
// Building.

Ref<StandardMaterial3D> StudioPropBuilder::make_standard_material(const Dictionary &p_material, bool p_double_sided) {
	return _make_material(p_material, String(), p_double_sided);
}

// The foliage shader when the material's "foliage" block is enabled, else the StandardMaterial3D.
static Ref<Material> _surface_material(const Dictionary &p_material, const String &p_texture_override, bool p_double_sided, const AABB &p_bounds) {
	const Variant foliage = p_material.get("foliage", Variant());
	if (foliage.get_type() == Variant::DICTIONARY && Dictionary(foliage).get("enabled", false).booleanize()) {
		return StudioFoliage::make_material(p_material, p_texture_override, p_bounds);
	}
	return _make_material(p_material, p_texture_override, p_double_sided);
}

// SHIKA_EDITOR_TIMING=1 (see StudioScene3D::PropTimes): nothing is read or added outside a timed build.
static uint64_t _time_start() {
	return StudioScene3D::prop_times ? StudioEditTiming::now() : 0;
}

static void _time_add(uint64_t StudioScene3D::PropTimes::*p_stage, uint64_t p_start) {
	if (StudioScene3D::prop_times) {
		StudioScene3D::prop_times->*p_stage += StudioEditTiming::now() - p_start;
	}
}

Node3D *StudioPropBuilder::build(const Dictionary &p_prop, const Options &p_options) {
	const uint64_t normalize_start = _time_start();
	const Dictionary prop = normalize(p_prop);
	_time_add(&StudioScene3D::PropTimes::normalize, normalize_start);
	const Dictionary physics = resolve_physics(prop, p_options.physics_override);
	const bool moving = !prop.is_empty() && p_options.physics != PHYSICS_OFF && physics_moves(physics);
	RigidBody3D *rigid = moving ? memnew(RigidBody3D) : nullptr;
	Node3D *root = rigid ? static_cast<Node3D *>(rigid) : memnew(Node3D);
	root->set_name("Prop");
	if (prop.is_empty()) {
		return root;
	}
	Node3D *content = memnew(Node3D);
	content->set_name("Parts");
	if (p_options.apply_pivot) {
		content->set_position(-pivot_point(prop));
	}
	root->add_child(content);
	const Vector3 body_scale = rigid ? p_options.scale : Vector3(1, 1, 1);
	if (rigid) {
		const String mode = physics["physics_mode"];
		content->set_position(content->get_position() * body_scale);
		content->set_scale(body_scale);
		rigid->set_mass(real_t(double(physics["mass"])));
		rigid->set_gravity_scale(real_t(double(physics["gravity_scale"])));
		Ref<PhysicsMaterial> surface;
		surface.instantiate();
		surface->set_friction(real_t(double(physics["friction"])));
		surface->set_bounce(real_t(double(physics["bounce"])));
		rigid->set_physics_material_override(surface);
		rigid->set_meta("studio_physics_mode", mode);
		rigid->set_meta("studio_push_impulse", physics["push_impulse"]);
		if (mode == "pushable") {
			// Crates slide instead of tipping over.
			rigid->set_axis_lock(PhysicsServer3D::BODY_AXIS_ANGULAR_X, true);
			rigid->set_axis_lock(PhysicsServer3D::BODY_AXIS_ANGULAR_Z, true);
		}
		if (p_options.physics == PHYSICS_FROZEN) {
			rigid->set_freeze_mode(RigidBody3D::FREEZE_MODE_KINEMATIC);
			rigid->set_freeze_enabled(true);
			rigid->set_sleeping(true);
		}
	}

	const bool has_collision = prop["has_collision"];
	StaticBody3D *body = nullptr;
	Node3D *debug_root = nullptr;
	if (is_model_prop(prop)) {
		const String model_path = prop["model_path"];
		const Vector3 base_scale = _read_vec3(prop["base_scale"], Vector3(1, 1, 1));
		const String node_path = _str(prop.get("node_path", Variant()));
		const uint64_t instantiate_start = _time_start();
		Node3D *model = _instantiate_model(model_path, node_path);
		_time_add(&StudioScene3D::PropTimes::instantiate, instantiate_start);
		if (!model) {
			// A missing or unreadable model: a magenta stand-in the size of its stored bounds (Problem Checker warns).
			AABB bounds = model_bounds(model_path, prop.get("model_aabb", Dictionary()), node_path);
			if (bounds.size == Vector3()) {
				bounds = AABB(Vector3(-0.25, 0, -0.25), Vector3(0.5, 0.5, 0.5));
			}
			Ref<BoxMesh> box;
			box.instantiate();
			box->set_size(bounds.size);
			Ref<StandardMaterial3D> mat;
			mat.instantiate();
			mat->set_albedo(Color(1, 0, 1));
			mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
			MeshInstance3D *stand_in = memnew(MeshInstance3D);
			stand_in->set_mesh(box);
			stand_in->set_material_override(mat);
			stand_in->set_position(bounds.get_center());
			model = memnew(Node3D);
			model->add_child(stand_in);
		}
		model->set_name("Model");
		model->set_scale(base_scale);
		content->add_child(model, true);
		const uint64_t tint_start = _time_start();
		apply_tint(model, Color::html(String(prop["tint"])));
		apply_opacity(model, read_opacity(prop));
		_time_add(&StudioScene3D::PropTimes::tint, tint_start);

		AABB box = model_collision_box(prop);
		if (!p_options.apply_pivot) {
			box.position += pivot_point(prop); // Back in authoring space.
		}
		if (box.size != Vector3()) {
			Ref<BoxShape3D> box_shape;
			box_shape.instantiate();
			box_shape->set_size(box.size);
			if (rigid) {
				// A moving prop always collides: one box, scaled like the "Parts" node.
				Ref<BoxShape3D> body_shape;
				body_shape.instantiate();
				body_shape->set_size(box.size * body_scale.abs());
				CollisionShape3D *collision_shape = memnew(CollisionShape3D);
				collision_shape->set_shape(body_shape);
				collision_shape->set_position(content->get_position() + box.get_center() * body_scale);
				rigid->add_child(collision_shape, true);
			}
			if (has_collision && (p_options.collision || p_options.wireframe)) {
				if (p_options.collision && !rigid) {
					body = memnew(StaticBody3D);
					body->set_name("Collision");
					content->add_child(body);
					CollisionShape3D *collision_shape = memnew(CollisionShape3D);
					collision_shape->set_shape(box_shape);
					collision_shape->set_position(box.get_center());
					body->add_child(collision_shape, true);
				}
				if (p_options.wireframe) {
					debug_root = memnew(Node3D);
					debug_root->set_name("CollisionDebug");
					content->add_child(debug_root);
					MeshInstance3D *lines = memnew(MeshInstance3D);
					lines->set_mesh(box_shape->get_debug_mesh());
					lines->set_material_override(_make_debug_material(Color(0.25, 1.0, 0.45)));
					lines->set_position(box.get_center());
					lines->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
					debug_root->add_child(lines);
				}
			}
		}
	}
	const uint64_t parts_start = _time_start();
	const Array parts = prop["parts"];
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary part = parts[i];
		const String shape = part["shape"];
		const Vector3 size = part_size(part);
		const Transform3D xf = part_transform(part);
		const Dictionary stored = part["material"];
		const Dictionary material = effective_material(stored);
		const Dictionary face_textures = stored["face_textures"]; // Per part, never from a preset.
		const Variant face_preset_value = stored.get("face_presets", Variant());
		const Dictionary face_presets = face_preset_value.get_type() == Variant::DICTIONARY ? Dictionary(face_preset_value) : Dictionary();
		const PackedStringArray faces = get_faces(shape);

		bool has_face_texture = false;
		for (const String &face : faces) {
			has_face_texture = has_face_texture || !_str(face_textures.get(face, Variant())).is_empty() || face_presets.has(face);
		}
		// A procedural shape, or a beveled box; a box without a bevel takes the code it always did.
		const Variant shape_params = part.get("shape_params", Variant());
		const bool procedural = StudioPropShapes::handles(shape, size, shape_params);
		const bool faceted = shape == "wedge" || (shape == "box" && (has_face_texture || procedural));
		Ref<Mesh> mesh;
		if (procedural) {
			mesh = StudioPropShapes::mesh(shape, size, shape_params);
		} else {
			mesh = faceted ? Ref<Mesh>(_make_faceted_mesh(shape, size)) : _make_simple_mesh(shape, size);
		}

		MeshInstance3D *instance = memnew(MeshInstance3D);
		instance->set_name(String(part["name"]));
		instance->set_mesh(mesh);
		instance->set_transform(xf);
		instance->set_meta("part_index", i);
		content->add_child(instance, true);
		const AABB bounds = mesh->get_aabb();
		const Ref<Material> base = _surface_material(material, String(), shape == "quad", bounds);
		if (faceted) {
			for (int s = 0; s < faces.size(); s++) {
				const String override_path = _str(face_textures.get(faces[s], Variant()));
				// A face texture beats the face's preset, which beats the part's.
				const bool linked = face_presets.has(faces[s]);
				const Dictionary face_material = linked ? effective_material(stored, faces[s]) : material;
				instance->set_surface_override_material(s, !linked && override_path.is_empty() ? base : _surface_material(face_material, override_path, false, bounds));
			}
		} else {
			instance->set_surface_override_material(0, base);
		}
		apply_opacity(instance, read_opacity(prop) * read_opacity(part));

		// A procedural shape is solid as its convex pieces (a doorway stays open). A beveled box is one box.
		if (procedural && shape != "box") {
			const Vector<StudioPropShapes::Piece> pieces = StudioPropShapes::pieces(shape, size, shape_params);
			if (rigid) {
				for (const StudioPropShapes::Piece &piece : pieces) {
					Vector<Vector3> points;
					for (const Vector3 &point : StudioPropShapes::piece_points(piece)) {
						points.push_back(content->get_position() + xf.xform(point) * body_scale);
					}
					Ref<ConvexPolygonShape3D> hull;
					hull.instantiate();
					hull->set_points(points);
					CollisionShape3D *piece_collision = memnew(CollisionShape3D);
					piece_collision->set_shape(hull);
					rigid->add_child(piece_collision, true);
				}
			}
			if (has_collision && (p_options.collision || p_options.wireframe)) {
				for (const StudioPropShapes::Piece &piece : pieces) {
					Vector3 offset;
					const Ref<Shape3D> piece_resource = StudioPropShapes::piece_shape(piece, offset);
					const Transform3D piece_xf = xf * Transform3D(Basis(), offset);
					if (p_options.collision && !rigid) {
						if (!body) {
							body = memnew(StaticBody3D);
							body->set_name("Collision");
							content->add_child(body);
						}
						CollisionShape3D *collision_shape = memnew(CollisionShape3D);
						collision_shape->set_shape(piece_resource);
						collision_shape->set_transform(piece_xf);
						body->add_child(collision_shape, true);
					}
					if (p_options.wireframe) {
						if (!debug_root) {
							debug_root = memnew(Node3D);
							debug_root->set_name("CollisionDebug");
							content->add_child(debug_root);
						}
						MeshInstance3D *lines = memnew(MeshInstance3D);
						lines->set_mesh(piece_resource->get_debug_mesh());
						lines->set_material_override(_make_debug_material(Color(0.25, 1.0, 0.45)));
						lines->set_transform(piece_xf);
						lines->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
						debug_root->add_child(lines);
					}
				}
			}
			continue;
		}

		if (rigid) {
			// A moving prop always collides: one shape per part, straight under the body.
			const Vector3 scaled = _scaled_part_size(size, xf.basis, body_scale);
			const Ref<Mesh> shape_mesh = body_scale.is_equal_approx(Vector3(1, 1, 1)) ? mesh : (shape == "wedge" ? Ref<Mesh>(_make_faceted_mesh(shape, scaled)) : _make_simple_mesh(shape, scaled));
			const Ref<Shape3D> body_shape = _make_shape(shape, scaled, shape_mesh);
			if (body_shape.is_valid()) {
				CollisionShape3D *collision_shape = memnew(CollisionShape3D);
				collision_shape->set_shape(body_shape);
				collision_shape->set_transform(Transform3D(xf.basis, content->get_position() + xf.origin * body_scale));
				rigid->add_child(collision_shape, true);
			}
		}
		if (has_collision && (p_options.collision || p_options.wireframe)) {
			Ref<Shape3D> shape_resource = _make_shape(shape, size, mesh);
			if (p_options.collision && !rigid && shape_resource.is_valid()) {
				if (!body) {
					body = memnew(StaticBody3D);
					body->set_name("Collision");
					content->add_child(body);
				}
				CollisionShape3D *collision_shape = memnew(CollisionShape3D);
				collision_shape->set_shape(shape_resource);
				collision_shape->set_transform(xf);
				body->add_child(collision_shape, true);
			}
			if (p_options.wireframe && shape_resource.is_valid()) {
				if (!debug_root) {
					debug_root = memnew(Node3D);
					debug_root->set_name("CollisionDebug");
					content->add_child(debug_root);
				}
				MeshInstance3D *lines = memnew(MeshInstance3D);
				lines->set_mesh(shape_resource->get_debug_mesh());
				lines->set_material_override(_make_debug_material(Color(0.25, 1.0, 0.45)));
				lines->set_transform(xf);
				lines->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
				debug_root->add_child(lines);
			}
		}
	}
	_time_add(&StudioScene3D::PropTimes::parts, parts_start);
	// Embedded lights sit with the parts, so the pivot moves them too. They carry no "studio_light_id":
	// Set Light events only target a scene's own lights.
	const Array lights = prop["lights"];
	for (int i = 0; i < lights.size(); i++) {
		Light3D *light = make_light(lights[i]);
		light->set_meta("prop_light_index", i);
		content->add_child(light, true);
	}
	return root;
}

Node3D *StudioPropBuilder::build_glb(const String &p_path, bool p_wireframe) {
	Ref<PackedScene> scene = ResourceLoader::load(p_path);
	if (scene.is_null()) {
		return nullptr;
	}
	Node *instance = scene->instantiate();
	if (!instance) {
		return nullptr;
	}
	Node3D *root = Object::cast_to<Node3D>(instance);
	if (!root) {
		root = memnew(Node3D);
		root->add_child(instance);
	}
	if (p_wireframe) {
		const AABB bounds = node_bounds(root);
		if (bounds.size != Vector3()) {
			Ref<BoxShape3D> box; // glTF has no collision of its own, so the wireframe is the bounding box.
			box.instantiate();
			box->set_size(bounds.size);
			Node3D *debug_root = memnew(Node3D);
			debug_root->set_name("CollisionDebug");
			MeshInstance3D *lines = memnew(MeshInstance3D);
			lines->set_mesh(box->get_debug_mesh());
			lines->set_material_override(_make_debug_material(Color(0.25, 1.0, 0.45)));
			lines->set_position(bounds.get_center());
			lines->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			debug_root->add_child(lines);
			root->add_child(debug_root);
		}
	}
	return root;
}

static void _gather_bounds(Node *p_node, const Transform3D &p_xf, AABB &r_box, bool &r_any) {
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Node *child = p_node->get_child(i);
		if (String(child->get_name()) == "CollisionDebug" || String(child->get_name()) == "GodRay") {
			continue;
		}
		Transform3D xf = p_xf;
		if (Node3D *child_3d = Object::cast_to<Node3D>(child)) {
			xf = p_xf * child_3d->get_transform();
		}
		// Meshes and other drawn geometry; lights, cameras and plain nodes have no bounds of their own.
		bool drawn = false;
		if (MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(child)) {
			drawn = instance->get_mesh().is_valid();
		} else {
			drawn = Object::cast_to<GeometryInstance3D>(child) != nullptr;
		}
		if (drawn) {
			const AABB box = xf.xform(Object::cast_to<GeometryInstance3D>(child)->get_aabb()).abs();
			if (r_any) {
				r_box.merge_with(box);
			} else {
				r_box = box;
				r_any = true;
			}
		}
		_gather_bounds(child, xf, r_box, r_any);
	}
}

AABB StudioPropBuilder::node_bounds(Node3D *p_root) {
	AABB bounds;
	bool any = false;
	if (p_root) {
		_gather_bounds(p_root, Transform3D(), bounds, any);
	}
	return bounds;
}

String StudioPropBuilder::resolve_prop_id(const String &p_id) {
	if (p_id.is_empty()) {
		return String();
	}
	// The usual case, without a scan.
	if (!p_id.contains("/") && !p_id.contains("\\")) {
		const String direct = path_for_id(p_id);
		if (FileAccess::exists(direct) && !read_prop(direct).is_empty()) {
			return direct;
		}
	}
	// A nested file or a bare .glb. Rescan once when nothing is indexed yet or the indexed file is gone.
	if (_prop_index_valid) {
		const HashMap<String, String>::Iterator found = _prop_index.find(p_id);
		if (!found) {
			return String();
		}
		if (FileAccess::exists(found->value) || ResourceLoader::exists(found->value)) {
			return found->value;
		}
	}
	list_prop_files();
	const HashMap<String, String>::Iterator found = _prop_index.find(p_id);
	return found ? found->value : String();
}

Node3D *StudioPropBuilder::build_by_id(const String &p_id, const Options &p_options) {
	uint64_t start = _time_start();
	const String path = resolve_prop_id(p_id);
	_time_add(&StudioScene3D::PropTimes::lookup, start);
	if (path.is_empty()) {
		return nullptr;
	}
	start = _time_start();
	if (path.get_extension().to_lower() == "glb") {
		Node3D *model = build_glb(path, p_options.wireframe);
		_time_add(&StudioScene3D::PropTimes::instantiate, start);
		return model;
	}
	const Dictionary prop = read_prop(path);
	_time_add(&StudioScene3D::PropTimes::lookup, start);
	return build(prop, p_options);
}

AABB StudioPropBuilder::bounds_by_id(const String &p_id) {
	const String path = resolve_prop_id(p_id);
	if (path.is_empty()) {
		return AABB();
	}
	if (path.get_extension().to_lower() == "glb") {
		return model_bounds(path, Dictionary(), String()); // Cached until the file changes.
	}
	const Dictionary prop = read_prop(path);
	AABB bounds = prop_bounds(prop);
	bounds.position -= pivot_point(prop);
	return bounds;
}
