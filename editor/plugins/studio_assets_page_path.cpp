// Point editing for a "path" part in the Prop Maker (StudioAssetsPage). A selected point or handle takes over
// the gizmo; everything else about the part (profile, closed, caps...) is in the generic shape_params rows.

#include "studio_assets_page.h"

#include "core/object/callable_mp.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_shapes.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/spin_box.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/scene_string_names.h"

static Vector3 _point_vec(const Dictionary &p_point, const char *p_key) {
	const Array value = p_point[p_key];
	return Vector3(value[0], value[1], value[2]);
}

static void _set_point_vec(Dictionary &r_point, const char *p_key, const Vector3 &p_value) {
	Array value;
	value.push_back(p_value.x);
	value.push_back(p_value.y);
	value.push_back(p_value.z);
	r_point[p_key] = value;
}

// The points of a part, as their own copy.
static Array _path_points_of(const Dictionary &p_part) {
	return Array(StudioPropShapes::params("path", p_part.get("shape_params", Variant()))["points"]).duplicate(true);
}

bool StudioAssetsPage::_path_active() const {
	return path_edit && !_has_light() && _has_selection() && selection.size() == 1 && !_is_part_locked(selected) && String(_part(selected).get("shape", "")) == "path";
}

// Where the selected point (or one of its handles) is, in prop space.
Vector3 StudioAssetsPage::_path_marker(const Dictionary &p_part, const Dictionary &p_point, int p_handle) const {
	Vector3 local = _point_vec(p_point, "p");
	if (p_handle != 0) {
		local += _point_vec(p_point, p_handle == 1 ? "in" : "out");
	}
	return StudioPropBuilder::part_transform(p_part).xform(local * StudioPropBuilder::part_size(p_part));
}

bool StudioAssetsPage::_path_gizmo_state(StudioGizmo3D::State &r_state) const {
	if (!_path_active()) {
		return false;
	}
	const Dictionary part = _part(selected);
	const Array points = _path_points_of(part);
	if (path_point < 0 || path_point >= points.size()) {
		return false;
	}
	r_state.valid = true;
	r_state.position = _path_marker(part, points[path_point], path_handle);
	r_state.extent = Vector3(0.05, 0.05, 0.05);
	r_state.scalable = false;
	return true;
}

// Writes the edited points back, keeping symmetry twins in step (one refresh of everything).
void StudioAssetsPage::_path_apply(const Array &p_points) {
	Vector<int> edited;
	edited.push_back(selected);
	const Vector<int> twins = _find_twins(edited); // Before the change: twins are matched on their points.
	Dictionary part = _part(selected);
	Dictionary params = Dictionary(part.get("shape_params", Dictionary())).duplicate(true);
	params["points"] = p_points;
	part["shape_params"] = StudioPropShapes::normalize_params("path", params);
	_sync_twins(edited, twins, true, false);
	_set_dirty(true);
	_rebuild_preview();
	_fill_part_fields();
}

bool StudioAssetsPage::_path_drag(const Vector3 &p_position) {
	if (!_path_active()) {
		return false;
	}
	const Dictionary part = _part(selected);
	Array points = _path_points_of(part);
	if (path_point < 0 || path_point >= points.size()) {
		return false;
	}
	const Vector3 scale = StudioPropBuilder::part_size(part);
	const Vector3 local = StudioPropBuilder::part_transform(part).affine_inverse().xform(p_position) / scale;
	Dictionary point = points[path_point];
	if (path_handle == 0) {
		_set_point_vec(point, "p", local);
	} else {
		const char *key = path_handle == 1 ? "in" : "out";
		const char *other = path_handle == 1 ? "out" : "in";
		// Handles that were opposite each other stay a smooth pair.
		const bool paired = (_point_vec(point, key) + _point_vec(point, other)).length() < 0.001 && _point_vec(point, key).length() > 0.001;
		const Vector3 handle = local - _point_vec(point, "p");
		_set_point_vec(point, key, handle);
		if (paired) {
			_set_point_vec(point, other, -handle);
		}
	}
	StudioPropShapes::set_caching(false); // Each step of a drag is a new shape.
	_path_apply(points);
	StudioPropShapes::set_caching(true);
	return true;
}

