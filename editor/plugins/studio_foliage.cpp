#include "studio_foliage.h"

#include "core/io/resource_loader.h"
#include "core/math/math_funcs.h"
#include "core/templates/hash_map.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/resources/multimesh.h"
#include "scene/resources/shader.h"
#include "scene/resources/surface_tool.h"
#include "scene/resources/texture.h"

namespace {

const char *META = "studio_foliage";
double wind_time_override = -1.0;
HashMap<String, Ref<Shader>> shaders;
HashMap<String, Ref<ArrayMesh>> meshes;

// The shader text is the same, line for line, as foliage_builder.gd's (ai_vegetation_test compares them).
const char *SHADER_UNIFORMS = R"(
uniform vec4 tint : source_color = vec4(1.0);
uniform float roughness = 0.8;
uniform float metallic = 0.0;
uniform vec3 emission : source_color = vec3(0.0);
uniform float emission_energy = 0.0;
uniform vec2 uv_scale = vec2(1.0);
uniform vec2 uv_offset = vec2(0.0);
uniform int sway_mode = 0;
uniform float mesh_min_y = 0.0;
uniform float mesh_height = 1.0;
uniform float sway_strength = 0.15;
uniform float sway_speed = 1.2;
uniform float sway_frequency = 1.5;
uniform float gust_strength = 0.3;
uniform float wind_strength = 0.0;
uniform vec2 wind_direction = vec2(0.0, 1.0);
uniform float wind_speed = 1.0;
uniform float wind_gust = 0.25;
uniform float wind_time = -1.0;
)";

const char *SHADER_BODY = R"(
void vertex() {
	vec3 origin = MODEL_MATRIX[3].xyz;
	float t = wind_time < 0.0 ? TIME : wind_time;
	float along = dot(origin.xz, wind_direction);
	float phase = INSTANCE_CUSTOM.x + along * sway_frequency;
	float clock = t * wind_speed * sway_speed;
	float gust = 1.0 + (sin(t * wind_speed * 0.7 - along * 0.35) * 0.5 + 0.5) * wind_gust * gust_strength * 4.0;
	float amount = sway_strength * wind_strength * 2.0 * gust;
	float up = clamp((VERTEX.y - mesh_min_y) / mesh_height, 0.0, 1.0);
	vec3 along_wind = vec3(wind_direction.x, 0.0, wind_direction.y);
	vec3 push;
	if (sway_mode == 1) {
		float w = clamp(length(UV - vec2(0.5)) * 1.6, 0.0, 1.0);
		vec3 flutter = vec3(sin(clock * 5.0 + phase + VERTEX.y * sway_frequency * 6.0),
				sin(clock * 6.5 + phase + VERTEX.x * sway_frequency * 7.0) * 0.5,
				cos(clock * 5.7 + phase + VERTEX.z * sway_frequency * 5.0));
		push = (flutter * 0.35 + along_wind * 0.5) * amount * w;
	} else {
		float w = sway_mode == 2 ? 1.0 - up : up;
		push = along_wind * (0.6 + 0.4 * sin(clock * 3.0 + phase)) * amount * w * w;
	}
	VERTEX += inverse(mat3(MODEL_MATRIX)) * push;
}

void fragment() {
	vec2 uv = UV * uv_scale + uv_offset;
	vec4 base = tint;
	base.rgb *= pow(COLOR.rgb, vec3(2.2));
)";

double _num(const Variant &p_value, double p_default, double p_min, double p_max) {
	double out = p_default;
	if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
		out = p_value;
	}
	return CLAMP(out, p_min, p_max);
}

bool _flag(const Variant &p_value, bool p_default) {
	if (p_value.get_type() == Variant::BOOL) {
		return p_value;
	}
	if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
		return double(p_value) != 0.0;
	}
	return p_default;
}

String _text(const Variant &p_value) {
	return p_value.get_type() == Variant::STRING ? String(p_value) : String();
}

String _choice(const Variant &p_value, const PackedStringArray &p_allowed, const String &p_default) {
	return p_value.get_type() == Variant::STRING && p_allowed.has(p_value) ? String(p_value) : p_default;
}

Color _color(const Variant &p_value, const String &p_default) {
	const Color fallback = Color::html(p_default);
	return p_value.get_type() == Variant::STRING ? Color::from_string(p_value, fallback) : fallback;
}

