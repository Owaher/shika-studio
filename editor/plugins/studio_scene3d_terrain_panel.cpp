#include "studio_scene3d_terrain_panel.h"

#include "core/input/input.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_material_presets.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/spin_box.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/resources/material.h"

SpinBox *StudioScene3DTerrainPanel::_add_spin(GridContainer *p_grid, const String &p_title, double p_min, double p_max, double p_step, const String &p_tooltip) {
	Label *label = memnew(Label);
	label->set_text(p_title);
	p_grid->add_child(label);
	SpinBox *spin = memnew(SpinBox);
	spin->set_min(p_min);
	spin->set_max(p_max);
	spin->set_step(p_step);
	spin->set_h_size_flags(SIZE_EXPAND_FILL);
	spin->set_tooltip_text(p_tooltip);
	p_grid->add_child(spin);
	return spin;
}

StudioScene3DTerrainPanel::StudioScene3DTerrainPanel() {
	const auto add_label = [](GridContainer *p_grid, const String &p_title) {
		Label *label = memnew(Label);
		label->set_text(p_title);
		p_grid->add_child(label);
	};
	Label *heading = memnew(Label);
	heading->set_text(TTRC("Terrain"));
	add_child(heading);
	GridContainer *settings = memnew(GridContainer);
	settings->set_columns(2);
	add_child(settings);
	size_x = _add_spin(settings, TTRC("Size X (m)"), 1, StudioTerrain::MAX_SIZE, 0.25);
	size_z = _add_spin(settings, TTRC("Size Z (m)"), 1, StudioTerrain::MAX_SIZE, 0.25);
	const String cells_tip = TTRC("Changing the cell count resamples the heights.");
	cells_x = _add_spin(settings, TTRC("Cells X"), 1, StudioTerrain::MAX_CELLS, 1, cells_tip);
	cells_z = _add_spin(settings, TTRC("Cells Z"), 1, StudioTerrain::MAX_CELLS, 1, cells_tip);
	uv_scale = _add_spin(settings, TTRC("UV Scale"), 0.01, 100, 0.01, TTRC("Multiplies the material's own UV scale."));
	for (SpinBox *spin : { size_x, size_z, cells_x, cells_z }) {
		spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioScene3DTerrainPanel::_layout_changed));
	}
	uv_scale->connect(SceneStringName(value_changed), callable_mp(this, &StudioScene3DTerrainPanel::_number_changed).bind("uv_scale"));

	add_label(settings, TTRC("Collision"));
	collision = memnew(CheckBox);
	collision->set_text(TTRC("On"));
	collision->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DTerrainPanel::_bool_changed).bind("has_collision"));
	settings->add_child(collision);
	add_label(settings, TTRC("Cast Shadow"));
	shadow = memnew(CheckBox);
	shadow->set_text(TTRC("On"));
	shadow->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DTerrainPanel::_bool_changed).bind("cast_shadow"));
	settings->add_child(shadow);
	add_label(settings, TTRC("Material Preset"));
	preset = memnew(OptionButton);
	preset->set_fit_to_longest_item(false);
	preset->set_h_size_flags(SIZE_EXPAND_FILL);
	preset->connect(SceneStringName(item_selected), callable_mp(this, &StudioScene3DTerrainPanel::_preset_selected));
	settings->add_child(preset);
	add_label(settings, TTRC("Tint"));
	tint = memnew(ColorPickerButton);
	tint->set_edit_alpha(false);
	tint->connect("color_changed", callable_mp(this, &StudioScene3DTerrainPanel::_tint_changed));
	settings->add_child(tint);

	Label *brush_heading = memnew(Label);
	brush_heading->set_text(TTRC("Sculpt"));
	add_child(brush_heading);
	GridContainer *brush = memnew(GridContainer);
	brush->set_columns(2);
	add_child(brush);
	add_label(brush, TTRC("Brush"));
	mode = memnew(OptionButton);
	mode->add_item(TTRC("Off"));
	mode->add_item(TTRC("Raise"));
	mode->add_item(TTRC("Lower"));
	mode->add_item(TTRC("Smooth"));
	mode->add_item(TTRC("Flatten"));
	mode->set_h_size_flags(SIZE_EXPAND_FILL);
	mode->set_tooltip_text(TTRC("Drag on the terrain to sculpt. Shift swaps Raise and Lower; Ctrl+Click takes the Flatten height."));
	mode->connect(SceneStringName(item_selected), callable_mp(this, &StudioScene3DTerrainPanel::_mode_selected));
	brush->add_child(mode);
	radius = _add_spin(brush, TTRC("Radius (m)"), 0.25, 100, 0.25);
	strength = _add_spin(brush, TTRC("Strength"), 0.1, 20, 0.1, TTRC("Raise and Lower: metres per second. Smooth and Flatten: how fast it blends."));
	flatten_height = _add_spin(brush, TTRC("Flatten Height (m)"), -StudioTerrain::MAX_HEIGHT, StudioTerrain::MAX_HEIGHT, 0.001, TTRC("Above the terrain's position."));
	radius->set_value(2);
	strength->set_value(2);
	set_visible(false);
}

