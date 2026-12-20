/**************************************************************************/
/*  studio_god_rays.cpp                                                   */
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

#include "studio_god_rays.h"

#include "core/math/math_funcs.h"
#include "core/object/object.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"

// runtime/fx/volumetric_ray.gdshader is the same source.
static const char *RAY_SHADER_CODE = R"(shader_type spatial;
render_mode unshaded, blend_add, cull_disabled, depth_draw_never, shadows_disabled, fog_disabled;

uniform vec3 ray_color : source_color = vec3(1.0);
uniform float ray_opacity : hint_range(0.0, 1.0) = 0.25;
uniform float depth_fade = 0.45;
uniform float shaft_strength : hint_range(0.0, 1.0) = 0.55;
uniform int box_count = 0;
uniform vec3 box_min[16];
uniform vec3 box_max[16];
uniform sampler2D depth_texture : hint_depth_texture, repeat_disable, filter_nearest;

varying vec3 local_position;
varying vec3 world_position;
varying vec3 light_position;

void vertex() {
	local_position = VERTEX;
	world_position = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	light_position = MODEL_MATRIX[3].xyz;
}

void fragment() {
	// Soft proximity fade where the ray meets scene geometry.
	float raw_depth = textureLod(depth_texture, SCREEN_UV, 0.0).r;
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY
	vec3 ndc = vec3(SCREEN_UV, raw_depth) * 2.0 - 1.0;
#else
	vec3 ndc = vec3(SCREEN_UV * 2.0 - 1.0, raw_depth);
#endif
	vec4 scene_view = INV_PROJECTION_MATRIX * vec4(ndc, 1.0);
	float scene_z = scene_view.z / scene_view.w;
	float proximity = clamp((VERTEX.z - scene_z) / max(depth_fade, 0.001), 0.0, 1.0);
	float near_camera = smoothstep(0.05, 0.9, -VERTEX.z);
	// Edge softening: a sheet seen edge-on fades out.
	float facing = abs(dot(normalize(NORMAL), normalize(VIEW)));
	float edge = smoothstep(0.02, 0.65, facing);
	// Radial shafts, fixed to the light's own directions so every layer agrees.
	vec3 direction = normalize(local_position + vec3(0.00001));
	float wave_a = sin(dot(direction, vec3(23.0, 17.0, 13.0)) + TIME * 0.55);
	float wave_b = sin(dot(direction, vec3(-19.0, 29.0, 11.0)) - TIME * 0.35);
	float shafts = mix(1.0, clamp(0.65 + 0.7 * wave_a * wave_b, 0.0, 1.35), shaft_strength);
	// Moving occluders: anything between the light and this point cuts the beam.
	float lit = 1.0;
	vec3 ray = world_position - light_position;
	vec3 safe_ray = mix(ray, vec3(0.00001), vec3(lessThan(abs(ray), vec3(0.00001))));
	for (int i = 0; i < min(box_count, 16); i++) {
		vec3 t0 = (box_min[i] - light_position) / safe_ray;
		vec3 t1 = (box_max[i] - light_position) / safe_ray;
		vec3 low = min(t0, t1);
		vec3 high = max(t0, t1);
		float enter = max(max(low.x, low.y), low.z);
		float leave = min(min(high.x, high.y), high.z);
		if (enter > 0.02 && enter < 1.0 && leave > enter) {
			lit = min(lit, 0.08);
		}
	}
	ALBEDO = ray_color;
	ALPHA = clamp(COLOR.a * ray_opacity * proximity * near_camera * edge * shafts * lit, 0.0, 1.0);
}
)";

static Ref<Shader> _ray_shader() {
	// Held by the materials that use it, so nothing outlives the rendering server.
	static ObjectID cached;
	Shader *existing = Object::cast_to<Shader>(ObjectDB::get_instance(cached));
	if (existing) {
		return Ref<Shader>(existing);
	}
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code(RAY_SHADER_CODE);
	cached = shader->get_instance_id();
	return shader;
}

// ---------------------------------------------------------------------------------------------
// Occlusion.

