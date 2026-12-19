#pragma once

#include "editor/plugins/studio_scene3d_builder.h"

// Phase 6A: editor-only checks on a 3D area's walking (the Maps / Side Scroll overlay, placement and the
// AI validator). Play and the game runtime don't use any of it.
namespace StudioWalkCheck {

// Where walking is allowed, as Play decides it: the Walk Bounds when on, else every object's box plus 1 m.
AABB walk_bounds(const Dictionary &p_scene);
// The Player Spawn's position (else the area's "start").
Vector3 spawn_position(const Dictionary &p_scene);
// The nearest walkable surface, or the floor, along a ray. False when the ray meets neither.
bool raycast(const Vector<StudioScene3D::WalkSolid> &p_solids, const Vector3 &p_origin, const Vector3 &p_direction, real_t p_floor, Vector3 &r_hit);

// Flood fill from the Player Spawn with the player's step, slope, drop and footprint rules. NPCs, locked
// doors and moving props are left out, and gaps narrower than the grid can be missed, so what it says is
// unreachable is a warning, never an error.
static constexpr real_t REACH_MIN_CELL = real_t(0.25);
static constexpr real_t REACH_MAX_CELL = real_t(0.5);
static constexpr int REACH_MAX_CELLS = 62500; // 250 x 250 columns.
static constexpr int REACH_MAX_NODES = 90000; // Columns hold one node per level.
static constexpr real_t REACH_MAX_SIDE = real_t(125.0); // A larger area is checked only around the spawn.
static constexpr real_t REACH_LEVEL_GAP = real_t(0.2); // Heights closer than this are one level.

struct Reach {
	real_t cell = REACH_MIN_CELL;
	Vector<Vector3> nodes; // Feet positions that can be reached.
	Vector<Vector3> blocked; // Positions a step was refused at.
	bool truncated = false; // Part of the area wasn't checked: nothing outside it is called unreachable.
};

void flood(const Dictionary &p_scene, const Vector<StudioScene3D::WalkSolid> &p_solids, Reach &r_reach);
// A reached position within p_radius on X / Z and less than a body's height away in Y.
bool reaches_point(const Reach &p_reach, const Vector3 &p_point, real_t p_radius);
// A reached position inside a trigger's box.
bool reaches_box(const Reach &p_reach, const Dictionary &p_trigger);

enum OverlayFlags {
	OVERLAY_WALKABLE = 1,
	OVERLAY_TRIGGERS = 2,
	OVERLAY_BOUNDS = 4,
	OVERLAY_CAMERA_BOUNDS = 8,
	OVERLAY_FACING = 16,
};
// A node named "StudioWalkOverlay" drawing what p_flags asks for.
Node3D *build_overlay(const Dictionary &p_scene, int p_flags);
// Where an exit leads, for the inspector ("" for other objects). Reads every area file.
String door_status(const Dictionary &p_scene, const Dictionary &p_trigger);

} // namespace StudioWalkCheck
