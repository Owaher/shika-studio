#include "studio_walk_check.h"

#include "core/math/math_funcs.h"
#include "core/templates/hash_map.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioDoors.
#include "scene/3d/mesh_instance_3d.h"
#include "scene/resources/material.h"
#include "scene/resources/surface_tool.h"

using namespace StudioScene3D;

namespace {

constexpr real_t BUCKET = real_t(4.0);

String _text(const Dictionary &p_dict, const char *p_key) {
	return p_dict.get(p_key, String());
}

Dictionary _object(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value) : Dictionary();
}

// The solids near each 4 m square, so a probe only looks at what it could touch.
struct Buckets {
	HashMap<Vector2i, Vector<WalkSolid>> squares;
	Vector<WalkSolid> none;

	Buckets(const Vector<WalkSolid> &p_solids, const Vector2 &p_low, const Vector2 &p_high) {
		const real_t margin = WALK_FOOT_RADIUS + real_t(0.05);
		for (const WalkSolid &solid : p_solids) {
			const real_t low_x = MAX(solid.bounds.position.x - margin, p_low.x - margin);
			const real_t low_z = MAX(solid.bounds.position.z - margin, p_low.y - margin);
			const real_t high_x = MIN(solid.bounds.get_end().x + margin, p_high.x + margin);
			const real_t high_z = MIN(solid.bounds.get_end().z + margin, p_high.y + margin);
			if (low_x > high_x || low_z > high_z) {
				continue;
			}
			for (int x = int(Math::floor(low_x / BUCKET)); x <= int(Math::floor(high_x / BUCKET)); x++) {
				for (int z = int(Math::floor(low_z / BUCKET)); z <= int(Math::floor(high_z / BUCKET)); z++) {
					squares[Vector2i(x, z)].push_back(solid);
				}
			}
		}
	}

	const Vector<WalkSolid> &near(const Vector3 &p_point) const {
		const Vector<WalkSolid> *found = squares.getptr(Vector2i(int(Math::floor(p_point.x / BUCKET)), int(Math::floor(p_point.z / BUCKET))));
		return found ? *found : none;
	}
};

bool _over(const Vector<Vector3> &p_points, const Vector3 &p_at) {
	bool positive = false;
	bool negative = false;
	for (int i = 0; i < p_points.size(); i++) {
		const Vector3 a = p_points[i];
		const Vector3 b = p_points[(i + 1) % p_points.size()];
		const real_t side = (b.x - a.x) * (p_at.z - a.z) - (b.z - a.z) * (p_at.x - a.x);
		positive = positive || side > 0.00001;
		negative = negative || side < -0.00001;
	}
	return !(positive && negative);
}

void _quad(const Ref<SurfaceTool> &p_tool, const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Vector3 &p_d, const Color &p_color) {
	const Vector3 points[6] = { p_a, p_b, p_c, p_a, p_c, p_d };
	for (const Vector3 &point : points) {
		p_tool->set_color(p_color);
		p_tool->add_vertex(point);
	}
}

// A flat strip from p_a to p_b.
void _line(const Ref<SurfaceTool> &p_tool, const Vector3 &p_a, const Vector3 &p_b, const Color &p_color, real_t p_width = real_t(0.05)) {
	Vector3 side = (p_b - p_a).cross(Vector3(0, 1, 0));
	side = side.length() > 0.0001 ? side.normalized() * p_width * 0.5 : Vector3(p_width * 0.5, 0, 0);
	_quad(p_tool, p_a - side, p_b - side, p_b + side, p_a + side, p_color);
}