// How far a segment gets before it passes under a terrain patch. A light already under it is not cut.
static real_t _terrain_fraction(const StudioTerrain::Grid &p_grid, const Vector3 &p_from, const Vector3 &p_direction) {
	const double cell = MIN(p_grid.cell_x(), p_grid.cell_z());
	const int steps = CLAMP(int(Math::ceil(Vector2(p_direction.x, p_direction.z).length() / cell)), 8, 96);
	const auto under = [&](double p_at) {
		const Vector3 point = p_from + p_direction * real_t(p_at);
		double y = 0;
		Vector3 normal;
		return p_grid.surface(point.x, point.z, y, normal) && point.y < y;
	};
	if (under(0)) {
		return 1.0;
	}
	for (int i = 1; i <= steps; i++) {
		if (under(double(i) / steps)) {
			double clear = double(i - 1) / steps;
			double blocked = double(i) / steps;
			for (int k = 0; k < 8; k++) {
				const double middle = (clear + blocked) * 0.5;
				(under(middle) ? blocked : clear) = middle;
			}
			return real_t(clear);
		}
	}
	return 1.0;
}

static uint64_t ray_tests = 0; // For the SHIKA_EDITOR_TIMING line.

uint64_t StudioGodRays::get_ray_tests() {
	return ray_tests;
}

real_t StudioGodRays::clear_fraction(const Vector3 &p_from, const Vector3 &p_to, const Vector<StudioScene3D::WalkSolid> &p_solids, bool p_has_floor, real_t p_floor) {
	ray_tests++;
	real_t best = 1.0;
	const Vector3 direction = p_to - p_from;
	if (p_has_floor && p_from.y > p_floor && p_to.y < p_floor) {
		const real_t at = (p_from.y - p_floor) / (p_from.y - p_to.y);
		const Vector3 hit = p_from + direction * at;
		double terrain_y = 0;
		if (!StudioScene3D::terrain_height(p_solids, hit.x, hit.z, terrain_y)) { // No floor under terrain.
			best = at;
		}
	}
	AABB segment(p_from, Vector3());
	segment.expand_to(p_to);
	segment = segment.grow(0.001);
	for (const StudioScene3D::WalkSolid &solid : p_solids) {
		if (!solid.occludes || !solid.bounds.intersects(segment)) {
			continue;
		}
		if (solid.terrain.is_valid()) {
			best = MIN(best, _terrain_fraction(solid.terrain, p_from, direction));
			continue;
		}
		real_t enter = 0;
		real_t leave = 1;
		bool inside = true; // The light is inside this solid.
		bool missed = false;
		for (const StudioScene3D::WalkFace &face : solid.faces) {
			if (face.points.is_empty()) {
				continue;
			}
			const real_t distance = face.normal.dot(p_from - face.points[0]);
			const real_t rate = face.normal.dot(direction);
			inside = inside && distance <= 0;
			if (Math::abs(rate) < real_t(0.000001)) {
				if (distance > 0) {
					missed = true;
					break;
				}
				continue;
			}
			const real_t t = -distance / rate;
			if (rate < 0) {
				enter = MAX(enter, t);
			} else {
				leave = MIN(leave, t);
			}
		}
		if (!missed && !inside && enter <= leave && enter < best && !solid.faces.is_empty()) {
			best = enter;
		}
	}
	return CLAMP(best, real_t(0), real_t(1));
}

// ---------------------------------------------------------------------------------------------
// Geometry.

namespace {

struct RayClip {
	const Vector<StudioScene3D::WalkSolid> *solids = nullptr;
	Transform3D to_world;
	bool has_floor = false;
	real_t floor = 0;

