#include "studio_terrain.h"

#include "core/math/math_funcs.h"
#include "editor/plugins/studio_material_presets.h"
#include "editor/plugins/studio_prop_builder.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/concave_polygon_shape_3d.h"
#include "scene/resources/material.h"

namespace {

double _number(const Variant &p_value, double p_default) {
	if (p_value.get_type() != Variant::INT && p_value.get_type() != Variant::FLOAT) {
		return p_default;
	}
	const double value = p_value;
	return Math::is_finite(value) ? value : p_default;
}

double _pair(const Dictionary &p_object, const char *p_key, int p_index, double p_default) {
	const Variant value = p_object.get(p_key, Variant());
	if (value.get_type() != Variant::ARRAY) {
		return p_default;
	}
	const Array pair = value;
	return p_index < pair.size() ? _number(pair[p_index], p_default) : p_default;
}

Vector3 _face_normal(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c) {
	return (p_c - p_a).cross(p_b - p_a).normalized(); // Clockwise from above faces up.
}

Ref<Material> _material(const Dictionary &p_object) {
	const Variant stored = p_object.get("material", Variant());
	const Dictionary material = stored.get_type() == Variant::DICTIONARY ? Dictionary(stored) : Dictionary();
	Ref<StandardMaterial3D> mat = StudioPropBuilder::make_standard_material(StudioMaterialPresets::resolve(material), false);
	const double scale = CLAMP(_number(p_object.get("uv_scale", Variant()), 1.0), 0.001, 1000.0);
	mat->set_uv1_scale(mat->get_uv1_scale() * real_t(scale));
	return mat;
}

int _chunks(int p_cells) {
	return (p_cells + StudioTerrain::CHUNK_CELLS - 1) / StudioTerrain::CHUNK_CELLS;
}

String _chunk_name(int p_x, int p_z) {
	return vformat("TerrainChunk%d_%d", p_x, p_z);
}

Ref<ArrayMesh> _chunk_mesh(const StudioTerrain::Grid &p_grid, int p_x, int p_z) {
	Array arrays;
	StudioTerrain::build_chunk_arrays(p_grid, p_x, p_z, arrays);
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	return mesh;
}

} // namespace

Vector3 StudioTerrain::Grid::local_vertex(int p_i, int p_j) const {
	return Vector3(-width * 0.5 + p_i * cell_x(), height(p_i, p_j), -depth * 0.5 + p_j * cell_z());
}

bool StudioTerrain::Grid::contains(double p_x, double p_z) const {
	return is_valid() && Math::abs(p_x - origin.x) <= width * 0.5 + 0.00001 && Math::abs(p_z - origin.z) <= depth * 0.5 + 0.00001;
}

bool StudioTerrain::Grid::surface(double p_x, double p_z, double &r_y, Vector3 &r_normal) const {
	if (!contains(p_x, p_z)) {
		return false;
	}
	const double gx = CLAMP((p_x - origin.x + width * 0.5) / cell_x(), 0.0, double(nx));
	const double gz = CLAMP((p_z - origin.z + depth * 0.5) / cell_z(), 0.0, double(nz));
	const int i = MIN(int(gx), nx - 1);
	const int j = MIN(int(gz), nz - 1);
	const double u = gx - i;
	const double v = gz - j;
	const double h00 = height(i, j);
	const double h11 = height(i + 1, j + 1);
	double slope_x = 0;
	double slope_z = 0;
	if (u >= v) {
		const double h10 = height(i + 1, j);
		r_y = origin.y + h00 + (h10 - h00) * u + (h11 - h10) * v;
		slope_x = (h10 - h00) / cell_x();
		slope_z = (h11 - h10) / cell_z();
	} else {
		const double h01 = height(i, j + 1);
		r_y = origin.y + h00 + (h11 - h01) * u + (h01 - h00) * v;
		slope_x = (h11 - h01) / cell_x();
		slope_z = (h01 - h00) / cell_z();
	}
	r_normal = Vector3(-slope_x, 1, -slope_z).normalized();
	return true;
}