void StudioScene3DTerrainPanel::set_callbacks(const Callable &p_before_change, const Callable &p_after_change) {
	before_change = p_before_change;
	after_change = p_after_change;
}

void StudioScene3DTerrainPanel::show_target(const Dictionary &p_target, bool p_locked) {
	const bool is_terrain = String(p_target.get("kind", "")) == "terrain_3d";
	if (stroking && (!is_terrain || p_target.get("id", "") != target.get("id", ""))) {
		cancel_stroke();
	}
	target = is_terrain ? p_target : Dictionary();
	locked = p_locked;
	set_visible(is_terrain);
	if (!is_terrain) {
		_hide_ring();
		return;
	}
	updating = true;
	int nx = 0, nz = 0;
	double width = 0, depth = 0;
	StudioTerrain::read_layout(target, nx, nz, width, depth);
	size_x->set_value_no_signal(width);
	size_z->set_value_no_signal(depth);
	cells_x->set_value_no_signal(nx);
	cells_z->set_value_no_signal(nz);
	uv_scale->set_value_no_signal(double(target.get("uv_scale", 1.0)));
	collision->set_pressed_no_signal(target.get("has_collision", true).booleanize());
	shadow->set_pressed_no_signal(target.get("cast_shadow", true).booleanize());
	const Dictionary material = target.get("material", Dictionary());
	preset->clear();
	preset->add_item(TTRC("None"));
	preset->set_item_metadata(0, String());
	const Array presets = StudioMaterialPresets::list();
	for (int i = 0; i < presets.size(); i++) {
		const Dictionary entry = presets[i];
		preset->add_item(entry.get("name", entry.get("id", "")));
		preset->set_item_metadata(-1 + preset->get_item_count(), entry.get("id", ""));
		if (String(entry.get("id", "")) == String(material.get("preset", ""))) {
			preset->select(preset->get_item_count() - 1);
		}
	}
	tint->set_pick_color(Color::from_string(String(material.get("tint", "#ffffff")), Color(1, 1, 1)));
	for (SpinBox *spin : { size_x, size_z, cells_x, cells_z, uv_scale }) {
		spin->set_editable(!locked);
	}
	collision->set_disabled(locked);
	shadow->set_disabled(locked);
	preset->set_disabled(locked);
	tint->set_disabled(locked);
	mode->set_disabled(locked);
	updating = false;
}

void StudioScene3DTerrainPanel::_write(const String &p_key, const Variant &p_value) {
	if (updating || locked || target.is_empty()) {
		return;
	}
	before_change.call("terrain_" + p_key);
	target[p_key] = p_value;
	after_change.call_deferred();
}

