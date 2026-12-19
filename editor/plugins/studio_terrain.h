#pragma once

#include "core/math/rect2.h"
#include "core/math/rect2i.h"
#include "core/math/vector3.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"
#include "scene/resources/mesh.h"

class MeshInstance3D;
class Node3D;
class StaticBody3D;

// terrain_3d heightfield patches (see STUDIO_SPEC.md, "Terrain"). The GDScript twin is
// res://runtime/core/terrain_builder.gd; keep the two alike.
//
// A patch is centred on its position and never rotated or scaled. heights holds (NX+1) * (NZ+1) values in
// metres above position.y, row by row along +Z: heights[j * (NX + 1) + i]. Every cell is two triangles split
// along the diagonal from (i, j) to (i+1, j+1), wound clockwise from above (Godot's front face). The mesh,
// the walk queries and the physics shape all come from those triangles.
namespace StudioTerrain {

static constexpr int MAX_CELLS = 128; // Per axis.
static constexpr int CHUNK_CELLS = 32; // One MeshInstance3D per chunk, so a brush stroke rebuilds little.
static constexpr double MIN_CELL = 0.25; // Metres. A smaller size is widened to cells * MIN_CELL.
static constexpr double MAX_SIZE = 1000.0;
static constexpr double MAX_HEIGHT = 500.0; // Either way.
static constexpr double HEIGHT_STEP = 0.001;

struct Grid {
	int nx = 0; // Cells. 0: no grid.
	int nz = 0;
	double width = 0;
	double depth = 0;
	Vector3 origin;
	Vector<double> heights;
	double low = 0; // The lowest and highest of heights.
	double high = 0;

	bool is_valid() const { return nx > 0 && nz > 0; }
	double cell_x() const { return width / nx; }
	double cell_z() const { return depth / nz; }
	double height(int p_i, int p_j) const { return heights[p_j * (nx + 1) + p_i]; }
	// In the patch's own space (origin not added).
	Vector3 local_vertex(int p_i, int p_j) const;
	Vector3 vertex(int p_i, int p_j) const { return local_vertex(p_i, p_j) + origin; }
	bool contains(double p_x, double p_z) const;
	// The surface height and upward normal of the triangle at world (p_x, p_z). False outside the patch.
	bool surface(double p_x, double p_z, double &r_y, Vector3 &r_normal) const;
	void update_range();
};

struct Triangle {
	Vector3 a, b, c; // World space, clockwise from above.
	Vector3 normal; // Upward, unit.
};

Grid read_grid(const Dictionary &p_object);
// p_object's cells and size as read_grid() uses them.
void read_layout(const Dictionary &p_object, int &r_nx, int &r_nz, double &r_width, double &r_depth);
// The triangles of the cells that reach into the world rectangle.
void triangles_in(const Grid &p_grid, double p_min_x, double p_max_x, double p_min_z, double p_max_z, Vector<Triangle> &r_triangles);
bool raycast(const Grid &p_grid, const Vector3 &p_origin, const Vector3 &p_direction, real_t &r_distance);
// An integer digest of every triangle corner, for the C++ / GDScript parity check.
int64_t mesh_digest(const Grid &p_grid);
// The steepest triangle and the share of triangles steeper than p_limit_degrees.
void slope_stats(const Grid &p_grid, double p_limit_degrees, double &r_max_degrees, double &r_steep_share);

// Adds the chunk meshes (and, with p_body, a StaticBody3D of the same triangles) under p_holder.
void build(Node3D *p_holder, const Dictionary &p_object, bool p_body);
// Rebuilds only the chunk meshes touching the vertex rectangle (inclusive position, size in vertices).
void update_chunks(Node3D *p_holder, const Grid &p_grid, const Rect2i &p_vertices);
void build_chunk_arrays(const Grid &p_grid, int p_chunk_x, int p_chunk_z, Array &r_arrays);

// World XZ rectangles of the collidable patches: the floor is cut away there.
Vector<Rect2> floor_holes(const Dictionary &p_scene);
// p_outer less every hole, as non-overlapping rectangles.
Vector<Rect2> floor_pieces(const Rect2 &p_outer, const Vector<Rect2> &p_holes);
// Cuts the holes out of the floor_texture ground quad (studio_tiles_3d), keeping its UVs.
void cut_ground_holes(MeshInstance3D *p_ground, const Vector<Rect2> &p_holes);
// A floor_height physics floor of boxes around the holes (in place of the infinite plane).
StaticBody3D *make_holed_physics_floor(real_t p_y, const Vector<Rect2> &p_holes);

enum BrushMode {
	BRUSH_RAISE,
	BRUSH_LOWER,
	BRUSH_SMOOTH,
	BRUSH_FLATTEN,
};

// One dab at world (p_x, p_z). p_amount is strength times seconds: metres for raise and lower, the blend
// share for smooth and flatten. p_target is flatten's height, relative to the patch. Returns the changed
// vertex rectangle (empty when nothing changed).
Rect2i apply_brush(Grid &r_grid, BrushMode p_mode, double p_x, double p_z, double p_radius, double p_amount, double p_target);
// The heights as the JSON array.
Array heights_to_array(const Vector<double> &p_heights);

} // namespace StudioTerrain
