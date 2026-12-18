#include "studio_gizmo_3d.h"

#include "core/math/math_funcs.h"
#include "core/math/plane.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/text_edit.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/primitive_meshes.h"

static const Color GIZMO_AXIS_COLORS[3] = { Color(0.95, 0.27, 0.27), Color(0.42, 0.88, 0.32), Color(0.3, 0.52, 1.0) };
static const Color GIZMO_ACTIVE_COLOR = Color(1.0, 0.9, 0.2);

static Ref<StandardMaterial3D> _gizmo_material(const Color &p_color) {
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	mat->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	mat->set_render_priority(100);
	mat->set_albedo(p_color);
	return mat;
}

// Maps the Y axis of the gizmo meshes onto world axis p_axis.
static Basis _gizmo_axis_basis(int p_axis) {
	if (p_axis == 0) {
		return Basis(Vector3(0, 0, 1), -Math::PI / 2);
	}
	if (p_axis == 2) {
		return Basis(Vector3(1, 0, 0), Math::PI / 2);
	}
	return Basis();
}

// Parameter t of the point on the line (p_line_origin + t * p_line_dir, p_line_dir unit) closest to the ray.
static real_t _gizmo_line_param(const Vector3 &p_ray_origin, const Vector3 &p_ray_dir, const Vector3 &p_line_origin, const Vector3 &p_line_dir) {
	const Vector3 w = p_line_origin - p_ray_origin;
	const real_t b = p_line_dir.dot(p_ray_dir);
	const real_t d = p_line_dir.dot(w);
	const real_t e = p_ray_dir.dot(w);
	const real_t denominator = 1.0 - b * b;
	if (Math::abs(denominator) < 0.00001) {
		return 0.0;
	}
	return (b * e - d) / denominator;
}

static Basis _state_basis(const StudioGizmo3D::State &p_state) {
	return Basis::from_euler(Vector3(Math::deg_to_rad(p_state.rotation_deg.x), Math::deg_to_rad(p_state.rotation_deg.y), Math::deg_to_rad(p_state.rotation_deg.z)));
}

void StudioGizmo3D::setup(StudioPropViewport *p_viewport, Host *p_host) {
	viewport = p_viewport;
	host = p_host;
	root = memnew(Node3D);
	viewport->get_overlay_root()->add_child(root);
	_rebuild();
}

void StudioGizmo3D::set_mode(Mode p_mode) {
	mode = p_mode;
	_rebuild();
	update();
}

void StudioGizmo3D::_rebuild() {
	while (root->get_child_count() > 0) {
		Node *child = root->get_child(0);
		root->remove_child(child);
		child->queue_free();
	}
	_end_drag();
	handles.clear();
	hover_handle = -1;

	const bool paired = mode == MODE_SCALE || mode == MODE_FACE; // A handle at each end of each axis.
	const int count = mode == MODE_SELECT ? 0 : (paired ? 6 : 3);
	for (int i = 0; i < count; i++) {
		Handle handle;
		handle.axis = paired ? i / 2 : i;
		handle.sign = (paired && (i % 2) == 1) ? -1 : 1;
		handle.material = _gizmo_material(GIZMO_AXIS_COLORS[handle.axis]);
		handle.node = memnew(Node3D);
		root->add_child(handle.node);

		if (mode == MODE_MOVE) {
			Ref<CylinderMesh> shaft;
			shaft.instantiate();
			shaft->set_top_radius(0.02);
			shaft->set_bottom_radius(0.02);
			shaft->set_height(0.8);
			shaft->set_radial_segments(8);
			shaft->set_rings(1);
			MeshInstance3D *shaft_instance = memnew(MeshInstance3D);
			shaft_instance->set_mesh(shaft);
			shaft_instance->set_material_override(handle.material);
			shaft_instance->set_position(Vector3(0, 0.4, 0));
			handle.node->add_child(shaft_instance);
			Ref<CylinderMesh> tip;
			tip.instantiate();
			tip->set_top_radius(0.0);
			tip->set_bottom_radius(0.07);
			tip->set_height(0.22);
			tip->set_radial_segments(12);
			tip->set_rings(1);
			MeshInstance3D *tip_instance = memnew(MeshInstance3D);
			tip_instance->set_mesh(tip);
			tip_instance->set_material_override(handle.material);
			tip_instance->set_position(Vector3(0, 0.91, 0));
			handle.node->add_child(tip_instance);
		} else if (mode == MODE_SCALE) {
			Ref<BoxMesh> cube;
			cube.instantiate();
			cube->set_size(Vector3(0.14, 0.14, 0.14));
			MeshInstance3D *cube_instance = memnew(MeshInstance3D);
			cube_instance->set_mesh(cube);
			cube_instance->set_material_override(handle.material);
			handle.node->add_child(cube_instance);
		} else if (mode == MODE_FACE) {
			Ref<BoxMesh> plate; // Flat against its face.
			plate.instantiate();
			Vector3 plate_size(0.24, 0.24, 0.24);
			plate_size[handle.axis] = 0.035;
			plate->set_size(plate_size);
			MeshInstance3D *plate_instance = memnew(MeshInstance3D);
			plate_instance->set_mesh(plate);
			plate_instance->set_material_override(handle.material);
			handle.node->add_child(plate_instance);
		} else {
			Ref<TorusMesh> ring;
			ring.instantiate();
			ring->set_inner_radius(0.965);
			ring->set_outer_radius(1.035);
			ring->set_rings(48);
			ring->set_ring_segments(6);
			MeshInstance3D *ring_instance = memnew(MeshInstance3D);
			ring_instance->set_mesh(ring);
			ring_instance->set_material_override(handle.material);
			handle.node->add_child(ring_instance);
		}
		handles.push_back(handle);
	}
}

