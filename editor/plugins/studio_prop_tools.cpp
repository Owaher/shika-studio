#include "studio_prop_tools.h"

#include "core/math/math_funcs.h"
#include "core/math/transform_3d.h"
#include "core/math/vector3i.h"
#include "core/templates/vector.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_shapes.h"

static constexpr real_t MIN_PIECE = real_t(0.01);
static constexpr int ROUND_SIDES = 12;

Vector3 StudioPropTools::get_vec3(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Variant());
	Vector3 out;
	if (value.get_type() == Variant::ARRAY) {
		const Array array = value;
		if (array.size() >= 3) {
			out = Vector3(double(array[0]), double(array[1]), double(array[2]));
		}
	}
	return out;
}

void StudioPropTools::set_vec3(Dictionary &r_dict, const String &p_key, const Vector3 &p_value) {
	Array array;
	array.push_back(Math::snapped(p_value.x, 0.0001));
	array.push_back(Math::snapped(p_value.y, 0.0001));
	array.push_back(Math::snapped(p_value.z, 0.0001));
	r_dict[p_key] = array;
}

Basis StudioPropTools::degrees_basis(const Vector3 &p_degrees) {
	return Basis::from_euler(Vector3(Math::deg_to_rad(p_degrees.x), Math::deg_to_rad(p_degrees.y), Math::deg_to_rad(p_degrees.z)));
}

Vector3 StudioPropTools::basis_degrees(const Basis &p_basis) {
	const Vector3 euler = p_basis.orthonormalized().get_euler();
	return Vector3(Math::rad_to_deg(euler.x), Math::rad_to_deg(euler.y), Math::rad_to_deg(euler.z));
}

// ---------------------------------------------------------------------------------------------
// Mirroring.

Dictionary StudioPropTools::mirrored_part(const Dictionary &p_part, int p_axis) {
	Dictionary copy = p_part.duplicate(true);
	const String shape = p_part.get("shape", "box");

	Vector3 position = get_vec3(p_part, "position");
	position[p_axis] = -position[p_axis];
	set_vec3(copy, "position", position);

	Vector3 flip(1, 1, 1);
	flip[p_axis] = -1;
	const Basis mirror = Basis::from_scale(flip);
	Basis basis = mirror * StudioPropBuilder::part_transform(p_part).basis * mirror;
	Vector3 size = get_vec3(p_part, "scale");
	if (shape == "wedge" && p_axis != 0) {
		// A reflected ramp is a ramp turned a quarter turn about X, with its Y and Z sizes swapped.
		basis = basis * Basis(Vector3(1, 0, 0), p_axis == 1 ? -Math::PI / 2 : Math::PI / 2);
		SWAP(size.y, size.z);
		set_vec3(copy, "scale", size);
	}
	if (StudioPropShapes::get_shapes().has(shape)) {
		// A procedural shape isn't symmetric on every axis, so the turn is made through one it is symmetric on:
		// Y for an elbow (its path lies flat), X for the others. Exact for all three mirror axes.
		Vector3 own(1, 1, 1);
		own[shape == "elbow" ? 1 : 0] = -1;
		basis = mirror * StudioPropBuilder::part_transform(p_part).basis * Basis::from_scale(own);
	}
	set_vec3(copy, "rotation_deg", basis_degrees(basis));
	if (shape == "path") {
		// The points themselves are reflected across X, and the outline with them.
		Dictionary params = StudioPropShapes::params(shape, p_part.get("shape_params", Variant()));
		const Array points = params["points"];
		for (int i = 0; i < points.size(); i++) {
			Dictionary point = points[i];
			for (const char *key : { "p", "in", "out" }) {
				Array value = point[key];
				value[0] = -double(value[0]);
			}
		}
		params["flip_profile"] = !bool(params["flip_profile"]);
		copy["shape_params"] = StudioPropShapes::normalize_params(shape, params);
	}

	// Face textures follow the faces they were on.
	Dictionary part_mat = copy.get("material", Dictionary());
	const Dictionary faces = part_mat.get("face_textures", Dictionary());
	Dictionary swapped;
	const String pairs[3][2] = { { "left", "right" }, { "top", "bottom" }, { "front", "back" } };
	const Array keys = faces.keys();
	for (const Variant &key : keys) {
		String face = key;
		if (shape == "box" || p_axis == 0) {
			if (face == pairs[p_axis][0]) {
				face = pairs[p_axis][1];
			} else if (face == pairs[p_axis][1]) {
				face = pairs[p_axis][0];
			}
		}
		swapped[face] = faces[key];
	}
	part_mat["face_textures"] = swapped;
	copy["material"] = part_mat;
	return copy;
}