// A click on a point or handle marker selects it.
bool StudioAssetsPage::_path_press(const Point2 &p_pos) {
	if (!_path_active()) {
		return false;
	}
	const Dictionary part = _part(selected);
	const Array points = _path_points_of(part);
	const Camera3D *camera = viewport->get_camera();
	real_t best = 10 * EDSCALE;
	int found_point = -1;
	int found_handle = 0;
	for (int i = 0; i < points.size(); i++) {
		const Dictionary point = points[i];
		for (int handle = 0; handle < 3; handle++) {
			// Only the selected point shows its handles.
			if (handle != 0 && (i != path_point || _point_vec(point, handle == 1 ? "in" : "out").is_zero_approx())) {
				continue;
			}
			const Vector3 at = _path_marker(part, point, handle);
			if (camera->is_position_behind(at)) {
				continue;
			}
			const real_t distance = camera->unproject_position(at).distance_to(p_pos);
			if (distance < best) {
				best = distance;
				found_point = i;
				found_handle = handle;
			}
		}
	}
	if (found_point < 0) {
		return false;
	}
	path_point = found_point;
	path_handle = found_handle;
	_update_overlays();
	_fill_part_fields();
	return true;
}

// Draws into the selection outline's line surface.
void StudioAssetsPage::_path_overlay(const Ref<ImmediateMesh> &p_lines) {
	if (!_path_active()) {
		return;
	}
	const Dictionary part = _part(selected);
	const Array points = _path_points_of(part);
	const auto line = [&](const Vector3 &p_from, const Vector3 &p_to, const Color &p_color) {
		p_lines->surface_set_color(p_color);
		p_lines->surface_add_vertex(p_from);
		p_lines->surface_set_color(p_color);
		p_lines->surface_add_vertex(p_to);
	};
	const auto cross = [&](const Vector3 &p_at, real_t p_r, const Color &p_color) {
		line(p_at - Vector3(p_r, 0, 0), p_at + Vector3(p_r, 0, 0), p_color);
		line(p_at - Vector3(0, p_r, 0), p_at + Vector3(0, p_r, 0), p_color);
		line(p_at - Vector3(0, 0, p_r), p_at + Vector3(0, 0, p_r), p_color);
	};
	const Transform3D xform = StudioPropBuilder::part_transform(part);
	const Vector<Vector3> centre = StudioPropShapes::path_line(StudioPropBuilder::part_size(part), part.get("shape_params", Variant()));
	for (int i = 0; i + 1 < centre.size(); i++) {
		line(xform.xform(centre[i]), xform.xform(centre[i + 1]), Color(0.3, 1.0, 1.0));
	}
	for (int i = 0; i < points.size(); i++) {
		const Dictionary point = points[i];
		const Vector3 at = _path_marker(part, point, 0);
		cross(at, i == path_point ? 0.08 : 0.05, i == path_point ? Color(1.0, 0.9, 0.2) : Color(1.0, 1.0, 1.0));
		if (i != path_point) {
			continue;
		}
		for (int handle = 1; handle < 3; handle++) {
			if (!_point_vec(point, handle == 1 ? "in" : "out").is_zero_approx()) {
				const Vector3 tip = _path_marker(part, point, handle);
				line(at, tip, Color(0.4, 1.0, 0.4));
				cross(tip, 0.035, Color(0.4, 1.0, 0.4));
			}
		}
	}
}

void StudioAssetsPage::_path_edit_toggled(bool p_on) {
	path_edit = p_on;
	path_point = p_on ? 0 : -1;
	path_handle = 0;
	if (p_on) {
		_set_mode(StudioGizmo3D::MODE_MOVE);
	} else {
		_update_overlays();
	}
	_fill_part_fields();
}

bool StudioAssetsPage::_path_delete_point() {
	if (!_path_active() || path_point < 0) {
		return false;
	}
	Array points = _path_points_of(_part(selected));
	if (path_point < points.size() && points.size() > 2) {
		_push_undo();
		points.remove_at(path_point);
		path_point = MIN(path_point, int(points.size()) - 1);
		path_handle = 0;
		_path_apply(points);
	}
	return true; // Delete never removes the whole part while its points are being edited.
}