void StudioGizmo3D::_end_drag() {
	if (drag_handle < 0) {
		return;
	}
	drag_handle = -1;
	host->gizmo_drag_end();
}

void StudioGizmo3D::_refresh_colors() {
	for (int i = 0; i < handles.size(); i++) {
		const bool active = i == hover_handle || i == drag_handle;
		handles[i].material->set_albedo(active ? GIZMO_ACTIVE_COLOR : GIZMO_AXIS_COLORS[handles[i].axis]);
	}
}

real_t StudioGizmo3D::_scale_for(const Vector3 &p_center) const {
	return MAX(viewport->get_camera_distance_to(p_center) * 0.14, 0.05);
}

void StudioGizmo3D::_geometry(int p_handle, const State &p_state, real_t p_scale, Vector3 &r_origin, Vector3 &r_dir) const {
	const Handle &handle = handles[p_handle];
	if (mode == MODE_SCALE) {
		const Basis basis = _state_basis(p_state);
		r_dir = (basis.get_column(handle.axis) * handle.sign).normalized();
		const real_t half = p_state.extent[handle.axis] * 0.5;
		r_origin = p_state.position + basis.xform(p_state.center_offset) + r_dir * (half + 0.25 * p_scale);
		return;
	}
	if (mode == MODE_FACE) {
		r_dir = (_state_basis(p_state).get_column(handle.axis) * handle.sign).normalized();
		r_origin = p_state.position + r_dir * (p_state.extent[handle.axis] * 0.5 + 0.03 * p_scale);
		return;
	}
	r_origin = p_state.position;
	r_dir = Vector3();
	r_dir[handle.axis] = 1.0; // World axis, for Move and Rotate.
}

void StudioGizmo3D::update() {
	const State state = host->gizmo_get_state();
	if (!state.valid || mode == MODE_SELECT || ((mode == MODE_SCALE || mode == MODE_FACE) && !state.scalable)) {
		root->set_visible(false);
		return;
	}
	root->set_visible(true);
	const real_t s = _scale_for(state.position);
	for (int i = 0; i < handles.size(); i++) {
		Vector3 origin;
		Vector3 dir;
		_geometry(i, state, s, origin, dir);
		Basis basis = (mode == MODE_SCALE || mode == MODE_FACE) ? _state_basis(state) : _gizmo_axis_basis(handles[i].axis);
		basis = basis * Basis::from_scale(Vector3(s, s, s));
		handles[i].node->set_transform(Transform3D(basis, origin));
	}
}