int StudioPropTools::find_matching_part(const Array &p_parts, const Dictionary &p_part, int p_exclude) {
	const String shape = p_part.get("shape", "box");
	const Vector3 position = get_vec3(p_part, "position");
	const Vector3 size = StudioPropBuilder::part_size(p_part);
	const Basis basis = StudioPropBuilder::part_transform(p_part).basis;
	for (int i = 0; i < p_parts.size(); i++) {
		if (i == p_exclude) {
			continue;
		}
		const Dictionary other = p_parts[i];
		if (String(other.get("shape", "box")) != shape || get_vec3(other, "position").distance_to(position) > real_t(0.002)) {
			continue;
		}
		if (other.get("shape_params", Variant()) != p_part.get("shape_params", Variant())) {
			continue;
		}
		if (StudioPropBuilder::part_size(other).distance_to(size) > real_t(0.002)) {
			continue;
		}
		const Basis other_basis = StudioPropBuilder::part_transform(other).basis;
		bool same = true;
		for (int axis = 0; axis < 3; axis++) {
			same = same && other_basis.get_column(axis).distance_to(basis.get_column(axis)) < real_t(0.01);
		}
		if (same) {
			return i;
		}
	}
	return -1;
}

// ---------------------------------------------------------------------------------------------
// Rays and surfaces.

struct _FacePlane {
	Vector3 normal; // Outward, unit.
	real_t d = 0; // Inside is normal.dot(point) <= d.
};

static void _add_plane(Vector<_FacePlane> &r_planes, const Vector3 &p_normal, real_t p_d) {
	_FacePlane plane;
	plane.normal = p_normal;
	plane.d = p_d;
	r_planes.push_back(plane);
}