String _shader_code(bool p_double_sided, bool p_nearest, bool p_albedo, bool p_normal, bool p_rough, bool p_cutout, bool p_backlight) {
	const String filter = p_nearest ? "filter_nearest_mipmap" : "filter_linear_mipmap";
	String code = "shader_type spatial;\n";
	code += vformat("render_mode depth_draw_opaque, %s;\n", p_double_sided ? "cull_disabled" : "cull_back");
	code += String(SHADER_UNIFORMS);
	if (p_albedo) {
		code += vformat("uniform sampler2D albedo_map : source_color, %s, repeat_enable;\n", filter);
	}
	if (p_normal) {
		code += vformat("uniform sampler2D normal_map : hint_normal, %s, repeat_enable;\n", filter);
		code += "uniform float normal_scale = 1.0;\n";
	}
	if (p_rough) {
		code += vformat("uniform sampler2D roughness_map : hint_roughness_r, %s, repeat_enable;\n", filter);
	}
	if (p_cutout) {
		code += "uniform float scissor = 0.5;\n";
	}
	if (p_backlight) {
		code += "uniform vec3 backlight_color : source_color = vec3(1.0);\n";
		code += "uniform float backlight_strength = 0.0;\n";
	}
	code += String(SHADER_BODY);
	if (p_albedo) {
		code += "\tbase *= texture(albedo_map, uv);\n";
	}
	code += "\tALBEDO = base.rgb;\n";
	if (p_cutout) {
		code += "\tALPHA = base.a;\n\tALPHA_SCISSOR_THRESHOLD = scissor;\n";
	}
	code += "\tROUGHNESS = roughness;\n\tMETALLIC = metallic;\n\tEMISSION = emission * emission_energy;\n";
	if (p_rough) {
		code += "\tROUGHNESS *= texture(roughness_map, uv).r;\n";
	}
	if (p_normal) {
		code += "\tNORMAL_MAP = texture(normal_map, uv).rgb;\n\tNORMAL_MAP_DEPTH = normal_scale;\n";
	}
	if (p_backlight) {
		code += "\tBACKLIGHT = backlight_color * backlight_strength;\n";
	}
	code += "}\n";
	return code;
}

Ref<Texture2D> _texture(const Variant &p_path) {
	const String path = _text(p_path);
	if (path.is_empty() || !ResourceLoader::exists(path)) {
		return Ref<Texture2D>();
	}
	return ResourceLoader::load(path);
}

void _set_wind(const Ref<Material> &p_material, const Dictionary &p_wind) {
	Ref<ShaderMaterial> material = p_material;
	if (material.is_null() || !material->has_meta(META)) {
		return;
	}
	const double angle = Math::deg_to_rad(double(p_wind["direction_deg"]));
	material->set_shader_parameter("wind_strength", bool(p_wind["enabled"]) ? double(p_wind["strength"]) : 0.0);
	material->set_shader_parameter("wind_direction", Vector2(Math::sin(angle), Math::cos(angle)));
	material->set_shader_parameter("wind_speed", p_wind["speed"]);
	material->set_shader_parameter("wind_gust", p_wind["gust"]);
	material->set_shader_parameter("wind_time", wind_time_override);
}

struct MeshData {
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedVector2Array uvs;
	PackedColorArray colors;

	void triangle(const Vector3 &a, const Vector3 &b, const Vector3 &c, const Vector2 &uva, const Vector2 &uvb, const Vector2 &uvc, double sa, double sb, double sc) {
		const Vector3 normal = (c - a).cross(b - a).normalized();
		const Vector3 points[3] = { a, b, c };
		const Vector2 coords[3] = { uva, uvb, uvc };
		const double shades[3] = { sa, sb, sc };
		for (int i = 0; i < 3; i++) {
			vertices.push_back(points[i]);
			normals.push_back(normal);
			uvs.push_back(coords[i]);
			colors.push_back(Color(shades[i], shades[i], shades[i]));
		}
	}

	// A rhombus leaf from its base to its tip, side the half width.
	void leaf(const Vector3 &p_base, const Vector3 &p_tip, const Vector3 &p_side, double p_shade) {
		const Vector3 middle = (p_base + p_tip) * 0.5;
		triangle(p_base, middle - p_side, p_tip, Vector2(0.5, 1), Vector2(0, 0.5), Vector2(0.5, 0), p_shade * 0.75, p_shade, p_shade);
		triangle(p_base, p_tip, middle + p_side, Vector2(0.5, 1), Vector2(0.5, 0), Vector2(1, 0.5), p_shade * 0.75, p_shade, p_shade);
	}
};

