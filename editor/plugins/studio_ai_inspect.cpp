/**************************************************************************/
/*  studio_ai_inspect.cpp                                               */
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

#include "studio_ai.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/projection.h"
#include "editor/plugins/studio_camera_director.h"
#include "editor/plugins/studio_foliage.h"
#include "editor/plugins/studio_interchange.h"
#include "editor/plugins/studio_lighting_presets.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_shapes.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/plugins/studio_walk_check.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"

// inspect_scene_3d: the area as StudioScene3D builds it, with spatial questions answered by the builder's own
// math. Boxes are the builder's object boxes; visibility and sightlines test those boxes, not meshes.

namespace {

// The named properties of a built resource or node, as JSON values (colours as "#rrggbb", resources as paths).
Dictionary _properties(const Object *p_object, const char *p_names) {
	Dictionary result;
	for (const String &name : String(p_names).split(",")) {
		const Variant value = p_object->get(name);
		if (value.get_type() == Variant::COLOR) {
			result[name] = "#" + Color(value).to_html(false);
		} else if (value.get_type() == Variant::OBJECT) {
			const Ref<Resource> resource = value;
			result[name] = resource.is_valid() ? resource->get_path() : String();
		} else {
			result[name] = value;
		}
	}
	return result;
}

// What the builder really set on lights and reflection probes under p_node.
void _collect_effective(Node *p_node, Array &r_lights, Array &r_probes) {
	if (p_node->is_class("Light3D")) {
		Dictionary entry = _properties(p_node, "shadow_enabled,shadow_blur,shadow_bias,shadow_normal_bias");
		entry["name"] = String(p_node->get_name());
		entry["class"] = p_node->get_class();
		r_lights.push_back(entry);
	} else if (p_node->is_class("ReflectionProbe")) {
		r_probes.push_back(_properties(p_node, "size,intensity,max_distance,box_projection,interior,update_mode,enable_shadows"));
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect_effective(p_node->get_child(i), r_lights, r_probes);
	}
}

constexpr int DEFAULT_PAGE = 50;
constexpr int MAX_PAGE = 200;
constexpr int MAX_LIGHTS = 100;
constexpr real_t ASPECT = real_t(16.0 / 9.0);
constexpr real_t SUPPORT_SLACK = real_t(0.05); // A surface this far above a bottom still carries it.

struct Item {
	String id;
	String kind;
	Dictionary object;
	AABB local;
	AABB world;
	bool has_box = false;
	bool visible = true;
	Node3D *node = nullptr;
};

Array _xyz(const Vector3 &p_value) {
	Array result;
	result.push_back(Math::snapped(p_value.x, real_t(0.001)));
	result.push_back(Math::snapped(p_value.y, real_t(0.001)));
	result.push_back(Math::snapped(p_value.z, real_t(0.001)));
	return result;
}

Dictionary _box(const AABB &p_box) {
	Dictionary result;
	result["min"] = _xyz(p_box.position);
	result["max"] = _xyz(p_box.get_end());
	result["size"] = _xyz(p_box.size);
	return result;
}

bool _read_point(const Variant &p_value, Vector3 &r_point) {
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	const Array value = p_value;
	if (value.size() != 3) {
		return false;
	}
	for (int i = 0; i < 3; i++) {
		if (value[i].get_type() != Variant::INT && value[i].get_type() != Variant::FLOAT) {
			return false;
		}
		r_point[i] = value[i];
	}
	return true;
}

// Trigger and crowd volumes are invisible in the game: they neither carry, block nor hide anything.
bool _is_solid_looking(const Item &p_item) {
	return p_item.has_box && p_item.visible && !StudioScene3D::is_box_kind(p_item.kind);
}

bool _in_frustum(const Vector<Plane> &p_planes, const AABB &p_box) {
	for (const Plane &plane : p_planes) {
		if (plane.is_point_over(p_box.get_support(-plane.normal))) {
			return false;
		}
	}
	return true;
}

// The first visible object whose box the segment crosses, ignoring p_skip and boxes around an endpoint.
String _blocker(const Vector<Item> &p_items, const Vector3 &p_from, const Vector3 &p_to, const String &p_skip) {
	String found;
	real_t nearest = INFINITY;
	for (const Item &item : p_items) {
		if (item.id == p_skip || !_is_solid_looking(item) || item.world.has_point(p_from) || item.world.has_point(p_to)) {
			continue;
		}
		Vector3 hit;
		if (item.world.intersects_segment(p_from, p_to, &hit) && p_from.distance_to(hit) < nearest) {
			nearest = p_from.distance_to(hit);
			found = item.id;
		}
	}
	return found;
}

const Item *_find(const Vector<Item> &p_items, const String &p_id) {
	for (const Item &item : p_items) {
		if (item.id == p_id) {
			return &item;
		}
	}
	return nullptr;
}

void _collect_materials(Node *p_node, Array &r_materials) {
	MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(p_node);
	if (mesh && mesh->get_mesh().is_valid() && mesh->get_name() != StringName("Shadow")) {
		for (int i = 0; i < mesh->get_mesh()->get_surface_count() && r_materials.size() < 16; i++) {
			const Ref<BaseMaterial3D> material = mesh->get_active_material(i);
			if (material.is_null()) {
				continue;
			}
			Dictionary entry;
			entry["albedo"] = "#" + material->get_albedo().to_html();
			const Ref<Texture2D> texture = material->get_texture(BaseMaterial3D::TEXTURE_ALBEDO);
			entry["texture"] = texture.is_valid() ? texture->get_path() : String();
			entry["roughness"] = material->get_roughness();
			entry["metallic"] = material->get_metallic();
			entry["transparent"] = material->get_transparency() != BaseMaterial3D::TRANSPARENCY_DISABLED;
		const char *map_names[5] = { "normal_texture", "roughness_texture", "metallic_texture", "ao_texture", "emission_texture" };
		const BaseMaterial3D::TextureParam map_slots[5] = { BaseMaterial3D::TEXTURE_NORMAL, BaseMaterial3D::TEXTURE_ROUGHNESS, BaseMaterial3D::TEXTURE_METALLIC, BaseMaterial3D::TEXTURE_AMBIENT_OCCLUSION, BaseMaterial3D::TEXTURE_EMISSION };
		for (int m = 0; m < 5; m++) {
			const Ref<Texture2D> map = material->get_texture(map_slots[m]);
			if (map.is_valid()) {
				entry[map_names[m]] = map->get_path();
			}
		}
			r_materials.push_back(entry);
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect_materials(p_node->get_child(i), r_materials);
	}
}

// The drawn mesh of a built part (position, normal and UV per vertex, surface after surface).
void _collect_part_meshes(Node *p_node, HashMap<int, PackedFloat32Array> &r_meshes) {
	MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(p_node);
	if (instance && instance->has_meta("part_index") && instance->get_mesh().is_valid()) {
		PackedFloat32Array numbers;
		const Ref<Mesh> mesh = instance->get_mesh();
		for (int s = 0; s < mesh->get_surface_count(); s++) {
			const Array arrays = mesh->surface_get_arrays(s);
			const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
			const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
			const PackedVector2Array uvs = arrays[Mesh::ARRAY_TEX_UV];
			for (int v = 0; v < vertices.size() && v < normals.size() && v < uvs.size(); v++) {
				for (const real_t number : { vertices[v].x, vertices[v].y, vertices[v].z, normals[v].x, normals[v].y, normals[v].z, uvs[v].x, uvs[v].y }) {
					numbers.push_back(number);
				}
			}
		}
		r_meshes[int(instance->get_meta("part_index"))] = numbers;
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect_part_meshes(p_node->get_child(i), r_meshes);
	}
}

// include "geometry": each part of a prop_3d as built, for comparing with the runtime's builder. "collision"
// is the corners of a procedural part's convex pieces, in the part's space (empty for the other shapes).
Array _part_geometry(const Item &p_item) {
	HashMap<int, PackedFloat32Array> meshes;
	_collect_part_meshes(p_item.node, meshes);
	Array result;
	const Array parts = StudioScene3D::object_prop(p_item.object).get("parts", Array());
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary part = parts[i];
		const String shape = part.get("shape", "box");
		const Vector3 size = StudioPropBuilder::part_size(part);
		const Variant shape_params = part.get("shape_params", Variant());
		PackedFloat32Array collision;
		if (StudioPropShapes::handles(shape, size, shape_params)) {
			for (const StudioPropShapes::Piece &piece : StudioPropShapes::pieces(shape, size, shape_params)) {
				for (const Vector3 &point : StudioPropShapes::piece_points(piece)) {
					collision.push_back(point.x);
					collision.push_back(point.y);
					collision.push_back(point.z);
				}
			}
		}
		Dictionary entry;
		entry["name"] = part.get("name", String());
		entry["mesh"] = meshes.has(i) ? meshes[i] : PackedFloat32Array();
		entry["collision"] = collision;
		result.push_back(entry);
	}
	return result;
}

// A scatter_3d's placement, regenerated the same way the builder does it: enough to compare with the runtime.
Dictionary _scatter_digest(const Dictionary &p_object, const Vector<StudioScene3D::WalkSolid> &p_solids, double p_floor) {
	const Dictionary settings = StudioFoliage::scatter_settings(p_object);
	const StudioFoliage::Instances data = StudioFoliage::generate(p_object, StudioScene3D::item_transform(p_object), p_solids, p_floor);
	Array transforms;
	Array colors;
	Vector3 sum;
	AABB bounds;
	for (int i = 0; i < data.transforms.size(); i++) {
		const Transform3D &xf = data.transforms[i];
		sum += xf.origin;
		if (i == 0) {
			bounds.position = xf.origin;
		} else {
			bounds.expand_to(xf.origin);
		}
		if (i >= 32) {
			continue;
		}
		PackedFloat32Array values;
		for (int column = 0; column < 3; column++) {
			const Vector3 axis = xf.basis.get_column(column);
			values.push_back(axis.x);
			values.push_back(axis.y);
			values.push_back(axis.z);
		}
		values.push_back(xf.origin.x);
		values.push_back(xf.origin.y);
		values.push_back(xf.origin.z);
		transforms.push_back(values);
		colors.push_back("#" + data.colors[i].to_html(false));
	}
	Dictionary out;
	out["source"] = settings["source"];
	out["requested"] = settings["count"];
	out["count"] = data.transforms.size();
	out["seed"] = settings["seed"];
	out["origin_sum"] = _xyz(sum);
	out["bounds_min"] = _xyz(bounds.position);
	out["bounds_max"] = _xyz(bounds.get_end());
	out["transforms"] = transforms;
	out["colors"] = colors;
	if (String(settings["source"]) != "prop") {
		const Ref<ShaderMaterial> material = StudioScene3D::scatter_material(p_object, StudioFoliage::builtin_mesh(settings["source"])->get_aabb());
		if (material.is_valid() && material->get_shader().is_valid()) {
			out["shader_hash"] = int64_t(material->get_shader()->get_code().hash());
		}
	}
	return out;
}

// A terrain_3d as the builder reads it: enough to compare with the runtime.
Dictionary _terrain_digest(const Dictionary &p_object) {
	const StudioTerrain::Grid grid = StudioTerrain::read_grid(p_object);
	Array cells;
	cells.push_back(grid.nx);
	cells.push_back(grid.nz);
	Array size;
	size.push_back(grid.width);
	size.push_back(grid.depth);
	double steepest = 0;
	double share = 0;
	StudioTerrain::slope_stats(grid, StudioScene3D::WALK_MAX_SLOPE_DEGREES, steepest, share);
	Dictionary out;
	out["cells"] = cells;
	out["size"] = size;
	out["min_height"] = grid.low;
	out["max_height"] = grid.high;
	out["triangles"] = grid.nx * grid.nz * 2;
	out["mesh_digest"] = StudioTerrain::mesh_digest(grid);
	out["max_slope_deg"] = steepest;
	out["steep_share"] = share;
	return out;
}

Dictionary _describe(const Item &p_item, const PackedStringArray &p_include, const Vector<Plane> &p_frustum) {
	Dictionary result;
	result["id"] = p_item.id;
	if (p_item.kind == "reflection_probe") {
		Dictionary probe;
		for (const char *key : { "size", "intensity", "max_distance", "box_projection", "interior", "update_mode", "enable_shadows" }) {
			probe[key] = p_item.object.get(key, Variant());
		}
		result["probe"] = probe;
	}
	if (p_item.kind == "decal_3d") {
		Dictionary decal;
		for (const char *key : { "size", "albedo_path", "normal_path", "orm_path", "emission_path", "emission_energy", "modulate", "albedo_mix", "normal_fade", "upper_fade", "lower_fade", "distance_fade", "cull_mask" }) {
			decal[key] = p_item.object.get(key, Variant());
		}
		const bool affect = p_item.object.get("affect_sprites", false).booleanize();
		decal["affect_sprites"] = affect;
		int64_t mask = p_item.object.get("cull_mask", 1048575);
		decal["effective_cull_mask"] = affect ? mask : (mask & ~int64_t(StudioScene3D::SPRITE_LAYER));
		result["decal"] = decal;
	}
	result["kind"] = p_item.kind;
	result["name"] = p_item.object.get("name", String());
	const Transform3D transform = StudioScene3D::object_transform(p_item.object);
	result["position"] = _xyz(transform.origin);
	result["rotation_deg"] = _xyz(StudioScene3D::get_vec3(p_item.object, "rotation_deg"));
	result["scale"] = _xyz(transform.basis.get_scale());
	result["visible"] = p_item.visible;
	result["in_camera_frustum"] = p_item.has_box && _in_frustum(p_frustum, p_item.world);
	if (p_include.has("bounds") && p_item.has_box) {
		result["local_aabb"] = _box(p_item.local);
		result["world_aabb"] = _box(p_item.world);
		result["dimensions"] = _xyz(p_item.world.size);
	}
	if (p_include.has("materials") && p_item.node) {
		Array materials;
		_collect_materials(p_item.node, materials);
		result["materials"] = materials;
		const PackedStringArray preset_ids = StudioPropBuilder::material_preset_ids(StudioScene3D::object_prop(p_item.object));
		if (!preset_ids.is_empty()) {
			result["material_presets"] = preset_ids;
		}
	}
	if (p_include.has("geometry") && p_item.kind == "prop_3d" && p_item.node) {
		result["geometry"] = _part_geometry(p_item);
	}
	if (p_include.has("collision")) {
		Vector<StudioScene3D::WalkSolid> solids;
		StudioScene3D::append_walk_solids(p_item.object, solids);
		Dictionary collision;
		collision["solid"] = !solids.is_empty();
		collision["standable"] = !solids.is_empty() && solids[0].standable;
		collision["moves"] = StudioScene3D::object_moves(p_item.object);
		result["collision"] = collision;
	}
	if (p_include.has("sprite") && (p_item.kind == "sprite_2d" || p_item.kind == "npc" || p_item.kind == "player_spawn") && p_item.has_box) {
		Dictionary sprite;
		sprite["width"] = p_item.local.size.x;
		sprite["height"] = p_item.local.size.y;
		sprite["feet"] = _xyz(transform.origin);
		sprite["settings"] = StudioScene3D::sprite_settings(p_item.object, StudioScene3D::character_record(p_item.object));
		sprite["render_layer"] = 20;
		result["sprite"] = sprite;
	}
	if (p_include.has("resources")) {
		PackedStringArray resources;
		const String texture = p_item.object.get("texture_path", String());
		if (!texture.is_empty()) {
			resources.push_back(texture);
		}
		const String prop_id = p_item.object.get("prop_id", String());
		if (!prop_id.is_empty()) {
			resources.push_back("prop:" + prop_id);
		}
		const Dictionary prop = StudioScene3D::object_prop(p_item.object);
		const String model = prop.get("model_path", String());
		if (!model.is_empty()) {
			resources.push_back(model);
		}
		result["resources"] = resources;
	}
	return result;
}

Dictionary _answer(const Dictionary &p_query, const Vector<Item> &p_items, const Vector<StudioScene3D::WalkSolid> &p_solids, const Dictionary &p_scene, const StudioCameraDirector::Shot &p_shot, const Vector<Plane> &p_frustum) {
	const String type = p_query.get("type", String());
	const real_t floor = p_scene.get("floor_height", 0.0);
	Dictionary result = p_query.duplicate();
	result["ok"] = true;
	const auto refuse = [&result](const String &p_message) {
		result["ok"] = false;
		result["error"] = p_message;
		return result;
	};

	if (type == "support" || type == "visible") {
		const Item *item = _find(p_items, p_query.get("id", String()));
		if (!item || !item->has_box) {
			return refuse("\"id\" must name an object with a box.");
		}
		if (type == "visible") {
			const Vector3 center = item->world.get_center();
			result["in_camera_frustum"] = _in_frustum(p_frustum, item->world);
			const String blocker = _blocker(p_items, p_shot.position, center, item->id);
			result["occluded_by"] = blocker;
			result["visible"] = item->visible && bool(result["in_camera_frustum"]) && blocker.is_empty();
			result["distance"] = p_shot.position.distance_to(center);
			return result;
		}
		const real_t bottom = item->world.position.y;
		real_t top = floor;
		String supporter = "floor";
		for (const Item &other : p_items) {
			if (other.id == item->id || !_is_solid_looking(other)) {
				continue;
			}
			const real_t surface = other.world.get_end().y;
			const bool overlaps = other.world.position.x < item->world.get_end().x && other.world.get_end().x > item->world.position.x &&
					other.world.position.z < item->world.get_end().z && other.world.get_end().z > item->world.position.z;
			if (overlaps && surface <= bottom + SUPPORT_SLACK && surface > top) {
				top = surface;
				supporter = other.id;
			}
		}
		result["support"] = supporter;
		result["support_height"] = top;
		result["gap"] = Math::snapped(bottom - top, real_t(0.001));
		return result;
	}
	if (type == "region") {
		Vector3 from;
		Vector3 to;
		if (!_read_point(p_query.get("min", Variant()), from) || !_read_point(p_query.get("max", Variant()), to)) {
			return refuse("\"min\" and \"max\" are [x, y, z].");
		}
		const AABB region = AABB(from, to - from).abs();
		PackedStringArray ids;
		for (const Item &item : p_items) {
			if (item.has_box && region.intersects(item.world)) {
				ids.push_back(item.id);
			}
		}
		result["ids"] = ids;
		return result;
	}
	if (type == "sightline") {
		Vector3 from;
		Vector3 to;
		if (!_read_point(p_query.get("from", Variant()), from) || !_read_point(p_query.get("to", Variant()), to)) {
			return refuse("\"from\" and \"to\" are [x, y, z].");
		}
		const String blocker = _blocker(p_items, from, to, String());
		result["clear"] = blocker.is_empty();
		result["blocked_by"] = blocker;
		return result;
	}
	if (type == "walkable" || type == "floor") {
		Vector3 point;
		if (!_read_point(p_query.get("position", Variant()), point)) {
			return refuse("\"position\" is [x, y, z].");
		}
		const StudioScene3D::WalkProbe probe = StudioScene3D::probe_walk(p_solids, point, floor);
		result["has_ground"] = probe.has_ground;
		result["ground_height"] = probe.ground;
		if (type == "walkable") {
			const Vector3 low = StudioScene3D::get_vec3(p_scene, "bounds_min", Vector3(-INFINITY, 0, -INFINITY));
			const Vector3 high = StudioScene3D::get_vec3(p_scene, "bounds_max", Vector3(INFINITY, 0, INFINITY));
			const bool inside = point.x >= low.x && point.x <= high.x && point.z >= low.z && point.z <= high.z;
			result["blocked"] = probe.blocked;
			result["in_bounds"] = inside;
			result["walkable"] = inside && !probe.blocked && probe.has_ground;
		}
		return result;
	}
	if (type == "walk_path") {
		Vector3 point;
		if (!_read_point(p_query.get("from", Variant()), point) || p_query.get("moves", Variant()).get_type() != Variant::ARRAY) {
			return refuse("\"from\" is [x, y, z] and \"moves\" a list of [x, z] steps.");
		}
		const Array moves = p_query["moves"];
		if (moves.size() > 500) {
			return refuse("At most 500 moves.");
		}
		const bool free_movement = String(p_scene.get("movement", "side")) == "free";
		const bool slide = p_query.get("slide", StudioScene3D::walk_slide_enabled(p_scene)).booleanize() && free_movement;
		const AABB bounds = StudioWalkCheck::walk_bounds(p_scene);
		const auto blocked = [&](const Vector3 &p_at) { return StudioScene3D::probe_walk(p_solids, p_at, floor).blocked; };
		Array path;
		for (const Variant &value : moves) {
			const Array pair = value.get_type() == Variant::ARRAY ? Array(value) : Array();
			if (pair.size() != 2) {
				return refuse("Each move is [x, z].");
			}
			const Vector3 step(double(pair[0]), 0, double(pair[1]));
			const int count = CLAMP(int(Math::ceil(step.length() / StudioScene3D::WALK_SUBSTEP)), 1, 1000);
			const Vector3 part = step / real_t(count);
			for (int i = 0; i < count; i++) {
				const Vector3 from = point;
				const bool stuck = blocked(from);
				const auto try_move = [&](const Vector3 &p_to) {
					Vector3 to = p_to;
					to.x = CLAMP(to.x, bounds.position.x, bounds.get_end().x);
					if (free_movement) {
						to.z = CLAMP(to.z, bounds.position.z, bounds.get_end().z);
					}
					if (to != point && (stuck || !blocked(to))) {
						point = to;
						return true;
					}
					return false;
				};
				if (!StudioScene3D::walk_substep(p_solids, from, part, slide, floor, try_move)) {
					break;
				}
				const StudioScene3D::WalkProbe probe = StudioScene3D::probe_walk(p_solids, point, floor);
				if (probe.has_ground) {
					point.y = probe.ground; // Here a drop lands at once.
				}
			}
			path.push_back(_xyz(point));
		}
		result["path"] = path;
		return result;
	}
	if (type == "ground_walk") {
		Vector3 from;
		Vector3 to;
		if (!_read_point(p_query.get("from", Variant()), from) || !_read_point(p_query.get("to", Variant()), to)) {
			return refuse("\"from\" and \"to\" are [x, y, z].");
		}
		result["position"] = _xyz(StudioScene3D::ground_walk(p_solids, from, to, floor));
		return result;
	}
	if (type == "terrain_height") {
		Vector3 point;
		if (!_read_point(p_query.get("position", Variant()), point)) {
			return refuse("\"position\" is [x, y, z].");
		}
		double y = 0;
		Vector3 normal(0, 1, 0);
		const bool found = StudioScene3D::terrain_height(p_solids, point.x, point.z, y, &normal);
		result["on_terrain"] = found;
		result["height"] = y;
		result["normal"] = _xyz(normal);
		return result;
	}
	if (type == "terrain_brush") {
		// A dry run of one sculpting dab on a copy of the heights; nothing is changed.
		const Item *item = _find(p_items, p_query.get("id", String()));
		if (!item || item->kind != "terrain_3d") {
			return refuse("\"id\" must name a terrain_3d.");
		}
		const PackedStringArray modes = String("raise,lower,smooth,flatten").split(",");
		const int mode = modes.find(String(p_query.get("mode", "")));
		const Array at = p_query.get("at", Array());
		if (mode < 0 || at.size() != 2) {
			return refuse("\"mode\" is raise, lower, smooth or flatten, and \"at\" is [x, z].");
		}
		StudioTerrain::Grid grid = StudioTerrain::read_grid(item->object);
		const Rect2i rect = StudioTerrain::apply_brush(grid, StudioTerrain::BrushMode(mode), double(at[0]), double(at[1]), double(p_query.get("radius", 2.0)), double(p_query.get("amount", 0.5)), double(p_query.get("target", 0.0)));
		Array changed;
		changed.push_back(rect.position.x);
		changed.push_back(rect.position.y);
		changed.push_back(rect.size.x);
		changed.push_back(rect.size.y);
		double sum = 0;
		for (const double height : grid.heights) {
			sum += height;
		}
		Array samples;
		for (const Variant &value : Array(p_query.get("vertices", Array()))) {
			const Array vertex = value;
			if (vertex.size() == 2) {
				samples.push_back(grid.height(CLAMP(int(vertex[0]), 0, grid.nx), CLAMP(int(vertex[1]), 0, grid.nz)));
			}
		}
		result["changed"] = changed;
		result["height_sum"] = sum;
		result["min_height"] = grid.low;
		result["max_height"] = grid.high;
		result["samples"] = samples;
		result["mesh_digest"] = StudioTerrain::mesh_digest(grid);
		return result;
	}
	if (type == "camera_point") {
		Vector3 point;
		if (!_read_point(p_query.get("position", Variant()), point)) {
			return refuse("\"position\" is [x, y, z].");
		}
		result["camera_point"] = _xyz(StudioScene3D::clamp_camera_point(p_scene, point));
		return result;
	}
	return refuse(vformat("Unknown query type \"%s\".", type));
}

} // namespace