bool StudioPropTools::raycast_part(const Dictionary &p_part, const Vector3 &p_origin, const Vector3 &p_dir, real_t &r_distance, Vector3 &r_normal) {
	const Transform3D xf = StudioPropBuilder::part_transform(p_part);
	const Transform3D inverse = xf.affine_inverse();
	const Vector3 origin = inverse.xform(p_origin);
	const Vector3 dir = inverse.basis.xform(p_dir);
	const Vector3 size = StudioPropBuilder::part_size(p_part);
	const Vector3 half = size * 0.5;
	const String shape = p_part.get("shape", "box");

	if (StudioPropShapes::get_shapes().has(shape)) {
		// The nearest of its convex pieces, so a click goes through a doorway.
		const Variant shape_params = p_part.get("shape_params", Variant());
		bool hit = false;
		Vector3 hit_normal;
		for (const StudioPropShapes::Piece &piece : StudioPropShapes::pick_pieces(shape, size, shape_params)) {
			Vector<Vector<Vector3>> faces = piece.faces;
			if (piece.type != StudioPropShapes::Piece::HULL) {
				// Boxes, and a cylinder as its box's ring of 12.
				const Vector<Vector3> corners = StudioPropShapes::piece_points(piece);
				if (piece.type == StudioPropShapes::Piece::BOX) {
					const int quads[6][4] = { { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
					for (const int(&quad)[4] : quads) {
						faces.push_back({ corners[quad[0]], corners[quad[1]], corners[quad[2]], corners[quad[3]] });
					}
				} else {
					Vector<Vector3> low;
					Vector<Vector3> high;
					for (int i = 0; i + 1 < corners.size(); i += 2) {
						low.push_back(corners[i]);
						high.push_back(corners[i + 1]);
					}
					faces.push_back(low);
					faces.push_back(high);
					for (int i = 0; i < low.size(); i++) {
						const int j = (i + 1) % low.size();
						faces.push_back({ low[i], low[j], high[j], high[i] });
					}
				}
			}
			Vector3 centre;
			int count = 0;
			for (const Vector<Vector3> &face : faces) {
				for (const Vector3 &point : face) {
					centre += point;
					count++;
				}
			}
			centre /= real_t(MAX(count, 1));
			real_t enter = -Math::INF;
			real_t leave = Math::INF;
			Vector3 enter_normal;
			bool missed = false;
			for (const Vector<Vector3> &face : faces) {
				Vector3 normal;
				Vector3 middle;
				for (int i = 0; i < face.size(); i++) {
					normal += face[i].cross(face[(i + 1) % face.size()]);
					middle += face[i];
				}
				if (face.size() < 3 || normal.length_squared() < real_t(0.000000000001)) {
					continue;
				}
				middle /= real_t(face.size());
				normal.normalize();
				if (normal.dot(middle - centre) < 0) {
					normal = -normal;
				}
				const real_t denominator = normal.dot(dir);
				const real_t distance = normal.dot(middle - origin);
				if (Math::abs(denominator) < real_t(0.0000001)) {
					missed = missed || distance < 0;
					continue;
				}
				const real_t t = distance / denominator;
				if (denominator < 0) {
					if (t > enter) {
						enter = t;
						enter_normal = normal;
					}
				} else {
					leave = MIN(leave, t);
				}
			}
			if (missed || enter > leave || enter < 0 || (hit && enter >= r_distance)) {
				continue;
			}
			hit = true;
			r_distance = enter;
			hit_normal = enter_normal;
		}
		if (hit) {
			r_normal = xf.basis.xform(hit_normal).normalized();
		}
		return hit;
	}

	if (shape == "sphere") {
		const Vector3 o = origin / half;
		const Vector3 d = dir / half;
		const real_t a = d.dot(d);
		const real_t b = 2 * o.dot(d);
		const real_t c = o.dot(o) - 1;
		const real_t discriminant = b * b - 4 * a * c;
		if (discriminant < 0 || a <= 0) {
			return false;
		}
		const real_t t = (-b - Math::sqrt(discriminant)) / (2 * a);
		if (t < 0) {
			return false;
		}
		const Vector3 hit = origin + dir * t;
		r_distance = t;
		r_normal = xf.basis.xform(hit / (half * half)).normalized();
		return true;
	}

	Vector<_FacePlane> planes;
	if (shape == "wedge") {
		_add_plane(planes, Vector3(0, -1, 0), half.y);
		_add_plane(planes, Vector3(0, 0, 1), half.z);
		_add_plane(planes, Vector3(-1, 0, 0), half.x);
		_add_plane(planes, Vector3(1, 0, 0), half.x);
		_add_plane(planes, Vector3(0, size.z, -size.y).normalized(), 0); // The slope runs through the centre.
	} else if (shape == "cylinder" || shape == "cone") {
		const bool cone = shape == "cone";
		const real_t apothem = half.x * Math::cos(real_t(Math::PI) / ROUND_SIDES);
		_add_plane(planes, Vector3(0, -1, 0), half.y);
		if (!cone) {
			_add_plane(planes, Vector3(0, 1, 0), half.y);
		}
		for (int i = 0; i < ROUND_SIDES; i++) {
			const real_t angle = real_t(Math::TAU) * (i + real_t(0.5)) / ROUND_SIDES;
			if (cone) {
				const Vector3 normal = Vector3(Math::cos(angle) * size.y, apothem, Math::sin(angle) * size.y).normalized();
				_add_plane(planes, normal, normal.dot(Vector3(0, half.y, 0)));
			} else {
				_add_plane(planes, Vector3(Math::cos(angle), 0, Math::sin(angle)), apothem);
			}
		}
	} else {
		for (int axis = 0; axis < 3; axis++) {
			Vector3 normal;
			normal[axis] = 1;
			_add_plane(planes, normal, half[axis]);
			_add_plane(planes, -normal, half[axis]);
		}
	}

	real_t enter = -Math::INF;
	real_t leave = Math::INF;
	Vector3 enter_normal;
	for (const _FacePlane &plane : planes) {
		const real_t denominator = plane.normal.dot(dir);
		const real_t distance = plane.d - plane.normal.dot(origin);
		if (Math::abs(denominator) < real_t(0.0000001)) {
			if (distance < 0) {
				return false;
			}
			continue;
		}
		const real_t t = distance / denominator;
		if (denominator < 0) {
			if (t > enter) {
				enter = t;
				enter_normal = plane.normal;
			}
		} else {
			leave = MIN(leave, t);
		}
	}
	if (enter > leave || enter < 0) {
		return false;
	}
	r_distance = enter;
	r_normal = xf.basis.xform(enter_normal).normalized();
	return true;
}

Basis StudioPropTools::align_vectors(const Vector3 &p_from, const Vector3 &p_to) {
	const real_t dot = CLAMP(p_from.dot(p_to), real_t(-1), real_t(1));
	if (dot > real_t(0.99999)) {
		return Basis();
	}
	if (dot < real_t(-0.99999)) {
		const Vector3 side = Math::abs(p_from.x) < real_t(0.9) ? Vector3(1, 0, 0) : Vector3(0, 0, 1);
		return Basis(p_from.cross(side).normalized(), real_t(Math::PI));
	}
	return Basis(p_from.cross(p_to).normalized(), Math::acos(dot));
}

// The part's local axis that points away from a surface it rests on: a quad lies flat on it, facing out.
static Vector3 _rest_axis(const String &p_shape) {
	return p_shape == "quad" ? Vector3(0, 0, 1) : Vector3(0, 1, 0);
}

Dictionary StudioPropTools::part_on_surface(const String &p_shape, const String &p_name, real_t p_size, const Vector3 &p_point, const Vector3 &p_normal) {
	Dictionary part = StudioPropBuilder::default_part(p_shape, p_name);
	if (!StudioPropShapes::get_shapes().has(p_shape)) {
		set_vec3(part, "scale", Vector3(p_size, p_size, p_size)); // A procedural shape keeps its own proportions.
	}
	const Vector3 axis = _rest_axis(p_shape);
	const Basis basis = align_vectors(axis, p_normal);
	const Vector3 size = StudioPropBuilder::part_size(part);
	// A quad is lifted a hair off the surface so the two don't fight for the same pixels.
	const real_t lift = p_shape == "quad" ? size.z * real_t(0.5) + real_t(0.001) : -StudioPropBuilder::part_local_aabb(part).position.y;
	set_vec3(part, "rotation_deg", basis_degrees(basis));
	set_vec3(part, "position", p_point + p_normal * lift);
	return part;
}

Array StudioPropTools::parts_snapped_to_surface(const Array &p_parts, int p_primary, const Vector3 &p_point, const Vector3 &p_normal) {
	Array out;
	if (p_primary < 0 || p_primary >= p_parts.size()) {
		return out;
	}
	const Dictionary primary = p_parts[p_primary];
	const String shape = primary.get("shape", "box");
	const Vector3 axis = _rest_axis(shape);
	const Basis old_basis = StudioPropBuilder::part_transform(primary).basis;
	const Basis new_basis = align_vectors(axis, p_normal);
	const Basis turn = new_basis * old_basis.inverse();
	const Vector3 size = StudioPropBuilder::part_size(primary);
	const real_t half = shape == "quad" ? size.z * real_t(0.5) + real_t(0.001) : -StudioPropBuilder::part_local_aabb(primary).position.y;
	const Vector3 old_foot = get_vec3(primary, "position") - old_basis.xform(axis * half);
	for (int i = 0; i < p_parts.size(); i++) {
		Dictionary copy = Dictionary(p_parts[i]).duplicate(true);
		set_vec3(copy, "position", p_point + turn.xform(get_vec3(copy, "position") - old_foot));
		set_vec3(copy, "rotation_deg", basis_degrees(turn * StudioPropBuilder::part_transform(p_parts[i]).basis));
		out.push_back(copy);
	}
	return out;
}

Array StudioPropTools::parts_stamped(const Array &p_sources, const Vector3 &p_point, const Vector3 &p_normal, real_t p_spin, real_t p_scale) {
	Array out;
	AABB bounds;
	for (int i = 0; i < p_sources.size(); i++) {
		const Dictionary source = p_sources[i];
		const AABB box = StudioPropBuilder::part_transform(source).xform(StudioPropBuilder::part_local_aabb(source));
		bounds = i == 0 ? box : bounds.merge(box);
	}
	const Vector3 anchor(bounds.get_center().x, bounds.position.y, bounds.get_center().z);
	const Basis turn = Basis(p_normal, p_spin) * align_vectors(Vector3(0, 1, 0), p_normal);
	for (int i = 0; i < p_sources.size(); i++) {
		const Dictionary source = p_sources[i];
		Dictionary copy = source.duplicate(true);
		set_vec3(copy, "position", p_point + turn.xform((get_vec3(source, "position") - anchor) * p_scale));
		set_vec3(copy, "rotation_deg", basis_degrees(turn * StudioPropBuilder::part_transform(source).basis));
		set_vec3(copy, "scale", (get_vec3(source, "scale") * p_scale).maxf(MIN_PIECE));
		copy["editor_locked"] = false;
		out.push_back(copy);
	}
	return out;
}

// ---------------------------------------------------------------------------------------------
// Parametric cuts.

// A piece of the box p_part: centred at p_center in its space, p_size big, with its material.
static void _add_piece(Array &r_pieces, const Dictionary &p_part, const char *p_suffix, const Vector3 &p_center, const Vector3 &p_size) {
	if (p_size.x < MIN_PIECE || p_size.y < MIN_PIECE || p_size.z < MIN_PIECE) {
		return;
	}
	Dictionary piece = p_part.duplicate(true);
	piece["name"] = String(p_part.get("name", "Box")) + " " + p_suffix;
	StudioPropTools::set_vec3(piece, "position", StudioPropBuilder::part_transform(p_part).xform(p_center));
	StudioPropTools::set_vec3(piece, "scale", p_size);
	r_pieces.push_back(piece);
}

Array StudioPropTools::punch_opening(const Dictionary &p_part, bool p_window, int p_axis, real_t p_width, real_t p_height, real_t p_offset_h, real_t p_offset_v, String &r_error) {
	Array pieces;
	if (String(p_part.get("shape", "box")) != "box") {
		r_error = "Only Box parts can have an opening punched in them.";
		return pieces;
	}
	const Vector3 size = StudioPropBuilder::part_size(p_part);
	const int through = p_axis == 0 ? 0 : 2;
	const int across = through == 0 ? 2 : 0;
	const real_t width = CLAMP(p_width, MIN_PIECE, size[across]);
	const real_t height = CLAMP(p_height, MIN_PIECE, size.y);
	const real_t slack = (size[across] - width) * real_t(0.5);
	const real_t center = CLAMP(p_offset_h, -slack, slack);
	const real_t wanted_bottom = p_window ? p_offset_v - height * real_t(0.5) : -size.y * real_t(0.5) + MAX(p_offset_v, real_t(0));
	const real_t bottom = CLAMP(wanted_bottom, -size.y * real_t(0.5), size.y * real_t(0.5) - height);
	const real_t top = bottom + height;
	const real_t left = center - width * real_t(0.5);
	const real_t right = center + width * real_t(0.5);

	const auto add = [&](const char *p_suffix, real_t p_u0, real_t p_u1, real_t p_y0, real_t p_y1) {
		Vector3 piece_center;
		piece_center[across] = (p_u0 + p_u1) * real_t(0.5);
		piece_center.y = (p_y0 + p_y1) * real_t(0.5);
		Vector3 piece_size;
		piece_size[through] = size[through];
		piece_size[across] = p_u1 - p_u0;
		piece_size.y = p_y1 - p_y0;
		_add_piece(pieces, p_part, p_suffix, piece_center, piece_size);
	};
	add("Left", -size[across] * real_t(0.5), left, -size.y * real_t(0.5), size.y * real_t(0.5));
	add("Right", right, size[across] * real_t(0.5), -size.y * real_t(0.5), size.y * real_t(0.5));
	add("Top", left, right, top, size.y * real_t(0.5));
	add("Bottom", left, right, -size.y * real_t(0.5), bottom);
	if (pieces.is_empty()) {
		r_error = "The opening is as big as the whole box; make it smaller.";
	}
	return pieces;
}

Array StudioPropTools::hollow_box(const Dictionary &p_part, real_t p_thickness, bool p_floor, bool p_ceiling, String &r_error) {
	Array pieces;
	if (String(p_part.get("shape", "box")) != "box") {
		r_error = "Only Box parts can be hollowed.";
		return pieces;
	}
	const Vector3 size = StudioPropBuilder::part_size(p_part);
	const real_t t = MAX(p_thickness, MIN_PIECE);
	const real_t floor_height = p_floor ? t : real_t(0);
	const real_t ceiling_height = p_ceiling ? t : real_t(0);
	if (t * 2 >= size.x || t * 2 >= size.z || floor_height + ceiling_height >= size.y) {
		r_error = "The walls are too thick for this box.";
		return pieces;
	}
	const Vector3 half = size * 0.5;
	const real_t wall_height = size.y - floor_height - ceiling_height;
	const real_t wall_y = -half.y + floor_height + wall_height * real_t(0.5);
	_add_piece(pieces, p_part, "Front Wall", Vector3(0, wall_y, -half.z + t * real_t(0.5)), Vector3(size.x, wall_height, t));
	_add_piece(pieces, p_part, "Back Wall", Vector3(0, wall_y, half.z - t * real_t(0.5)), Vector3(size.x, wall_height, t));
	_add_piece(pieces, p_part, "Left Wall", Vector3(-half.x + t * real_t(0.5), wall_y, 0), Vector3(t, wall_height, size.z - t * 2));
	_add_piece(pieces, p_part, "Right Wall", Vector3(half.x - t * real_t(0.5), wall_y, 0), Vector3(t, wall_height, size.z - t * 2));
	if (p_floor) {
		_add_piece(pieces, p_part, "Floor", Vector3(0, -half.y + t * real_t(0.5), 0), Vector3(size.x, t, size.z));
	}
	if (p_ceiling) {
		_add_piece(pieces, p_part, "Ceiling", Vector3(0, half.y - t * real_t(0.5), 0), Vector3(size.x, t, size.z));
	}
	return pieces;
}

int StudioPropTools::flush_trim(const Dictionary &p_fixed, Dictionary &r_other, real_t p_tolerance) {
	const String fixed_shape = p_fixed.get("shape", "box");
	const String shape = r_other.get("shape", "box");
	if ((fixed_shape != "box" && fixed_shape != "quad") || (shape != "box" && shape != "quad")) {
		return -1;
	}
	const Transform3D fixed_xf = StudioPropBuilder::part_transform(p_fixed);
	const Transform3D other_xf = StudioPropBuilder::part_transform(r_other);
	const Basis to_fixed = fixed_xf.basis.inverse();
	const Basis relative = to_fixed * other_xf.basis;
	int axis_map[3] = { 0, 1, 2 }; // The other part's axis lying along each of the fixed part's.
	for (int k = 0; k < 3; k++) {
		const Vector3 column = relative.get_column(k);
		for (int a = 0; a < 3; a++) {
			const real_t value = Math::abs(column[a]);
			if (value > real_t(0.999)) {
				axis_map[a] = k;
			} else if (value > real_t(0.01)) {
				return -1;
			}
		}
	}
	const Vector3 fixed_half = StudioPropBuilder::part_size(p_fixed) * 0.5;
	const Vector3 other_size = StudioPropBuilder::part_size(r_other);
	const Vector3 center = to_fixed.xform(other_xf.origin - fixed_xf.origin);
	Vector3 half;
	Vector3 overlap;
	int gaps = 0;
	int gap_axis = 0;
	for (int a = 0; a < 3; a++) {
		half[a] = other_size[axis_map[a]] * real_t(0.5);
		overlap[a] = fixed_half[a] + half[a] - Math::abs(center[a]);
		if (overlap[a] < -p_tolerance) {
			return 0; // Too far apart to be a seam.
		}
		if (overlap[a] < real_t(-0.0001)) {
			gaps++;
			gap_axis = a;
		}
	}
	if (gaps > 1) {
		return 0;
	}
	if (gaps == 1) {
		for (int a = 0; a < 3; a++) {
			if (a != gap_axis && overlap[a] <= real_t(0.0001)) {
				return 0; // They only meet at an edge.
			}
		}
		const real_t side = center[gap_axis] < 0 ? real_t(-1) : real_t(1);
		set_vec3(r_other, "position", other_xf.origin + fixed_xf.basis.get_column(gap_axis) * side * overlap[gap_axis]);
		return 1;
	}
	if (overlap.x <= real_t(0.0001) || overlap.y <= real_t(0.0001) || overlap.z <= real_t(0.0001)) {
		return 0; // Already flush.
	}
	int best = -1;
	for (int a = 0; a < 3; a++) {
		const bool thin_quad = shape == "quad" && axis_map[a] == 2;
		if (!thin_quad && overlap[a] <= half[a] * 2 - MIN_PIECE && (best < 0 || overlap[a] < overlap[best])) {
			best = a;
		}
	}
	if (best < 0) {
		return -1; // Swallowed whole: nothing sensible to trim.
	}
	const real_t side = center[best] < 0 ? real_t(-1) : real_t(1);
	Vector3 size = get_vec3(r_other, "scale");
	size[axis_map[best]] = other_size[axis_map[best]] - overlap[best];
	set_vec3(r_other, "scale", size);
	set_vec3(r_other, "position", other_xf.origin + fixed_xf.basis.get_column(best) * side * overlap[best] * real_t(0.5));
	return 1;
}

// ---------------------------------------------------------------------------------------------
// Pivots.

// The 8 corners (no zero component), then the 12 edge midpoints (one zero component).
static Vector<Vector3i> _pivot_signs() {
	Vector<Vector3i> signs;
	for (int zeros = 0; zeros <= 1; zeros++) {
		for (int y = -1; y <= 1; y++) {
			for (int x = -1; x <= 1; x++) {
				for (int z = -1; z <= 1; z++) {
					if (int(x == 0) + int(y == 0) + int(z == 0) == zeros) {
						signs.push_back(Vector3i(x, y, z));
					}
				}
			}
		}
	}
	return signs;
}

int StudioPropTools::get_pivot_count() {
	return _pivot_signs().size() + 1;
}

String StudioPropTools::get_pivot_label(int p_index) {
	const Vector<Vector3i> signs = _pivot_signs();
	if (p_index <= 0 || p_index > signs.size()) {
		return "Centre";
	}
	const Vector3i s = signs[p_index - 1];
	PackedStringArray words;
	if (s.y != 0) {
		words.push_back(s.y < 0 ? "Bottom" : "Top");
	}
	if (s.z != 0) {
		words.push_back(s.z < 0 ? "Front" : "Back");
	}
	if (s.x != 0) {
		words.push_back(s.x < 0 ? "Left" : "Right");
	}
	return String(words.size() == 3 ? "Corner: " : "Edge: ") + String(" ").join(words);
}

Vector3 StudioPropTools::get_pivot_offset(int p_index, const Vector3 &p_size) {
	const Vector<Vector3i> signs = _pivot_signs();
	if (p_index <= 0 || p_index > signs.size()) {
		return Vector3();
	}
	const Vector3i s = signs[p_index - 1];
	return Vector3(s.x, s.y, s.z) * p_size * 0.5;
}