void StudioScene3DTerrainPanel::_layout_changed(double p_value) {
	if (updating || locked || target.is_empty()) {
		return;
	}
	const StudioTerrain::Grid old = StudioTerrain::read_grid(target);
	Array cells;
	cells.push_back(int(cells_x->get_value()));
	cells.push_back(int(cells_z->get_value()));
	Array size;
	size.push_back(size_x->get_value());
	size.push_back(size_z->get_value());
	before_change.call("terrain_layout");
	target["cells"] = cells;
	target["size"] = size;
	int nx = 0, nz = 0;
	double width = 0, depth = 0;
	StudioTerrain::read_layout(target, nx, nz, width, depth);
	if (nx != old.nx || nz != old.nz) {
		// The same shape over the new grid.
		Vector<double> heights;
		for (int j = 0; j <= nz; j++) {
			for (int i = 0; i <= nx; i++) {
				double y = 0;
				Vector3 normal;
				old.surface(old.origin.x + old.width * (double(i) / nx - 0.5), old.origin.z + old.depth * (double(j) / nz - 0.5), y, normal);
				heights.push_back(y - old.origin.y);
			}
		}
		target["heights"] = StudioTerrain::heights_to_array(heights);
	}
	after_change.call_deferred();
}

void StudioScene3DTerrainPanel::_number_changed(double p_value, const String &p_key) {
	_write(p_key, p_value);
}

void StudioScene3DTerrainPanel::_bool_changed(bool p_value, const String &p_key) {
	_write(p_key, p_value);
}

Dictionary StudioScene3DTerrainPanel::_material_copy() const {
	return Dictionary(target.get("material", Dictionary())).duplicate(true);
}

void StudioScene3DTerrainPanel::_preset_selected(int p_index) {
	Dictionary material = _material_copy();
	const String id = preset->get_item_metadata(p_index);
	if (id.is_empty()) {
		StudioMaterialPresets::detach(material);
	} else {
		StudioMaterialPresets::assign(material, id);
	}
	_write("material", material);
}

void StudioScene3DTerrainPanel::_tint_changed(const Color &p_color) {
	Dictionary material = _material_copy();
	material["tint"] = "#" + p_color.to_html(false);
	StudioMaterialPresets::mark_override(material, "tint");
	_write("material", material);
}

void StudioScene3DTerrainPanel::_mode_selected(int p_index) {
	if (p_index == 0) {
		_hide_ring();
	}
}

bool StudioScene3DTerrainPanel::is_sculpting() const {
	return !target.is_empty() && !locked && mode->get_selected() > 0;
}

bool StudioScene3DTerrainPanel::_hit(const StudioTerrain::Grid &p_grid, const Vector3 &p_origin, const Vector3 &p_direction, Vector3 &r_point) const {
	real_t distance = 0;
	if (!StudioTerrain::raycast(p_grid, p_origin, p_direction, distance)) {
		return false;
	}
	r_point = p_origin + p_direction * distance;
	return true;
}

bool StudioScene3DTerrainPanel::sculpt_input(const Ref<InputEvent> &p_event, const Vector3 &p_origin, const Vector3 &p_direction, Node3D *p_holder) {
	if (!is_sculpting() || !p_holder) {
		return false;
	}
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	if (button.is_valid()) {
		if (button->get_button_index() != MouseButton::LEFT) {
			return false;
		}
		if (!button->is_pressed()) {
			const bool was = stroking;
			_end_stroke();
			return was;
		}
		const StudioTerrain::Grid now = StudioTerrain::read_grid(target);
		Vector3 point;
		if (!_hit(now, p_origin, p_direction, point)) {
			return false; // Off the terrain: an ordinary click.
		}
		if (button->is_command_or_control_pressed()) {
			flatten_height->set_value(point.y - now.origin.y);
			return true;
		}
		grid = now;
		brush_at = point;
		holder_id = p_holder->get_instance_id();
		stroking = true;
		changed = false;
		set_process_internal(true);
		_update_ring(grid);
		return true;
	}
	if (motion.is_valid()) {
		if (!stroking) {
			grid = StudioTerrain::read_grid(target);
			holder_id = p_holder->get_instance_id();
		}
		Vector3 point;
		if (_hit(grid, p_origin, p_direction, point)) {
			brush_at = point;
			_update_ring(grid);
		} else if (!stroking) {
			_hide_ring();
		}
		return stroking;
	}
	return false;
}