int StudioGizmo3D::_pick(const Point2 &p_pos, const State &p_state) const {
	if (!p_state.valid || mode == MODE_SELECT || ((mode == MODE_SCALE || mode == MODE_FACE) && !p_state.scalable)) {
		return -1;
	}
	const Vector3 ray_origin = viewport->get_ray_origin(p_pos);
	const Vector3 ray_dir = viewport->get_ray_direction(p_pos);
	const real_t s = _scale_for(p_state.position);
	int best = -1;
	real_t best_u = Math::INF;
	for (int i = 0; i < handles.size(); i++) {
		Vector3 origin;
		Vector3 dir;
		_geometry(i, p_state, s, origin, dir);
		real_t u = -1.0;
		if (mode == MODE_MOVE) {
			const real_t t = CLAMP(_gizmo_line_param(ray_origin, ray_dir, origin, dir), 0.0, s);
			const Vector3 on_line = origin + dir * t;
			const real_t along = ray_dir.dot(on_line - ray_origin);
			if (along > 0 && on_line.distance_to(ray_origin + ray_dir * along) < 0.1 * s) {
				u = along;
			}
		} else if (mode == MODE_SCALE || mode == MODE_FACE) {
			const real_t along = ray_dir.dot(origin - ray_origin);
			if (along > 0 && origin.distance_to(ray_origin + ray_dir * along) < 0.14 * s) {
				u = along;
			}
		} else {
			const Plane plane(dir, dir.dot(origin));
			Vector3 hit;
			if (plane.intersects_ray(ray_origin, ray_dir, &hit)) {
				const real_t along = ray_dir.dot(hit - ray_origin);
				if (along > 0 && Math::abs(hit.distance_to(origin) - s) < 0.12 * s) {
					u = along;
				}
			}
		}
		if (u >= 0 && u < best_u) {
			best_u = u;
			best = i;
		}
	}
	return best;
}

// An axis seen almost end-on gives no usable distance along it: a small mouse move would fling the item.
static bool _axis_end_on(const Vector3 &p_axis, const Vector3 &p_ray_dir) {
	const real_t along = p_axis.dot(p_ray_dir);
	return 1.0 - along * along < 0.005;
}

void StudioGizmo3D::_begin(int p_handle, const Point2 &p_pos, const State &p_state) {
	const Vector3 ray_origin = viewport->get_ray_origin(p_pos);
	const Vector3 ray_dir = viewport->get_ray_direction(p_pos);
	Vector3 origin;
	Vector3 dir;
	_geometry(p_handle, p_state, _scale_for(p_state.position), origin, dir);
	if (mode != MODE_ROTATE && _axis_end_on(dir, ray_dir)) {
		return;
	}
	host->gizmo_drag_begin();
	drag_start = p_state;
	drag_handle = p_handle;
	drag_vector0 = dir;
	drag_t0 = 0.0;
	if (mode == MODE_ROTATE) {
		const Plane plane(dir, dir.dot(p_state.position));
		Vector3 hit;
		drag_vector0 = plane.intersects_ray(ray_origin, ray_dir, &hit) ? (hit - p_state.position).normalized() : Vector3();
	} else {
		drag_t0 = _gizmo_line_param(ray_origin, ray_dir, p_state.position, dir);
	}
	_refresh_colors();
}

Vector3 StudioGizmo3D::resize_position(const State &p_start, const Vector3 &p_ratio) const {
	if (drag_handle < 0 || drag_handle >= handles.size()) {
		return p_start.position;
	}
	const Handle &handle = handles[drag_handle];
	const Basis basis = _state_basis(p_start);
	Vector3 center = p_start.position + basis.xform(p_start.center_offset);
	if (!drag_symmetric) {
		const real_t grown = p_start.extent[handle.axis] * (p_ratio[handle.axis] - 1.0);
		center += basis.get_column(handle.axis).normalized() * (handle.sign * grown * 0.5);
	}
	return center - basis.xform(p_start.center_offset * p_ratio);
}

