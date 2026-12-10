#pragma once

#include "core/math/aabb.h"
#include "core/math/color.h"
#include "core/math/transform_3d.h"
#include "core/string/ustring.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

class Light3D;
class MeshInstance3D;
class Node;
class Node3D;
class Sprite3D;

// The shared 3D prop builder (Milestone 1, see STUDIO_SPEC.md, "3D props"). A prop is a JSON file,
// res://props/<id>.json: {id, name, tags, pivot_preset, has_collision, parts: [{name, shape, position,
// rotation_deg, scale, material, editor_locked}], lights: [{name, type, position, rotation_deg, color,
// energy, range, spot_angle, god_ray, ray_opacity, shadow_enabled, editor_locked}], opacity}. A part has an
// "opacity" of its own too (0..1, default 1), multiplied by the prop's. "scale" is the part's size in metres (every shape is 1 x 1 x 1 at
// scale [1, 1, 1]); sizes go into the mesh, never into the node, so a triplanar texture keeps its
// tiling when a part is resized. The Assets tab (Prop Maker), the Database's Prop Library and the
// future Side Scroll and Maps editors all build their Node3D from the same JSON through build().
namespace StudioPropBuilder {

struct Options {
	bool collision = false; // A StaticBody3D with one CollisionShape3D per part, when the prop has_collision.
	bool wireframe = false; // Debug lines of those collision shapes, when the prop has_collision.
	bool apply_pivot = true; // Moves the parts so the pivot preset sits at the node's origin. The Prop Maker edits with this off.
};

// Vocabulary.
PackedStringArray get_shapes(); // box, wedge, cylinder, sphere, cone, quad.
PackedStringArray get_pivot_presets(); // bottom_center, center, back_center.
// The faces with their own texture slot: box (top, bottom, front, back, left, right) and wedge (slope,
// bottom, back, left, right). Other shapes have none.
PackedStringArray get_faces(const String &p_shape);

// Data.
Dictionary default_material();
Dictionary default_part(const String &p_shape, const String &p_name);
Dictionary default_light(const String &p_type, const String &p_name); // "omni" or "spot".
// A prop with every key present and in range (unknown keys are kept), or an empty Dictionary when
// p_data isn't a Dictionary with a "parts" array.
Dictionary normalize(const Variant &p_data);
// Lowercase a-z, 0-9 and _ only (other runs become one _, ends trimmed).
String slugify(const String &p_text);
String path_for_id(const String &p_id);
Dictionary read_prop(const String &p_path); // Normalized, or empty when unreadable or not a prop.
Error write_prop(const String &p_path, const Dictionary &p_prop);
// Every res://props/*.json that is a prop, then every *.glb (nested folders included), sorted.
PackedStringArray list_prop_files();

// Opacity, shared by every 3D view (see STUDIO_SPEC.md, "Opacity").
real_t read_opacity(const Dictionary &p_item); // "opacity" in 0..1; 1 when unset.
// The sprite's alpha. Fully opaque sprites keep the alpha-cut discard pixel art needs; others blend.
void apply_sprite_opacity(Sprite3D *p_sprite, real_t p_opacity);
// Every Sprite3D and mesh under p_root. Below 1 a mesh gets its own see-through copy of each material (alpha
// multiplied by p_opacity, so nested opacities multiply); at 1 nothing changes. Shadow blobs, god rays and
// collision lines are left alone.
void apply_opacity(Node *p_root, real_t p_opacity);

// Geometry in the prop's authoring space (parts as stored, before the pivot).
Transform3D part_transform(const Dictionary &p_part); // Position and rotation only.
Vector3 part_size(const Dictionary &p_part); // Quads are 0.02 thick; round shapes have z == x.
AABB part_local_aabb(const Dictionary &p_part); // Centred on the part's origin.
AABB prop_bounds(const Dictionary &p_prop); // Of every part, empty (size zero) with no parts.
Vector3 pivot_point(const Dictionary &p_prop); // Where the pivot preset sits in authoring space.

// The Light3D for one entry of a prop's "lights", placed in the prop's authoring space. A light with
// "god_ray" carries volumetric rays (StudioGodRays) and casts shadows.
Light3D *make_light(const Dictionary &p_light);

// Building. The caller owns the returned node (nullptr when a .glb can't be loaded).
Node3D *build(const Dictionary &p_prop, const Options &p_options = Options());
Node3D *build_glb(const String &p_path, bool p_wireframe);
// Props by ID (Side Scroll scenes): res://props/<id>.json, else <id>.glb. Empty path when neither exists.
String resolve_prop_id(const String &p_id);
Node3D *build_by_id(const String &p_id, const Options &p_options = Options()); // nullptr when not found.
AABB bounds_by_id(const String &p_id); // With the pivot applied; empty when not found.
// Bounds of the meshes under p_root, in p_root's space, skipping its collision debug lines.
AABB node_bounds(Node3D *p_root);

} // namespace StudioPropBuilder