void StudioScene3DTerrainPanel::_notification(int p_what) {
	if (p_what != NOTIFICATION_INTERNAL_PROCESS || !stroking) {
		return;
	}
	if (!Input::get_singleton()->is_mouse_button_pressed(MouseButton::LEFT)) {
		_end_stroke(); // Released outside the view.
		return;
	}
	int brush_mode = mode->get_selected() - 1;
	if (Input::get_singleton()->is_key_pressed(Key::SHIFT) && brush_mode <= StudioTerrain::BRUSH_LOWER) {
		brush_mode = brush_mode == StudioTerrain::BRUSH_RAISE ? StudioTerrain::BRUSH_LOWER : StudioTerrain::BRUSH_RAISE;
	}
	const double amount = strength->get_value() * MIN(get_process_delta_time(), 0.1);
	const Rect2i rect = StudioTerrain::apply_brush(grid, StudioTerrain::BrushMode(brush_mode), brush_at.x, brush_at.z, radius->get_value(), amount, flatten_height->get_value());
	if (rect.has_area()) {
		changed = true;
		StudioTerrain::update_chunks(Object::cast_to<Node3D>(ObjectDB::get_instance(holder_id)), grid, rect);
		_update_ring(grid);
	}
}

void StudioScene3DTerrainPanel::_end_stroke() {
	if (!stroking) {
		return;
	}
	stroking = false;
	set_process_internal(false);
	if (!changed || target.is_empty()) {
		return;
	}
	before_change.call(String()); // The snapshot still holds the old heights: one drag, one undo step.
	target["heights"] = StudioTerrain::heights_to_array(grid.heights);
	after_change.call_deferred();
}

void StudioScene3DTerrainPanel::cancel_stroke() {
	stroking = false;
	changed = false;
	set_process_internal(false);
}

// The brush circle, draped on the surface.
void StudioScene3DTerrainPanel::_update_ring(const StudioTerrain::Grid &p_grid) {
	Node3D *holder = Object::cast_to<Node3D>(ObjectDB::get_instance(holder_id));
	if (!holder) {
		return;
	}
	MeshInstance3D *ring = Object::cast_to<MeshInstance3D>(ObjectDB::get_instance(ring_id));
	if (!ring || ring->get_parent() != holder) {
		ring = memnew(MeshInstance3D);
		Ref<ImmediateMesh> mesh;
		mesh.instantiate();
		ring->set_mesh(mesh);
		Ref<StandardMaterial3D> material;
		material.instantiate();
		material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
		material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
		material->set_albedo(Color(1.0, 0.85, 0.2));
		ring->set_material_override(material);
		holder->add_child(ring);
		ring_id = ring->get_instance_id();
	}
	const Ref<ImmediateMesh> mesh = ring->get_mesh();
	mesh->clear_surfaces();
	mesh->surface_begin(Mesh::PRIMITIVE_LINE_STRIP);
	const double r = radius->get_value();
	for (int i = 0; i <= 64; i++) {
		const double angle = Math::TAU * i / 64.0;
		const double x = CLAMP(brush_at.x + Math::cos(angle) * r, p_grid.origin.x - p_grid.width * 0.5, p_grid.origin.x + p_grid.width * 0.5);
		const double z = CLAMP(brush_at.z + Math::sin(angle) * r, p_grid.origin.z - p_grid.depth * 0.5, p_grid.origin.z + p_grid.depth * 0.5);
		double y = p_grid.origin.y;
		Vector3 normal;
		p_grid.surface(x, z, y, normal);
		mesh->surface_add_vertex(Vector3(x, y + 0.05, z) - p_grid.origin); // The holder stands at the origin.
	}
	mesh->surface_end();
}

void StudioScene3DTerrainPanel::_hide_ring() {
	MeshInstance3D *ring = Object::cast_to<MeshInstance3D>(ObjectDB::get_instance(ring_id));
	if (ring) {
		ring->queue_free();
	}
	ring_id = ObjectID();
}