	real_t fraction(const Vector3 &p_end) const {
		if (!solids) {
			return 1.0;
		}
		return StudioGodRays::clear_fraction(to_world.origin, to_world.xform(p_end), *solids, has_floor, floor);
	}
};

static constexpr int RINGS = 10;
static constexpr int SPOT_SEGMENTS = 96;
static constexpr int SPOT_PLANES = 6;
static constexpr int PLANE_STEPS = 32;
static constexpr int DISK_SEGMENTS = 96;
static constexpr int SPHERE_SEGMENTS = 32;
static constexpr int SPHERE_STACKS = 16;

void _vertex(const Ref<ImmediateMesh> &p_mesh, const Vector3 &p_position, const Vector3 &p_normal, real_t p_alpha) {
	p_mesh->surface_set_normal(p_normal);
	p_mesh->surface_set_color(Color(1, 1, 1, p_alpha));
	p_mesh->surface_add_vertex(p_position);
}

// A sheet running from the light outwards: p_ends are its edge directions at full length, in order.
void _add_sheet(const Ref<ImmediateMesh> &p_mesh, const Vector<Vector3> &p_ends, const Vector<Vector3> &p_normals, real_t p_weight, const RayClip &p_clip) {
	Vector<real_t> reach;
	for (const Vector3 &end : p_ends) {
		reach.push_back(p_clip.fraction(end));
	}
	const auto emit = [&](int p_edge, int p_ring) {
		const real_t t = real_t(p_ring) / RINGS;
		const real_t alpha = p_weight * Math::pow(real_t(1) - t, real_t(1.5));
		_vertex(p_mesh, p_ends[p_edge] * MIN(t, reach[p_edge]), p_normals[p_edge], alpha);
	};
	for (int edge = 0; edge + 1 < p_ends.size(); edge++) {
		for (int ring = 0; ring < RINGS; ring++) {
			emit(edge, ring);
			emit(edge, ring + 1);
			emit(edge + 1, ring + 1);
			if (ring > 0) {
				emit(edge, ring);
				emit(edge + 1, ring + 1);
				emit(edge + 1, ring);
			}
		}
	}
}

void _add_spot(const Ref<ImmediateMesh> &p_mesh, real_t p_angle, real_t p_range, const RayClip &p_clip) {
	const real_t half = Math::deg_to_rad(CLAMP(p_angle, real_t(1), real_t(80)));
	static const real_t SHELLS[] = { 1.0, 0.66, 0.33 };
	for (const real_t shell : SHELLS) {
		const real_t spread = Math::tan(half * shell);
		Vector<Vector3> ends;
		Vector<Vector3> normals;
		for (int i = 0; i <= SPOT_SEGMENTS; i++) {
			const real_t around = real_t(Math::TAU) * (i % SPOT_SEGMENTS) / SPOT_SEGMENTS;
			const Vector3 side(Math::cos(around), Math::sin(around), 0);
			ends.push_back((side * spread + Vector3(0, 0, -1)) * p_range);
			normals.push_back((side + Vector3(0, 0, spread)).normalized());
		}
		_add_sheet(p_mesh, ends, normals, 0.3, p_clip);
	}
	for (int plane = 0; plane < SPOT_PLANES; plane++) {
		const real_t around = real_t(Math::PI) * plane / SPOT_PLANES;
		const Vector3 side(Math::cos(around), Math::sin(around), 0);
		const Vector3 normal(-Math::sin(around), Math::cos(around), 0);
		Vector<Vector3> ends;
		Vector<Vector3> normals;
		for (int i = 0; i <= PLANE_STEPS; i++) {
			const real_t across = real_t(i) / PLANE_STEPS * 2 - 1;
			ends.push_back((side * Math::tan(half * across) + Vector3(0, 0, -1)) * p_range);
			normals.push_back(normal);
		}
		_add_sheet(p_mesh, ends, normals, 0.2, p_clip);
	}
}

void _add_omni(const Ref<ImmediateMesh> &p_mesh, real_t p_range, const RayClip &p_clip) {
	// Radial light shafts: disks through the light on several axes.
	static const Vector3 AXES[] = { Vector3(0, 1, 0), Vector3(1, 0, 0), Vector3(0, 0, 1), Vector3(1, 0, 1), Vector3(1, 0, -1), Vector3(1, 1, 0) };
	for (const Vector3 &axis_in : AXES) {
		const Vector3 axis = axis_in.normalized();
		const Vector3 u = (Math::abs(axis.y) < 0.9 ? Vector3(0, 1, 0) : Vector3(1, 0, 0)).cross(axis).normalized();
		const Vector3 v = axis.cross(u);
		Vector<Vector3> ends;
		Vector<Vector3> normals;
		for (int i = 0; i <= DISK_SEGMENTS; i++) {
			const real_t around = real_t(Math::TAU) * (i % DISK_SEGMENTS) / DISK_SEGMENTS;
			ends.push_back((u * Math::cos(around) + v * Math::sin(around)) * p_range);
			normals.push_back(axis);
		}
		_add_sheet(p_mesh, ends, normals, 0.2, p_clip);
	}
	// Nested ray shells. A blocked point of a shell is invisible.
	Vector<Vector3> directions;
	Vector<real_t> reach;
	for (int stack = 0; stack <= SPHERE_STACKS; stack++) {
		const real_t pitch = real_t(Math::PI) * stack / SPHERE_STACKS - real_t(Math::PI) * 0.5;
		for (int segment = 0; segment <= SPHERE_SEGMENTS; segment++) {
			const real_t around = real_t(Math::TAU) * (segment % SPHERE_SEGMENTS) / SPHERE_SEGMENTS;
			const Vector3 direction(Math::cos(pitch) * Math::cos(around), Math::sin(pitch), Math::cos(pitch) * Math::sin(around));
			directions.push_back(direction);
			reach.push_back(p_clip.fraction(direction * p_range));
		}
	}
	static const real_t SHELLS[] = { 0.25, 0.5, 0.8 };
	static const real_t WEIGHTS[] = { 0.5, 0.28, 0.14 };
	for (int shell = 0; shell < 3; shell++) {
		const auto emit = [&](int p_stack, int p_segment) {
			const int index = p_stack * (SPHERE_SEGMENTS + 1) + p_segment;
			const real_t alpha = reach[index] < SHELLS[shell] ? real_t(0) : WEIGHTS[shell];
			_vertex(p_mesh, directions[index] * p_range * MIN(SHELLS[shell], reach[index]), directions[index], alpha);
		};
		for (int stack = 0; stack < SPHERE_STACKS; stack++) {
			for (int segment = 0; segment < SPHERE_SEGMENTS; segment++) {
				emit(stack, segment);
				emit(stack + 1, segment);
				emit(stack + 1, segment + 1);
				emit(stack, segment);
				emit(stack + 1, segment + 1);
				emit(stack, segment + 1);
			}
		}
	}
}

void _rebuild(MeshInstance3D *p_ray, const RayClip &p_clip) {
	Ref<ImmediateMesh> mesh = p_ray->get_mesh();
	if (mesh.is_null()) {
		return;
	}
	const bool spot = p_ray->get_meta(SNAME("ray_spot"), true);
	const real_t range = MAX(double(p_ray->get_meta(SNAME("ray_range"), 5.0)), 0.05);
	mesh->clear_surfaces();
	mesh->surface_begin(Mesh::PRIMITIVE_TRIANGLES);
	if (spot) {
		_add_spot(mesh, double(p_ray->get_meta(SNAME("ray_angle"), 30.0)), range, p_clip);
	} else {
		_add_omni(mesh, range, p_clip);
	}
	mesh->surface_end();
}

} // namespace

