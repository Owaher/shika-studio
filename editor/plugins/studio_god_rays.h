/**************************************************************************/
/*  studio_god_rays.h                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "core/math/aabb.h"
#include "core/math/color.h"
#include "core/templates/vector.h"
#include "editor/plugins/studio_scene3d_builder.h"

class Light3D;
class MeshInstance3D;
class Node;
class Node3D;

// Volumetric god rays for SpotLight3D and OmniLight3D (see STUDIO_SPEC.md, "God rays"). A ray is a
// MeshInstance3D named "GodRay" under its light: nested cones and radial planes for a spotlight, nested
// spheres and radial disks for an omni light, drawn by an additive shader. Solid geometry shortens the
// rays on the CPU (apply_occlusion) and moving characters cut them in the shader (set_boxes).
// runtime/core/god_rays.gd and runtime/fx/volumetric_ray.gdshader are the same math.
namespace StudioGodRays {

static constexpr int MAX_BOXES = 16; // The moving occluders one ray's shader takes.

// A ray for a light of this shape, unclipped, pointing along -Z.
MeshInstance3D *make(bool p_spot, real_t p_angle, real_t p_range, const Color &p_color, real_t p_opacity);
// The ray under p_light, or nullptr.
MeshInstance3D *find(const Node *p_light);
// Adds, updates or removes p_light's ray. A light with a ray casts shadows; without one it goes back to
// the shadow setting it had. Directional lights are ignored.
void set_ray(Light3D *p_light, bool p_enabled, real_t p_opacity);
void set_color(Node3D *p_light, const Color &p_color);
// Every ray under p_root.
void collect(Node *p_root, Vector<MeshInstance3D *> &r_rays);
// Shortens every ray under p_root where p_solids (world space, p_root at the origin) or the floor block
// it. A solid that contains the light (a lamp's own housing) is ignored.
void apply_occlusion(Node *p_root, const Vector<StudioScene3D::WalkSolid> &p_solids, bool p_has_floor = false, real_t p_floor = 0);
// The moving occluders (world boxes) every ray in p_rays is cut behind; at most MAX_BOXES count.
void set_boxes(const Vector<MeshInstance3D *> &p_rays, const Vector<AABB> &p_boxes);
// How far (0-1) the segment from p_from to p_to gets before a solid or the floor stops it.
real_t clear_fraction(const Vector3 &p_from, const Vector3 &p_to, const Vector<StudioScene3D::WalkSolid> &p_solids, bool p_has_floor = false, real_t p_floor = 0);

// clear_fraction() calls since startup.
uint64_t get_ray_tests();

} // namespace StudioGodRays