void StudioGizmo3D::_drag(const Point2 &p_pos, bool p_symmetric, bool p_uniform) {
	if (drag_handle < 0 || drag_handle >= handles.size()) {
		return;
	}
	const Vector3 ray_origin = viewport->get_ray_origin(p_pos);
	const Vector3 ray_dir = viewport->get_ray_direction(p_pos);
	const int axis = handles[drag_handle].axis;
	State state = drag_start;
	if (mode != MODE_ROTATE && _axis_end_on(drag_vector0, ray_dir)) {
		return; // Keep the last value until the view is usable again.
	}

	if (mode == MODE_MOVE) {
		const real_t delta = _gizmo_line_param(ray_origin, ray_dir, drag_start.position, drag_vector0) - drag_t0;
		// The movement snaps, not the position: an off-grid item doesn't jump on the first mouse move.
		state.position[axis] = drag_start.position[axis] + Math::snapped(delta, grid_snap);
	} else if (mode == MODE_SCALE) {
		// The dragged edge lands on a grid line measured along the handle. The opposite edge stays, or with Alt
		// the centre stays and both edges move.
		drag_symmetric = p_symmetric;
		const real_t delta = _gizmo_line_param(ray_origin, ray_dir, drag_start.position, drag_vector0) - drag_t0;
		const real_t start_extent = MAX(drag_start.extent[axis], 0.001);
		const real_t center = drag_vector0.dot(drag_start.position + _state_basis(drag_start).xform(drag_start.center_offset));
		const real_t edge = Math::snapped(center + start_extent * 0.5 + delta, grid_snap);
		const real_t wanted = MAX(p_symmetric ? (edge - center) * 2.0 : edge - (center - start_extent * 0.5), real_t(0.01));
		const real_t start_size = MAX(drag_start.size[axis], 0.0001);
		const real_t value = drag_start.relative ? MAX(start_size * wanted / start_extent, 0.01) : wanted;
		const real_t factor = drag_start.relative ? value / start_size : value / start_extent;
		Vector3 ratio(1, 1, 1);
		ratio[axis] = factor;
		state.size[axis] = value;
		if (p_uniform) {
			// Shift: every axis grows by the dragged axis's factor, so the starting X : Y : Z ratios are kept.
			ratio = Vector3(factor, factor, factor);
			state.size = drag_start.size * factor;
			state.size[axis] = value;
		} else if (drag_start.lock_xz && axis != 1) {
			state.size.x = value;
			state.size.z = value;
			ratio.x = factor;
			ratio.z = factor;
		}
		state.position = resize_position(drag_start, ratio);
		state.extent = drag_start.extent * ratio;
		state.center_offset = drag_start.center_offset * ratio;
	} else if (mode == MODE_FACE) {
		// The dragged face lands on a grid line measured along its own direction; the opposite face stays.
		const real_t delta = _gizmo_line_param(ray_origin, ray_dir, drag_start.position, drag_vector0) - drag_t0;
		const real_t start_extent = MAX(drag_start.extent[axis], 0.001);
		const real_t face = drag_vector0.dot(drag_start.position) + start_extent * 0.5;
		const real_t opposite = face - start_extent;
		const real_t new_extent = MAX(Math::snapped(face + delta, grid_snap) - opposite, real_t(0.01));
		state.size[axis] = new_extent;
		if (drag_start.lock_xz && axis != 1) {
			state.size.x = new_extent;
			state.size.z = new_extent;
		}
		state.position = drag_start.position + drag_vector0 * ((new_extent - start_extent) * 0.5);
	} else {
		if (drag_vector0 == Vector3()) {
			return;
		}
		Vector3 axis_dir;
		axis_dir[axis] = 1.0;
		const Plane plane(axis_dir, axis_dir.dot(drag_start.position));
		Vector3 hit;
		if (!plane.intersects_ray(ray_origin, ray_dir, &hit)) {
			return;
		}
		const Vector3 current = (hit - drag_start.position).normalized();
		const real_t angle = drag_vector0.signed_angle_to(current, axis_dir);
		const real_t snapped_degrees = Math::snapped(Math::rad_to_deg(angle), rotation_snap);
		const Basis basis = Basis(axis_dir, Math::deg_to_rad(snapped_degrees)) * _state_basis(drag_start);
		const Vector3 euler = basis.orthonormalized().get_euler();
		state.rotation_deg = Vector3(Math::rad_to_deg(euler.x), Math::rad_to_deg(euler.y), Math::rad_to_deg(euler.z));
	}
	host->gizmo_set_state(state);
}

bool StudioGizmo3D::handle_button(const Ref<InputEventMouseButton> &p_event) {
	if (p_event->get_button_index() != MouseButton::LEFT) {
		return false;
	}
	if (p_event->is_pressed()) {
		const State state = host->gizmo_get_state();
		const int handle = _pick(p_event->get_position(), state);
		if (handle < 0) {
			return false;
		}
		_begin(handle, p_event->get_position(), state);
		return true;
	}
	if (drag_handle >= 0) {
		_end_drag();
		_refresh_colors();
		return true;
	}
	return false;
}

bool StudioGizmo3D::handle_motion(const Ref<InputEventMouseMotion> &p_event) {
	if (drag_handle >= 0) {
		if (p_event->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
			_drag(p_event->get_position(), p_event->is_alt_pressed(), p_event->is_shift_pressed());
			return true;
		}
		_end_drag(); // The release went somewhere else.
		_refresh_colors();
	}
	const int handle = _pick(p_event->get_position(), host->gizmo_get_state());
	if (handle != hover_handle) {
		hover_handle = handle;
		_refresh_colors();
	}
	return false;
}

bool StudioGizmo3D::text_field_has_focus(const Viewport *p_viewport) {
	const Control *focus = p_viewport ? p_viewport->gui_get_focus_owner() : nullptr;
	return Object::cast_to<LineEdit>(focus) || Object::cast_to<TextEdit>(focus);
}
