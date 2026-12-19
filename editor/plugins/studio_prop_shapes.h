#pragma once

#include "core/math/aabb.h"
#include "core/math/transform_3d.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"
#include "scene/resources/3d/shape_3d.h"
#include "scene/resources/mesh.h"

// Procedural part shapes: the twin of runtime/core/prop_shapes.gd (see STUDIO_SPEC.md, "Procedural part
// shapes"). Every shape fills its part's "scale" box, centred on the part's origin (+Z is the back). Its own
// settings live in the part's optional "shape_params", which only holds values that differ from the default.
namespace StudioPropShapes {

enum ParamType {
	PARAM_FLOAT,
	PARAM_INT,
	PARAM_BOOL,
	PARAM_ENUM,
};

struct Spec {
	const char *key;
	ParamType type;
	double def; // PARAM_BOOL: 0 or 1. PARAM_ENUM: unused, the default is the first option.
	double min;
	double max;
	const char *options; // PARAM_ENUM: comma separated.
};

// What's solid: convex pieces used by physics shapes, walk solids, ray picking and collision wireframes alike.
struct Piece {
	enum Type {
		BOX,
		CYLINDER,
		HULL,
	};
	Type type = BOX;
	Vector3 center; // BOX and CYLINDER.
	Vector3 size;
	Vector<Vector<Vector3>> faces; // HULL.
};

PackedStringArray get_shapes(); // frame, tube, elbow, arch, stairs, railing, path.
bool is_round(const String &p_shape); // One diameter: z == x.
// The parameters a shape takes ("box": the bevel); nullptr and 0 for one without any.
const Spec *get_specs(const String &p_shape, int &r_count);
Vector3 default_size(const String &p_shape); // (1, 1, 1) for the shapes not built here.

Dictionary params(const String &p_shape, const Variant &p_stored); // Every parameter, in range.
Dictionary normalize_params(const String &p_shape, const Variant &p_stored); // Only what a part stores.
// The bevel a box of this size is drawn with: clamped here, never written back to the file.
real_t bevel_of(const Vector3 &p_size, const Variant &p_stored);
// Whether this part is built here (otherwise StudioPropBuilder's own primitive code makes it, unchanged).
bool handles(const String &p_shape, const Vector3 &p_size, const Variant &p_stored);
String stairs_collision(const Vector3 &p_size, const Variant &p_stored); // "ramp" or "steps".

// For parts handles() accepts. A beveled box has six surfaces in get_faces("box") order, the others one.
Ref<ArrayMesh> mesh(const String &p_shape, const Vector3 &p_size, const Variant &p_stored);
Vector<Piece> pieces(const String &p_shape, const Vector3 &p_size, const Variant &p_stored);
Vector<Vector3> piece_points(const Piece &p_piece); // A cylinder as 12 sides.
// The physics shape of a piece; r_offset is where it sits in the part's space.
Ref<Shape3D> piece_shape(const Piece &p_piece, Vector3 &r_offset);
void clear_cache();

// The box a part fills in its own space: its size, except a path, whose box is what's swept.
AABB local_aabb(const String &p_shape, const Vector3 &p_size, const Variant &p_stored);
// What a click hits: pieces(), but also for a path whose collision is "none".
Vector<Piece> pick_pieces(const String &p_shape, const Vector3 &p_size, const Variant &p_stored);

struct PathInfo {
	int samples = 0;
	double length = 0;
	bool tight_bend = false; // The profile folds over on the inside of a bend.
	bool custom_fallback = false; // An unusable custom outline is drawn as "rect".
};
PathInfo path_info(const Vector3 &p_size, const Variant &p_stored);
Vector<Vector3> path_line(const Vector3 &p_size, const Variant &p_stored); // The sampled centreline.
// Off while a point is dragged, so the drag doesn't flush the cache.
void set_caching(bool p_caching);

} // namespace StudioPropShapes