void _box_lines(const Ref<SurfaceTool> &p_tool, const Transform3D &p_xf, const Vector3 &p_half, const Color &p_color) {
	Vector3 corners[8];
	for (int i = 0; i < 8; i++) {
		corners[i] = p_xf.xform(Vector3((i & 1) ? p_half.x : -p_half.x, (i & 2) ? p_half.y : -p_half.y, (i & 4) ? p_half.z : -p_half.z));
	}
	static const int EDGES[12][2] = { { 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 }, { 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
	for (const auto &edge : EDGES) {
		_line(p_tool, corners[edge[0]], corners[edge[1]], p_color);
	}
}

void _arrow(const Ref<SurfaceTool> &p_tool, const Vector3 &p_at, const String &p_facing, const Color &p_color) {
	const Vector3 forward = p_facing == "up" ? Vector3(0, 0, -1) : (p_facing == "left" ? Vector3(-1, 0, 0) : (p_facing == "right" ? Vector3(1, 0, 0) : Vector3(0, 0, 1)));
	const Vector3 side = Vector3(forward.z, 0, -forward.x);
	const Vector3 base = p_at + Vector3(0, 0.06, 0);
	const Vector3 tip = base + forward * 0.8;
	_line(p_tool, base, tip, p_color, 0.08);
	_line(p_tool, tip, tip - forward * 0.3 + side * 0.2, p_color, 0.08);
	_line(p_tool, tip, tip - forward * 0.3 - side * 0.2, p_color, 0.08);
}

int _find_door(const Array &p_areas, const Dictionary &p_scene, const String &p_door) {
	const Array objects = p_scene.get("objects", Array());
	for (int i = 0; i < objects.size(); i++) {
		if (_text(_object(objects[i]), "door_id") == p_door) {
			return -2; // In this area.
		}
	}
	return StudioDoors::find_area_of_door(p_areas, p_door);
}

} // namespace

Vector3 StudioWalkCheck::spawn_position(const Dictionary &p_scene) {
	const Array objects = p_scene.get("objects", Array());
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = _object(objects[i]);
		if (_text(object, "kind") == "player_spawn") {
			return get_vec3(object, "position");
		}
	}
	const Dictionary start = _object(p_scene.get("start", Variant()));
	return Vector3(double(start.get("x", 0.0)), 0, double(start.get("z", 0.0)));
}

AABB StudioWalkCheck::walk_bounds(const Dictionary &p_scene) {
	if (p_scene.get("use_bounds", false).booleanize()) {
		const Vector3 a = get_vec3(p_scene, "bounds_min", Vector3(-10, -1, -10));
		const Vector3 b = get_vec3(p_scene, "bounds_max", Vector3(10, 10, 10));
		return AABB(a.min(b), a.max(b) - a.min(b));
	}
	AABB box(spawn_position(p_scene), Vector3());
	const Array objects = p_scene.get("objects", Array());
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = _object(objects[i]);
		const String kind = _text(object, "kind");
		if (object.is_empty() || kind == "crowd_zone_3d" || kind == "reflection_probe" || kind == "decal_3d" || kind == "scatter_3d") {
			continue;
		}
		box.merge_with(object_transform(object).xform(object_local_bounds(object, p_scene)));
	}
	return box.grow(1.0);
}

bool StudioWalkCheck::raycast(const Vector<WalkSolid> &p_solids, const Vector3 &p_origin, const Vector3 &p_direction, real_t p_floor, Vector3 &r_hit) {
	const real_t walkable = Math::cos(Math::deg_to_rad(WALK_MAX_SLOPE_DEGREES)) - real_t(0.0001);
	bool found = false;
	real_t nearest = 0;
	const auto consider = [&](real_t p_distance) {
		if (p_distance > 0 && (!found || p_distance < nearest)) {
			found = true;
			nearest = p_distance;
		}
	};
	if (Math::abs(p_direction.y) > 0.00001) {
		const real_t distance = (p_floor - p_origin.y) / p_direction.y;
		const Vector3 at = p_origin + p_direction * distance;
		double terrain_y = 0;
		if (!terrain_height(p_solids, at.x, at.z, terrain_y)) { // No floor under terrain.
			consider(distance);
		}
	}
	for (const WalkSolid &solid : p_solids) {
		if (!solid.standable) {
			continue;
		}
		real_t terrain_distance = 0;
		if (solid.terrain.is_valid() && StudioTerrain::raycast(solid.terrain, p_origin, p_direction, terrain_distance)) {
			consider(terrain_distance);
		}
		for (const WalkFace &face : solid.faces) {
			const real_t facing = face.normal.dot(p_direction);
			if (face.normal.y < walkable || facing > -0.00001) {
				continue;
			}
			const real_t distance = face.normal.dot(face.points[0] - p_origin) / facing;
			if (_over(face.points, p_origin + p_direction * distance)) {
				consider(distance);
			}
		}
	}
	if (found) {
		r_hit = p_origin + p_direction * nearest;
	}
	return found;
}