void _grass(MeshData &r_out) {
	const double levels[4] = { 0.0, 0.45, 0.75, 1.0 };
	const double widths[4] = { 0.026, 0.021, 0.013, 0.0 };
	for (int i = 0; i < 6; i++) {
		const double angle = Math::TAU * i / 6.0 + 0.35 * Math::sin(i * 2.1);
		const Vector3 outward(Math::cos(angle), 0, Math::sin(angle));
		const Vector3 side(-outward.z, 0, outward.x);
		const double height = 0.45 * (0.78 + 0.22 * Math::abs(Math::sin(i * 1.7 + 0.5)));
		const double lean = 0.09 + 0.05 * Math::abs(Math::cos(i * 2.9));
		const Vector3 root = outward * (0.03 + 0.025 * (i % 3));
		Vector3 left[4];
		Vector3 right[4];
		for (int k = 0; k < 4; k++) {
			const double f = levels[k];
			const Vector3 centre = root + outward * (lean * f * f) + Vector3(0, height * f, 0);
			left[k] = centre - side * widths[k];
			right[k] = centre + side * widths[k];
		}
		for (int k = 0; k < 2; k++) {
			const double v0 = 1.0 - levels[k];
			const double v1 = 1.0 - levels[k + 1];
			const double s0 = 0.5 + 0.5 * levels[k];
			const double s1 = 0.5 + 0.5 * levels[k + 1];
			r_out.triangle(left[k], left[k + 1], right[k + 1], Vector2(0, v0), Vector2(0, v1), Vector2(1, v1), s0, s1, s1);
			r_out.triangle(left[k], right[k + 1], right[k], Vector2(0, v0), Vector2(1, v1), Vector2(1, v0), s0, s1, s0);
		}
		r_out.triangle(left[2], left[3], right[2], Vector2(0, 0.25), Vector2(0.5, 0), Vector2(1, 0.25), 0.875, 1.0, 0.875);
	}
}

void _shrub(MeshData &r_out) {
	for (int i = 0; i < 14; i++) {
		const double f = i / 13.0;
		const double angle = i * 2.39996;
		const Vector3 outward(Math::cos(angle), 0, Math::sin(angle));
		const Vector3 side(-outward.z, 0, outward.x);
		const double tilt = Math::deg_to_rad(25.0 + 45.0 * f);
		const Vector3 along = outward * Math::cos(tilt) + Vector3(0, Math::sin(tilt), 0);
		const Vector3 centre = outward * (0.2 * (1.0 - 0.55 * f)) + Vector3(0, 0.055 + 0.34 * f, 0);
		r_out.leaf(centre - along * 0.13, centre + along * 0.13, side * 0.09, 0.62 + 0.38 * f);
	}
}

Vector3 _vine_point(int p_ribbon, double p_depth) {
	const double x = p_ribbon == 0 ? -0.08 : 0.08;
	return Vector3(x + Math::sin(p_depth * 7.0 + p_ribbon * 2.0) * 0.03, -p_depth, Math::cos(p_depth * 5.0 + p_ribbon) * 0.03);
}

void _vine(MeshData &r_out) {
	const Vector3 side(0.012, 0, 0);
	for (int ribbon = 0; ribbon < 2; ribbon++) {
		for (int k = 0; k < 6; k++) {
			const Vector3 top = _vine_point(ribbon, k / 6.0);
			const Vector3 bottom = _vine_point(ribbon, (k + 1) / 6.0);
			const double v0 = k / 6.0;
			const double v1 = (k + 1) / 6.0;
			r_out.triangle(bottom - side, top - side, top + side, Vector2(0, v1), Vector2(0, v0), Vector2(1, v0), 0.6, 0.6, 0.6);
			r_out.triangle(bottom - side, top + side, bottom + side, Vector2(0, v1), Vector2(1, v0), Vector2(1, v1), 0.6, 0.6, 0.6);
		}
	}
	for (int j = 0; j < 10; j++) {
		const Vector3 base = _vine_point(j % 2, 0.06 + 0.093 * j);
		const double angle = j * 2.4;
		const Vector3 outward(Math::cos(angle), 0, Math::sin(angle));
		const Vector3 across(-outward.z, 0, outward.x);
		r_out.leaf(base, base + outward * 0.09 + Vector3(0, -0.055, 0), across * 0.04, 0.8 + 0.2 * Math::abs(Math::sin(j * 1.3)));
	}
}

struct MergeState {
	Node *root = nullptr;
	bool rigged = false;
	Vector<Ref<Material>> materials;
	Vector<Ref<SurfaceTool>> tools;
};

