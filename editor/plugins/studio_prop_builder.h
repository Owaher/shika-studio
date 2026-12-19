#pragma once

#include "core/math/aabb.h"
#include "core/math/color.h"
#include "core/math/transform_3d.h"
#include "core/string/ustring.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"
#include "scene/resources/material.h"

class Light3D;
class MeshInstance3D;
class Node;
class Node3D;
class RigidBody3D;
class Sprite3D;
class StaticBody3D;

// The shared 3D prop builder (Milestone 1, see STUDIO_SPEC.md, "3D props"). A prop is a JSON file,
// res://props/<id>.json: {id, name, tags, pivot_preset, has_collision, parts: [{name, shape, position,
// rotation_deg, scale, material, editor_locked}], lights: [{name, type, position, rotation_deg, color,
// energy, range, spot_angle, god_ray, ray_opacity, shadow_enabled, editor_locked}], opacity}, plus the
// optional physics keys (see "Physics" below). A part has an
// "opacity" of its own too (0..1, default 1), multiplied by the prop's. "scale" is the part's size in metres (every shape is 1 x 1 x 1 at
// scale [1, 1, 1]); sizes go into the mesh, never into the node, so a triplanar texture keeps its
// tiling when a part is resized. The Assets tab (Prop Maker), the Database's Prop Library and the
// future Side Scroll and Maps editors all build their Node3D from the same JSON through build().
namespace StudioPropBuilder {

// Physics (see STUDIO_SPEC.md, "Physics props"). A prop's "physics_mode" is static (default), dynamic (a
// RigidBody3D that falls and settles) or pushable (dynamic, upright, and nudged by the player).
enum PhysicsState {
	PHYSICS_OFF, // Every prop builds as before (Prop Maker, Prop Library, thumbnails).
	PHYSICS_FROZEN, // Moving props build as a RigidBody3D, frozen and asleep (Side Scroll / Maps editors, Event Previewer).
	PHYSICS_ACTIVE, // Moving props simulate (Play tab, game runtime).
};

struct Options {
	bool collision = false; // A StaticBody3D with one CollisionShape3D per part, when the prop has_collision.
	bool wireframe = false; // Debug lines of those collision shapes, when the prop has_collision.
	bool apply_pivot = true; // Moves the parts so the pivot preset sits at the node's origin. The Prop Maker edits with this off.
	PhysicsState physics = PHYSICS_OFF;
	Dictionary physics_override; // A placed prop_3d object: its own physics keys win over the prop's.
	Vector3 scale = Vector3(1, 1, 1); // A moving prop's object scale, baked into its parts (a body can't be scaled).
};

// Vocabulary.
PackedStringArray get_shapes(); // box, wedge, cylinder, sphere, cone, quad.
PackedStringArray get_pivot_presets(); // bottom_center, center, back_center.
// The faces with their own texture slot: box (top, bottom, front, back, left, right) and wedge (slope,
// bottom, back, left, right). Other shapes have none.
PackedStringArray get_faces(const String &p_shape);

// Data.
Dictionary default_material();
// Every material key present and in range; "preset", "preset_overrides" and "face_presets" only when set.
Dictionary normalize_material(const Variant &p_source);
// What a part material (or one face of it) renders as, with linked presets applied (studio_material_presets.h).
Dictionary effective_material(const Dictionary &p_material, const String &p_face = String());
PackedStringArray get_transparency_modes(); // auto, opaque, alpha, scissor, hash.
PackedStringArray get_cull_modes(); // auto, back, front, disabled.
// The StandardMaterial3D of a normalized part material (no foliage shader).
Ref<StandardMaterial3D> make_standard_material(const Dictionary &p_material, bool p_double_sided);
// Every texture a part renders with (face textures and linked presets included), without repeats.
PackedStringArray part_texture_paths(const Dictionary &p_part);
// Every preset ID the prop's parts and faces link to, without repeats.
PackedStringArray material_preset_ids(const Dictionary &p_prop);
Dictionary default_part(const String &p_shape, const String &p_name);
Dictionary default_light(const String &p_type, const String &p_name); // "omni" or "spot".
// A prop with every key present and in range (unknown keys are kept), or an empty Dictionary when
// p_data isn't a Dictionary with a "parts" array.
Dictionary normalize(const Variant &p_data);
// Lowercase a-z, 0-9 and _ only (other runs become one _, ends trimmed).
String slugify(const String &p_text);
String path_for_id(const String &p_id);
Dictionary read_prop(const String &p_path); // Normalized, or empty when unreadable or not a prop. Cached.
// Forgets every parsed file and the ID index. The plugin also calls it on shutdown, with clear_model_cache().
void clear_prop_cache();
// Grows whenever a cached prop is rewritten, reparsed or forgotten, for caches built on top of this one.
uint64_t get_cache_generation();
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

// 3D model props (see STUDIO_SPEC.md, "3D model props"). A prop with a "model_path" (res://...glb or .gltf)
// builds that PackedScene instead of parts: {model_path, base_scale [x, y, z], pivot_preset, has_collision,
// collision_mode "auto" | "custom", collision_size, collision_offset, tint, opacity, model_aabb}. "parts" stays
// an empty array so every reader that expects a prop keeps working. prop_bounds() of a model prop is the
// model's AABB times base_scale, so pivot_point(), bounds_by_id() and the walk solids need no special case.
bool is_model_prop(const Dictionary &p_prop);
// The unscaled AABB of the meshes of p_model_path (cached per file and modified time); p_fallback is the
// prop's stored "model_aabb", used when the file can't be loaded. Empty when neither is usable.
AABB model_bounds(const String &p_model_path, const Dictionary &p_fallback = Dictionary(), const String &p_node_path = String());
// Whether p_node_path names a 3D node inside the model (never the model's root).
bool model_has_node(const String &p_model_path, const String &p_node_path);
// Candidate node_paths for Split GLB into Props: the root's top-level 3D children, or every MeshInstance3D.
PackedStringArray model_node_paths(const String &p_model_path, bool p_meshes_only);
// The model's collision box in the prop's pivoted space (before the object's transform): the scaled model
// bounds in "auto" mode, collision_size centred on collision_offset in "custom" mode.
AABB model_collision_box(const Dictionary &p_prop);
// A new model prop (normalized) for p_model_path, measured now: bottom_center pivot, scale 1, auto collision.
Dictionary make_model_prop(const String &p_id, const String &p_name, const String &p_model_path);
// Multiplies p_tint into every mesh material under p_root (on copies; white changes nothing).
void apply_tint(Node *p_root, const Color &p_tint);
void clear_model_cache();

// Geometry in the prop's authoring space (parts as stored, before the pivot).
Transform3D part_transform(const Dictionary &p_part); // Position and rotation only.
Vector3 part_size(const Dictionary &p_part); // Quads are 0.02 thick; round shapes have z == x.
AABB part_local_aabb(const Dictionary &p_part); // Centred on the part's origin.
AABB prop_bounds(const Dictionary &p_prop); // Of every part, empty (size zero) with no parts.
Vector3 pivot_point(const Dictionary &p_prop); // Where the pivot preset sits in authoring space.

// The Light3D for one entry of a prop's "lights", placed in the prop's authoring space. A light with
// "god_ray" carries volumetric rays (StudioGodRays) and casts shadows.
Light3D *make_light(const Dictionary &p_light);

// Physics. Keys: physics_mode, mass (1.0), friction (0.8), bounce (0.1), gravity_scale (1.0), push_impulse
// (2.5). A prop stores them only when set; a placed object's own keys override the prop's ("" or a missing key
// means "use the prop's").
PackedStringArray get_physics_modes(); // static, dynamic, pushable.
PackedStringArray get_physics_keys(); // physics_mode, mass, friction, bounce, gravity_scale, push_impulse.
Dictionary physics_defaults();
Variant clamp_physics_value(const String &p_key, const Variant &p_value); // Nil when p_value isn't usable.
// Every physics key, in range: the prop's values with p_override's on top.
Dictionary resolve_physics(const Dictionary &p_prop, const Dictionary &p_override = Dictionary());
bool physics_moves(const Dictionary &p_physics); // dynamic or pushable.
// The prop's RigidBody3D under a placed object's holder (or the holder's prop root itself), else nullptr.
RigidBody3D *find_body(Node *p_node);
// A flat floor for moving props at height p_y (a WorldBoundaryShape3D), named "PhysicsFloor".
StaticBody3D *make_physics_floor(real_t p_y);
// A pushable body gets push_impulse along p_direction (flattened, normalized), at most every PUSH_INTERVAL_MSEC.
// True when it was pushed.
static constexpr uint64_t PUSH_INTERVAL_MSEC = 200;
bool push_body(RigidBody3D *p_body, const Vector3 &p_direction);

// Building. The caller owns the returned node (nullptr when a .glb can't be loaded). With Options::physics
// on and a dynamic or pushable prop, the returned "Prop" is a RigidBody3D: one CollisionShape3D per part
// (whatever has_collision says), the "Parts" node scaled by Options::scale.
Node3D *build(const Dictionary &p_prop, const Options &p_options = Options());
Node3D *build_glb(const String &p_path, bool p_wireframe);
// Props by ID (Side Scroll scenes): res://props/<id>.json, else <id>.glb. Empty path when neither exists.
String resolve_prop_id(const String &p_id);
Node3D *build_by_id(const String &p_id, const Options &p_options = Options()); // nullptr when not found.
AABB bounds_by_id(const String &p_id); // With the pivot applied; empty when not found.
// Bounds of the meshes under p_root, in p_root's space, skipping its collision debug lines.
AABB node_bounds(Node3D *p_root);

} // namespace StudioPropBuilder
