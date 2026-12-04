
#pragma once

#include "core/math/aabb.h"
#include "core/math/transform_3d.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"
#include "scene/resources/environment.h"
#include "scene/resources/texture.h"

class Node3D;

// Side Scroll 3D scenes (Milestone 2, see STUDIO_SPEC.md, "Side Scroll 3D scenes"): res://scenes/<id>.json
// with "world": "3d" holds a camera (with named Camera Angle Markers), an environment, lights and
// objects (3D props, Sprite3D cutouts, NPCs, the player spawn and Area3D triggers). The Side Scroll
// editor and the future runtime build their Node3D from the same JSON through build().
namespace StudioScene3D {

struct BuildOptions {
	bool editor = false; // Editor visuals: trigger wireframes, light icons, Camera Angle Marker gizmos.
	bool show_camera = false; // Editor only: the scene camera as a mesh with a view-frustum cone.
};

bool is_3d(const Dictionary &p_scene);
// Objects whose box is their "size" (trigger volumes and crowd zones), so they have no scale.
bool is_box_kind(const String &p_kind);
// Phase 2: a prop_3d with no prop_id that keeps its own parts in "prop" ({pivot_preset, has_collision, parts}).
bool has_inline_prop(const Dictionary &p_object);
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

// The object's box before its transform: props use their built bounds (pivot applied), sprites their
// texture size (anchored at the feet), triggers their size. An NPC drawn from its character's sheet uses
// that sheet's frame size, which depends on p_scene's sprite_sheet / movement.
AABB object_local_bounds(const Dictionary &p_object, const Dictionary &p_scene = Dictionary());

// Character sheets (Milestone 3 QoL): shared by the builder (NPCs show their idle frame in the editor) and
// the Play tab, so both pick the same cells.
// The cells of a sheet animation: its "frames", else frame_count cells from row * columns + start_frame.
Vector<int> animation_cells(const Dictionary &p_animation, int p_columns);
// The frame of p_sheet now. p_rpg: the top-down sheet (rpg_columns x rpg_rows, a row per facing down /
// left / right / up, rpg_animations walk_<facing> / idle_<facing> / idle, else a 0-1-2-1 walk). Otherwise
// the sidescroller sheet (columns x rows, "walk" / "idle" / p_animation; it faces right and left mirrors).
// Facing "up" / "down" on a sidescroller sheet plays walk_up / walk_down (idle_up / idle_down standing);
// without those frames it plays walk / idle facing p_side_facing, the last "left" or "right".
bool character_frame(const Dictionary &p_record, const Ref<Texture2D> &p_sheet, bool p_rpg, const String &p_facing, bool p_moving, const String &p_animation, real_t p_time, Rect2 &r_region, bool &r_mirror, const String &p_side_facing = String());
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
};

struct WalkProbe {
	bool blocked = false; // Something rises more than a step above the feet, within the body's height.
	bool has_ground = false;
	real_t ground = 0; // The surface to stand on, at most a step above the feet (any distance below).
};

// The solids of a prop_3d (nothing for other objects, or for a prop whose has_collision is off) or of a
// tile_3d with has_collision. Boxes, wedges, quads and cylinders (12 sides) are exact; spheres and cones
// their box; .glb and missing props the object's box.
void append_walk_solids(const Dictionary &p_object, Vector<WalkSolid> &r_solids);
// append_walk_solids() for every object of p_scene.
void collect_walk_solids(const Dictionary &p_scene, Vector<WalkSolid> &r_solids);
// What the footprint at p_feet touches. p_floor: the scene's floor_height, a surface everywhere. On a
// slope the height under the feet's centre counts; on flat tops, the highest point under the footprint.
// Where that would be a drop, the player stays up until the whole footprint has cleared the surface.
WalkProbe probe_walk(const Vector<WalkSolid> &p_solids, const Vector3 &p_feet, real_t p_floor);

Ref<Environment> make_environment(const Dictionary &p_scene);
Node3D *build(const Dictionary &p_scene, const BuildOptions &p_options = BuildOptions());

} // namespace StudioScene3D