void _merge_into(Node *p_node, const Transform3D &p_xf, MergeState &r_state) {
	if (Object::cast_to<Skeleton3D>(p_node)) {
		r_state.rigged = true;
	}
	Transform3D here = p_xf;
	Node3D *node_3d = Object::cast_to<Node3D>(p_node);
	if (node_3d && p_node != r_state.root) {
		here = p_xf * node_3d->get_transform();
	}
	MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(p_node);
	if (instance && instance->get_mesh().is_valid()) {
		const Ref<Mesh> mesh = instance->get_mesh();
		for (int s = 0; s < mesh->get_surface_count(); s++) {
			if (mesh->surface_get_arrays(s)[Mesh::ARRAY_BONES].get_type() != Variant::NIL) {
				r_state.rigged = true;
				continue;
			}
			const Ref<Material> material = instance->get_active_material(s);
			int index = r_state.materials.find(material);
			if (index < 0) {
				index = r_state.materials.size();
				r_state.materials.push_back(material);
				Ref<SurfaceTool> tool;
				tool.instantiate();
				r_state.tools.push_back(tool);
			}
			r_state.tools.write[index]->append_from(mesh, s, here);
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_merge_into(p_node->get_child(i), here, r_state);
	}
}

uint32_t _next_state(uint32_t p_state) {
	p_state ^= p_state << 13;
	p_state ^= p_state >> 17;
	p_state ^= p_state << 5;
	return p_state;
}

uint32_t _seed_state(int64_t p_seed) {
	uint32_t state = uint32_t(uint64_t(uint32_t(p_seed)) * uint64_t(2654435761u) + uint64_t(0x9E3779B9u));
	if (state == 0) {
		state = 1;
	}
	for (int i = 0; i < 4; i++) {
		state = _next_state(state);
	}
	return state;
}

Vector2 _pair(const Variant &p_value, const Vector2 &p_default, double p_min, double p_max) {
	Vector2 out = p_default;
	if (p_value.get_type() == Variant::ARRAY && Array(p_value).size() >= 2) {
		const Array values = p_value;
		out = Vector2(_num(values[0], p_default.x, p_min, p_max), _num(values[1], p_default.y, p_min, p_max));
	}
	return Vector2(MIN(out.x, out.y), MAX(out.x, out.y));
}

bool _over(const Vector<Vector3> &p_points, double p_x, double p_z) {
	bool positive = false;
	bool negative = false;
	for (int i = 0; i < p_points.size(); i++) {
		const Vector3 a = p_points[i];
		const Vector3 b = p_points[(i + 1) % p_points.size()];
		const double side = (double(b.x) - a.x) * (p_z - a.z) - (double(b.z) - a.z) * (p_x - a.x);
		positive = positive || side > 0.00001;
		negative = negative || side < -0.00001;
	}
	return !(positive && negative);
}

// The highest upward surface at (x, z) between p_bottom and p_top.
bool _ground_below(const Vector<StudioScene3D::WalkSolid> &p_solids, double p_floor, double p_x, double p_z, double p_bottom, double p_top, double &r_y, Vector3 &r_normal) {
	bool found = false;
	double terrain_y = 0;
	Vector3 terrain_normal;
	const bool over_terrain = StudioScene3D::terrain_height(p_solids, p_x, p_z, terrain_y, &terrain_normal);
	if (over_terrain) { // Terrain stands in for the floor.
		if (terrain_y >= p_bottom - 0.001 && terrain_y <= p_top + 0.001) {
			found = true;
			r_y = terrain_y;
			r_normal = terrain_normal;
		}
	} else if (p_floor >= p_bottom - 0.001 && p_floor <= p_top + 0.001) {
		found = true;
		r_y = p_floor;
		r_normal = Vector3(0, 1, 0);
	}
	for (const StudioScene3D::WalkSolid &solid : p_solids) {
		const Vector3 low = solid.bounds.position;
		const Vector3 high = solid.bounds.get_end();
		if (p_x < low.x - 0.0001 || p_x > high.x + 0.0001 || p_z < low.z - 0.0001 || p_z > high.z + 0.0001) {
			continue;
		}
		for (const StudioScene3D::WalkFace &face : solid.faces) {
			if (face.normal.y <= 0.001 || !_over(face.points, p_x, p_z)) {
				continue;
			}
			const Vector3 on = face.points[0];
			const double y = on.y - (face.normal.x * (p_x - on.x) + face.normal.z * (p_z - on.z)) / face.normal.y;
			if (y >= p_bottom - 0.001 && y <= p_top + 0.001 && (!found || y > r_y)) {
				found = true;
				r_y = y;
				r_normal = face.normal;
			}
		}
	}
	return found;
}

} // namespace

PackedStringArray StudioFoliage::get_modes() {
	return PackedStringArray({ "grass", "leaf", "vine" });
}

PackedStringArray StudioFoliage::get_sources() {
	return PackedStringArray({ "grass_clump", "shrub_cluster", "vine_drape", "prop" });
}

PackedStringArray StudioFoliage::get_regions() {
	return PackedStringArray({ "rect", "circle" });
}