void StudioWalkCheck::flood(const Dictionary &p_scene, const Vector<WalkSolid> &p_solids, Reach &r_reach) {
	r_reach = Reach();
	const real_t floor_height = double(p_scene.get("floor_height", 0.0));
	const bool free_movement = String(p_scene.get("movement", "side")) == "free";
	const AABB bounds = walk_bounds(p_scene);
	Vector3 start = spawn_position(p_scene);
	Vector2 low(bounds.position.x, bounds.position.z);
	Vector2 high(bounds.get_end().x, bounds.get_end().z);
	start.x = CLAMP(start.x, low.x, high.x);
	if (free_movement) {
		start.z = CLAMP(start.z, low.y, high.y);
	} else {
		low.y = high.y = start.z; // Side movement only walks along X.
	}
	const Vector2 half(REACH_MAX_SIDE * 0.5, REACH_MAX_SIDE * 0.5);
	const Vector2 window_low = low.max(Vector2(start.x, start.z) - half);
	const Vector2 window_high = high.min(Vector2(start.x, start.z) + half);
	r_reach.truncated = !window_low.is_equal_approx(low) || !window_high.is_equal_approx(high);
	const Vector2 size = window_high - window_low;
	r_reach.cell = CLAMP(Math::sqrt(MAX(size.x * size.y, real_t(0)) / real_t(REACH_MAX_CELLS)), REACH_MIN_CELL, REACH_MAX_CELL);
	const Buckets buckets(p_solids, window_low, window_high);

	const StudioScene3D::WalkProbe landing = probe_walk(buckets.near(start), start, floor_height);
	if (landing.has_ground && landing.ground >= start.y - WALK_STEP_HEIGHT) {
		start.y = landing.ground;
	}
	HashMap<Vector2i, Vector<real_t>> seen;
	const auto column = [&](const Vector3 &p_at) {
		return Vector2i(int(Math::round((p_at.x - start.x) / r_reach.cell)), int(Math::round((p_at.z - start.z) / r_reach.cell)));
	};
	seen[Vector2i()].push_back(start.y);
	r_reach.nodes.push_back(start);
	static const int STEPS[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
	for (int at = 0; at < r_reach.nodes.size(); at++) {
		const Vector3 from = r_reach.nodes[at];
		const Vector2i here = column(from);
		for (const auto &step : STEPS) {
			if (!free_movement && step[0] == 0) {
				continue;
			}
			const Vector2i next = here + Vector2i(step[0], step[1]);
			const real_t x = start.x + next.x * r_reach.cell;
			const real_t z = start.z + next.y * r_reach.cell;
			if (x < window_low.x - 0.001 || x > window_high.x + 0.001 || z < window_low.y - 0.001 || z > window_high.y + 0.001) {
				continue;
			}
			// Two substeps, so a slope is followed and a thin wall isn't stepped over.
			Vector3 point = from;
			bool refused = false;
			for (int sub = 1; sub <= 2 && !refused; sub++) {
				point.x = Math::lerp(from.x, x, real_t(sub) * real_t(0.5));
				point.z = Math::lerp(from.z, z, real_t(sub) * real_t(0.5));
				const StudioScene3D::WalkProbe probe = probe_walk(buckets.near(point), point, floor_height);
				refused = probe.blocked;
				if (!refused && probe.has_ground) {
					point.y = probe.ground; // A step up, or (dropping off a ledge) down.
				}
			}
			if (refused) {
				r_reach.blocked.push_back(point);
				continue;
			}
			Vector<real_t> &levels = seen[next];
			bool known = false;
			for (const real_t level : levels) {
				known = known || Math::abs(level - point.y) < REACH_LEVEL_GAP;
			}
			if (known) {
				continue;
			}
			if (r_reach.nodes.size() >= REACH_MAX_NODES) {
				r_reach.truncated = true;
				return;
			}
			levels.push_back(point.y);
			r_reach.nodes.push_back(point);
		}
	}
}

bool StudioWalkCheck::reaches_point(const Reach &p_reach, const Vector3 &p_point, real_t p_radius) {
	const real_t radius = MAX(p_radius, p_reach.cell);
	for (const Vector3 &node : p_reach.nodes) {
		if (Math::abs(node.y - p_point.y) < WALK_BODY_HEIGHT && Vector2(node.x - p_point.x, node.z - p_point.z).length() <= radius) {
			return true;
		}
	}
	return false;
}

bool StudioWalkCheck::reaches_box(const Reach &p_reach, const Dictionary &p_trigger) {
	const Transform3D into = item_transform(p_trigger).affine_inverse();
	const Vector3 half = get_vec3(p_trigger, "size", Vector3(1, 2, 1)).maxf(0.05) * 0.5;
	// Half a cell of slack: a doorway box can fall between two grid positions.
	const real_t slack = p_reach.cell * 0.5;
	for (const Vector3 &node : p_reach.nodes) {
		const Vector3 local = into.xform(node + Vector3(0, 0.1, 0));
		if (Math::abs(local.x) <= half.x + slack && Math::abs(local.y) <= half.y && Math::abs(local.z) <= half.z + slack) {
			return true;
		}
	}
	return false;
}

String StudioWalkCheck::door_status(const Dictionary &p_scene, const Dictionary &p_trigger) {
	if (_text(p_trigger, "kind") != "trigger_3d" || _text(p_trigger, "trigger_type") != "exit") {
		return String();
	}
	const String target_door = _text(p_trigger, "target_door");
	if (!target_door.is_empty()) {
		const Array areas = StudioDoors::list_areas();
		const int index = _find_door(areas, p_scene, target_door);
		if (index == -2) {
			return vformat("Leads to door %s in this area.", target_door);
		}
		if (index < 0) {
			return vformat("No scene or map has door %s.", target_door);
		}
		const Dictionary found = areas[index];
		return vformat("Leads to door %s in %s %s.", target_door, String(found["kind"]), String(found["id"]));
	}
	const String target_scene = _text(p_trigger, "target_scene");
	return target_scene.is_empty() ? String("This exit isn't linked yet.") : vformat("Leads to %s.", target_scene);
}

Node3D *StudioWalkCheck::build_overlay(const Dictionary &p_scene, int p_flags) {
	Node3D *overlay = memnew(Node3D);
	overlay->set_name("StudioWalkOverlay");
	Ref<SurfaceTool> tool;
	tool.instantiate();
	tool->begin(Mesh::PRIMITIVE_TRIANGLES);
	bool any = false;
	const real_t floor_height = double(p_scene.get("floor_height", 0.0));
	const Array objects = p_scene.get("objects", Array());

	if (p_flags & OVERLAY_WALKABLE) {
		Vector<WalkSolid> solids;
		collect_walk_solids(p_scene, solids);
		Reach reach;
		flood(p_scene, solids, reach);
		const real_t half = reach.cell * real_t(0.4);
		const auto tile = [&](const Vector3 &p_at, const Color &p_color) {
			const Vector3 at = p_at + Vector3(0, 0.03, 0);
			_quad(tool, at + Vector3(-half, 0, -half), at + Vector3(half, 0, -half), at + Vector3(half, 0, half), at + Vector3(-half, 0, half), p_color);
			any = true;
		};
		for (const Vector3 &node : reach.nodes) {
			tile(node, Color(0.2, 0.9, 0.35, 0.35));
		}
		for (const Vector3 &point : reach.blocked) {
			tile(point, Color(1, 0.2, 0.2, 0.35));
		}
	}
	if (p_flags & OVERLAY_BOUNDS) {
		const AABB bounds = walk_bounds(p_scene);
		const Vector3 extent = bounds.size * 0.5;
		_box_lines(tool, Transform3D(Basis(), bounds.get_center()), extent, p_scene.get("use_bounds", false).booleanize() ? Color(1, 0.85, 0.1, 0.9) : Color(1, 0.85, 0.1, 0.45));
		any = true;
	}
	Vector2 low;
	Vector2 high;
	if ((p_flags & OVERLAY_CAMERA_BOUNDS) && read_camera_bounds(p_scene, low, high)) {
		const real_t y = floor_height + real_t(0.08);
		const Vector3 corners[4] = { Vector3(low.x, y, low.y), Vector3(high.x, y, low.y), Vector3(high.x, y, high.y), Vector3(low.x, y, high.y) };
		for (int i = 0; i < 4; i++) {
			_line(tool, corners[i], corners[(i + 1) % 4], Color(0.2, 0.85, 1, 0.9), 0.1);
		}
		any = true;
	}
	Array areas;
	if (p_flags & OVERLAY_TRIGGERS) {
		areas = StudioDoors::list_areas();
	}
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = _object(objects[i]);
		const String kind = _text(object, "kind");
		if (kind == "player_spawn" && (p_flags & OVERLAY_FACING)) {
			const String facing = _text(object, "facing");
			_arrow(tool, get_vec3(object, "position"), facing.is_empty() ? String("down") : facing, facing.is_empty() ? Color(1, 1, 1, 0.45) : Color(1, 1, 1, 0.95));
			any = true;
		}
		if (kind != "trigger_3d") {
			continue;
		}
		const String type = _text(object, "trigger_type");
		const Vector3 extent = get_vec3(object, "size", Vector3(1, 2, 1)).maxf(0.05) * 0.5;
		if (p_flags & OVERLAY_TRIGGERS) {
			Color color = type == "exit" ? Color(1, 0.6, 0.1, 0.9) : (type == "area" ? Color(0.75, 0.4, 1, 0.9) : Color(0.3, 0.6, 1, 0.9));
			const String target_door = _text(object, "target_door");
			if (type == "exit" && !target_door.is_empty() && _find_door(areas, p_scene, target_door) == -1) {
				color = Color(1, 0.1, 0.1, 1); // A broken door link.
			}
			_box_lines(tool, item_transform(object), extent, color);
			any = true;
		}
		if ((p_flags & OVERLAY_FACING) && type == "exit" && !_text(object, "door_id").is_empty() && is_facing(object.get("arrival_facing", Variant()))) {
			_arrow(tool, get_vec3(object, "position") - Vector3(0, extent.y, 0), _text(object, "arrival_facing"), Color(1, 0.6, 0.1, 0.95));
			any = true;
		}
	}
	if (!any) {
		return overlay;
	}
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(StandardMaterial3D::SHADING_MODE_UNSHADED);
	material->set_transparency(StandardMaterial3D::TRANSPARENCY_ALPHA);
	material->set_cull_mode(StandardMaterial3D::CULL_DISABLED);
	material->set_flag(StandardMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	tool->set_material(material);
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	mesh->set_mesh(tool->commit());
	overlay->add_child(mesh);
	return overlay;
}
