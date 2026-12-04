#pragma once

#include "core/math/basis.h"
#include "core/math/vector3.h"
#include "core/string/ustring.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// Geometry behind the Prop Maker's tools (see STUDIO_SPEC.md, "3D props"). Everything works on part
// Dictionaries (StudioPropBuilder's) in the prop's authoring space; nothing here touches the editor UI.
namespace StudioPropTools {

Vector3 get_vec3(const Dictionary &p_dict, const String &p_key);
void set_vec3(Dictionary &r_dict, const String &p_key, const Vector3 &p_value);
Basis degrees_basis(const Vector3 &p_degrees);
Vector3 basis_degrees(const Basis &p_basis);

// A mirrored copy of p_part, flipped across the plane through the prop origin perpendicular to p_axis
// (face textures follow their faces).
Dictionary mirrored_part(const Dictionary &p_part, int p_axis);
// The index of a part with p_part's shape, position, size and rotation, other than p_exclude (-1: none).
int find_matching_part(const Array &p_parts, const Dictionary &p_part, int p_exclude = -1);

// Where the ray (unit p_dir) enters p_part, with the outward normal of the face it hits. Boxes, quads and
// wedges are exact, cylinders and cones 12-sided, spheres analytic. A ray starting inside misses.
bool raycast_part(const Dictionary &p_part, const Vector3 &p_origin, const Vector3 &p_dir, real_t &r_distance, Vector3 &r_normal);
// The shortest rotation taking p_from onto p_to (both unit).
Basis align_vectors(const Vector3 &p_from, const Vector3 &p_to);

// A new part of p_shape resting flat on a surface at p_point whose outward normal is p_normal.
Dictionary part_on_surface(const String &p_shape, const String &p_name, real_t p_size, const Vector3 &p_point, const Vector3 &p_normal);
// Copies of p_parts moved as one block so that p_parts[p_primary] rests flat on the surface.
Array parts_snapped_to_surface(const Array &p_parts, int p_primary, const Vector3 &p_point, const Vector3 &p_normal);
// Copies of p_sources stamped as one block: its bottom centre on p_point, its up along p_normal, turned
// p_spin radians about that normal and scaled by p_scale.
Array parts_stamped(const Array &p_sources, const Vector3 &p_point, const Vector3 &p_normal, real_t p_spin, real_t p_scale);

// The box parts left after cutting a rectangular opening through local axis p_axis (0: X, 2: Z). A doorway
// starts at the bottom (p_offset_v raises it); a window is centred, moved by the offsets. Empty with
// r_error set when it can't be done.
Array punch_opening(const Dictionary &p_part, bool p_window, int p_axis, real_t p_width, real_t p_height, real_t p_offset_h, real_t p_offset_v, String &r_error);
// A box turned into four walls p_thickness thick, with an optional floor and ceiling.
Array hollow_box(const Dictionary &p_part, real_t p_thickness, bool p_floor, bool p_ceiling, String &r_error);

// Closes a gap of up to p_tolerance between r_other and p_fixed, or trims r_other back so the two no longer
// overlap. Boxes and quads turned in 90 degree steps of each other only. 1: r_other changed, 0: nothing to
// do, -1: this pair isn't supported.
int flush_trim(const Dictionary &p_fixed, Dictionary &r_other, real_t p_tolerance);

// Rotation pivots on a part: 0 is the centre, then its 8 corners and 12 edge midpoints.
int get_pivot_count();
String get_pivot_label(int p_index);
Vector3 get_pivot_offset(int p_index, const Vector3 &p_size); // In the part's own space.

} // namespace StudioPropTools