Dictionary StudioFoliage::default_block(const String &p_mode) {
	Dictionary block;
	block["enabled"] = false;
	block["mode"] = p_mode;
	block["sway_strength"] = 0.15;
	block["sway_speed"] = 1.2;
	block["sway_frequency"] = 1.5;
	block["gust_strength"] = 0.3;
	block["backlight_color"] = "#d8f09c";
	block["backlight_strength"] = 0.0;
	block["double_sided"] = true;
	block["alpha_scissor_threshold"] = 0.5;
	return block;
}

Dictionary StudioFoliage::normalize_block(const Variant &p_source) {
	const Dictionary source = p_source.get_type() == Variant::DICTIONARY ? Dictionary(p_source) : Dictionary();
	const String color = _text(source.get("backlight_color", Variant()));
	Dictionary block;
	block["enabled"] = _flag(source.get("enabled", Variant()), false);
	block["mode"] = _choice(source.get("mode", Variant()), get_modes(), "grass");
	block["sway_strength"] = _num(source.get("sway_strength", Variant()), 0.15, 0.0, 2.0);
	block["sway_speed"] = _num(source.get("sway_speed", Variant()), 1.2, 0.0, 10.0);
	block["sway_frequency"] = _num(source.get("sway_frequency", Variant()), 1.5, 0.0, 10.0);
	block["gust_strength"] = _num(source.get("gust_strength", Variant()), 0.3, 0.0, 2.0);
	block["backlight_color"] = color.is_empty() ? String("#d8f09c") : color;
	block["backlight_strength"] = _num(source.get("backlight_strength", Variant()), 0.0, 0.0, 4.0);
	block["double_sided"] = _flag(source.get("double_sided", Variant()), true);
	block["alpha_scissor_threshold"] = _num(source.get("alpha_scissor_threshold", Variant()), 0.5, 0.0, 1.0);
	return block;
}

Dictionary StudioFoliage::effective_wind(const Variant &p_environment) {
	Dictionary source;
	if (p_environment.get_type() == Variant::DICTIONARY) {
		const Variant wind = Dictionary(p_environment).get("wind", Variant());
		if (wind.get_type() == Variant::DICTIONARY) {
			source = wind;
		}
	}
	Dictionary out;
	out["enabled"] = _flag(source.get("enabled", Variant()), false);
	out["strength"] = _num(source.get("strength", Variant()), 0.2, 0.0, 2.0);
	out["direction_deg"] = _num(source.get("direction_deg", Variant()), 0.0, -360.0, 360.0);
	out["speed"] = _num(source.get("speed", Variant()), 1.0, 0.0, 8.0);
	out["gust"] = _num(source.get("gust", Variant()), 0.25, 0.0, 1.0);
	return out;
}

void StudioFoliage::set_wind_time_override(double p_seconds) {
	wind_time_override = p_seconds;
}

double StudioFoliage::get_wind_time_override() {
	return wind_time_override;
}

Ref<ShaderMaterial> StudioFoliage::make_material(const Dictionary &p_material, const String &p_texture_override, const AABB &p_bounds) {
	const Dictionary block = normalize_block(p_material.get("foliage", Variant()));
	Color tint = _color(p_material.get("tint", Variant()), "#ffffff");
	tint.a = _num(p_material.get("alpha", Variant()), 1.0, 0.0, 1.0);
	const Ref<Texture2D> albedo = _texture(p_texture_override.is_empty() ? p_material.get("texture_path", Variant()) : Variant(p_texture_override));
	const Ref<Texture2D> normal = _texture(p_material.get("normal_texture_path", Variant()));
	const Ref<Texture2D> rough = _texture(p_material.get("roughness_texture_path", Variant()));
	const double backlight = block["backlight_strength"];
	const bool cutout = albedo.is_valid() || tint.a < 0.999;
	const bool double_sided = block["double_sided"];
	const bool nearest = _flag(p_material.get("filter_nearest", Variant()), true);
	const String key = vformat("%d%d%d%d%d%d%d", int(double_sided), int(nearest), int(albedo.is_valid()), int(normal.is_valid()), int(rough.is_valid()), int(cutout), int(backlight > 0.0));
	if (!shaders.has(key)) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(_shader_code(double_sided, nearest, albedo.is_valid(), normal.is_valid(), rough.is_valid(), cutout, backlight > 0.0));
		shaders[key] = shader;
	}
	Ref<ShaderMaterial> out;
	out.instantiate();
	out->set_shader(shaders[key]);
	out->set_meta(META, true);
	out->set_shader_parameter("tint", tint);
	out->set_shader_parameter("roughness", _num(p_material.get("roughness", Variant()), 0.8, 0.0, 1.0));
	out->set_shader_parameter("metallic", _num(p_material.get("metallic", Variant()), 0.0, 0.0, 1.0));
	const double energy = _num(p_material.get("emission_energy", Variant()), 0.0, 0.0, 1024.0);
	if (energy > 0.0) {
		out->set_shader_parameter("emission", _color(p_material.get("emission_color", Variant()), "#000000"));
		out->set_shader_parameter("emission_energy", energy);
	}
	const char *uv_keys[2] = { "uv_scale", "uv_offset" };
	for (int i = 0; i < 2; i++) {
		Vector2 uv = i == 0 ? Vector2(1, 1) : Vector2();
		const Variant value = p_material.get(uv_keys[i], Variant());
		if (value.get_type() == Variant::ARRAY && Array(value).size() >= 2) {
			uv = Vector2(double(Array(value)[0]), double(Array(value)[1]));
		}
		out->set_shader_parameter(uv_keys[i], uv);
	}
	if (albedo.is_valid()) {
		out->set_shader_parameter("albedo_map", albedo);
	}
	if (normal.is_valid()) {
		out->set_shader_parameter("normal_map", normal);
		out->set_shader_parameter("normal_scale", _num(p_material.get("normal_scale", Variant()), 1.0, -4.0, 4.0));
	}
	if (rough.is_valid()) {
		out->set_shader_parameter("roughness_map", rough);
	}
	if (cutout) {
		out->set_shader_parameter("scissor", block["alpha_scissor_threshold"]);
	}
	if (backlight > 0.0) {
		out->set_shader_parameter("backlight_color", _color(block["backlight_color"], "#d8f09c"));
		out->set_shader_parameter("backlight_strength", backlight);
	}
	out->set_shader_parameter("sway_mode", get_modes().find(block["mode"]));
	out->set_shader_parameter("mesh_min_y", p_bounds.position.y);
	out->set_shader_parameter("mesh_height", MAX(p_bounds.size.y, real_t(0.001)));
	for (const char *sway : { "sway_strength", "sway_speed", "sway_frequency", "gust_strength" }) {
		out->set_shader_parameter(sway, block[sway]);
	}
	return out;
}