void StudioTerrain::Grid::update_range() {
	low = heights.is_empty() ? 0.0 : heights[0];
	high = low;
	for (const double value : heights) {
		low = MIN(low, value);
		high = MAX(high, value);
	}
}

void StudioTerrain::read_layout(const Dictionary &p_object, int &r_nx, int &r_nz, double &r_width, double &r_depth) {
	r_nx = int(CLAMP(_pair(p_object, "cells", 0, 32), 1.0, double(MAX_CELLS)));
	r_nz = int(CLAMP(_pair(p_object, "cells", 1, 32), 1.0, double(MAX_CELLS)));
	r_width = CLAMP(_pair(p_object, "size", 0, 16), MAX(1.0, r_nx * MIN_CELL), MAX_SIZE);
	r_depth = CLAMP(_pair(p_object, "size", 1, 16), MAX(1.0, r_nz * MIN_CELL), MAX_SIZE);
}

StudioTerrain::Grid StudioTerrain::read_grid(const Dictionary &p_object) {
	Grid grid;
	read_layout(p_object, grid.nx, grid.nz, grid.width, grid.depth);
	const Variant position = p_object.get("position", Variant());
	if (position.get_type() == Variant::ARRAY) {
		const Array at = position;
		if (at.size() >= 3) {
			grid.origin = Vector3(_number(at[0], 0), _number(at[1], 0), _number(at[2], 0));
		}
	}
	const Variant stored = p_object.get("heights", Variant());
	const Array heights = stored.get_type() == Variant::ARRAY ? Array(stored) : Array();
	const int count = (grid.nx + 1) * (grid.nz + 1);
	grid.heights.resize(count);
	double *write = grid.heights.ptrw();
	for (int i = 0; i < count; i++) { // A short array is padded with 0, a long one cut.
		write[i] = i < heights.size() ? CLAMP(_number(heights[i], 0.0), -MAX_HEIGHT, MAX_HEIGHT) : 0.0;
	}
	grid.update_range();
	return grid;
}

void StudioTerrain::triangles_in(const Grid &p_grid, double p_min_x, double p_max_x, double p_min_z, double p_max_z, Vector<Triangle> &r_triangles) {
	if (!p_grid.is_valid()) {
		return;
	}
	const double left = p_grid.origin.x - p_grid.width * 0.5;
	const double back = p_grid.origin.z - p_grid.depth * 0.5;
	if (p_max_x < left || p_min_x > left + p_grid.width || p_max_z < back || p_min_z > back + p_grid.depth) {
		return;
	}
	const int i0 = CLAMP(int(Math::floor((p_min_x - left) / p_grid.cell_x())), 0, p_grid.nx - 1);
	const int i1 = CLAMP(int(Math::floor((p_max_x - left) / p_grid.cell_x())), 0, p_grid.nx - 1);
	const int j0 = CLAMP(int(Math::floor((p_min_z - back) / p_grid.cell_z())), 0, p_grid.nz - 1);
	const int j1 = CLAMP(int(Math::floor((p_max_z - back) / p_grid.cell_z())), 0, p_grid.nz - 1);
	for (int j = j0; j <= j1; j++) {
		for (int i = i0; i <= i1; i++) {
			const Vector3 p00 = p_grid.vertex(i, j);
			const Vector3 p10 = p_grid.vertex(i + 1, j);
			const Vector3 p11 = p_grid.vertex(i + 1, j + 1);
			const Vector3 p01 = p_grid.vertex(i, j + 1);
			r_triangles.push_back(Triangle{ p00, p10, p11, _face_normal(p00, p10, p11) });
			r_triangles.push_back(Triangle{ p00, p11, p01, _face_normal(p00, p11, p01) });
		}
	}
}