MeshInstance3D *StudioGodRays::make(bool p_spot, real_t p_angle, real_t p_range, const Color &p_color, real_t p_opacity) {
	Ref<ImmediateMesh> mesh;
	mesh.instantiate();
	Ref<ShaderMaterial> mat;
	mat.instantiate();
	mat->set_shader(_ray_shader());
	mat->set_shader_parameter("ray_color", Color(p_color.r, p_color.g, p_color.b, 1));
	mat->set_shader_parameter("ray_opacity", CLAMP(p_opacity, real_t(0), real_t(1)));
	mat->set_shader_parameter("box_count", 0);

	MeshInstance3D *ray = memnew(MeshInstance3D);
	ray->set_name("GodRay");
	ray->set_mesh(mesh);
	ray->set_material_override(mat);
	ray->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	ray->set_meta(SNAME("ray_spot"), p_spot);
	ray->set_meta(SNAME("ray_angle"), p_angle);
	ray->set_meta(SNAME("ray_range"), p_range);
	_rebuild(ray, RayClip());
	return ray;
}

MeshInstance3D *StudioGodRays::find(const Node *p_light) {
	if (!p_light) {
		return nullptr;
	}
	for (int i = 0; i < p_light->get_child_count(); i++) {
		MeshInstance3D *child = Object::cast_to<MeshInstance3D>(p_light->get_child(i));
		if (child && child->has_meta(SNAME("ray_range"))) {
			return child;
		}
	}
	return nullptr;
}