void StudioFoliage::apply_wind(Node *p_root, const Dictionary &p_wind) {
	if (!p_root) {
		return;
	}
	if (GeometryInstance3D *geometry = Object::cast_to<GeometryInstance3D>(p_root)) {
		_set_wind(geometry->get_material_override(), p_wind);
		Ref<Mesh> mesh;
		if (MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(p_root)) {
			mesh = instance->get_mesh();
			if (mesh.is_valid()) {
				for (int s = 0; s < mesh->get_surface_count(); s++) {
					_set_wind(instance->get_surface_override_material(s), p_wind);
				}
			}
		} else if (MultiMeshInstance3D *multi = Object::cast_to<MultiMeshInstance3D>(p_root)) {
			if (multi->get_multimesh().is_valid()) {
				mesh = multi->get_multimesh()->get_mesh();
			}
		}
		if (mesh.is_valid()) {
			for (int s = 0; s < mesh->get_surface_count(); s++) {
				_set_wind(mesh->surface_get_material(s), p_wind);
			}
		}
	}
	for (int i = 0; i < p_root->get_child_count(); i++) {
		apply_wind(p_root->get_child(i), p_wind);
	}
}

Ref<ArrayMesh> StudioFoliage::builtin_mesh(const String &p_source) {
	if (meshes.has(p_source)) {
		return meshes[p_source];
	}
	MeshData data;
	if (p_source == "shrub_cluster") {
		_shrub(data);
	} else if (p_source == "vine_drape") {
		_vine(data);
	} else {
		_grass(data);
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = data.vertices;
	arrays[Mesh::ARRAY_NORMAL] = data.normals;
	arrays[Mesh::ARRAY_TEX_UV] = data.uvs;
	arrays[Mesh::ARRAY_COLOR] = data.colors;
	Ref<ArrayMesh> plain;
	plain.instantiate();
	plain->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	Ref<SurfaceTool> tool;
	tool.instantiate();
	tool->create_from(plain, 0);
	tool->generate_tangents();
	const Ref<ArrayMesh> mesh = tool->commit();
	meshes[p_source] = mesh;
	return mesh;
}

String StudioFoliage::builtin_mode(const String &p_source) {
	return p_source == "shrub_cluster" ? "leaf" : (p_source == "vine_drape" ? "vine" : "grass");
}

Ref<ArrayMesh> StudioFoliage::merge_meshes(Node *p_root, String &r_error) {
	MergeState state;
	state.root = p_root;
	_merge_into(p_root, Transform3D(), state);
	if (state.rigged) {
		r_error = "rigged models can't be scattered";
		return Ref<ArrayMesh>();
	}
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	for (int i = 0; i < state.tools.size(); i++) {
		state.tools.write[i]->commit(mesh);
		Ref<Material> material = state.materials[i];
		// Foliage materials get their own copy, so this scene's wind doesn't reach other users of it.
		if (material.is_valid() && material->has_meta(META)) {
			Ref<Material> copy = material->duplicate();
			copy->set_meta(META, true);
			material = copy;
		}
		mesh->surface_set_material(mesh->get_surface_count() - 1, material);
	}
	if (mesh->get_surface_count() == 0) {
		r_error = "it has no meshes";
		return Ref<ArrayMesh>();
	}
	return mesh;
}

Dictionary StudioFoliage::scatter_settings(const Dictionary &p_object) {
	Vector3 size(6, 2, 6);
	const Variant value = p_object.get("size", Variant());
	if (value.get_type() == Variant::ARRAY && Array(value).size() >= 3) {
		const Array array = value;
		size = Vector3(_num(array[0], 6.0, 0.05, 500.0), _num(array[1], 2.0, 0.05, 500.0), _num(array[2], 6.0, 0.05, 500.0));
	}
	Dictionary out;
	out["size"] = size;
	out["region_shape"] = _choice(p_object.get("region_shape", Variant()), get_regions(), "rect");
	out["source"] = _choice(p_object.get("source", Variant()), get_sources(), "grass_clump");
	out["prop_id"] = _text(p_object.get("prop_id", Variant()));
	out["seed"] = int64_t(_num(p_object.get("seed", Variant()), 1337.0, 0.0, 2147483647.0));
	out["count"] = int(_num(p_object.get("count", Variant()), 120.0, 1.0, MAX_COUNT));
	out["scale_range"] = _pair(p_object.get("scale_range", Variant()), Vector2(0.8, 1.25), 0.01, 20.0);
	out["yaw_range_deg"] = _pair(p_object.get("yaw_range_deg", Variant()), Vector2(0, 360), -360.0, 360.0);
	out["tilt_max_deg"] = _num(p_object.get("tilt_max_deg", Variant()), 8.0, 0.0, 90.0);
	out["min_spacing"] = _num(p_object.get("min_spacing", Variant()), 0.0, 0.0, 10.0);
	out["max_slope_deg"] = _num(p_object.get("max_slope_deg", Variant()), 45.0, 0.0, 90.0);
	out["align_to_normal"] = _flag(p_object.get("align_to_normal", Variant()), false);
	out["ground_snap"] = _flag(p_object.get("ground_snap", Variant()), true);
	out["require_ground"] = _flag(p_object.get("require_ground", Variant()), false);
	out["cast_shadow"] = _flag(p_object.get("cast_shadow", Variant()), false);
	out["visibility_range_end"] = _num(p_object.get("visibility_range_end", Variant()), 0.0, 0.0, 4096.0);
	out["visibility_range_fade_margin"] = _num(p_object.get("visibility_range_fade_margin", Variant()), 0.0, 0.0, 512.0);
	out["color_a"] = _color(p_object.get("color_a", Variant()), "#6ca14c");
	out["color_b"] = _color(p_object.get("color_b", Variant()), "#8fbe58");
	return out;
}

StudioFoliage::Instances StudioFoliage::generate(const Dictionary &p_object, const Transform3D &p_xf, const Vector<StudioScene3D::WalkSolid> &p_solids, double p_floor_height) {
	const Dictionary s = scatter_settings(p_object);
	const Vector3 size = s["size"];
	const int count = s["count"];
	const double spacing = s["min_spacing"];
	const bool circle = String(s["region_shape"]) == "circle";
	const bool vine = String(s["source"]) == "vine_drape";
	const Vector2 scales = s["scale_range"];
	const Vector2 yaws = s["yaw_range_deg"];
	const Color color_a = s["color_a"];
	const Color color_b = s["color_b"];
	const bool ground_snap = s["ground_snap"];
	const bool require_ground = s["require_ground"];
	const bool align = s["align_to_normal"];
	const double tilt_max = s["tilt_max_deg"];
	const double flat_slope = Math::cos(Math::deg_to_rad(double(s["max_slope_deg"]))) - 0.0001;
	const Transform3D inverse = p_xf.affine_inverse();
	Instances out;
	HashMap<Vector2i, Vector<Vector2>> cells;
	uint32_t state = _seed_state(s["seed"]);
	const int attempts = count * (spacing > 0.0 ? 8 : 4);
	const double top = double(p_xf.origin.y) + double(size.y) * 0.5;
	const double bottom = double(p_xf.origin.y) - double(size.y) * 0.5;
	for (int attempt = 0; attempt < attempts && out.transforms.size() < count; attempt++) {
		double r[8];
		for (int i = 0; i < 8; i++) {
			state = _next_state(state);
			r[i] = double(state >> 8) / 16777216.0;
		}
		double x = (r[0] - 0.5) * double(size.x);
		double z = (r[1] - 0.5) * double(size.z);
		if (circle) {
			const double radius = Math::sqrt(r[0]);
			x = Math::cos(r[1] * Math::TAU) * radius * double(size.x) * 0.5;
			z = Math::sin(r[1] * Math::TAU) * radius * double(size.z) * 0.5;
		}
		Vector2i cell;
		if (spacing > 0.0) {
			cell = Vector2i(int(Math::floor(x / spacing)), int(Math::floor(z / spacing)));
			bool crowded = false;
			for (int cx = cell.x - 1; cx <= cell.x + 1; cx++) {
				for (int cz = cell.y - 1; cz <= cell.y + 1; cz++) {
					if (const Vector<Vector2> *others = cells.getptr(Vector2i(cx, cz))) {
						for (const Vector2 &other : *others) {
							crowded = crowded || double(other.distance_squared_to(Vector2(x, z))) < spacing * spacing;
						}
					}
				}
			}
			if (crowded) {
				continue;
			}
		}
		Vector3 at(x, vine ? double(size.y) * 0.5 : -double(size.y) * 0.5, z);
		Vector3 normal(0, 1, 0);
		if (ground_snap && !vine) {
			const Vector3 world = p_xf.xform(Vector3(x, 0, z));
			double y = 0.0;
			Vector3 hit_normal;
			if (!_ground_below(p_solids, p_floor_height, world.x, world.z, bottom, top, y, hit_normal)) {
				if (require_ground) {
					continue;
				}
			} else {
				normal = hit_normal;
				if (normal.y < flat_slope) {
					continue;
				}
				at = inverse.xform(Vector3(world.x, y, world.z));
			}
		}
		if (spacing > 0.0) {
			cells[cell].push_back(Vector2(x, z));
		}
		const Vector3 tilt_axis = Vector3(Math::cos(r[5] * Math::TAU), 0, Math::sin(r[5] * Math::TAU)).normalized();
		Basis basis = Basis(Vector3(0, 1, 0), Math::deg_to_rad(Math::lerp(double(yaws.x), double(yaws.y), r[3]))) * Basis(tilt_axis, Math::deg_to_rad(tilt_max * r[4]));
		if (align && !vine) {
			const Vector3 local_normal = inverse.basis.xform(normal).normalized();
			const Vector3 axis = Vector3(0, 1, 0).cross(local_normal);
			if (axis.length() > 0.00001) {
				basis = Basis(axis.normalized(), Vector3(0, 1, 0).angle_to(local_normal)) * basis;
			}
		}
		const double scale = Math::lerp(double(scales.x), double(scales.y), r[2]);
		out.transforms.push_back(Transform3D(basis * Basis::from_scale(Vector3(scale, scale, scale)), at));
		out.colors.push_back(color_a.lerp(color_b, r[6]));
		out.phases.push_back(r[7] * Math::TAU);
	}
	return out;
}

MultiMeshInstance3D *StudioFoliage::make_instance(const Dictionary &p_object, const Ref<Mesh> &p_mesh, const Instances &p_data, bool p_tinted, const Ref<Material> &p_material) {
	const Dictionary s = scatter_settings(p_object);
	Ref<MultiMesh> multimesh;
	multimesh.instantiate();
	multimesh->set_transform_format(MultiMesh::TRANSFORM_3D);
	multimesh->set_use_colors(p_tinted);
	multimesh->set_use_custom_data(true);
	multimesh->set_mesh(p_mesh);
	multimesh->set_instance_count(p_data.transforms.size());
	for (int i = 0; i < p_data.transforms.size(); i++) {
		multimesh->set_instance_transform(i, p_data.transforms[i]);
		if (p_tinted) {
			multimesh->set_instance_color(i, p_data.colors[i]);
		}
		multimesh->set_instance_custom_data(i, Color(p_data.phases[i], 0, 0, 0));
	}
	MultiMeshInstance3D *out = memnew(MultiMeshInstance3D);
	out->set_name("Scatter");
	out->set_multimesh(multimesh);
	if (p_material.is_valid()) {
		out->set_material_override(p_material);
	}
	out->set_cast_shadows_setting(bool(s["cast_shadow"]) ? GeometryInstance3D::SHADOW_CASTING_SETTING_ON : GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	out->set_extra_cull_margin(0.5);
	const double range_end = s["visibility_range_end"];
	const double margin = s["visibility_range_fade_margin"];
	if (range_end > 0.0) {
		out->set_visibility_range_end(range_end);
		out->set_visibility_range_end_margin(margin);
		if (margin > 0.0) {
			out->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_SELF);
		}
	}
	return out;
}

void StudioFoliage::clear_cache() {
	shaders.clear();
	meshes.clear();
}