bool StudioTerrain::raycast(const Grid &p_grid, const Vector3 &p_origin, const Vector3 &p_direction, real_t &r_distance) {
	if (!p_grid.is_valid()) {
		return false;
	}
	const AABB box(p_grid.origin + Vector3(-p_grid.width * 0.5, p_grid.low, -p_grid.depth * 0.5), Vector3(p_grid.width, p_grid.high - p_grid.low, p_grid.depth));
	if (!box.grow(0.01).has_point(p_origin) && !box.grow(0.01).intersects_ray(p_origin, p_direction)) {
		return false;
	}
	Vector<Triangle> triangles;
	triangles_in(p_grid, box.position.x, box.get_end().x, box.position.z, box.get_end().z, triangles);
	bool found = false;
	for (const Triangle &triangle : triangles) {
		// Möller-Trumbore, either side.
		const Vector3 e1 = triangle.b - triangle.a;
		const Vector3 e2 = triangle.c - triangle.a;
		const Vector3 p = p_direction.cross(e2);
		const real_t det = e1.dot(p);
		if (Math::abs(det) < real_t(0.0000001)) {
			continue;
		}
		const Vector3 s = p_origin - triangle.a;
		const real_t u = s.dot(p) / det;
		const Vector3 q = s.cross(e1);
		const real_t v = p_direction.dot(q) / det;
		if (u < real_t(-0.0001) || v < real_t(-0.0001) || u + v > real_t(1.0001)) {
			continue;
		}
		const real_t distance = e2.dot(q) / det;
		if (distance > 0 && (!found || distance < r_distance)) {
			found = true;
			r_distance = distance;
		}
	}
	return found;
}

int64_t StudioTerrain::mesh_digest(const Grid &p_grid) {
	Vector<Triangle> triangles;
	triangles_in(p_grid, p_grid.origin.x - p_grid.width, p_grid.origin.x + p_grid.width, p_grid.origin.z - p_grid.depth, p_grid.origin.z + p_grid.depth, triangles);
	int64_t digest = 17;
	for (const Triangle &triangle : triangles) {
		for (const Vector3 &point : { triangle.a, triangle.b, triangle.c }) {
			for (int axis = 0; axis < 3; axis++) {
				digest = (digest * 31 + int64_t(Math::round(double(point[axis]) * 1000.0))) & 0x7fffffff;
			}
		}
	}
	return digest;
}

void StudioTerrain::slope_stats(const Grid &p_grid, double p_limit_degrees, double &r_max_degrees, double &r_steep_share) {
	Vector<Triangle> triangles;
	triangles_in(p_grid, p_grid.origin.x - p_grid.width, p_grid.origin.x + p_grid.width, p_grid.origin.z - p_grid.depth, p_grid.origin.z + p_grid.depth, triangles);
	r_max_degrees = 0;
	int steep = 0;
	for (const Triangle &triangle : triangles) {
		const double degrees = Math::rad_to_deg(Math::acos(CLAMP(double(triangle.normal.y), -1.0, 1.0)));
		r_max_degrees = MAX(r_max_degrees, degrees);
		steep += degrees > p_limit_degrees ? 1 : 0;
	}
	r_steep_share = triangles.is_empty() ? 0.0 : double(steep) / triangles.size();
}

