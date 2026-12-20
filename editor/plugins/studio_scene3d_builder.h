
#pragma once

#include "core/math/aabb.h"
#include "core/math/transform_3d.h"
#include "core/math/vector2.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "editor/plugins/studio_terrain.h"
#include "scene/3d/sprite_3d.h"
#include "core/variant/dictionary.h"
#include "scene/resources/camera_attributes.h"
#include "scene/resources/environment.h"
#include "editor/plugins/studio_edit_timing.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/texture.h"

class MeshInstance3D;
class Node3D;
class Sprite3D;

// Side Scroll 3D scenes (Milestone 2, see STUDIO_SPEC.md, "Side Scroll 3D scenes"): res://scenes/<id>.json
// with "world": "3d" holds a camera (with named Camera Angle Markers), an environment, lights and
// objects (3D props, Sprite3D cutouts, NPCs, the player spawn and Area3D triggers). The Side Scroll
// editor and the future runtime build their Node3D from the same JSON through build().
namespace StudioScene3D {

// SHIKA_EDITOR_TIMING=1: where build() spends its prop time, in microseconds. studio_prop_builder.cpp adds
// to prop_times, which is null outside a timed build.
struct PropTimes {
	uint64_t lookup = 0;
	uint64_t normalize = 0;
	uint64_t parts = 0;
	uint64_t instantiate = 0;
	uint64_t tint = 0;
};
extern PropTimes *prop_times;

struct BuildOptions {
	bool editor = false; // Editor visuals: trigger wireframes, light icons, Camera Angle Marker gizmos.
	bool show_camera = false; // Editor only: the scene camera as a mesh with a view-frustum cone.
	// StudioPropBuilder::PhysicsState for dynamic / pushable props: FROZEN (1, a sleeping RigidBody3D) by
	// default; ACTIVE (2, the Play tab) simulates them on a "PhysicsFloor" at floor_height, and gives the
	// scene's solid static props a StaticBody3D to land on.
	int physics = 1;
	StudioEditTiming::Stages *timing = nullptr; // Editor only: set with SHIKA_EDITOR_TIMING=1.
};

bool is_3d(const Dictionary &p_scene);
// Objects whose box is their "size" (trigger volumes and crowd zones), so they have no scale.
bool is_box_kind(const String &p_kind);
// Phase 2: a prop_3d with no prop_id that keeps its own parts in "prop" ({pivot_preset, has_collision, parts}).
bool has_inline_prop(const Dictionary &p_object);
// Sprite Media (Add Media > Sprite Media): a "sprite_2d" with "media_type": "sprite". Its sheet is cut into
// "media_hframes" x "media_vframes" cells, "media_frames" picks the cells to play ("0-3, 6"; empty: all of
// them), "media_fps" and "media_loop" run them. Other sprites are static images.
bool is_sprite_media(const Dictionary &p_object);
void apply_sprite_media_defaults(Dictionary &r_object);
// The cells "media_frames" names, each clamped to the sheet; every cell when it is empty or names none.
Vector<int> sprite_media_cells(const Dictionary &p_object);
// The facing a character sheet draws for an object's "facing": the RPG sheet has all four (default down),
// a side scroll sheet only left (mirrored) and right.
String sheet_facing(const Dictionary &p_object, bool p_rpg);
// Tints the god rays under a built light (nothing when it has none).
void set_god_ray_color(Node3D *p_light, const Color &p_color);
// Hierarchy folders ("folders": [{id, name, collapsed, editor_locked}]; objects and lights name theirs in
// "folder_id"). The runtime ignores them.
Dictionary find_folder(const Dictionary &p_scene, const String &p_folder_id);
// Locked itself ("editor_locked") or in a locked folder.
bool is_item_locked(const Dictionary &p_scene, const Dictionary &p_item);
Dictionary default_scene(const String &p_id, const String &p_title);
// A new 3D map (res://maps, Milestone 3 Part 2): "movement": "free" and a high, tilted camera.
Dictionary default_map(const String &p_id, const String &p_title);
// Every key present (unknown keys are kept); objects get missing IDs.
Dictionary normalize(const Dictionary &p_scene);
// A new 3D scene from a 2D one: pixels become metres (100 px = 1 m) about the scene's centre and floor;
// props and cast become sprites and NPCs, the Player a player_spawn, exits and triggers trigger volumes.
// Layers aren't converted.
Dictionary convert_from_2d(const Dictionary &p_scene_2d, const String &p_new_id);

Dictionary default_object(const String &p_kind);
Dictionary default_light(const String &p_type);
// A new scene's "environment": colours, ambient light, and the fog, sky and glow blocks (all off).
Dictionary default_environment();
// The settings a file only holds when they are set (ambient / reflection sources, the fog extras, SSR, SDFGI,
// volumetric fog, adjustments), with the values used for a missing key. normalize() never adds them.
Dictionary optional_environment();
// "camera.dof", likewise optional: {near: {enabled, distance, transition}, far: {...}, amount}.
Dictionary default_dof();
// The camera's depth of field (null when neither side is on). The caller puts it on the camera that shows the
// scene's shot, never on a free-flying one.
Ref<CameraAttributesPractical> make_camera_attributes(const Dictionary &p_scene);
// The limits normalize() holds numbers to, by field path ("environment.glow.intensity"). The schema tools
// (StudioAI) read the same table.
struct NumberRange {
	const char *path;
	double min;
	double max;
};
const NumberRange *get_number_ranges(int &r_count);
Dictionary default_marker(const String &p_id, const Transform3D &p_from, real_t p_fov);

Vector3 get_vec3(const Dictionary &p_dict, const String &p_key, const Vector3 &p_default = Vector3());
void set_vec3(Dictionary &r_dict, const String &p_key, const Vector3 &p_value);
// Position and rotation_deg.
Transform3D item_transform(const Dictionary &p_item);
// item_transform with the object's scale ("scale" for props and sprites).
Transform3D object_transform(const Dictionary &p_object);
// A Camera Angle Marker of p_scene's camera by ID (empty when there is none).
Dictionary find_marker(const Dictionary &p_scene, const String &p_marker_id);
// The node build() made for the object with this ID (each object node carries it as the
// "studio_object_id" meta), or nullptr.
Node3D *find_object_node(Node3D *p_root, const String &p_object_id);
// Tile batching: build() draws 2+ identical, fully opaque tile_3d objects (same StudioTiles::batch_key())
// as one MultiMeshInstance3D ("TileBatch<n>", "studio_tile_batch" meta). Each tile still has its own
// holder node (find_object_node() finds it) carrying "studio_batch_node" (the batch node itself) and
// "studio_batch_index"; it has no mesh of its own while batched.
// find_object_node(), and for a batched tile first moves it out of its batch: its instance is hidden and the
// holder gets its own mesh, so code that moves, hides or fades one object's node (Transform Prop) can.
Node3D *editable_object_node(Node3D *p_root, const Dictionary &p_object);

// The object's box before its transform: props use their built bounds (pivot applied), sprites their
// texture size (anchored at the feet), triggers their size. An NPC drawn from its character's sheet uses
// that sheet's frame size, which depends on p_scene's sprite_sheet / movement.
AABB object_local_bounds(const Dictionary &p_object, const Dictionary &p_scene = Dictionary());

// The render layer (20) of cutout and character sprites, their blob shadows and balloons. Cameras, lights and
// probes see it by default; a decal skips it unless its "affect_sprites" is on.
static constexpr uint32_t SPRITE_LAYER = 1u << 19;

// The 3D sprite keys of an object laid over its character record's "sprite3d" block (the object wins), with
// every default filled in and every value clamped. All optional in the JSON.
Dictionary sprite_settings(const Dictionary &p_object, const Dictionary &p_record = Dictionary());
// p_object's character record from characters.json, or {}.
Dictionary character_record(const Dictionary &p_object);
// "pixel_size" in metres (a number or a numeric string), else 0.01.
double sprite_pixel_size(const Dictionary &p_object);

// The setup every cutout and character sprite shares: by default transparent pixels are discarded (so a quad
// never depth-sorts against god rays or fog) and pixel art (p_nearest) samples without mipmaps. p_settings:
// sprite_settings(), or {} for the defaults.
void configure_sprite(Sprite3D *p_sprite, bool p_nearest, const Dictionary &p_settings = Dictionary());
// Puts a p_height_px tall frame's feet at p_base. A positive "ground_offset_px" moves the art down by that
// many texture pixels; with "billboard_pivot" "feet" the sprite turns about its feet instead of its centre.
void anchor_sprite(Sprite3D *p_sprite, real_t p_height_px, const Vector3 &p_base = Vector3());
// The "alpha_cut" configure_sprite() gave the sprite (discard when it never ran).
SpriteBase3D::AlphaCutMode configured_alpha_cut(const Sprite3D *p_sprite);

// Side Scroll: a character that has just stopped after walking shows its main idle unmirrored, whichever
// way it walked. Facing set any other way (placed, Set Position, turning to talk) still mirrors.
struct IdleRest {
	bool walking = false;
	String facing; // The facing it stopped with ("" when not at rest after a walk).