void StudioGodRays::set_ray(Light3D *p_light, bool p_enabled, real_t p_opacity) {
	if (!p_light || Object::cast_to<DirectionalLight3D>(p_light)) {
		return;
	}
	MeshInstance3D *ray = find(p_light);
	if (!p_enabled) {
		if (ray) {
			p_light->remove_child(ray);
			memdelete(ray);
			p_light->set_shadow(p_light->get_meta(SNAME("studio_shadow"), false));
		}
		return;
	}
	if (!ray) {
		const bool spot = Object::cast_to<SpotLight3D>(p_light) != nullptr;
		p_light->set_meta(SNAME("studio_shadow"), p_light->has_shadow());
		ray = make(spot, p_light->get_param(Light3D::PARAM_SPOT_ANGLE), p_light->get_param(Light3D::PARAM_RANGE), p_light->get_color(), p_opacity);
		p_light->add_child(ray);
		p_light->set_shadow(true); // God rays always cast real shadows.
		return;
	}
	const Ref<ShaderMaterial> mat = ray->get_material_override();
	if (mat.is_valid()) {
		mat->set_shader_parameter("ray_opacity", CLAMP(p_opacity, real_t(0), real_t(1)));
	}
}

void StudioGodRays::set_color(Node3D *p_light, const Color &p_color) {
	MeshInstance3D *ray = find(p_light);
	if (!ray) {
		return;
	}
	const Ref<ShaderMaterial> mat = ray->get_material_override();
	if (mat.is_valid()) {
		mat->set_shader_parameter("ray_color", Color(p_color.r, p_color.g, p_color.b, 1));
	}
}

void StudioGodRays::collect(Node *p_root, Vector<MeshInstance3D *> &r_rays) {
	if (!p_root) {
		return;
	}
	MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(p_root);
	if (instance && instance->has_meta(SNAME("ray_range"))) {
		r_rays.push_back(instance);
		return;
	}
	for (int i = 0; i < p_root->get_child_count(); i++) {
		collect(p_root->get_child(i), r_rays);
	}
}

void StudioGodRays::apply_occlusion(Node *p_root, const Vector<StudioScene3D::WalkSolid> &p_solids, bool p_has_floor, real_t p_floor) {
	Vector<MeshInstance3D *> rays;
	collect(p_root, rays);
	for (MeshInstance3D *ray : rays) {
		// The ray's transform up to p_root, worked out by hand so it also works outside the tree.
		Transform3D xf;
		for (Node *node = ray; node && node != p_root; node = node->get_parent()) {
			if (const Node3D *spatial = Object::cast_to<Node3D>(node)) {
				xf = spatial->get_transform() * xf;
			}
		}
		RayClip clip;
		clip.solids = &p_solids;
		clip.to_world = xf;
		clip.has_floor = p_has_floor;
		clip.floor = p_floor;
		_rebuild(ray, clip);
	}
}

void StudioGodRays::set_boxes(const Vector<MeshInstance3D *> &p_rays, const Vector<AABB> &p_boxes) {
	PackedVector3Array low;
	PackedVector3Array high;
	const int count = MIN(p_boxes.size(), MAX_BOXES);
	for (int i = 0; i < MAX_BOXES; i++) {
		low.push_back(i < count ? p_boxes[i].position : Vector3());
		high.push_back(i < count ? p_boxes[i].get_end() : Vector3());
	}
	for (MeshInstance3D *ray : p_rays) {
		const Ref<ShaderMaterial> mat = ray->get_material_override();
		if (mat.is_valid()) {
			mat->set_shader_parameter("box_count", count);
			mat->set_shader_parameter("box_min", low);
			mat->set_shader_parameter("box_max", high);
		}
	}
}