// Splits the span after the selected point (keeping its curve), or extends an open path past its end.
void StudioAssetsPage::_path_insert_pressed() {
	if (!_path_active()) {
		return;
	}
	const Dictionary part = _part(selected);
	const Dictionary params = StudioPropShapes::params("path", part.get("shape_params", Variant()));
	Array points = Array(params["points"]).duplicate(true);
	if (points.size() >= 64) {
		return;
	}
	const int count = points.size();
	const int at = CLAMP(path_point, 0, count - 1);
	_push_undo();
	Dictionary added;
	Dictionary before = points[at];
	if (at == count - 1 && !bool(params["closed"])) {
		const Vector3 end = _point_vec(before, "p");
		const Vector3 previous = _point_vec(Dictionary(points[at - 1]), "p");
		_set_point_vec(added, "p", end + (end - previous).normalized() * 0.5);
		_set_point_vec(added, "in", Vector3());
		_set_point_vec(added, "out", Vector3());
	} else {
		Dictionary after = points[(at + 1) % count];
		const Vector3 p0 = _point_vec(before, "p");
		const Vector3 c1 = p0 + _point_vec(before, "out");
		const Vector3 p3 = _point_vec(after, "p");
		const Vector3 c2 = p3 + _point_vec(after, "in");
		const bool straight = _point_vec(before, "out").is_zero_approx() && _point_vec(after, "in").is_zero_approx();
		const Vector3 q0 = (p0 + c1) * 0.5;
		const Vector3 q1 = (c1 + c2) * 0.5;
		const Vector3 q2 = (c2 + p3) * 0.5;
		const Vector3 r0 = (q0 + q1) * 0.5;
		const Vector3 r1 = (q1 + q2) * 0.5;
		const Vector3 middle = straight ? (p0 + p3) * 0.5 : (r0 + r1) * 0.5;
		_set_point_vec(added, "p", middle);
		_set_point_vec(added, "in", straight ? Vector3() : r0 - middle);
		_set_point_vec(added, "out", straight ? Vector3() : r1 - middle);
		if (!straight) {
			_set_point_vec(before, "out", q0 - p0);
			_set_point_vec(after, "in", q2 - p3);
		}
	}
	points.insert(at + 1, added);
	path_point = at + 1;
	path_handle = 0;
	_path_apply(points);
}

void StudioAssetsPage::_path_delete_pressed() {
	_path_delete_point();
}

// Smooth: handles along the line between the neighbours. Corner: no handles.
void StudioAssetsPage::_path_handles_pressed(bool p_smooth) {
	if (!_path_active()) {
		return;
	}
	Array points = _path_points_of(_part(selected));
	const int count = points.size();
	if (path_point < 0 || path_point >= count) {
		return;
	}
	_push_undo();
	Dictionary point = points[path_point];
	const Vector3 here = _point_vec(point, "p");
	const Vector3 previous = _point_vec(Dictionary(points[(path_point + count - 1) % count]), "p");
	const Vector3 next = _point_vec(Dictionary(points[(path_point + 1) % count]), "p");
	const Vector3 along = p_smooth ? (next - previous).normalized() : Vector3();
	_set_point_vec(point, "in", -along * (here.distance_to(previous) / 3.0));
	_set_point_vec(point, "out", along * (here.distance_to(next) / 3.0));
	path_handle = 0;
	_path_apply(points);
}

void StudioAssetsPage::_path_profile_size_changed(double p_value, int p_axis) {
	if (updating || !_has_selection() || _is_part_locked(selected)) {
		return;
	}
	const Dictionary params = StudioPropShapes::params("path", _part(selected).get("shape_params", Variant()));
	Array size = Array(params["profile_size"]).duplicate();
	size[p_axis] = p_value;
	_set_shape_param("profile_size", size);
}

// "x,y; x,y; ..." in -0.5..0.5 of the profile size.
void StudioAssetsPage::_path_outline_submitted(const String &p_text) {
	if (updating || !_has_selection() || _is_part_locked(selected)) {
		return;
	}
	Array outline;
	for (const String &entry : p_text.split(";", false)) {
		const PackedStringArray numbers = entry.split(",");
		if (numbers.size() == 2) {
			Array corner;
			corner.push_back(numbers[0].strip_edges().to_float());
			corner.push_back(numbers[1].strip_edges().to_float());
			outline.push_back(corner);
		}
	}
	_set_shape_param("profile_points", outline);
}