Dictionary StudioAI::inspect_scene_3d(const Dictionary &p_args) {
	const String path = resolve_area(p_args.get("area", String()));
	if (path.is_empty()) {
		return fail("UNKNOWN_AREA", "\"area\" must be a scene or map ID, or its res:// path.");
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return fail("INVALID_JSON", vformat("%s isn't readable JSON.", path));
	}
	const Dictionary data = json->get_data();
	if (!StudioScene3D::is_3d(data)) {
		return fail("NOT_3D", vformat("%s isn't a 3D area.", path));
	}
	const Dictionary scene = StudioScene3D::normalize(data);

	StudioCameraDirector::Shot shot = StudioCameraDirector::scene_camera_shot(scene);
	const String marker_id = p_args.get("marker_id", String());
	if (!marker_id.is_empty()) {
		const Dictionary marker = StudioScene3D::find_marker(scene, marker_id);
		if (marker.is_empty()) {
			return fail("UNKNOWN_MARKER", vformat("No Camera Angle Marker \"%s\".", marker_id));
		}
		shot = StudioCameraDirector::shot_from_dict(marker, shot);
	}
	Projection projection;
	projection.set_perspective(shot.fov, ASPECT, real_t(0.05), real_t(4000.0));
	Vector<Plane> frustum;
	for (const Plane &plane : projection.get_projection_planes(shot.get_transform())) {
		frustum.push_back(plane);
	}

	Node3D *root = StudioScene3D::build(scene, StudioScene3D::BuildOptions());
	Vector<StudioScene3D::WalkSolid> solids;
	StudioScene3D::collect_walk_solids(scene, solids);

	Vector<Item> items;
	const Array objects = scene.get("objects", Array());
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		Item item;
		item.object = object;
		item.id = object.get("id", String());
		item.kind = object.get("kind", String());
		item.local = StudioScene3D::object_local_bounds(object, scene);
		item.has_box = item.local.size != Vector3();
		item.world = StudioScene3D::object_transform(object).xform(item.local);
		item.node = StudioScene3D::find_object_node(root, item.id);
		item.visible = item.node ? item.node->is_visible() : bool(object.get("visible", true));
		items.push_back(item);
	}

	const PackedStringArray ids = p_args.get("ids", PackedStringArray());
	const PackedStringArray kinds = p_args.get("kinds", PackedStringArray());
	const String name = p_args.get("name", String());
	const bool visible_only = p_args.get("visible_only", false);
	PackedStringArray include = p_args.get("include", PackedStringArray());
	if (include.is_empty()) {
		include = String("bounds,collision").split(",");
	}
	bool has_region = false;
	AABB region;
	if (p_args.get("region", Variant()).get_type() == Variant::DICTIONARY) {
		const Dictionary value = p_args["region"];
		Vector3 from;
		Vector3 to;
		has_region = _read_point(value.get("min", Variant()), from) && _read_point(value.get("max", Variant()), to);
		region = AABB(from, to - from).abs();
	}
	const int offset = MAX(0, int(p_args.get("offset", 0)));
	const int limit = CLAMP(int(p_args.get("limit", DEFAULT_PAGE)), 0, MAX_PAGE);

	Array page;
	int total = 0;
	for (Item &item : items) {
		if ((!ids.is_empty() && !ids.has(item.id)) || (!kinds.is_empty() && !kinds.has(item.kind)) ||
				(!name.is_empty() && !String(item.object.get("name", String())).containsn(name)) ||
				(has_region && !(item.has_box && region.intersects(item.world))) ||
				(visible_only && !(item.visible && item.has_box && _in_frustum(frustum, item.world)))) {
			continue;
		}
		if (total >= offset && page.size() < limit) {
			if (include.has("materials")) {
				item.node = StudioScene3D::editable_object_node(root, item.object); // A batched tile has no mesh of its own.
			}
			Dictionary described = _describe(item, include, frustum);
			if (item.kind == "terrain_3d") {
				described["terrain"] = _terrain_digest(item.object);
			}
			if (item.kind == "scatter_3d") {
				described["scatter"] = _scatter_digest(item.object, solids, double(scene.get("floor_height", 0.0)));
			}
			page.push_back(described);
		}
		total++;
	}

	Array lights;
	const Array scene_lights = scene.get("lights", Array());
	for (int i = 0; i < scene_lights.size() && i < MAX_LIGHTS; i++) {
		lights.push_back(scene_lights[i]);
	}

	Array answers;
	const Variant query_value = p_args.get("queries", Variant());
	const Array queries = query_value.get_type() == Variant::ARRAY ? Array(query_value) : Array();
	for (int i = 0; i < queries.size() && i < MAX_PAGE; i++) {
		const Dictionary query = queries[i].get_type() == Variant::DICTIONARY ? Dictionary(queries[i]) : Dictionary();
		answers.push_back(_answer(query, items, solids, scene, shot, frustum));
	}

	Dictionary camera;
	camera["position"] = _xyz(shot.position);
	camera["rotation_deg"] = _xyz(shot.rotation_deg);
	camera["fov"] = shot.fov;
	camera["aspect"] = ASPECT;
	const Dictionary scene_camera = scene.get("camera", Dictionary());
	if (scene_camera.has("dof")) {
		camera["dof"] = scene_camera["dof"];
	}

	Dictionary result;
	result["ok"] = true;
	result["schema_version"] = SCHEMA_VERSION;
	result["area"] = path;
	result["studio_requires"] = StudioInterchange::compute_requires(data);
	result["camera"] = camera;
	result["total"] = total;
	result["offset"] = offset;
	result["limit"] = limit;
	result["truncated"] = total > offset + page.size();
	result["items"] = page;
	result["lights"] = lights;
	result["environment"] = scene.get("environment", Dictionary());
	result["effective_wind"] = StudioFoliage::effective_wind(scene.get("environment", Variant()));
	result["queries"] = answers;
	if (bool(p_args.get("effective_environment", false))) {
		// The values the C++ builder produced, to compare with the runtime's.
		Dictionary effective;
		const Ref<Environment> environment = StudioScene3D::make_environment(scene);
		effective["environment"] = _properties(environment.ptr(), "background_mode,ambient_light_source,reflected_light_source,ambient_light_energy,tonemap_mode,glow_enabled,ssao_enabled,ssil_enabled,fog_enabled,fog_mode,fog_density,fog_sky_affect,fog_height,fog_height_density,fog_depth_curve,fog_sun_scatter,fog_aerial_perspective,ssr_enabled,ssr_max_steps,ssr_fade_in,ssr_fade_out,ssr_depth_tolerance,sdfgi_enabled,sdfgi_cascades,sdfgi_min_cell_size,sdfgi_use_occlusion,sdfgi_energy,volumetric_fog_enabled,volumetric_fog_density,volumetric_fog_albedo,volumetric_fog_emission,volumetric_fog_emission_energy,volumetric_fog_anisotropy,volumetric_fog_length,volumetric_fog_ambient_inject,volumetric_fog_sky_affect,volumetric_fog_detail_spread,adjustment_enabled,adjustment_brightness,adjustment_contrast,adjustment_saturation,adjustment_color_correction");
		const Ref<CameraAttributesPractical> attributes = StudioScene3D::make_camera_attributes(scene);
		effective["camera_attributes"] = attributes.is_valid() ? Variant(_properties(attributes.ptr(), "dof_blur_near_enabled,dof_blur_near_distance,dof_blur_near_transition,dof_blur_far_enabled,dof_blur_far_distance,dof_blur_far_transition,dof_blur_amount")) : Variant();
		Array built_lights;
		Array built_probes;
		_collect_effective(root, built_lights, built_probes);
		effective["lights"] = built_lights;
		effective["probes"] = built_probes;
		result["effective"] = effective;
	}
	const String preset_id = p_args.get("apply_preset", String());
	if (!preset_id.is_empty()) {
		// What applying the preset would give, on a copy of the file: nothing is written.
		const Dictionary preset = StudioLightingPresets::find(preset_id);
		if (preset.is_empty()) {
			memdelete(root);
			return fail("UNKNOWN_PRESET", vformat("No lighting preset \"%s\".", preset_id));
		}
		Dictionary copy = data.duplicate(true);
		StudioLightingPresets::apply(copy, preset, p_args.get("reset_missing", false));
		Dictionary preview;
		preview["environment"] = copy.get("environment", Dictionary());
		preview["dof"] = Dictionary(copy.get("camera", Dictionary())).get("dof", Variant());
		result["preset_preview"] = preview;
	}
	if (bool(p_args.get("capture_preset", false))) {
		result["preset_capture"] = StudioLightingPresets::capture(data, "preview", "Preview"); // What Save Current would store.
	}

	memdelete(root);
	return result;
}