void StudioTerrain::build_chunk_arrays(const Grid &p_grid, int p_chunk_x, int p_chunk_z, Array &r_arrays) {
	const int first_i = p_chunk_x * CHUNK_CELLS;
	const int first_j = p_chunk_z * CHUNK_CELLS;
	const int cells_x = MIN(CHUNK_CELLS, p_grid.nx - first_i);
	const int cells_z = MIN(CHUNK_CELLS, p_grid.nz - first_j);
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedFloat32Array tangents;
	PackedVector2Array uvs;
	PackedInt32Array indices;
	for (int j = first_j; j <= first_j + cells_z; j++) {
		for (int i = first_i; i <= first_i + cells_x; i++) {
			const Vector3 point = p_grid.local_vertex(i, j);
			// Central differences over the whole grid, so chunks join without a seam.
			const int left = MAX(i - 1, 0), right = MIN(i + 1, p_grid.nx);
			const int back = MAX(j - 1, 0), front = MIN(j + 1, p_grid.nz);
			const double slope_x = (p_grid.height(right, j) - p_grid.height(left, j)) / ((right - left) * p_grid.cell_x());
			const double slope_z = (p_grid.height(i, front) - p_grid.height(i, back)) / ((front - back) * p_grid.cell_z());
			vertices.push_back(point);
			normals.push_back(Vector3(-slope_x, 1, -slope_z).normalized());
			const Vector3 tangent = Vector3(1, slope_x, 0).normalized();
			tangents.push_back(tangent.x);
			tangents.push_back(tangent.y);
			tangents.push_back(tangent.z);
			tangents.push_back(1);
			uvs.push_back(Vector2(point.x + p_grid.origin.x, point.z + p_grid.origin.z));
		}
	}
	const int row = cells_x + 1;
	for (int j = 0; j < cells_z; j++) {
		for (int i = 0; i < cells_x; i++) {
			const int p00 = j * row + i;
			const int p10 = p00 + 1;
			const int p01 = p00 + row;
			const int p11 = p01 + 1;
			for (const int index : { p00, p10, p11, p00, p11, p01 }) {
				indices.push_back(index);
			}
		}
	}
	r_arrays.resize(Mesh::ARRAY_MAX);
	r_arrays[Mesh::ARRAY_VERTEX] = vertices;
	r_arrays[Mesh::ARRAY_NORMAL] = normals;
	r_arrays[Mesh::ARRAY_TANGENT] = tangents;
	r_arrays[Mesh::ARRAY_TEX_UV] = uvs;
	r_arrays[Mesh::ARRAY_INDEX] = indices;
}

void StudioTerrain::build(Node3D *p_holder, const Dictionary &p_object, bool p_body) {
	const Grid grid = read_grid(p_object);
	const Ref<Material> material = _material(p_object);
	const bool shadow = p_object.get("cast_shadow", true).booleanize();
	for (int z = 0; z < _chunks(grid.nz); z++) {
		for (int x = 0; x < _chunks(grid.nx); x++) {
			MeshInstance3D *chunk = memnew(MeshInstance3D);
			chunk->set_name(_chunk_name(x, z));
			chunk->set_mesh(_chunk_mesh(grid, x, z));
			chunk->set_material_override(material);
			chunk->set_cast_shadows_setting(shadow ? GeometryInstance3D::SHADOW_CASTING_SETTING_ON : GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			p_holder->add_child(chunk);
		}
	}
	if (p_body && p_object.get("has_collision", true).booleanize()) {
		Vector<Triangle> triangles;
		triangles_in(grid, grid.origin.x - grid.width, grid.origin.x + grid.width, grid.origin.z - grid.depth, grid.origin.z + grid.depth, triangles);
		PackedVector3Array faces;
		for (const Triangle &triangle : triangles) {
			faces.push_back(triangle.a - grid.origin); // The holder stands at the origin.
			faces.push_back(triangle.b - grid.origin);
			faces.push_back(triangle.c - grid.origin);
		}
		Ref<ConcavePolygonShape3D> shape;
		shape.instantiate();
		shape->set_faces(faces);
		CollisionShape3D *collision = memnew(CollisionShape3D);
		collision->set_shape(shape);
		StaticBody3D *body = memnew(StaticBody3D);
		body->set_name("TerrainBody");
		body->add_child(collision);
		p_holder->add_child(body);
	}
}

void StudioTerrain::update_chunks(Node3D *p_holder, const Grid &p_grid, const Rect2i &p_vertices) {
	if (!p_holder || !p_vertices.has_area()) {
		return;
	}
	// One vertex further on each side: its normal depends on the changed heights.
	const int i0 = MAX(p_vertices.position.x - 1, 0), i1 = MIN(p_vertices.get_end().x, p_grid.nx);
	const int j0 = MAX(p_vertices.position.y - 1, 0), j1 = MIN(p_vertices.get_end().y, p_grid.nz);
	for (int z = MAX(j0 - 1, 0) / CHUNK_CELLS; z <= MIN(j1, p_grid.nz - 1) / CHUNK_CELLS; z++) {
		for (int x = MAX(i0 - 1, 0) / CHUNK_CELLS; x <= MIN(i1, p_grid.nx - 1) / CHUNK_CELLS; x++) {
			MeshInstance3D *chunk = Object::cast_to<MeshInstance3D>(p_holder->get_node_or_null(NodePath(_chunk_name(x, z))));
			if (chunk) {
				chunk->set_mesh(_chunk_mesh(p_grid, x, z));
			}
		}
	}
}

Vector<Rect2> StudioTerrain::floor_holes(const Dictionary &p_scene) {
	Vector<Rect2> holes;
	const Array objects = p_scene.get("objects", Array());
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		if (String(object.get("kind", "")) != "terrain_3d" || !object.get("has_collision", true).booleanize()) {
			continue;
		}
		const Grid grid = read_grid(object);
		holes.push_back(Rect2(grid.origin.x - grid.width * 0.5, grid.origin.z - grid.depth * 0.5, grid.width, grid.depth));
	}
	return holes;
}

