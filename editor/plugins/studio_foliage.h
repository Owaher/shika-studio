#pragma once

#include "core/math/aabb.h"
#include "core/math/transform_3d.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

class MultiMeshInstance3D;
class Node;

// Foliage materials, wind, built-in foliage meshes and scatter placement (see STUDIO_SPEC.md, "Vegetation and
// wind"). The GDScript twin is res://runtime/core/foliage_builder.gd; keep the two alike, the shader text, mesh
// formulas and random draws above all. Wind is per scene ("environment.wind", calm when omitted) and set on each
// foliage material, without project settings or global shader uniforms.
namespace StudioFoliage {

static constexpr int MAX_COUNT = 5000;
static constexpr int WARN_COUNT = 1000;
static constexpr int WARN_SHADOW_COUNT = 250;
static constexpr int WARN_SCENE_COUNT = 10000;

PackedStringArray get_modes(); // grass, leaf, vine.
PackedStringArray get_sources(); // grass_clump, shrub_cluster, vine_drape, prop.
PackedStringArray get_regions(); // rect, circle.

Dictionary default_block(const String &p_mode = "grass"); // A material's "foliage" block, disabled.
Dictionary normalize_block(const Variant &p_source); // Every key present and in range.
Dictionary effective_wind(const Variant &p_environment); // Every wind key; disabled when there is no block.

// Seconds the wind is frozen at, for repeatable captures and tests; below 0 (the default) the shader uses TIME.
void set_wind_time_override(double p_seconds);
double get_wind_time_override();

// A new foliage ShaderMaterial for a normalized part material holding a "foliage" block. p_bounds is the mesh's
// local AABB, which the sway weight runs over.
Ref<ShaderMaterial> make_material(const Dictionary &p_material, const String &p_texture_override, const AABB &p_bounds);
// Sets a scene's effective wind on every foliage material under p_root.
void apply_wind(Node *p_root, const Dictionary &p_wind);

Ref<ArrayMesh> builtin_mesh(const String &p_source);
String builtin_mode(const String &p_source);

// One mesh of everything under p_root, a surface per material. Null with r_error set for rigged or empty models.
Ref<ArrayMesh> merge_meshes(Node *p_root, String &r_error);

Dictionary scatter_settings(const Dictionary &p_object); // Every scatter_3d key with its value in range.

struct Instances {
	Vector<Transform3D> transforms; // In the scatter's own space.
	Vector<Color> colors;
	Vector<float> phases;
};
// p_xf is the object's position and rotation; p_solids are the static walk solids. vine_drape hangs from the top
// face of the box and takes no ground snap.
Instances generate(const Dictionary &p_object, const Transform3D &p_xf, const Vector<StudioScene3D::WalkSolid> &p_solids, double p_floor_height);
MultiMeshInstance3D *make_instance(const Dictionary &p_object, const Ref<Mesh> &p_mesh, const Instances &p_data, bool p_tinted, const Ref<Material> &p_material);

// Frees the cached shaders and meshes (also on shutdown).
void clear_cache();

} // namespace StudioFoliage