void StudioAssetsPage::_path_outline_left() {
	if (path_outline) {
		_path_outline_submitted(path_outline->get_text());
	}
}

// The path's own rows, after the generic ones. They live in the shape grid, so they're freed with it.
void StudioAssetsPage::_build_path_fields() {
	const auto row = [&](const String &p_label, Control *p_control) {
		Label *label = memnew(Label);
		label->set_text(p_label);
		shape_grid->add_child(label);
		p_control->set_h_size_flags(SIZE_EXPAND_FILL);
		shape_grid->add_child(p_control);
	};
	HBoxContainer *size_row = memnew(HBoxContainer);
	for (int axis = 0; axis < 2; axis++) {
		SpinBox *spin = memnew(SpinBox);
		spin->set_min(0.005);
		spin->set_max(10);
		spin->set_step(0.005);
		spin->set_prefix(axis == 0 ? "W" : "H");
		spin->set_h_size_flags(SIZE_EXPAND_FILL);
		spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_path_profile_size_changed).bind(axis));
		size_row->add_child(spin);
		path_size_spins[axis] = spin;
	}
	row(TTR("Profile Size (m)"), size_row);

	path_outline = memnew(LineEdit);
	path_outline->set_placeholder("-0.5,-0.5; 0.5,-0.5; 0,0.5");
	path_outline->set_tooltip_text(TTRC("Profile \"Custom\": 3 to 16 corners as x,y pairs from -0.5 to 0.5 of the profile size."));
	path_outline->connect(SceneStringName(text_submitted), callable_mp(this, &StudioAssetsPage::_path_outline_submitted));
	path_outline->connect(SceneStringName(focus_exited), callable_mp(this, &StudioAssetsPage::_path_outline_left));
	row(TTR("Custom Outline"), path_outline);

	path_edit_button = memnew(Button);
	path_edit_button->set_toggle_mode(true);
	path_edit_button->set_text(TTRC("Edit Points"));
	path_edit_button->set_tooltip_text(TTRC("Click a point or handle in the view and drag it with the gizmo. Delete removes the point."));
	path_edit_button->connect(SceneStringName(toggled), callable_mp(this, &StudioAssetsPage::_path_edit_toggled));
	row(TTR("Points"), path_edit_button);

	HBoxContainer *buttons = memnew(HBoxContainer);
	const char *titles[4] = { TTRC("Insert"), TTRC("Delete"), TTRC("Smooth"), TTRC("Corner") };
	for (int i = 0; i < 4; i++) {
		Button *button = memnew(Button);
		button->set_text(titles[i]);
		if (i == 0) {
			button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_path_insert_pressed));
		} else if (i == 1) {
			button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_path_delete_pressed));
		} else {
			button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_path_handles_pressed).bind(i == 2));
		}
		buttons->add_child(button);
		path_buttons[i] = button;
	}
	row(String(), buttons);
}

void StudioAssetsPage::_fill_path_fields(const Dictionary &p_part) {
	if (String(p_part.get("shape", "")) != "path" || !path_edit_button) {
		return;
	}
	const Dictionary params = StudioPropShapes::params("path", p_part.get("shape_params", Variant()));
	const Array size = params["profile_size"];
	for (int axis = 0; axis < 2; axis++) {
		path_size_spins[axis]->set_value_no_signal(size[axis]);
	}
	PackedStringArray corners;
	for (const Variant &entry : Array(params["profile_points"])) {
		const Array corner = entry;
		corners.push_back(String::num(corner[0], 4) + "," + String::num(corner[1], 4));
	}
	if (!path_outline->has_focus()) {
		path_outline->set_text(String("; ").join(corners));
	}
	path_outline->set_editable(String(params["profile"]) == "custom");
	path_edit_button->set_pressed_no_signal(path_edit);
	const int count = Array(params["points"]).size();
	path_point = MIN(path_point, count - 1);
	for (int i = 0; i < 4; i++) {
		path_buttons[i]->set_disabled(!_path_active() || path_point < 0 || (i == 1 && count <= 2));
	}
}