Vector<Rect2> StudioTerrain::floor_pieces(const Rect2 &p_outer, const Vector<Rect2> &p_holes) {
	Vector<Rect2> pieces;
	pieces.push_back(p_outer);
	for (const Rect2 &hole : p_holes) {
		Vector<Rect2> next;
		for (const Rect2 &piece : pieces) {
			const Rect2 cut = piece.intersection(hole);
			if (!cut.has_area()) {
				next.push_back(piece);
				continue;
			}
			const Vector2 low = piece.position, high = piece.get_end();
			const Vector2 cut_low = cut.position, cut_high = cut.get_end();
			const Rect2 sides[4] = {
				Rect2(low.x, low.y, high.x - low.x, cut_low.y - low.y),
				Rect2(low.x, cut_high.y, high.x - low.x, high.y - cut_high.y),
				Rect2(low.x, cut_low.y, cut_low.x - low.x, cut_high.y - cut_low.y),
				Rect2(cut_high.x, cut_low.y, high.x - cut_high.x, cut_high.y - cut_low.y),
			};
			for (const Rect2 &side : sides) {
				if (side.size.x > 0.0001 && side.size.y > 0.0001) {
					next.push_back(side);
				}
			}
		}
		pieces = next;
	}
	return pieces;
}

void StudioTerrain::cut_ground_holes(MeshInstance3D *p_ground, const Vector<Rect2> &p_holes) {
	if (!p_ground || p_holes.is_empty() || p_ground->get_mesh().is_null()) {
		return;
	}
	const Array source = p_ground->get_mesh()->surface_get_arrays(0);
	const PackedVector3Array corners = source[Mesh::ARRAY_VERTEX];
	const PackedVector2Array corner_uvs = source[Mesh::ARRAY_TEX_UV];
	if (corners.is_empty() || corners.size() != corner_uvs.size()) {
		return;
	}
	int low = 0, high = 0;
	for (int i = 1; i < corners.size(); i++) {
		if (corners[i].x <= corners[low].x && corners[i].z <= corners[low].z) {
			low = i;
		}
		if (corners[i].x >= corners[high].x && corners[i].z >= corners[high].z) {
			high = i;
		}
	}
	const Vector2 from(corners[low].x, corners[low].z);
	const Vector2 extent = Vector2(corners[high].x, corners[high].z) - from;
	const Vector2 uv_from = corner_uvs[low];
	const Vector2 uv_extent = corner_uvs[high] - uv_from;
	const real_t y = corners[low].y;
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedVector2Array uvs;
	for (const Rect2 &piece : floor_pieces(Rect2(from, extent), p_holes)) {
		const Vector2 a = piece.position, c = piece.get_end();
		const Vector2 quad[6] = { a, Vector2(c.x, a.y), c, a, c, Vector2(a.x, c.y) };
		for (const Vector2 &point : quad) {
			vertices.push_back(Vector3(point.x, y, point.y));
			normals.push_back(Vector3(0, 1, 0));
			uvs.push_back(uv_from + (point - from) / extent * uv_extent);
		}
	}
	if (vertices.is_empty()) {
		p_ground->set_visible(false);
		return;
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	p_ground->set_mesh(mesh);
}

StaticBody3D *StudioTerrain::make_holed_physics_floor(real_t p_y, const Vector<Rect2> &p_holes) {
	StaticBody3D *floor = memnew(StaticBody3D);
	floor->set_name("PhysicsFloor");
	for (const Rect2 &piece : floor_pieces(Rect2(-2000, -2000, 4000, 4000), p_holes)) {
		Ref<BoxShape3D> box;
		box.instantiate();
		box->set_size(Vector3(piece.size.x, 1, piece.size.y));
		CollisionShape3D *shape = memnew(CollisionShape3D);
		shape->set_shape(box);
		shape->set_position(Vector3(piece.get_center().x, p_y - real_t(0.5), piece.get_center().y));
		floor->add_child(shape);
	}
	return floor;
}

Rect2i StudioTerrain::apply_brush(Grid &r_grid, BrushMode p_mode, double p_x, double p_z, double p_radius, double p_amount, double p_target) {
	if (!r_grid.is_valid() || p_radius <= 0 || p_amount <= 0) {
		return Rect2i();
	}
	const double left = r_grid.origin.x - r_grid.width * 0.5;
	const double back = r_grid.origin.z - r_grid.depth * 0.5;
	const int i0 = MAX(int(Math::ceil((p_x - p_radius - left) / r_grid.cell_x())), 0);
	const int i1 = MIN(int(Math::floor((p_x + p_radius - left) / r_grid.cell_x())), r_grid.nx);
	const int j0 = MAX(int(Math::ceil((p_z - p_radius - back) / r_grid.cell_z())), 0);
	const int j1 = MIN(int(Math::floor((p_z + p_radius - back) / r_grid.cell_z())), r_grid.nz);
	const Vector<double> before = r_grid.heights; // Smooth reads the heights as they were.
	double *write = r_grid.heights.ptrw();
	const int row = r_grid.nx + 1;
	Rect2i changed;
	for (int j = j0; j <= j1; j++) {
		for (int i = i0; i <= i1; i++) {
			const double dx = left + i * r_grid.cell_x() - p_x;
			const double dz = back + j * r_grid.cell_z() - p_z;
			const double t = Math::sqrt(dx * dx + dz * dz) / p_radius;
			if (t >= 1.0) {
				continue;
			}
			const double weight = 1.0 - t * t * (3.0 - 2.0 * t); // Smoothstep falloff.
			const int at = j * row + i;
			const double old = before[at];
			double value = old;
			if (p_mode == BRUSH_RAISE) {
				value = old + p_amount * weight;
			} else if (p_mode == BRUSH_LOWER) {
				value = old - p_amount * weight;
			} else if (p_mode == BRUSH_SMOOTH) {
				const double average = (before[j * row + MAX(i - 1, 0)] + before[j * row + MIN(i + 1, r_grid.nx)] + before[MAX(j - 1, 0) * row + i] + before[MIN(j + 1, r_grid.nz) * row + i]) / 4.0;
				value = Math::lerp(old, average, MIN(p_amount * weight, 1.0));
			} else {
				value = Math::lerp(old, p_target, MIN(p_amount * weight, 1.0));
			}
			value = CLAMP(Math::snapped(value, HEIGHT_STEP), -MAX_HEIGHT, MAX_HEIGHT);
			if (Math::abs(value - old) < HEIGHT_STEP * 0.5) {
				continue;
			}
			write[at] = value;
			changed = changed.has_area() ? changed.expand(Vector2i(i, j)).expand(Vector2i(i + 1, j + 1)) : Rect2i(i, j, 1, 1);
		}
	}
	if (changed.has_area()) {
		r_grid.update_range();
	}
	return changed;
}

Array StudioTerrain::heights_to_array(const Vector<double> &p_heights) {
	Array out;
	out.resize(p_heights.size());
	for (int i = 0; i < p_heights.size(); i++) {
		out[i] = Math::snapped(p_heights[i], HEIGHT_STEP);
	}
	return out;
}
