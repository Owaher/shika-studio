#include "studio_prop_shapes.h"

#include "core/io/json.h"
#include "core/math/geometry_2d.h"
#include "core/math/math_funcs.h"
#include "core/templates/hash_map.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/convex_polygon_shape_3d.h"
#include "scene/resources/3d/cylinder_shape_3d.h"
#include "scene/resources/curve.h"
#include "scene/resources/surface_tool.h"

// Keep this file and runtime/core/prop_shapes.gd in step: same parameters, formulas and vertex order
// (runtime/tests/ai_geometry_test.gd compares them number by number).

namespace {

constexpr double BEVEL_MIN = 0.0005;
constexpr int CACHE_LIMIT = 128;
constexpr int RAIL_MAX_SPANS = 31;
constexpr int RAIL_MAX_BALUSTERS = 128;
constexpr int PATH_MAX_POINTS = 64;
constexpr int PATH_MAX_SEGMENTS = 255; // 256 samples.
constexpr int PATH_MAX_PIECES = 32;
constexpr int PATH_MAX_PROFILE = 16;
// Besides these scalars a path has "points", "profile_size" and "profile_points" (see params()).
const StudioPropShapes::Spec PATH_SPECS[] = {
	{ "profile", StudioPropShapes::PARAM_ENUM, 0, 0, 0, "circle,rect,l_molding,custom" },
	{ "profile_sides", StudioPropShapes::PARAM_INT, 8, 3, 16, nullptr },
	{ "sample_length", StudioPropShapes::PARAM_FLOAT, 0.2, 0.02, 5.0, nullptr },
	{ "closed", StudioPropShapes::PARAM_BOOL, 0, 0, 1, nullptr },
	{ "caps", StudioPropShapes::PARAM_BOOL, 1, 0, 1, nullptr },
	{ "collision", StudioPropShapes::PARAM_ENUM, 0, 0, 0, "pieces,none" },
	{ "flip_profile", StudioPropShapes::PARAM_BOOL, 0, 0, 1, nullptr },
};

const StudioPropShapes::Spec BOX_SPECS[] = {
	{ "bevel", StudioPropShapes::PARAM_FLOAT, 0.0, 0.0, 10.0, nullptr },
	{ "bevel_segments", StudioPropShapes::PARAM_INT, 1, 1, 4, nullptr },
};
const StudioPropShapes::Spec FRAME_SPECS[] = {
	{ "border", StudioPropShapes::PARAM_FLOAT, 0.1, 0.005, 10.0, nullptr },
	{ "sill", StudioPropShapes::PARAM_BOOL, 1, 0, 1, nullptr },
	{ "panel", StudioPropShapes::PARAM_FLOAT, 0.0, 0.0, 10.0, nullptr },
};
const StudioPropShapes::Spec TUBE_SPECS[] = {
	{ "wall", StudioPropShapes::PARAM_FLOAT, 0.05, 0.005, 10.0, nullptr },
	{ "sides", StudioPropShapes::PARAM_INT, 16, 6, 32, nullptr },
	{ "collision", StudioPropShapes::PARAM_ENUM, 0, 0, 0, "solid,shell" },
};
const StudioPropShapes::Spec ELBOW_SPECS[] = {
	{ "wall", StudioPropShapes::PARAM_FLOAT, 0.05, 0.005, 10.0, nullptr },
	{ "bend_deg", StudioPropShapes::PARAM_FLOAT, 90.0, 15.0, 180.0, nullptr },
	{ "sides", StudioPropShapes::PARAM_INT, 16, 6, 24, nullptr },
	{ "segments", StudioPropShapes::PARAM_INT, 8, 4, 24, nullptr },
	{ "collision", StudioPropShapes::PARAM_ENUM, 0, 0, 0, "solid,shell" },
};
const StudioPropShapes::Spec ARCH_SPECS[] = {
	{ "thickness", StudioPropShapes::PARAM_FLOAT, 0.2, 0.005, 10.0, nullptr },
	{ "rise", StudioPropShapes::PARAM_FLOAT, 0.0, 0.0, 100.0, nullptr },
	{ "segments", StudioPropShapes::PARAM_INT, 16, 4, 32, nullptr },
};
const StudioPropShapes::Spec STAIRS_SPECS[] = {
	{ "steps", StudioPropShapes::PARAM_INT, 8, 1, 64, nullptr },
	{ "style", StudioPropShapes::PARAM_ENUM, 0, 0, 0, "solid,open" },
	{ "collision", StudioPropShapes::PARAM_ENUM, 0, 0, 0, "auto,ramp,steps" },
};
const StudioPropShapes::Spec RAILING_SPECS[] = {
	{ "post_spacing", StudioPropShapes::PARAM_FLOAT, 1.0, 0.1, 100.0, nullptr },
	{ "rails", StudioPropShapes::PARAM_INT, 2, 1, 6, nullptr },
	{ "rail_size", StudioPropShapes::PARAM_FLOAT, 0.06, 0.005, 1.0, nullptr },
	{ "baluster_spacing", StudioPropShapes::PARAM_FLOAT, 0.15, 0.0, 10.0, nullptr },
	{ "baluster_size", StudioPropShapes::PARAM_FLOAT, 0.025, 0.005, 1.0, nullptr },
};

double _number(const Variant &p_value, double p_default) {
	return (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) ? double(p_value) : p_default;
}

Variant _default_value(const StudioPropShapes::Spec &p_spec) {
	switch (p_spec.type) {
		case StudioPropShapes::PARAM_BOOL:
			return p_spec.def != 0;
		case StudioPropShapes::PARAM_ENUM:
			return String(p_spec.options).get_slice(",", 0);
		case StudioPropShapes::PARAM_INT:
			return int(p_spec.def);
		default:
			return p_spec.def;
	}
}

Variant _clamp_value(const StudioPropShapes::Spec &p_spec, const Variant &p_value) {
	switch (p_spec.type) {
		case StudioPropShapes::PARAM_BOOL:
			return p_value.get_type() == Variant::BOOL ? p_value : _default_value(p_spec);
		case StudioPropShapes::PARAM_ENUM:
			if (p_value.get_type() == Variant::STRING && String(p_spec.options).split(",").has(String(p_value))) {
				return p_value;
			}
			return _default_value(p_spec);
		default:
			break;
	}
	if (p_value.get_type() != Variant::INT && p_value.get_type() != Variant::FLOAT) {
		return _default_value(p_spec);
	}
	if (p_spec.type == StudioPropShapes::PARAM_INT) {
		return int(CLAMP(Math::round(double(p_value)), p_spec.min, p_spec.max));
	}
	return Math::snapped(CLAMP(double(p_value), p_spec.min, p_spec.max), 0.0001);
}

// ---------------------------------------------------------------------------------------------
// Mesh accumulation.

struct Surface {
	Vector<Vector3> vertices;
	Vector<Vector3> normals;
	Vector<Vector2> uvs;
};

Vector2 _planar_uv(const Vector3 &p_vertex, const Vector3 &p_normal) {
	const int drop = p_normal.abs().max_axis_index();
	const real_t sign = p_normal[drop] > 0 ? 1.0 : -1.0;
	if (drop == 0) {
		return Vector2(-sign * p_vertex.z, -p_vertex.y);
	}
	if (drop == 1) {
		return Vector2(p_vertex.x, sign * p_vertex.z);
	}
	return Vector2(sign * p_vertex.x, -p_vertex.y);
}

// One triangle, wound to face its normals. Zero-area ones are dropped (tangents can't be made for them).
void _tri(Surface &r_surface, const Vector3 (&p_v)[3], const Vector3 (&p_n)[3], const Vector2 (&p_uv)[3]) {
	const Vector3 cross = (p_v[2] - p_v[0]).cross(p_v[1] - p_v[0]);
	if (double(cross.length_squared()) < 1e-14) {
		return;
	}
	int order[3] = { 0, 1, 2 };
	if (cross.dot(p_n[0] + p_n[1] + p_n[2]) < 0) {
		order[1] = 2;
		order[2] = 1;
	}
	for (const int k : order) {
		r_surface.vertices.push_back(p_v[k]);
		r_surface.normals.push_back(p_n[k]);
		r_surface.uvs.push_back(p_uv[k]);
	}
}

// A flat convex polygon with metre UVs projected along its normal.
void _flat(Surface &r_surface, const Vector<Vector3> &p_points, const Vector3 &p_normal) {
	const Vector3 n = p_normal.normalized();
	for (int i = 1; i + 1 < p_points.size(); i++) {
		const Vector3 v[3] = { p_points[0], p_points[i], p_points[i + 1] };
		const Vector3 normals[3] = { n, n, n };
		const Vector2 uvs[3] = { _planar_uv(v[0], n), _planar_uv(v[1], n), _planar_uv(v[2], n) };
		_tri(r_surface, v, normals, uvs);
	}
}

// A quad a-b-c-d with a normal and UV per corner.
void _quad(Surface &r_surface, const Vector3 (&p_v)[4], const Vector3 (&p_n)[4], const Vector2 (&p_uv)[4]) {
	const Vector3 v0[3] = { p_v[0], p_v[1], p_v[2] };
	const Vector3 n0[3] = { p_n[0], p_n[1], p_n[2] };
	const Vector2 uv0[3] = { p_uv[0], p_uv[1], p_uv[2] };
	_tri(r_surface, v0, n0, uv0);
	const Vector3 v1[3] = { p_v[0], p_v[2], p_v[3] };
	const Vector3 n1[3] = { p_n[0], p_n[2], p_n[3] };
	const Vector2 uv1[3] = { p_uv[0], p_uv[2], p_uv[3] };
	_tri(r_surface, v1, n1, uv1);
}

// ---------------------------------------------------------------------------------------------
// Solids shared by meshes and pieces.

Vector<Vector3> _dedupe(const Vector<Vector3> &p_points) {
	Vector<Vector3> out;
	for (const Vector3 &p : p_points) {
		if (out.is_empty() || !p.is_equal_approx(out[out.size() - 1])) {
			out.push_back(p);
		}
	}
	if (out.size() > 1 && out[0].is_equal_approx(out[out.size() - 1])) {
		out.resize(out.size() - 1);
	}
	return out;
}

// The faces of the solid between two matching convex rings.
Vector<Vector<Vector3>> _prism_faces(const Vector<Vector3> &p_a, const Vector<Vector3> &p_b) {
	Vector<Vector<Vector3>> faces;
	faces.push_back(p_a);
	faces.push_back(p_b);
	for (int i = 0; i < p_a.size(); i++) {
		const int j = (i + 1) % p_a.size();
		faces.push_back({ p_a[i], p_a[j], p_b[j], p_b[i] });
	}
	return faces;
}

void _draw_faces(Surface &r_surface, const Vector<Vector<Vector3>> &p_faces) {
	Vector3 center;
	int count = 0;
	for (const Vector<Vector3> &face : p_faces) {
		for (const Vector3 &p : face) {
			center += p;
			count++;
		}
	}
	center /= real_t(MAX(count, 1));
	for (const Vector<Vector3> &face : p_faces) {
		const Vector<Vector3> points = _dedupe(face);
		if (points.size() < 3) {
			continue;
		}
		Vector3 normal;
		Vector3 middle;
		for (int i = 0; i < points.size(); i++) {
			normal += points[i].cross(points[(i + 1) % points.size()]);
			middle += points[i];
		}
		middle /= real_t(points.size());
		if (double(normal.length_squared()) < 1e-14) {
			continue;
		}
		if (normal.dot(middle - center) < 0) {
			normal = -normal;
		}
		_flat(r_surface, points, normal);
	}
}

// A drawn box with flat faces.
void _draw_box(Surface &r_surface, const Vector3 &p_center, const Vector3 &p_size) {
	const Vector3 h = p_size * 0.5;
	const int corners[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
	for (int axis = 0; axis < 3; axis++) {
		for (const int side : { -1, 1 }) {
			const int b = (axis + 1) % 3;
			const int c = (axis + 2) % 3;
			Vector3 normal;
			normal[axis] = side;
			Vector<Vector3> points;
			for (const int(&corner)[2] : corners) {
				Vector3 v;
				v[axis] = side * h[axis];
				v[b] = corner[0] * h[b];
				v[c] = corner[1] * h[c];
				points.push_back(p_center + v);
			}
			_flat(r_surface, points, normal);
		}
	}
}

StudioPropShapes::Piece _box_piece(const Vector3 &p_center, const Vector3 &p_size) {
	StudioPropShapes::Piece piece;
	piece.type = StudioPropShapes::Piece::BOX;
	piece.center = p_center;
	piece.size = p_size;
	return piece;
}

StudioPropShapes::Piece _range_box(const Vector3 &p_low, const Vector3 &p_high) {
	return _box_piece((p_low + p_high) * 0.5, p_high - p_low);
}

StudioPropShapes::Piece _hull_piece(const Vector<Vector3> &p_a, const Vector<Vector3> &p_b) {
	StudioPropShapes::Piece piece;
	piece.type = StudioPropShapes::Piece::HULL;
	piece.faces = _prism_faces(p_a, p_b);
	return piece;
}

// ---------------------------------------------------------------------------------------------
// Beveled box: six surfaces in get_faces("box") order, each with its flat and half of every adjoining edge.

struct BevelFace {
	int a = 0;
	int b = 1;
	int c = 2;
	real_t sa = 1;
	Vector3 at(real_t p_va, real_t p_vb, real_t p_vc) const {
		Vector3 v;
		v[a] = p_va;
		v[b] = p_vb;
		v[c] = p_vc;
		return v;
	}
};

struct Sample {
	real_t side = 1;
	double tangent = 0; // tan of the angle round the edge, 0 to 45 degrees.
};

void _beveled_box(const Vector3 &p_size, real_t p_bevel, int p_segments, Vector<Surface> &r_surfaces) {
	const Vector3 h = p_size * 0.5;
	const Vector3 inner = h - Vector3(p_bevel, p_bevel, p_bevel);
	const int box_faces[6][2] = { { 1, 1 }, { 1, -1 }, { 2, -1 }, { 2, 1 }, { 0, -1 }, { 0, 1 } };
	for (const int(&face)[2] : box_faces) {
		BevelFace f;
		f.a = face[0];
		f.b = (f.a + 1) % 3;
		f.c = (f.a + 2) % 3;
		f.sa = face[1];
		Surface surface;
		Vector3 axis;
		axis[f.a] = f.sa;
		if (p_segments == 1) { // A crisp chamfer: flat normals everywhere.
			_flat(surface, { f.at(f.sa * h[f.a], -inner[f.b], -inner[f.c]), f.at(f.sa * h[f.a], inner[f.b], -inner[f.c]), f.at(f.sa * h[f.a], inner[f.b], inner[f.c]), f.at(f.sa * h[f.a], -inner[f.b], inner[f.c]) }, axis);
			const int tangents[2] = { f.b, f.c };
			const real_t corners[4][2] = { { 0.0, -1.0 }, { 0.0, 1.0 }, { 0.5, 1.0 }, { 0.5, -1.0 } };
			for (const int t : tangents) {
				const int o = t == f.b ? f.c : f.b;
				for (const real_t st : { real_t(-1), real_t(1) }) {
					Vector<Vector3> quad;
					for (const real_t(&corner)[2] : corners) {
						Vector3 v;
						v[f.a] = f.sa * (h[f.a] - p_bevel * corner[0]);
						v[t] = st * (inner[t] + p_bevel * corner[0]);
						v[o] = corner[1] * inner[o];
						quad.push_back(v);
					}
					Vector3 normal = axis;
					normal[t] = st;
					_flat(surface, quad, normal);
				}
			}
			for (const real_t sb : { real_t(-1), real_t(1) }) {
				for (const real_t sc : { real_t(-1), real_t(1) }) {
					const Vector3 pa = f.at(f.sa * h[f.a], sb * inner[f.b], sc * inner[f.c]);
					const Vector3 pb = f.at(f.sa * inner[f.a], sb * h[f.b], sc * inner[f.c]);
					const Vector3 pc = f.at(f.sa * inner[f.a], sb * inner[f.b], sc * h[f.c]);
					const Vector3 normal = f.at(f.sa, sb, sc);
					_flat(surface, { pa, (pa + pb) * 0.5, (pa + pb + pc) / 3.0, (pa + pc) * 0.5 }, normal);
				}
			}
		} else { // Smooth across the round only: the flat's corners all keep the face normal.
			Vector<Sample> samples;
			for (int j = p_segments; j >= 0; j--) {
				samples.push_back({ -1, Math::tan(Math::PI / 4.0 * j / p_segments) });
			}
			for (int j = 0; j <= p_segments; j++) {
				samples.push_back({ 1, Math::tan(Math::PI / 4.0 * j / p_segments) });
			}
			const auto vertex = [&](const Sample &p_u, const Sample &p_v, Vector3 &r_pos, Vector3 &r_normal, Vector2 &r_uv) {
				const Vector3 base = f.at(f.sa * inner[f.a], p_u.side * inner[f.b], p_v.side * inner[f.c]);
				r_normal = f.at(f.sa, p_u.side * p_u.tangent, p_v.side * p_v.tangent).normalized();
				r_pos = base + r_normal * p_bevel;
				r_uv = _planar_uv(r_pos, axis);
			};
			for (int i = 0; i < samples.size() - 1; i++) {
				for (int k = 0; k < samples.size() - 1; k++) {
					Vector3 v[4];
					Vector3 n[4];
					Vector2 uv[4];
					vertex(samples[i], samples[k], v[0], n[0], uv[0]);
					vertex(samples[i + 1], samples[k], v[1], n[1], uv[1]);
					vertex(samples[i + 1], samples[k + 1], v[2], n[2], uv[2]);
					vertex(samples[i], samples[k + 1], v[3], n[3], uv[3]);
					_quad(surface, v, n, uv);
				}
			}
		}
		r_surfaces.push_back(surface);
	}
}

// ---------------------------------------------------------------------------------------------
// Shapes. Each fills a surface (drawn) and pieces (solid).

void _frame(const Vector3 &p_size, const Dictionary &p, Surface &s, Vector<StudioPropShapes::Piece> &r_pieces) {
	const Vector3 h = p_size * 0.5;
	const real_t border = MIN(double(p["border"]), MIN(p_size.x, p_size.y) * 0.45);
	const bool sill = p["sill"];
	Vector<StudioPropShapes::Piece> boxes;
	boxes.push_back(_range_box(Vector3(-h.x, -h.y, -h.z), Vector3(-h.x + border, h.y, h.z)));
	boxes.push_back(_range_box(Vector3(h.x - border, -h.y, -h.z), Vector3(h.x, h.y, h.z)));
	boxes.push_back(_range_box(Vector3(-h.x + border, h.y - border, -h.z), Vector3(h.x - border, h.y, h.z)));
	if (sill) {
		boxes.push_back(_range_box(Vector3(-h.x + border, -h.y, -h.z), Vector3(h.x - border, -h.y + border, h.z)));
	}
	const real_t panel = MIN(double(p["panel"]), double(p_size.z));
	if (panel > 0.0005) { // Flush with the back face (+Z).
		boxes.push_back(_range_box(Vector3(-h.x + border, -h.y + (sill ? border : real_t(0)), h.z - panel), Vector3(h.x - border, h.y - border, h.z)));
	}
	for (const StudioPropShapes::Piece &box : boxes) {
		_draw_box(s, box.center, box.size);
		r_pieces.push_back(box);
	}
}

Vector3 _ring_point(double p_angle, double p_radius, double p_y) {
	return Vector3(Math::cos(p_angle) * p_radius, p_y, Math::sin(p_angle) * p_radius);
}

void _tube(const Vector3 &p_size, const Dictionary &p, Surface &s, Vector<StudioPropShapes::Piece> &r_pieces) {
	const double half = p_size.y * 0.5;
	const double outer = p_size.x * 0.5;
	const double inner = outer - double(p["wall"]);
	const bool solid = inner <= 0.0005;
	const int sides = p["sides"];
	for (int i = 0; i < sides; i++) {
		const double a0 = Math::TAU * i / sides;
		const double a1 = Math::TAU * (i + 1) / sides;
		const Vector3 n0 = _ring_point(a0, 1.0, 0.0);
		const Vector3 n1 = _ring_point(a1, 1.0, 0.0);
		{
			const Vector3 v[4] = { _ring_point(a0, outer, -half), _ring_point(a1, outer, -half), _ring_point(a1, outer, half), _ring_point(a0, outer, half) };
			const Vector3 n[4] = { n0, n1, n1, n0 };
			const Vector2 uv[4] = { Vector2(a0 * outer, half), Vector2(a1 * outer, half), Vector2(a1 * outer, -half), Vector2(a0 * outer, -half) };
			_quad(s, v, n, uv);
		}
		if (!solid) {
			const Vector3 v[4] = { _ring_point(a0, inner, -half), _ring_point(a1, inner, -half), _ring_point(a1, inner, half), _ring_point(a0, inner, half) };
			const Vector3 n[4] = { -n0, -n1, -n1, -n0 };
			const Vector2 uv[4] = { Vector2(a0 * inner, half), Vector2(a1 * inner, half), Vector2(a1 * inner, -half), Vector2(a0 * inner, -half) };
			_quad(s, v, n, uv);
		}
		for (const double y : { -half, half }) {
			const Vector3 up(0, SIGN(y), 0);
			if (solid) {
				_flat(s, { Vector3(0, y, 0), _ring_point(a0, outer, y), _ring_point(a1, outer, y) }, up);
			} else {
				_flat(s, { _ring_point(a0, outer, y), _ring_point(a1, outer, y), _ring_point(a1, inner, y), _ring_point(a0, inner, y) }, up);
			}
		}
	}
	if (solid || String(p["collision"]) == "solid") {
		StudioPropShapes::Piece cylinder = _box_piece(Vector3(), Vector3(p_size.x, p_size.y, p_size.x));
		cylinder.type = StudioPropShapes::Piece::CYLINDER;
		r_pieces.push_back(cylinder);
		return;
	}
	const int count = MIN(sides, 12);
	for (int j = 0; j < count; j++) {
		const double a0 = Math::TAU * j / count;
		const double a1 = Math::TAU * (j + 1) / count;
		r_pieces.push_back(_hull_piece(
				{ _ring_point(a0, outer, -half), _ring_point(a1, outer, -half), _ring_point(a1, inner, -half), _ring_point(a0, inner, -half) },
				{ _ring_point(a0, outer, half), _ring_point(a1, outer, half), _ring_point(a1, inner, half), _ring_point(a0, inner, half) }));
	}
}

// The elbow's centerline is a quarter (or bend_deg) of an ellipse in the XZ plane: it starts at the -Z face
// heading +Z and turns toward +X. Its radii are solved so the swept pipe fills the scale box exactly.
struct ElbowPath {
	double radius = 0;
	double bend = 0;
	double rx = 0;
	double rz = 0;
	double start_x = 0;
	double start_z = 0;
};

ElbowPath _elbow_path(const Vector3 &p_size, double p_bend_deg) {
	const double radius = MIN(p_size.y * 0.5, MIN(p_size.x, p_size.z) / 3.0);
	const double bend = Math::deg_to_rad(p_bend_deg);
	const double c = Math::cos(bend);
	const double sn = Math::sin(bend);
	double rx = p_size.x - 2.0 * radius;
	double rz = p_size.z - 2.0 * radius;
	double z_min = 0.0;
	for (int i = 0; i < 40; i++) {
		const double length = MAX(Math::sqrt(rx * sn * rx * sn + rz * c * rz * c), 0.000001);
		const double nx = Math::abs(rz * c) / length;
		const double nz = Math::abs(rx * sn) / length;
		z_min = MIN(0.0, rz * sn - radius * nz);
		if (p_bend_deg >= 90.0) {
			rz = MAX(p_size.z - radius + z_min, 0.001);
		} else {
			rz = MAX((p_size.z + z_min - radius * nz) / sn, 0.001);
		}
		rx = MAX((p_size.x - radius - radius * nx) / (1.0 - c), 0.001);
	}
	ElbowPath path;
	path.radius = radius;
	path.bend = bend;
	path.rx = rx;
	path.rz = rz;
	path.start_x = -p_size.x * 0.5 + radius;
	path.start_z = -p_size.z * 0.5 - z_min;
	return path;
}

// The elbow's cross-section at angle p_phi.
struct ElbowFrame {
	Vector3 center;
	Vector3 tangent;
	Vector3 side;
	Vector3 point(double p_angle, double p_radius) const {
		return center + (side * real_t(Math::cos(p_angle)) + Vector3(0, 1, 0) * real_t(Math::sin(p_angle))) * real_t(p_radius);
	}
};

ElbowFrame _elbow_frame(const ElbowPath &p_path, double p_phi) {
	ElbowFrame frame;
	frame.center = Vector3(p_path.start_x + p_path.rx * (1.0 - Math::cos(p_phi)), 0.0, p_path.start_z + p_path.rz * Math::sin(p_phi));
	frame.tangent = Vector3(p_path.rx * Math::sin(p_phi), 0.0, p_path.rz * Math::cos(p_phi)).normalized();
	frame.side = Vector3(frame.tangent.z, 0.0, -frame.tangent.x);
	return frame;
}

void _elbow(const Vector3 &p_size, const Dictionary &p, Surface &s, Vector<StudioPropShapes::Piece> &r_pieces) {
	const ElbowPath path = _elbow_path(p_size, p["bend_deg"]);
	const double outer = path.radius;
	const double inner = outer - double(p["wall"]);
	const bool solid = inner <= 0.0005;
	const int sides = p["sides"];
	const int segments = p["segments"];
	double travelled = 0.0;
	ElbowFrame previous = _elbow_frame(path, 0.0);
	for (int k = 0; k < segments; k++) {
		const ElbowFrame next = _elbow_frame(path, path.bend * (k + 1) / segments);
		const double step = (next.center - previous.center).length();
		for (int i = 0; i < sides; i++) {
			const double a0 = Math::TAU * i / sides;
			const double a1 = Math::TAU * (i + 1) / sides;
			for (int w = 0; w < (solid ? 1 : 2); w++) {
				const double r = w == 0 ? outer : inner;
				const double flip = w == 0 ? 1.0 : -1.0;
				const Vector3 v[4] = { previous.point(a0, r), previous.point(a1, r), next.point(a1, r), next.point(a0, r) };
				const Vector3 n[4] = { previous.point(a0, flip) - previous.center, previous.point(a1, flip) - previous.center,
					next.point(a1, flip) - next.center, next.point(a0, flip) - next.center };
				const Vector2 uv[4] = { Vector2(a0 * r, travelled), Vector2(a1 * r, travelled), Vector2(a1 * r, travelled + step), Vector2(a0 * r, travelled + step) };
				_quad(s, v, n, uv);
			}
		}
		travelled += step;
		previous = next;
	}
	const double ends[2][2] = { { 0.0, -1.0 }, { path.bend, 1.0 } };
	for (const double(&end)[2] : ends) {
		const ElbowFrame frame = _elbow_frame(path, end[0]);
		const Vector3 normal = frame.tangent * real_t(end[1]);
		for (int i = 0; i < sides; i++) {
			const double a0 = Math::TAU * i / sides;
			const double a1 = Math::TAU * (i + 1) / sides;
			// The cap plane is vertical, so the UVs are taken in its own plane.
			const Vector3 from = frame.point(a0, outer);
			const Vector3 to = frame.point(a1, outer);
			const Vector2 uv0 = Vector2(Math::cos(a0), -Math::sin(a0)) * real_t(outer);
			const Vector2 uv1 = Vector2(Math::cos(a1), -Math::sin(a1)) * real_t(outer);
			if (solid) {
				const Vector3 v[3] = { frame.center, from, to };
				const Vector3 n[3] = { normal, normal, normal };
				const Vector2 uv[3] = { Vector2(), uv0, uv1 };
				_tri(s, v, n, uv);
			} else {
				const Vector3 v[4] = { from, to, frame.point(a1, inner), frame.point(a0, inner) };
				const Vector3 n[4] = { normal, normal, normal, normal };
				const Vector2 uv[4] = { uv0, uv1, Vector2(Math::cos(a1), -Math::sin(a1)) * real_t(inner), Vector2(Math::cos(a0), -Math::sin(a0)) * real_t(inner) };
				_quad(s, v, n, uv);
			}
		}
	}
	const bool shell = !solid && String(p["collision"]) == "shell";
	const int count = MIN(segments, shell ? 4 : 8); // At most 16 shell pieces.
	for (int k = 0; k < count; k++) {
		const ElbowFrame from = _elbow_frame(path, path.bend * k / count);
		const ElbowFrame to = _elbow_frame(path, path.bend * (k + 1) / count);
		if (!shell) {
			Vector<Vector3> low;
			Vector<Vector3> high;
			for (int i = 0; i < 8; i++) {
				low.push_back(from.point(Math::TAU * i / 8.0, outer));
				high.push_back(to.point(Math::TAU * i / 8.0, outer));
			}
			r_pieces.push_back(_hull_piece(low, high));
			continue;
		}
		for (int q = 0; q < 4; q++) {
			const double a0 = Math::TAU * (q - 0.5) / 4.0;
			const double a1 = Math::TAU * (q + 0.5) / 4.0;
			r_pieces.push_back(_hull_piece(
					{ from.point(a0, outer), from.point(a1, outer), from.point(a1, inner), from.point(a0, inner) },
					{ to.point(a0, outer), to.point(a1, outer), to.point(a1, inner), to.point(a0, inner) }));
		}
	}
}

// A half ellipse of height "rise" (0: half the width) on two solid piers that reach the bottom whenever
// the height is more than the rise.
void _arch(const Vector3 &p_size, const Dictionary &p, Surface &s, Vector<StudioPropShapes::Piece> &r_pieces) {
	const Vector3 h = p_size * 0.5;
	const double outer_x = h.x;
	double rise = double(p["rise"]) > 0.0 ? double(p["rise"]) : outer_x;
	rise = CLAMP(rise, MIN(0.02, double(p_size.y)), double(p_size.y));
	const double thickness = MIN(double(p["thickness"]), MIN(outer_x, rise) * 0.9);
	const double inner_x = outer_x - thickness;
	const double inner_y = rise - thickness;
	const double spring = h.y - rise;
	const int segments = p["segments"];
	const bool piers = p_size.y - rise > 0.0005;
	const auto at = [&](double p_angle, double p_rx, double p_ry, double p_z) {
		return Vector3(p_rx * Math::cos(p_angle), spring + p_ry * Math::sin(p_angle), p_z);
	};
	double travelled = 0.0;
	for (int i = 0; i < segments; i++) {
		const double a0 = Math::PI - Math::PI * i / segments;
		const double a1 = Math::PI - Math::PI * (i + 1) / segments;
		const double step = (at(a1, outer_x, rise, 0.0) - at(a0, outer_x, rise, 0.0)).length();
		for (const double z : { double(-h.z), double(h.z) }) {
			_flat(s, { at(a0, outer_x, rise, z), at(a1, outer_x, rise, z), at(a1, inner_x, inner_y, z), at(a0, inner_x, inner_y, z) }, Vector3(0, 0, z > 0 ? 1 : -1));
		}
		const double walls[2][3] = { { outer_x, rise, 1.0 }, { inner_x, inner_y, -1.0 } };
		for (const double(&wall)[3] : walls) {
			const double rx = wall[0];
			const double ry = wall[1];
			const Vector3 n0 = Vector3(Math::cos(a0) / rx, Math::sin(a0) / ry, 0).normalized() * real_t(wall[2]);
			const Vector3 n1 = Vector3(Math::cos(a1) / rx, Math::sin(a1) / ry, 0).normalized() * real_t(wall[2]);
			const Vector3 v[4] = { at(a0, rx, ry, -h.z), at(a1, rx, ry, -h.z), at(a1, rx, ry, h.z), at(a0, rx, ry, h.z) };
			const Vector3 n[4] = { n0, n1, n1, n0 };
			const Vector2 uv[4] = { Vector2(travelled, -h.z), Vector2(travelled + step, -h.z), Vector2(travelled + step, h.z), Vector2(travelled, h.z) };
			_quad(s, v, n, uv);
		}
		travelled += step;
	}
	for (const double side : { -1.0, 1.0 }) {
		const Vector3 low(MIN(side * outer_x, side * inner_x), -h.y, -h.z);
		const Vector3 high(MAX(side * outer_x, side * inner_x), spring, h.z);
		if (piers) {
			const StudioPropShapes::Piece box = _range_box(low, high);
			_draw_box(s, box.center, box.size);
			r_pieces.push_back(box);
		} else {
			_flat(s, { Vector3(low.x, spring, -h.z), Vector3(high.x, spring, -h.z), Vector3(high.x, spring, h.z), Vector3(low.x, spring, h.z) }, Vector3(0, -1, 0));
		}
	}
	const int count = MIN(segments, 8);
	for (int i = 0; i < count; i++) {
		const double a0 = Math::PI - Math::PI * i / count;
		const double a1 = Math::PI - Math::PI * (i + 1) / count;
		r_pieces.push_back(_hull_piece(
				{ at(a0, outer_x, rise, -h.z), at(a1, outer_x, rise, -h.z), at(a1, inner_x, inner_y, -h.z), at(a0, inner_x, inner_y, -h.z) },
				{ at(a0, outer_x, rise, h.z), at(a1, outer_x, rise, h.z), at(a1, inner_x, inner_y, h.z), at(a0, inner_x, inner_y, h.z) }));
	}
}

// Steps climbing toward +Z. "open": treads between two sloped side stringers.
void _stairs(const Vector3 &p_size, const Dictionary &p, const Variant &p_stored, Surface &s, Vector<StudioPropShapes::Piece> &r_pieces) {
	const Vector3 h = p_size * 0.5;
	const int steps = p["steps"];
	const double run = double(p_size.z) / steps;
	const double rise = double(p_size.y) / steps;
	const bool open = String(p["style"]) == "open";
	const bool ramp = StudioPropShapes::stairs_collision(p_size, p_stored) == "ramp";
	const double side = MIN(0.06, p_size.x * 0.2);
	const double tread = MIN(rise, 0.05);
	for (int i = 0; i < steps; i++) {
		const double top = -h.y + rise * (i + 1);
		const double z0 = -h.z + run * i;
		const double z1 = -h.z + run * (i + 1);
		const StudioPropShapes::Piece box = _range_box(Vector3(-h.x, open ? top - tread : double(-h.y), z0), Vector3(h.x, top, z1));
		if (open) {
			_draw_box(s, box.center, Vector3(p_size.x - side * 2.0, box.size.y, box.size.z));
		} else {
			_draw_box(s, box.center, box.size);
		}
		if (!ramp) {
			r_pieces.push_back(box);
		}
	}
	if (open) {
		const Vector2 outline[6] = { Vector2(-h.z, -h.y), Vector2(-h.z + run, -h.y), Vector2(h.z, h.y - rise),
			Vector2(h.z, h.y), Vector2(h.z - run, h.y), Vector2(-h.z, -h.y + rise) };
		const double sides_x[2][2] = { { -h.x, -h.x + side }, { h.x - side, h.x } };
		for (const double(&x)[2] : sides_x) {
			Vector<Vector3> a;
			Vector<Vector3> b;
			for (const Vector2 &point : outline) {
				a.push_back(Vector3(x[0], point.y, point.x));
				b.push_back(Vector3(x[1], point.y, point.x));
			}
			_draw_faces(s, _prism_faces(a, b));
		}
	}
	if (ramp) {
		r_pieces.push_back(_hull_piece(
				{ Vector3(-h.x, -h.y, -h.z), Vector3(-h.x, -h.y, h.z), Vector3(-h.x, h.y, h.z) },
				{ Vector3(h.x, -h.y, -h.z), Vector3(h.x, -h.y, h.z), Vector3(h.x, h.y, h.z) }));
	}
}

// Posts at both ends of the length (more every post_spacing), rails between them, balusters between the
// rails. It's solid as one box.
void _railing(const Vector3 &p_size, const Dictionary &p, Surface &s, Vector<StudioPropShapes::Piece> &r_pieces) {
	const Vector3 h = p_size * 0.5;
	const double post = MIN(double(p_size.z), p_size.x * 0.5);
	const int spans = CLAMP(int(Math::ceil((p_size.x - post) / double(p["post_spacing"]) - 0.0001)), 1, RAIL_MAX_SPANS);
	const double pitch = (p_size.x - post) / spans;
	const int rails = p["rails"];
	const double rail = MIN(double(p["rail_size"]), MIN(p_size.y / (rails * 1.5), double(p_size.z)));
	const double top = h.y - rail * 0.5;
	const double bottom = MIN(-h.y + MIN(0.15, p_size.y * 0.2) + rail * 0.5, top);
	const double spacing = p["baluster_spacing"];
	const double thick = MIN(double(p["baluster_size"]), double(p_size.z));
	for (int i = 0; i <= spans; i++) {
		_draw_box(s, Vector3(-h.x + post * 0.5 + pitch * i, 0, 0), Vector3(post, p_size.y, p_size.z));
	}
	for (int i = 0; i < spans; i++) {
		const double left = -h.x + post + pitch * i;
		const double gap = pitch - post;
		if (gap <= 0.001) {
			continue;
		}
		for (int j = 0; j < rails; j++) {
			const double y = rails == 1 ? top : Math::lerp(bottom, top, double(j) / (rails - 1));
			_draw_box(s, Vector3(left + gap * 0.5, y, 0), Vector3(gap, rail, rail));
		}
		if (spacing <= 0.0) {
			continue;
		}
		const int count = MIN(int(Math::floor(gap / MAX(spacing, 0.03))), RAIL_MAX_BALUSTERS / spans);
		const double y0 = rails >= 2 ? bottom + rail * 0.5 : double(-h.y);
		const double y1 = top - rail * 0.5;
		if (y1 - y0 <= 0.001) {
			continue;
		}
		for (int k = 0; k < count; k++) {
			_draw_box(s, Vector3(left + gap * (k + 1) / (count + 1), (y0 + y1) * 0.5, 0), Vector3(thick, y1 - y0, thick));
		}
	}
	r_pieces.push_back(_box_piece(Vector3(), p_size));
}

// ---------------------------------------------------------------------------------------------
// Path: a 2D profile swept along Bezier control points. The part's size multiplies the points (not the
// profile). Profile x is sideways (+Z on a path heading +X) and y is up.

double _number_in(const Variant &p_value, double p_fallback, double p_low, double p_high) {
	if (p_value.get_type() != Variant::INT && p_value.get_type() != Variant::FLOAT) {
		return p_fallback;
	}
	return Math::snapped(CLAMP(double(p_value), p_low, p_high), 0.0001);
}

Array _triple(const Variant &p_value) {
	const Array source = p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array();
	Array out;
	for (int i = 0; i < 3; i++) {
		out.push_back(_number_in(i < source.size() ? source[i] : Variant(0.0), 0.0, -500.0, 500.0));
	}
	return out;
}

Dictionary _point(const Variant &p_p, const Variant &p_in, const Variant &p_out) {
	Dictionary point;
	point["p"] = _triple(p_p);
	point["in"] = _triple(p_in);
	point["out"] = _triple(p_out);
	return point;
}

// At most 64 {p, in, out} points; fewer than two usable ones give the default straight metre.
Array _clean_points(const Variant &p_value) {
	Array out;
	if (p_value.get_type() == Variant::ARRAY) {
		for (const Variant &entry : Array(p_value)) {
			if (entry.get_type() == Variant::DICTIONARY && out.size() < PATH_MAX_POINTS) {
				const Dictionary point = entry;
				out.push_back(_point(point.get("p", Variant()), point.get("in", Variant()), point.get("out", Variant())));
			}
		}
	}
	if (out.size() < 2) {
		out.clear();
		for (const double x : { -0.5, 0.5 }) {
			Array at;
			at.push_back(x);
			at.push_back(0.0);
			at.push_back(0.0);
			out.push_back(_point(at, Variant(), Variant()));
		}
	}
	return out;
}

void _path_params(const Dictionary &p_source, Dictionary &r_out) {
	r_out["points"] = _clean_points(p_source.get("points", Variant()));
	const Variant stored_size = p_source.get("profile_size", Variant());
	const Array size = stored_size.get_type() == Variant::ARRAY ? Array(stored_size) : Array();
	Array profile_size;
	for (int i = 0; i < 2; i++) {
		profile_size.push_back(size.size() >= 2 ? _number_in(size[i], 0.1, 0.005, 10.0) : 0.1);
	}
	r_out["profile_size"] = profile_size;
	Array outline;
	const Variant stored_points = p_source.get("profile_points", Variant());
	if (stored_points.get_type() == Variant::ARRAY) {
		for (const Variant &entry : Array(stored_points)) {
			if (entry.get_type() == Variant::ARRAY && Array(entry).size() >= 2 && outline.size() < PATH_MAX_PROFILE) {
				const Array point = entry;
				Array corner;
				corner.push_back(_number_in(point[0], 0.0, -0.5, 0.5));
				corner.push_back(_number_in(point[1], 0.0, -0.5, 0.5));
				outline.push_back(corner);
			}
		}
	}
	r_out["profile_points"] = outline;
}

Vector3 _array_vec(const Variant &p_value) {
	const Array value = p_value;
	return Vector3(value[0], value[1], value[2]);
}

// The centreline as a polyline (metres), at most 256 samples, repeats under 1 mm dropped.
Vector<Vector3> _path_samples(const Vector3 &p_size, const Dictionary &p_params) {
	const Array points = p_params["points"];
	const bool closed = bool(p_params["closed"]) && points.size() >= 3;
	Ref<Curve3D> curve;
	curve.instantiate();
	const int count = points.size() + (closed ? 1 : 0);
	for (int i = 0; i < count; i++) {
		const Dictionary point = points[i % points.size()];
		curve->add_point(_array_vec(point["p"]) * p_size, _array_vec(point["in"]) * p_size, _array_vec(point["out"]) * p_size);
	}
	Vector<double> lengths;
	for (int i = 0; i + 1 < count; i++) {
		// Straight spans of an open path are one segment. A loop subdivides them, to spread its closing twist.
		if (!closed && double(curve->get_point_out(i).length_squared()) < 1e-10 && double(curve->get_point_in(i + 1).length_squared()) < 1e-10) {
			lengths.push_back(-1.0);
			continue;
		}
		double length = 0.0;
		Vector3 previous = curve->sample(i, 0.0);
		for (int k = 0; k < 16; k++) {
			const Vector3 next = curve->sample(i, (k + 1) / 16.0);
			length += previous.distance_to(next);
			previous = next;
		}
		lengths.push_back(length);
	}
	double spacing = p_params["sample_length"];
	Vector<int> parts;
	while (true) {
		parts.clear();
		int total = 0;
		for (const double length : lengths) {
			const int n = length < 0.0 ? 1 : CLAMP(int(Math::ceil(length / spacing - 0.0001)), 1, PATH_MAX_SEGMENTS);
			parts.push_back(n);
			total += n;
		}
		if (total <= PATH_MAX_SEGMENTS) {
			break;
		}
		spacing *= MAX(1.05, double(total) / PATH_MAX_SEGMENTS);
	}
	Vector<Vector3> out = { curve->get_point_position(0) };
	for (int i = 0; i + 1 < count; i++) {
		for (int k = 0; k < parts[i]; k++) {
			const Vector3 point = k + 1 < parts[i] ? curve->sample(i, double(k + 1) / parts[i]) : curve->get_point_position(i + 1);
			if (double(point.distance_to(out[out.size() - 1])) >= 0.001) {
				out.push_back(point);
			}
		}
	}
	if (closed && out.size() > 2 && double(out[out.size() - 1].distance_to(out[0])) >= 0.001) {
		out.push_back(out[0]);
	}
	if (out.size() < 2) {
		const Vector3 only = out[0];
		out = { only - Vector3(0.05, 0, 0), only + Vector3(0.05, 0, 0) };
	}
	return out;
}

// Doubles, as the runtime's script numbers are.
double _cross2(const Vector2 &p_a, const Vector2 &p_b) {
	return double(p_a.x) * double(p_b.y) - double(p_a.y) * double(p_b.x);
}

double _area2(const Vector<Vector2> &p_outline) {
	double area = 0.0;
	for (int i = 0; i < p_outline.size(); i++) {
		area += _cross2(p_outline[i], p_outline[(i + 1) % p_outline.size()]);
	}
	return area * 0.5;
}

bool _is_simple(const Vector<Vector2> &p_outline) {
	const int n = p_outline.size();
	for (int i = 0; i < n; i++) {
		for (int j = i + 1; j < n; j++) {
			if (j == i + 1 || (i == 0 && j == n - 1)) {
				continue;
			}
			const Vector2 a = p_outline[i];
			const Vector2 b = p_outline[(i + 1) % n];
			const Vector2 c = p_outline[j];
			const Vector2 d = p_outline[(j + 1) % n];
			if (_cross2(b - a, c - a) * _cross2(b - a, d - a) <= 0.0 && _cross2(d - c, a - c) * _cross2(d - c, b - c) <= 0.0) {
				return false;
			}
		}
	}
	return true;
}

// The custom outline in metres when it can be used (three or more corners, not crossing itself), else empty.
Vector<Vector2> _custom_outline(const Dictionary &p_params) {
	const Array size = p_params["profile_size"];
	const Vector2 scale(size[0], size[1]);
	Vector<Vector2> outline;
	for (const Variant &entry : Array(p_params["profile_points"])) {
		const Array point = entry;
		const Vector2 v = Vector2(point[0], point[1]) * scale;
		if (outline.is_empty() || double(v.distance_to(outline[outline.size() - 1])) >= 0.0005) {
			outline.push_back(v);
		}
	}
	if (outline.size() > 1 && double(outline[0].distance_to(outline[outline.size() - 1])) < 0.0005) {
		outline.resize(outline.size() - 1);
	}
	if (outline.size() < 3 || Math::abs(_area2(outline)) < 1e-7 || !_is_simple(outline)) {
		return Vector<Vector2>();
	}
	return outline;
}

Vector<Vector2> _rect_outline(double p_x0, double p_y0, double p_x1, double p_y1) {
	return { Vector2(p_x0, p_y0), Vector2(p_x1, p_y0), Vector2(p_x1, p_y1), Vector2(p_x0, p_y1) };
}

// Counter-clockwise, mirrored sideways when flipped.
Vector<Vector2> _oriented(const Vector<Vector2> &p_outline, bool p_flip) {
	Vector<Vector2> out;
	for (const Vector2 &v : p_outline) {
		out.push_back(p_flip ? Vector2(-v.x, v.y) : v);
	}
	if (_area2(out) < 0.0) {
		out.reverse();
	}
	return out;
}

Vector<Vector2> _convex_hull(const Vector<Vector2> &p_outline) {
	Vector<Vector2> sorted = p_outline;
	sorted.sort();
	Vector<Vector2> hull;
	for (int pass = 0; pass < 2; pass++) {
		Vector<Vector2> chain;
		for (const Vector2 &v : sorted) {
			while (chain.size() >= 2 && _cross2(chain[chain.size() - 1] - chain[chain.size() - 2], v - chain[chain.size() - 2]) <= 0.0) {
				chain.resize(chain.size() - 1);
			}
			chain.push_back(v);
		}
		chain.resize(chain.size() - 1);
		hull.append_array(chain);
		sorted.reverse();
	}
	return hull;
}

struct Profile {
	Vector<Vector2> outline; // Drawn.
	Vector<Vector<Vector2>> solids; // Convex outlines that collide.
};

Profile _path_profile(const Dictionary &p_params) {
	const Array size = p_params["profile_size"];
	const double w = size[0];
	const double h = size[1];
	const bool flip = p_params["flip_profile"];
	String kind = p_params["profile"];
	Profile profile;
	Vector<Vector2> outline;
	if (kind == "custom") {
		outline = _custom_outline(p_params);
		if (!outline.is_empty()) {
			profile.outline = _oriented(outline, flip);
			profile.solids.push_back(_oriented(_convex_hull(outline), flip));
			return profile;
		}
		kind = "rect";
	}
	if (kind == "circle") {
		const int sides = p_params["profile_sides"];
		for (int i = 0; i < sides; i++) {
			const double angle = Math::TAU * i / sides - Math::PI / 2.0;
			outline.push_back(Vector2(Math::cos(angle), Math::sin(angle)) * real_t(w) * real_t(0.5));
		}
	} else if (kind == "l_molding") { // A floor leg and an upright leg at the back.
		const double t = MIN(w, h) * 0.25;
		outline = { Vector2(-w, -h) * real_t(0.5), Vector2(w * 0.5, -h * 0.5), Vector2(w, h) * real_t(0.5), Vector2(w * 0.5 - t, h * 0.5),
			Vector2(w * 0.5 - t, -h * 0.5 + t), Vector2(-w * 0.5, -h * 0.5 + t) };
		profile.outline = _oriented(outline, flip);
		profile.solids.push_back(_oriented(_rect_outline(-w * 0.5, -h * 0.5, w * 0.5, -h * 0.5 + t), flip));
		profile.solids.push_back(_oriented(_rect_outline(w * 0.5 - t, -h * 0.5 + t, w * 0.5, h * 0.5), flip));
		return profile;
	} else {
		outline = _rect_outline(-w * 0.5, -h * 0.5, w * 0.5, h * 0.5);
	}
	profile.outline = _oriented(outline, flip);
	profile.solids.push_back(profile.outline);
	return profile;
}

// The frames along the polyline, carried by the smallest rotation from segment to segment (no Frenet flips).
struct Frames {
	Vector<Vector3> points;
	Vector<Vector3> dirs;
	Vector<Vector3> sides;
	Vector<double> lengths; // At each sample.
	double total = 0;
	double roll = 0; // Spread over a loop to close it.
	bool closed = false;
};

Vector3 _transport(const Vector3 &p_side, const Vector3 &p_from, const Vector3 &p_to) {
	const Vector3 axis = p_from.cross(p_to);
	const double sine = axis.length();
	Vector3 out = p_side;
	if (sine > 1e-6) {
		out = p_side.rotated(axis / real_t(sine), Math::atan2(sine, double(p_from.dot(p_to))));
	}
	return (out - p_to * out.dot(p_to)).normalized();
}

Frames _frames(const Vector<Vector3> &p_points, bool p_closed) {
	Frames f;
	f.points = p_points;
	f.closed = p_closed;
	f.lengths.push_back(0.0);
	for (int i = 0; i + 1 < p_points.size(); i++) {
		f.dirs.push_back((p_points[i + 1] - p_points[i]).normalized());
		f.lengths.push_back(f.lengths[i] + double(p_points[i].distance_to(p_points[i + 1])));
	}
	f.total = f.lengths[f.lengths.size() - 1];
	Vector3 up(0, 1, 0);
	if (Math::abs(double(f.dirs[0].dot(up))) > 0.99) {
		up = Vector3(0, 0, -1);
	}
	f.sides.push_back(f.dirs[0].cross(up).normalized());
	for (int i = 1; i < f.dirs.size(); i++) {
		f.sides.push_back(_transport(f.sides[i - 1], f.dirs[i - 1], f.dirs[i]));
	}
	if (p_closed) {
		const Vector3 back = _transport(f.sides[f.sides.size() - 1], f.dirs[f.dirs.size() - 1], f.dirs[0]);
		f.roll = Math::atan2(double(back.cross(f.sides[0]).dot(f.dirs[0])), double(back.dot(f.sides[0])));
	}
	return f;
}

// Sideways and up of segment k at sample i (one of its ends).
void _basis_at(const Frames &p_f, int p_segment, int p_sample, Vector3 &r_side, Vector3 &r_up) {
	const Vector3 dir = p_f.dirs[p_segment];
	r_side = p_f.sides[p_segment];
	if (p_f.closed && p_f.total > 0.0) {
		r_side = r_side.rotated(dir, p_f.roll * p_f.lengths[p_sample] / p_f.total);
	}
	r_up = r_side.cross(dir).normalized();
}

// The outline at sample i, on the mitre plane between the segments meeting there (stretched at most 3x).
Vector<Vector3> _ring(const Frames &p_f, const Vector<Vector2> &p_outline, int p_sample) {
	const int segments = p_f.dirs.size();
	const int i = p_f.closed ? p_sample % segments : p_sample;
	const int after = MIN(i, segments - 1);
	const int before = i > 0 ? i - 1 : (p_f.closed ? segments - 1 : 0);
	const Vector3 dir = p_f.dirs[after];
	Vector3 plane = p_f.dirs[before] + dir;
	plane = double(plane.length_squared()) < 1e-6 ? dir : plane.normalized();
	const double facing = MAX(double(dir.dot(plane)), 1.0 / 3.0);
	Vector3 side, up;
	_basis_at(p_f, after, i, side, up);
	Vector<Vector3> out;
	for (const Vector2 &v : p_outline) {
		const Vector3 offset = side * v.x + up * v.y;
		out.push_back(p_f.points[i] + offset - dir * real_t(double(offset.dot(plane)) / facing));
	}
	return out;
}

// Sample indices that follow the centreline within 1 cm using at most p_count straight runs.
Vector<int> _breaks(const Vector<Vector3> &p_points, int p_count) {
	const int last = p_points.size() - 1;
	Vector<int> keep = { 0, last };
	if (double(p_points[0].distance_to(p_points[last])) < 0.001) {
		int far = 0;
		for (int i = 0; i <= last; i++) {
			if (double(p_points[i].distance_to(p_points[0])) > double(p_points[far].distance_to(p_points[0])) + 0.00001) {
				far = i;
			}
		}
		keep = { 0, far, last };
	}
	if (last <= p_count) {
		Vector<int> all;
		for (int i = 0; i <= last; i++) {
			all.push_back(i);
		}
		return all;
	}
	while (keep.size() - 1 < p_count) {
		int worst = -1;
		double worst_distance = 0.01;
		for (int j = 0; j + 1 < keep.size(); j++) {
			const Vector3 a = p_points[keep[j]];
			const Vector3 b = p_points[keep[j + 1]];
			for (int i = keep[j] + 1; i < keep[j + 1]; i++) {
				const Vector3 ab = b - a;
				const double t = CLAMP(double((p_points[i] - a).dot(ab)) / MAX(double(ab.length_squared()), 1e-12), 0.0, 1.0);
				const double distance = p_points[i].distance_to(a + ab * real_t(t));
				if (distance > worst_distance + 0.00001) {
					worst_distance = distance;
					worst = i;
				}
			}
		}
		if (worst < 0) {
			break;
		}
		keep.push_back(worst);
		keep.sort();
	}
	return keep;
}

void _path(const Vector3 &p_size, const Dictionary &p_params, Surface &s, Vector<StudioPropShapes::Piece> &r_pieces) {
	const Vector<Vector3> points = _path_samples(p_size, p_params);
	const bool closed = bool(p_params["closed"]) && Array(p_params["points"]).size() >= 3 && points.size() > 3;
	const Frames f = _frames(points, closed);
	const Profile profile = _path_profile(p_params);
	const Vector<Vector2> &outline = profile.outline;
	const bool smooth = String(p_params["profile"]) == "circle";
	const int segments = f.dirs.size();
	Vector<Vector<Vector3>> rings;
	for (int i = 0; i <= segments; i++) {
		rings.push_back(_ring(f, outline, i));
	}
	for (int k = 0; k < segments; k++) {
		Vector3 side0, up0, side1, up1;
		_basis_at(f, k, k, side0, up0);
		_basis_at(f, k, k + 1, side1, up1);
		const double u0 = f.lengths[k];
		const double u1 = f.lengths[k + 1];
		double v0 = 0.0;
		for (int e = 0; e < outline.size(); e++) {
			const int next = (e + 1) % outline.size();
			const Vector2 a = outline[e];
			const Vector2 b = outline[next];
			const double v1 = v0 + double(a.distance_to(b));
			const Vector2 edge = Vector2(b.y - a.y, a.x - b.x).normalized();
			const Vector2 na = smooth ? a.normalized() : edge;
			const Vector2 nb = smooth ? b.normalized() : edge;
			const Vector3 v[4] = { rings[k][e], rings[k + 1][e], rings[k + 1][next], rings[k][next] };
			const Vector3 n[4] = { side0 * na.x + up0 * na.y, side1 * na.x + up1 * na.y, side1 * nb.x + up1 * nb.y, side0 * nb.x + up0 * nb.y };
			const Vector2 uv[4] = { Vector2(u0, v0), Vector2(u1, v0), Vector2(u1, v1), Vector2(u0, v1) };
			_quad(s, v, n, uv);
			v0 = v1;
		}
	}
	if (bool(p_params["caps"]) && !closed) {
		const Vector<int> indices = Geometry2D::triangulate_polygon(outline);
		for (int end = 0; end < 2; end++) {
			const Vector<Vector3> &ring = rings[end == 0 ? 0 : segments];
			const Vector3 normal = end == 0 ? -f.dirs[0] : f.dirs[segments - 1];
			const Vector3 normals[3] = { normal, normal, normal };
			for (int t = 0; t + 2 < indices.size(); t += 3) {
				Vector3 v[3];
				Vector2 uv[3];
				for (int j = 0; j < 3; j++) {
					const int index = indices[t + j];
					v[j] = ring[index];
					uv[j] = Vector2(outline[index].x, -outline[index].y);
				}
				_tri(s, v, normals, uv);
			}
		}
	}
	const Vector<int> breaks = _breaks(points, PATH_MAX_PIECES / profile.solids.size());
	for (int j = 0; j + 1 < breaks.size(); j++) {
		for (const Vector<Vector2> &solid : profile.solids) {
			StudioPropShapes::Piece piece;
			piece.type = StudioPropShapes::Piece::HULL;
			piece.faces = _prism_faces(_ring(f, solid, breaks[j]), _ring(f, solid, breaks[j + 1]));
			r_pieces.push_back(piece);
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Cache: plain arrays only, so nothing here still holds a server resource when the program ends.

struct CachedSurface {
	Vector<Vector3> vertices;
	Vector<Vector3> normals;
	Vector<float> tangents;
	Vector<Vector2> uvs;
};

struct Built {
	Vector<CachedSurface> surfaces;
	Vector<StudioPropShapes::Piece> pieces;
};

HashMap<String, Built> _cache;
bool _caching = true;

CachedSurface _with_tangents(const Surface &p_surface) {
	Ref<SurfaceTool> tool;
	tool.instantiate();
	tool->begin(Mesh::PRIMITIVE_TRIANGLES);
	for (int i = 0; i < p_surface.vertices.size(); i++) {
		tool->set_normal(p_surface.normals[i]);
		tool->set_uv(p_surface.uvs[i]);
		tool->add_vertex(p_surface.vertices[i]);
	}
	tool->generate_tangents();
	const Array arrays = tool->commit_to_arrays();
	CachedSurface out;
	out.vertices = arrays[Mesh::ARRAY_VERTEX];
	out.normals = arrays[Mesh::ARRAY_NORMAL];
	out.tangents = arrays[Mesh::ARRAY_TANGENT];
	out.uvs = arrays[Mesh::ARRAY_TEX_UV];
	return out;
}

Built _build(const String &p_shape, const Vector3 &p_size, const Variant &p_stored) {
	const Dictionary p = StudioPropShapes::params(p_shape, p_stored);
	const String key = p_shape + "|" + String::num(p_size.x, 6) + "," + String::num(p_size.y, 6) + "," + String::num(p_size.z, 6) + "|" + JSON::stringify(p, "", false, true);
	const HashMap<String, Built>::Iterator found = _cache.find(key);
	if (found) {
		return found->value;
	}
	Built built;
	Vector<Surface> surfaces;
	if (p_shape == "box") {
		_beveled_box(p_size, StudioPropShapes::bevel_of(p_size, p_stored), p["bevel_segments"], surfaces);
		built.pieces.push_back(_box_piece(Vector3(), p_size)); // A bevel is a few centimetres: it collides as the box.
	} else {
		Surface s;
		if (p_shape == "frame") {
			_frame(p_size, p, s, built.pieces);
		} else if (p_shape == "tube") {
			_tube(p_size, p, s, built.pieces);
		} else if (p_shape == "elbow") {
			_elbow(p_size, p, s, built.pieces);
		} else if (p_shape == "arch") {
			_arch(p_size, p, s, built.pieces);
		} else if (p_shape == "stairs") {
			_stairs(p_size, p, p_stored, s, built.pieces);
		} else if (p_shape == "railing") {
			_railing(p_size, p, s, built.pieces);
		} else if (p_shape == "path") {
			_path(p_size, p, s, built.pieces);
		}
		surfaces.push_back(s);
	}
	for (const Surface &surface : surfaces) {
		if (!surface.vertices.is_empty()) {
			built.surfaces.push_back(_with_tangents(surface));
		}
	}
	if (_caching && _cache.size() >= CACHE_LIMIT) {
		_cache.clear();
	}
	if (_caching) {
		_cache[key] = built;
	}
	return built;
}

} // namespace

PackedStringArray StudioPropShapes::get_shapes() {
	return String("frame,tube,elbow,arch,stairs,railing,path").split(",");
}

bool StudioPropShapes::is_round(const String &p_shape) {
	return p_shape == "tube";
}

const StudioPropShapes::Spec *StudioPropShapes::get_specs(const String &p_shape, int &r_count) {
#define SHAPE_SPECS(m_name, m_specs)          \
	if (p_shape == m_name) {                  \
		r_count = int(std_size(m_specs));    \
		return m_specs;                       \
	}
	SHAPE_SPECS("box", BOX_SPECS)
	SHAPE_SPECS("frame", FRAME_SPECS)
	SHAPE_SPECS("tube", TUBE_SPECS)
	SHAPE_SPECS("elbow", ELBOW_SPECS)
	SHAPE_SPECS("arch", ARCH_SPECS)
	SHAPE_SPECS("stairs", STAIRS_SPECS)
	SHAPE_SPECS("railing", RAILING_SPECS)
	SHAPE_SPECS("path", PATH_SPECS)
#undef SHAPE_SPECS
	r_count = 0;
	return nullptr;
}

Vector3 StudioPropShapes::default_size(const String &p_shape) {
	if (p_shape == "frame") {
		return Vector3(1.2, 2.1, 0.15);
	}
	if (p_shape == "tube") {
		return Vector3(0.3, 2.0, 0.3);
	}
	if (p_shape == "elbow") {
		return Vector3(1.0, 0.2, 1.0);
	}
	if (p_shape == "arch") {
		return Vector3(2.0, 2.5, 0.4);
	}
	if (p_shape == "stairs") {
		return Vector3(1.2, 1.5, 2.0);
	}
	if (p_shape == "railing") {
		return Vector3(2.0, 1.0, 0.08);
	}
	return Vector3(1, 1, 1);
}

Dictionary StudioPropShapes::params(const String &p_shape, const Variant &p_stored) {
	const Dictionary source = p_stored.get_type() == Variant::DICTIONARY ? Dictionary(p_stored) : Dictionary();
	Dictionary out;
	int count = 0;
	const Spec *specs = get_specs(p_shape, count);
	for (int i = 0; i < count; i++) {
		out[specs[i].key] = _clamp_value(specs[i], source.get(specs[i].key, Variant()));
	}
	if (p_shape == "path") {
		_path_params(source, out);
	}
	return out;
}

Dictionary StudioPropShapes::normalize_params(const String &p_shape, const Variant &p_stored) {
	const Dictionary full = params(p_shape, p_stored);
	Dictionary out;
	int count = 0;
	const Spec *specs = get_specs(p_shape, count);
	for (int i = 0; i < count; i++) {
		const Variant value = full[specs[i].key];
		const bool same = specs[i].type == PARAM_FLOAT ? Math::is_equal_approx(double(value), specs[i].def) : value == _default_value(specs[i]);
		if (!same) {
			out[specs[i].key] = value;
		}
	}
	if (p_shape == "path") {
		out["points"] = full["points"]; // The shape itself: always stored.
		const Array profile_size = full["profile_size"];
		if (!(Math::is_equal_approx(double(profile_size[0]), 0.1) && Math::is_equal_approx(double(profile_size[1]), 0.1))) {
			out["profile_size"] = profile_size;
		}
		if (!Array(full["profile_points"]).is_empty()) {
			out["profile_points"] = full["profile_points"];
		}
	}
	if (p_shape == "box" && !out.has("bevel")) {
		out.clear(); // Segments without a bevel mean nothing.
	}
	return out;
}

real_t StudioPropShapes::bevel_of(const Vector3 &p_size, const Variant &p_stored) {
	const Dictionary source = p_stored.get_type() == Variant::DICTIONARY ? Dictionary(p_stored) : Dictionary();
	double bevel = _clamp_value(BOX_SPECS[0], source.get("bevel", Variant()));
	bevel = MIN(bevel, MIN(p_size.x, MIN(p_size.y, p_size.z)) * 0.5 - 0.001);
	return bevel >= BEVEL_MIN ? real_t(bevel) : real_t(0);
}

bool StudioPropShapes::handles(const String &p_shape, const Vector3 &p_size, const Variant &p_stored) {
	if (get_shapes().has(p_shape)) {
		return true;
	}
	return p_shape == "box" && p_stored.get_type() == Variant::DICTIONARY && bevel_of(p_size, p_stored) > 0;
}

String StudioPropShapes::stairs_collision(const Vector3 &p_size, const Variant &p_stored) {
	const String mode = params("stairs", p_stored)["collision"];
	if (mode == "auto") {
		return p_size.y <= p_size.z + 0.0001 ? "ramp" : "steps"; // Up to 45 degrees.
	}
	return mode;
}

Ref<ArrayMesh> StudioPropShapes::mesh(const String &p_shape, const Vector3 &p_size, const Variant &p_stored) {
	const Built built = _build(p_shape, p_size, p_stored);
	Ref<ArrayMesh> result;
	result.instantiate();
	for (const CachedSurface &surface : built.surfaces) {
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = surface.vertices;
		arrays[Mesh::ARRAY_NORMAL] = surface.normals;
		arrays[Mesh::ARRAY_TANGENT] = surface.tangents;
		arrays[Mesh::ARRAY_TEX_UV] = surface.uvs;
		result->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	}
	return result;
}

Vector<StudioPropShapes::Piece> StudioPropShapes::pieces(const String &p_shape, const Vector3 &p_size, const Variant &p_stored) {
	if (p_shape == "path" && String(params(p_shape, p_stored)["collision"]) == "none") {
		return Vector<Piece>();
	}
	return _build(p_shape, p_size, p_stored).pieces;
}

Vector<StudioPropShapes::Piece> StudioPropShapes::pick_pieces(const String &p_shape, const Vector3 &p_size, const Variant &p_stored) {
	return _build(p_shape, p_size, p_stored).pieces;
}

AABB StudioPropShapes::local_aabb(const String &p_shape, const Vector3 &p_size, const Variant &p_stored) {
	if (p_shape != "path") {
		return AABB(-p_size * 0.5, p_size);
	}
	const Built built = _build(p_shape, p_size, p_stored);
	AABB box;
	bool first = true;
	for (const CachedSurface &surface : built.surfaces) {
		for (const Vector3 &vertex : surface.vertices) {
			if (first) {
				box = AABB(vertex, Vector3());
				first = false;
			} else {
				box.expand_to(vertex);
			}
		}
	}
	return box;
}

StudioPropShapes::PathInfo StudioPropShapes::path_info(const Vector3 &p_size, const Variant &p_stored) {
	const Dictionary p = params("path", p_stored);
	const Vector<Vector3> points = _path_samples(p_size, p);
	PathInfo info;
	info.samples = points.size();
	const Array profile_size = p["profile_size"];
	const double reach = MAX(double(profile_size[0]), double(profile_size[1])) * 0.5;
	// The inner side of a segment folds over when the mitres at its two ends overlap.
	double previous_turn = 0.0;
	for (int i = 0; i + 1 < points.size(); i++) {
		const Vector3 along = points[i + 1] - points[i];
		const double length = along.length();
		info.length += length;
		double turn = 0.0;
		if (i + 2 < points.size()) {
			turn = double(along.normalized().angle_to((points[i + 2] - points[i + 1]).normalized()));
		}
		if (reach * (Math::tan(MIN(previous_turn, 3.0) * 0.5) + Math::tan(MIN(turn, 3.0) * 0.5)) > length + 0.0001) {
			info.tight_bend = true;
		}
		previous_turn = turn;
	}
	info.custom_fallback = String(p["profile"]) == "custom" && _custom_outline(p).is_empty();
	return info;
}

Vector<Vector3> StudioPropShapes::path_line(const Vector3 &p_size, const Variant &p_stored) {
	return _path_samples(p_size, params("path", p_stored));
}

void StudioPropShapes::set_caching(bool p_caching) {
	_caching = p_caching;
}

Vector<Vector3> StudioPropShapes::piece_points(const Piece &p_piece) {
	Vector<Vector3> out;
	const Vector3 h = p_piece.size * 0.5;
	if (p_piece.type == Piece::BOX) {
		for (const int sx : { -1, 1 }) {
			for (const int sy : { -1, 1 }) {
				for (const int sz : { -1, 1 }) {
					out.push_back(p_piece.center + Vector3(sx * h.x, sy * h.y, sz * h.z));
				}
			}
		}
	} else if (p_piece.type == Piece::CYLINDER) {
		for (int i = 0; i < 12; i++) {
			const double angle = Math::TAU * i / 12.0;
			for (const double y : { double(-h.y), double(h.y) }) {
				out.push_back(p_piece.center + Vector3(Math::cos(angle) * h.x, y, Math::sin(angle) * h.z));
			}
		}
	} else {
		for (const Vector<Vector3> &face : p_piece.faces) {
			for (const Vector3 &point : face) {
				if (!out.has(point)) {
					out.push_back(point);
				}
			}
		}
	}
	return out;
}

Ref<Shape3D> StudioPropShapes::piece_shape(const Piece &p_piece, Vector3 &r_offset) {
	r_offset = Vector3();
	if (p_piece.type == Piece::BOX) {
		Ref<BoxShape3D> box;
		box.instantiate();
		box->set_size(p_piece.size);
		r_offset = p_piece.center;
		return box;
	}
	if (p_piece.type == Piece::CYLINDER) {
		Ref<CylinderShape3D> cylinder;
		cylinder.instantiate();
		cylinder->set_radius(p_piece.size.x * 0.5);
		cylinder->set_height(p_piece.size.y);
		r_offset = p_piece.center;
		return cylinder;
	}
	Ref<ConvexPolygonShape3D> hull;
	hull.instantiate();
	hull->set_points(piece_points(p_piece));
	return hull;
}

void StudioPropShapes::clear_cache() {
	_cache.clear();
}