	// Call once per sprite update; true while the idle should be drawn unmirrored.
	bool update(bool p_moving, const String &p_facing) {
		if (p_moving) {
			walking = true;
			facing = String();
			return false;
		}
		if (walking) {
			walking = false;
			facing = p_facing;
		} else if (facing != p_facing) {
			facing = String();
		}
		return !facing.is_empty();
	}
	// The facing was set deliberately.
	void clear() {
		walking = false;
		facing = String();
	}
};

// Character sheets (Milestone 3 QoL): shared by the builder (NPCs show their idle frame in the editor) and
// the Play tab, so both pick the same cells.
// The cells of a sheet animation: its "frames", else frame_count cells from row * columns + start_frame.
Vector<int> animation_cells(const Dictionary &p_animation, int p_columns);
// The frame of p_sheet now. p_rpg: the top-down sheet (rpg_columns x rpg_rows, a row per facing down /
// left / right / up, rpg_animations walk_<facing> / idle_<facing> / idle, else a 0-1-2-1 walk). Otherwise
// the sidescroller sheet (columns x rows, "walk" / "idle" / p_animation; it faces right and left mirrors).
// Facing "up" / "down" on a sidescroller sheet plays walk_up / walk_down (idle_up / idle_down standing);
// without those frames it plays walk / idle facing p_side_facing, the last "left" or "right".
// p_rested (see IdleRest) draws a sidescroller sheet's main idle unmirrored.
bool character_frame(const Dictionary &p_record, const Ref<Texture2D> &p_sheet, bool p_rpg, const String &p_facing, bool p_moving, const String &p_animation, real_t p_time, Rect2 &r_region, bool &r_mirror, const String &p_side_facing = String(), bool p_rested = false);
// Whether characters in p_scene use their RPG sheet: sprite_sheet "rpg", or "auto" with free movement.
bool uses_rpg_sheet(const Dictionary &p_scene);
// res://data/characters.json "characters" by ID (cached until the file changes).
Dictionary load_characters();
// The sheet a character uses: the RPG sheet when p_rpg and it has one, else its sidescroller sheet (null
// when it has neither). r_rpg says which.
Ref<Texture2D> character_sheet(const Dictionary &p_record, bool p_rpg, bool &r_rpg);

// ---------------------------------------------------------------------------------------------
// Walkable surfaces (see STUDIO_SPEC.md, "3D elevation"). Analytic, so nothing needs physics: each part
// of a solid prop_3d is a convex solid of planar faces in world space.
static constexpr real_t WALK_FOOT_RADIUS = real_t(0.25); // The footprint is a square this far from the feet.
static constexpr real_t WALK_BODY_HEIGHT = real_t(1.6);
static constexpr real_t WALK_STEP_HEIGHT = real_t(0.45); // The highest rise or snapped drop per step.
static constexpr real_t WALK_MAX_SLOPE_DEGREES = real_t(50.0);

struct WalkFace {
	Vector<Vector3> points; // A convex polygon.
	Vector3 normal; // Outward, unit.
};

struct WalkSolid {
	Vector<WalkFace> faces;
	AABB bounds;
	bool standable = true; // Spheres and cones block, but can't be stood on.
	bool occludes = true; // Stops god rays. See-through parts (alpha under 0.5) don't.
	StudioTerrain::Grid terrain; // A terrain_3d: no faces, its triangles are made where asked for.
};

struct WalkProbe {
	bool blocked = false; // Something rises more than a step above the feet, within the body's height.
	bool has_ground = false;
	real_t ground = 0; // The surface to stand on, at most a step above the feet (any distance below).
	Vector3 normal = Vector3(0, 1, 0); // Of that surface, set for terrain.
	bool on_terrain = false;
};
// The highest collidable terrain at (p_x, p_z). False where there is none.
bool terrain_height(const Vector<WalkSolid> &p_solids, double p_x, double p_z, double &r_y, Vector3 *r_normal = nullptr);
// p_point, raised onto the terrain when it lies under it.
Vector3 lift_to_terrain(const Vector<WalkSolid> &p_solids, const Vector3 &p_point);

// The solids of a prop_3d (nothing for other objects, or for a prop whose has_collision is off) or of a
// tile_3d with has_collision. Boxes, wedges, quads and cylinders (12 sides) are exact; spheres and cones
// their box; .glb and missing props the object's box.
// Dynamic and pushable props add nothing here: they move, so append_moving_walk_solids() adds them.
void append_walk_solids(const Dictionary &p_object, Vector<WalkSolid> &r_solids);
// A prop_3d's prop, normalized: its inline parts or res://props/<id>.json (empty for a .glb or a missing prop).
Dictionary object_prop(const Dictionary &p_object);
// A prop_3d whose resolved physics_mode (the object's own keys over the prop's) is dynamic or pushable.
bool object_moves(const Dictionary &p_object);
bool has_moving_props(const Dictionary &p_scene);
// The solids of every moving prop built under p_root (the node build() returned), where its body is now.
void append_moving_walk_solids(Node3D *p_root, Vector<WalkSolid> &r_solids);
// Walking from p_from to p_to into a pushable prop pushes it (StudioPropBuilder::push_body). True when one was.
bool push_moving_props(Node3D *p_root, const Vector3 &p_from, const Vector3 &p_to);
// Puts a placed object's node back at its object's transform. A moving prop's holder takes position and
// rotation only, and its body returns to the holder and stops.
void place_object_node(Node3D *p_node, const Dictionary &p_object);
// append_walk_solids() for every object of p_scene.
void collect_walk_solids(const Dictionary &p_scene, Vector<WalkSolid> &r_solids);
// What the footprint at p_feet touches. p_floor: the scene's floor_height, a surface everywhere. On a
// slope the height under the feet's centre counts; on flat tops, the highest point under the footprint.
// Where that would be a drop, the player stays up until the whole footprint has cleared the surface.
WalkProbe probe_walk(const Vector<WalkSolid> &p_solids, const Vector3 &p_feet, real_t p_floor);

// Phase 6A. All of it is off unless an area or object asks, so older files walk exactly as before.
static constexpr real_t WALK_SUBSTEP = real_t(0.1);
static constexpr int WALK_SLIDE_ITERATIONS = 3;
static constexpr real_t WALK_MIN_SLIDE = real_t(0.002); // A slide shorter than this is standing still.
// The object's "ground_snap" when it has one (npc, crowd_zone_3d), else the area's.
bool ground_snap_enabled(const Dictionary &p_scene, const Dictionary &p_object = Dictionary());
bool walk_slide_enabled(const Dictionary &p_scene);
// p_motion turned along the wall that blocks p_from + p_motion (zero when nothing blocks, or head-on).
Vector3 walk_slide_motion(const Vector<WalkSolid> &p_solids, const Vector3 &p_from, const Vector3 &p_motion, real_t p_floor);
// One substep in the order every walker uses: straight, then along the wall (p_slide), then X, then Z.
// p_try moves there and returns true, or returns false.
template <typename F>
bool walk_substep(const Vector<WalkSolid> &p_solids, const Vector3 &p_from, const Vector3 &p_part, bool p_slide, real_t p_floor, F &&p_try) {
	if (p_try(p_from + p_part)) {
		return true;
	}
	if (p_slide) {
		Vector3 motion = p_part;
		for (int i = 0; i < WALK_SLIDE_ITERATIONS; i++) {
			motion = walk_slide_motion(p_solids, p_from, motion, p_floor);
			if (motion.length() < WALK_MIN_SLIDE || motion.dot(p_part) <= 0) {
				break;
			}
			if (p_try(p_from + motion)) {
				return true;
			}
		}
	}
	return p_try(p_from + Vector3(p_part.x, 0, 0)) || p_try(p_from + Vector3(0, 0, p_part.z));
}
// Feet moved from p_from to p_to on X / Z, following surfaces within a step; where there is none within a
// step, p_to's height is used. p_to == p_from settles the feet in place.
Vector3 ground_walk(const Vector<WalkSolid> &p_solids, const Vector3 &p_from, const Vector3 &p_to, real_t p_floor);
// A scripted move with ground_snap: walks on X / Z toward the target and sets the target's height to the
// ground on arrival. A move with no X / Z distance is the straight 3D move. True on arrival.
bool ground_step(const Vector<WalkSolid> &p_solids, real_t p_floor, Vector3 &r_feet, Vector3 &r_target, real_t p_speed, real_t p_delta);
// p_point held inside the area's "camera_bounds" {"min": [x, z], "max": [x, z]} (corners may be in any order;
// an axis with no width holds the point there). Unchanged without them.
Vector3 clamp_camera_point(const Dictionary &p_scene, const Vector3 &p_point);
bool read_camera_bounds(const Dictionary &p_scene, Vector2 &r_low, Vector2 &r_high);
// "down", "up", "left" or "right".
bool is_facing(const Variant &p_value);

// ---------------------------------------------------------------------------------------------
// Character shadows ("character_shadows" on the scene, on by default): a hard-edged pixel circle, drawn in
// code, on the ground under the Player Spawn, NPCs, the player and crowd passersby.
bool has_character_shadows(const Dictionary &p_scene);
// A flat shadow node named "Shadow".
MeshInstance3D *make_character_shadow();
// The height a shadow lies at under p_feet: the surface there (the floor, a ramp, a tile), just above it.
real_t shadow_height(const Vector<WalkSolid> &p_solids, const Vector3 &p_feet, real_t p_floor);
// Moves p_character's "Shadow" child (nothing without one) to the ground under its feet.
void place_character_shadow(Node3D *p_character, const Vector<WalkSolid> &p_solids, real_t p_floor);

Ref<Environment> make_environment(const Dictionary &p_scene);
// scatter_3d (studio_foliage.h). build() fills each scatter's holder once the walk solids are known.
void fill_scatter(Node3D *p_holder, const Dictionary &p_object, const Vector<WalkSolid> &p_solids, real_t p_floor);
// The merged mesh of a "prop" source (null with r_error for a missing, rigged or unreadable prop).
Ref<ArrayMesh> scatter_prop_mesh(const String &p_prop_id, String &r_error);
// A built-in source's material: the object's "material", swaying unless its foliage block says no.
Ref<Material> scatter_material(const Dictionary &p_object, const AABB &p_bounds);
Node3D *build(const Dictionary &p_scene, const BuildOptions &p_options = BuildOptions());
// The holder node build() makes for object p_index of a normalize()d scene in the editor, so one prop can be
// replaced in a built world. Not for tiles, terrain or scatter, which build() completes afterwards.
Node3D *build_object_node(const Dictionary &p_normalized_scene, int p_index);

} // namespace StudioScene3D
