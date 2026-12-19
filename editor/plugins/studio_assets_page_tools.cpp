// The Prop Maker's locking, symmetry, embedded lights, Character Reference, click tools, material and
// parametric tools. The class is StudioAssetsPage (studio_assets_page.h); the geometry is StudioPropTools.

#include "studio_assets_page.h"

#include "core/input/input_event.h"
#include "core/math/math_funcs.h"
#include "core/math/plane.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_tools.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/plugins/studio_scene3d_builder.h" // Characters and their sheets.
#include "editor/plugins/studio_theme.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/sprite_3d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/tree.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/resources/texture.h"
#include "scene/scene_string_names.h"

static constexpr double SURFACE_PART_SIZE = 0.5;
static constexpr double REFERENCE_PIXEL_SIZE = 0.01;
static constexpr const char *FACING_VALUES[] = { "left", "right", "down", "up" };

struct _MaterialPreset {
	const char *label;
	const char *tint;
	double roughness;
	double metallic;
	double alpha;
	const char *emission_color;
	double emission_energy;
};

// Presets change the surface only: textures, mapping and UVs stay as they are.
static const _MaterialPreset MATERIAL_PRESETS[] = {
	{ TTRC("Matte Wood"), "#8a5a33", 0.9, 0.0, 1.0, "#000000", 0.0 },
	{ TTRC("Polished Metal"), "#c8ccd4", 0.15, 1.0, 1.0, "#000000", 0.0 },
	{ TTRC("Clear Glass"), "#dff2ff", 0.05, 0.0, 0.25, "#000000", 0.0 },
	{ TTRC("Frosted Glass"), "#eef6fa", 0.65, 0.0, 0.55, "#000000", 0.0 },
	{ TTRC("Neon Glow"), "#ff4fd8", 0.5, 0.0, 1.0, "#ff4fd8", 3.0 },
	{ TTRC("Stone / Brick"), "#8d867c", 0.95, 0.0, 1.0, "#000000", 0.0 },
	{ TTRC("Fabric"), "#7d6f9e", 1.0, 0.0, 1.0, "#000000", 0.0 },
};

static void _tool_line(const Ref<ImmediateMesh> &p_mesh, const Vector3 &p_from, const Vector3 &p_to, const Color &p_color) {
	p_mesh->surface_set_color(p_color);
	p_mesh->surface_add_vertex(p_from);
	p_mesh->surface_set_color(p_color);
	p_mesh->surface_add_vertex(p_to);
}

static void _grid_row(GridContainer *p_grid, const char *p_label, Control *p_control) {
	Label *label = memnew(Label);
	label->set_text(TTRGET(p_label));
	p_grid->add_child(label);
	p_control->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(p_control);
}

static StudioDragNumber *_make_spin(double p_min, double p_max, double p_step, double p_value) {
	StudioDragNumber *spin = memnew(StudioDragNumber);
	spin->set_min(p_min);
	spin->set_max(p_max);
	spin->set_step(p_step);
	spin->set_value_no_signal(p_value);
	spin->set_default_value(p_value);
	return spin;
}

// Enables or disables every input under p_node (a locked item's inspector is read-only).
static void _set_controls_enabled(Node *p_node, bool p_enabled) {
	if (StudioDragNumber *spin = Object::cast_to<StudioDragNumber>(p_node)) {
		spin->set_editable(p_enabled);
		return;
	}
	if (LineEdit *edit = Object::cast_to<LineEdit>(p_node)) {
		edit->set_editable(p_enabled);
		return;
	}
	if (BaseButton *button = Object::cast_to<BaseButton>(p_node)) {
		button->set_disabled(!p_enabled);
		return;
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_set_controls_enabled(p_node->get_child(i), p_enabled);
	}
}

// ---------------------------------------------------------------------------------------------
// Locking ("editor_locked").

bool StudioAssetsPage::_is_part_locked(int p_index) const {
	return bool(_part(p_index).get("editor_locked", false));
}

bool StudioAssetsPage::_is_light_locked(int p_index) const {
	return bool(_light(p_index).get("editor_locked", false));
}

Vector<int> StudioAssetsPage::_unlocked_selection() const {
	Vector<int> out;
	for (const int index : selection) {
		if (index >= 0 && index < _parts().size() && !_is_part_locked(index)) {
			out.push_back(index);
		}
	}
	return out;
}

void StudioAssetsPage::_set_selection_locked(bool p_locked) {
	Vector<Dictionary> targets;
	if (_has_light()) {
		targets.push_back(_light(selected_light));
	}
	for (const int index : selection) {
		targets.push_back(_part(index));
	}
	bool changes = false;
	for (const Dictionary &target : targets) {
		changes = changes || bool(target.get("editor_locked", false)) != p_locked;
	}
	if (!changes) {
		return;
	}
	_push_undo();
	for (Dictionary &target : targets) {
		target["editor_locked"] = p_locked;
	}
	_set_dirty(true);
	_rebuild_tree();
	_fill_part_fields();
	_update_overlays();
	_set_status(p_locked ? TTR("Locked. Clicks go through it; select it in the list to inspect or unlock it.") : TTR("Unlocked."));
}

void StudioAssetsPage::_unlock_all() {
	Vector<Dictionary> targets;
	for (int i = 0; i < _parts().size(); i++) {
		if (_is_part_locked(i)) {
			targets.push_back(_part(i));
		}
	}
	for (int i = 0; i < _lights().size(); i++) {
		if (_is_light_locked(i)) {
			targets.push_back(_light(i));
		}
	}
	if (targets.is_empty()) {
		return;
	}
	_push_undo();
	for (Dictionary &target : targets) {
		target["editor_locked"] = false;
	}
	_set_dirty(true);
	_rebuild_tree();
	_fill_part_fields();
	_update_overlays();
	_set_status(vformat(TTR("Unlocked %d item(s)."), targets.size()));
}

void StudioAssetsPage::_update_lock_state() {
	if (!_has_selection()) {
		return;
	}
	const bool locked = _is_part_locked(selected);
	_set_controls_enabled(part_box, !locked);
	if (locked) {
		return;
	}
	const String shape = _part(selected).get("shape", "box");
	vec_spins[GROUP_SCALE][2]->set_editable(shape != "cylinder" && shape != "sphere" && shape != "cone");
	punch_button->set_disabled(shape != "box");
	hollow_button->set_disabled(shape != "box");
	flush_button->set_disabled(_unlocked_selection().size() < 2);
}

void StudioAssetsPage::_tree_menu_requested(const Vector2 &p_position, int p_button, bool p_lights) {
	if (p_button != int(MouseButton::RIGHT)) {
		return;
	}
	if (p_lights) {
		_light_tree_selected();
	}
	has_place_point = false;
	const Tree *tree = p_lights ? lights_tree : parts_tree;
	_popup_context_menu(tree->get_screen_position() + p_position);
}

// ---------------------------------------------------------------------------------------------
// Live symmetry. Twins are found by geometry just before an edit, so nothing extra is saved.

int StudioAssetsPage::_symmetry_axis() const {
	const int choice = symmetry_option ? symmetry_option->get_selected() : 0;
	return choice == 1 ? 0 : (choice == 2 ? 2 : -1);
}

Vector<int> StudioAssetsPage::_find_twins(const Vector<int> &p_parts) const {
	const int axis = _symmetry_axis();
	Vector<int> twins;
	for (const int index : p_parts) {
		int twin = -1;
		if (axis >= 0 && !_part(index).is_empty()) {
			twin = StudioPropTools::find_matching_part(_parts(), StudioPropTools::mirrored_part(_part(index), axis), index);
			if (twin >= 0 && (p_parts.has(twin) || twins.has(twin) || _is_part_locked(twin))) {
				twin = -1;
			}
		}
		twins.push_back(twin);
	}
	return twins;
}

void StudioAssetsPage::_sync_twins(const Vector<int> &p_parts, const Vector<int> &p_twins, bool p_geometry, bool p_material) {
	const int axis = _symmetry_axis();
	if (axis < 0) {
		return;
	}
	for (int k = 0; k < p_parts.size() && k < p_twins.size(); k++) {
		if (p_twins[k] < 0 || _part(p_parts[k]).is_empty() || _is_part_locked(p_parts[k])) {
			continue;
		}
		const Dictionary mirrored = StudioPropTools::mirrored_part(_part(p_parts[k]), axis);
		Dictionary twin = _part(p_twins[k]);
		if (twin.is_empty()) {
			continue;
		}
		if (p_geometry) {
			twin["position"] = mirrored["position"];
			twin["rotation_deg"] = mirrored["rotation_deg"];
			twin["scale"] = mirrored["scale"];
		}
		if (p_material) {
			twin["material"] = mirrored["material"];
			twin["opacity"] = mirrored.get("opacity", 1.0);
		}
	}
}

// Mirrored partners for new parts. A part that is its own mirror image, or already has one, gets none.
void StudioAssetsPage::_spawn_twins(const Vector<int> &p_parts) {
	const int axis = _symmetry_axis();
	if (axis < 0) {
		return;
	}
	Array parts = _parts();
	for (const int index : p_parts) {
		if (_part(index).is_empty()) {
			continue;
		}
		Dictionary mirrored = StudioPropTools::mirrored_part(_part(index), axis);
		if (StudioPropTools::find_matching_part(parts, mirrored) >= 0) {
			continue;
		}
		mirrored["name"] = _unique_part_name(String(mirrored.get("name", "Part")) + "_mirror");
		parts.push_back(mirrored);
		prop["parts"] = parts;
	}
}

// ---------------------------------------------------------------------------------------------
// Embedded lights.

Array StudioAssetsPage::_lights() const {
	return prop.get("lights", Array());
}

Dictionary StudioAssetsPage::_light(int p_index) const {
	const Array lights = _lights();
	return p_index >= 0 && p_index < lights.size() ? Dictionary(lights[p_index]) : Dictionary();
}

bool StudioAssetsPage::_has_light() const {
	return selected_light >= 0 && selected_light < _lights().size();
}

void StudioAssetsPage::_add_light(const String &p_type) {
	_push_undo();
	Array lights = _lights();
	const String base_name = p_type == "spot" ? "Spot Light" : "Light";
	Dictionary light = StudioPropBuilder::default_light(p_type, vformat("%s %d", base_name, lights.size() + 1));
	if (has_place_point) {
		StudioPropTools::set_vec3(light, "position", place_point + Vector3(0, 0.5, 0));
		has_place_point = false;
	}
	lights.push_back(light);
	prop["lights"] = lights;
	_set_dirty(true);
	_rebuild_light_tree();
	_rebuild_preview();
	_select_light(lights.size() - 1);
}

void StudioAssetsPage::_select_light(int p_index) {
	selection.clear();
	selected = -1;
	group_start_parts.clear();
	selected_light = p_index >= 0 && p_index < _lights().size() ? p_index : -1;
	_sync_tree_selection();
	_fill_part_fields(); // Hides the part inspector and fills the light's.
	_update_overlays();
}

void StudioAssetsPage::_delete_light() {
	if (!_has_light()) {
		return;
	}
	if (_is_light_locked(selected_light)) {
		_set_status(TTR("Locked lights can't be deleted. Unlock them first (Ctrl+Shift+L)."));
		return;
	}
	_push_undo();
	Array lights = _lights();
	lights.remove_at(selected_light);
	prop["lights"] = lights;
	selected_light = -1;
	_set_dirty(true);
	_rebuild_light_tree();
	_fill_part_fields();
	_rebuild_preview();
}

void StudioAssetsPage::_duplicate_light() {
	if (!_has_light() || _is_light_locked(selected_light)) {
		return;
	}
	_push_undo();
	Array lights = _lights();
	Dictionary copy = _light(selected_light).duplicate(true);
	copy["name"] = String(copy.get("name", "Light")) + " Copy";
	StudioPropTools::set_vec3(copy, "position", StudioPropTools::get_vec3(copy, "position") + Vector3(0.5, 0, 0));
	lights.push_back(copy);
	prop["lights"] = lights;
	_set_dirty(true);
	_rebuild_light_tree();
	_rebuild_preview();
	_select_light(lights.size() - 1);
}

void StudioAssetsPage::_rebuild_light_tree() {
	updating_tree = true;
	lights_tree->clear();
	TreeItem *root = lights_tree->create_item();
	const Array lights = _lights();
	for (int i = 0; i < lights.size(); i++) {
		const Dictionary light = lights[i];
		TreeItem *item = lights_tree->create_item(root);
		item->set_text(0, vformat("%s  (%s)%s", String(light.get("name", "Light")), String(light.get("type", "omni")), _is_light_locked(i) ? "  [Locked]" : ""));
		item->set_metadata(0, i);
		if (i == selected_light) {
			item->select(0);
		}
	}
	updating_tree = false;
}

void StudioAssetsPage::_light_tree_selected() {
	if (updating_tree) {
		return;
	}
	TreeItem *item = lights_tree->get_selected();
	if (!item) {
		return;
	}
	const int index = item->get_metadata(0);
	if (index == selected_light && selection.is_empty()) {
		return;
	}
	_select_light(index);
}

void StudioAssetsPage::_fill_light_fields() {
	const bool has = _has_light();
	light_box->set_visible(has);
	const bool was_updating_tree = updating_tree;
	updating_tree = true;
	TreeItem *root = lights_tree->get_root();
	if (!has) {
		lights_tree->deselect_all();
	} else if (root && selected_light < root->get_child_count() && !root->get_child(selected_light)->is_selected(0)) {
		root->get_child(selected_light)->select(0);
	}
	updating_tree = was_updating_tree;
	if (!has) {
		return;
	}
	const Dictionary light = _light(selected_light);
	const bool spot = String(light.get("type", "omni")) == "spot";
	updating = true;
	if (light_name_edit->get_text() != String(light.get("name", ""))) {
		light_name_edit->set_text(light.get("name", ""));
	}
	light_type_option->select(spot ? 1 : 0);
	const char *keys[2] = { "position", "rotation_deg" };
	for (int group = 0; group < 2; group++) {
		const Vector3 v = StudioPropTools::get_vec3(light, keys[group]);
		for (int axis = 0; axis < 3; axis++) {
			light_spins[group][axis]->set_value_no_signal(v[axis]);
		}
	}
	light_color_picker->set_pick_color(Color::html(String(light.get("color", "#ffffff"))));
	light_energy_spin->set_value_no_signal(light.get("energy", 1.0));
	light_range_spin->set_value_no_signal(light.get("range", 5.0));
	light_angle_spin->set_value_no_signal(light.get("spot_angle", 30.0));
	light_opacity_spin->set_value_no_signal(light.get("ray_opacity", 0.25));
	light_ray_check->set_pressed_no_signal(light.get("god_ray", false));
	light_shadow_check->set_pressed_no_signal(light.get("shadow_enabled", false));
	light_shadow_blur_spin->set_value_no_signal(double(light.get("shadow_blur", 1.0)));
	updating = false;
	const bool locked = _is_light_locked(selected_light);
	_set_controls_enabled(light_box, !locked);
	if (!locked) {
		light_angle_spin->set_editable(spot);
		light_opacity_spin->set_editable(true); // Spot and omni lights both have rays.
		light_ray_check->set_disabled(false);
	}
}

void StudioAssetsPage::_set_light_value(const String &p_key, const Variant &p_value, const String &p_undo_key) {
	if (updating || !_has_light() || _is_light_locked(selected_light)) {
		return;
	}
	_push_undo(p_undo_key);
	Dictionary light = _light(selected_light);
	light[p_key] = p_value;
	_set_dirty(true);
	_rebuild_preview();
}

void StudioAssetsPage::_light_name_changed(const String &p_text) {
	if (updating || !_has_light() || p_text.strip_edges().is_empty()) {
		return;
	}
	_set_light_value("name", p_text.strip_edges(), "light_name");
	_rebuild_light_tree();
}

void StudioAssetsPage::_light_type_selected(int p_index) {
	_set_light_value("type", p_index == 1 ? "spot" : "omni", String());
	_rebuild_light_tree();
	_fill_light_fields();
}

void StudioAssetsPage::_light_vec_changed(double p_value, int p_group, int p_axis) {
	if (updating || !_has_light()) {
		return;
	}
	const char *keys[2] = { "position", "rotation_deg" };
	Vector3 v = StudioPropTools::get_vec3(_light(selected_light), keys[p_group]);
	v[p_axis] = p_value;
	Array out;
	out.push_back(v.x);
	out.push_back(v.y);
	out.push_back(v.z);
	_set_light_value(keys[p_group], out, vformat("light_vec_%d_%d", p_group, p_axis));
}

void StudioAssetsPage::_light_color_changed(const Color &p_color) {
	_set_light_value("color", "#" + p_color.to_html(false), "light_color");
}

void StudioAssetsPage::_light_number_changed(double p_value, const String &p_key) {
	_set_light_value(p_key, p_value, "light_" + p_key);
}

void StudioAssetsPage::_light_flag_toggled(bool p_pressed, const String &p_key) {
	_set_light_value(p_key, p_pressed, String());
}

int StudioAssetsPage::_pick_light(const Point2 &p_pos, real_t &r_distance) const {
	const Vector3 origin = viewport->get_ray_origin(p_pos);
	const Vector3 direction = viewport->get_ray_direction(p_pos);
	int best = -1;
	r_distance = Math::INF;
	for (int i = 0; i < _lights().size(); i++) {
		if (_is_light_locked(i)) {
			continue;
		}
		const AABB box(StudioPropTools::get_vec3(_light(i), "position") - Vector3(0.15, 0.15, 0.15), Vector3(0.3, 0.3, 0.3));
		Vector3 clip;
		bool inside = false;
		if (box.find_intersects_ray(origin, direction, inside, &clip) && origin.distance_to(clip) < r_distance) {
			r_distance = origin.distance_to(clip);
			best = i;
		}
	}
	return best;
}

// A wire cube per light (the selected one yellow, locked ones grey); spotlights also show where they aim.
void StudioAssetsPage::_update_light_overlay() {
	Ref<ImmediateMesh> mesh;
	mesh.instantiate();
	const Array lights = _lights();
	if (!lights.is_empty()) {
		mesh->surface_begin(Mesh::PRIMITIVE_LINES);
		for (int i = 0; i < lights.size(); i++) {
			const Dictionary light = lights[i];
			const Vector3 at = StudioPropTools::get_vec3(light, "position");
			const Color color = i == selected_light ? Color(1.0, 0.85, 0.25) : (_is_light_locked(i) ? Color(0.6, 0.62, 0.68) : Color::html(String(light.get("color", "#ffffff"))));
			const AABB box(at - Vector3(0.1, 0.1, 0.1), Vector3(0.2, 0.2, 0.2));
			for (int c = 0; c < 8; c++) {
				for (int bit = 1; bit <= 4; bit <<= 1) {
					if ((c ^ bit) > c) {
						_tool_line(mesh, box.get_endpoint(c), box.get_endpoint(c ^ bit), color);
					}
				}
			}
			if (String(light.get("type", "omni")) == "spot") {
				const Basis basis = StudioPropBuilder::part_transform(light).basis;
				_tool_line(mesh, at, at - basis.get_column(2) * real_t(0.6), color);
			}
		}
		mesh->surface_end();
	}
	light_overlay->set_mesh(mesh);
}

// ---------------------------------------------------------------------------------------------
// Character Reference.

void StudioAssetsPage::_refresh_characters() {
	if (!character_option) {
		return;
	}
	const Dictionary characters = StudioScene3D::load_characters();
	character_option->clear();
	character_option->add_item(TTR("None"));
	character_option->set_item_metadata(0, String());
	int chosen = 0;
	const Array ids = characters.keys();
	for (const Variant &key : ids) {
		const String id = key;
		const String label = Dictionary(characters[key]).get("display_name", "");
		character_option->add_item(label.is_empty() ? id : vformat("%s (%s)", label, id));
		const int index = character_option->get_item_count() - 1;
		character_option->set_item_metadata(index, id);
		if (id == reference_id) {
			chosen = index;
		}
	}
	character_option->select(chosen);
	if (chosen == 0) {
		reference_id = String();
	}
	_update_reference();
}

void StudioAssetsPage::_character_selected(int p_index) {
	reference_id = character_option->get_item_metadata(p_index);
	reference_time = 0.0;
	_update_reference();
	if (!reference_id.is_empty() && !reference_sprite->is_visible()) {
		_set_status(vformat(TTR("%s has no sprite sheet to show."), reference_id));
	}
}

void StudioAssetsPage::_reference_option_selected(int p_index) {
	_update_reference();
}

void StudioAssetsPage::_reference_scale_changed(double p_value) {
	_update_reference();
}

void StudioAssetsPage::_reset_reference() {
	reference_position = Vector3(1.0, 0.0, 0.0);
	_update_reference();
}

void StudioAssetsPage::_update_reference() {
	const bool wants_rpg = sheet_option->get_selected() == 1;
	// A side scroller sheet only faces left and right.
	facing_option->set_item_disabled(2, !wants_rpg);
	facing_option->set_item_disabled(3, !wants_rpg);
	if (!wants_rpg && facing_option->get_selected() > 1) {
		facing_option->select(1);
	}
	const Dictionary characters = reference_id.is_empty() ? Dictionary() : StudioScene3D::load_characters();
	if (reference_id.is_empty() || !characters.has(reference_id)) {
		reference_sprite->set_visible(false);
		return;
	}
	const Dictionary record = characters[reference_id];
	bool rpg = false;
	const Ref<Texture2D> sheet = StudioScene3D::character_sheet(record, wants_rpg, rpg);
	String facing = FACING_VALUES[CLAMP(facing_option->get_selected(), 0, 3)];
	if (!rpg && facing != "left") {
		facing = "right";
	}
	Rect2 region;
	bool mirror = false;
	if (!StudioScene3D::character_frame(record, sheet, rpg, facing, false, String(), reference_time, region, mirror)) {
		reference_sprite->set_visible(false);
		return;
	}
	const double pixel = reference_pixel_spin->get_value();
	reference_sprite->set_texture(sheet);
	reference_sprite->set_pixel_size(pixel);
	reference_sprite->set_region_enabled(true);
	reference_sprite->set_region_rect(region);
	reference_sprite->set_flip_h(mirror);
	reference_sprite->set_position(reference_position + Vector3(0, region.size.y * pixel * 0.5, 0)); // Feet.
	reference_sprite->set_visible(true);
}

bool StudioAssetsPage::_reference_hit(const Point2 &p_pos, real_t &r_distance) const {
	if (!reference_sprite->is_visible()) {
		return false;
	}
	const Size2 size = reference_sprite->get_region_rect().size * reference_sprite->get_pixel_size();
	const real_t half = size.x * real_t(0.35);
	const AABB box(reference_position - Vector3(half, 0, half), Vector3(half * 2, size.y, half * 2));
	const Vector3 origin = viewport->get_ray_origin(p_pos);
	Vector3 clip;
	bool inside = false;
	if (!box.find_intersects_ray(origin, viewport->get_ray_direction(p_pos), inside, &clip)) {
		return false;
	}
	r_distance = origin.distance_to(clip);
	return true;
}

// Drag slides the reference over its floor plane; Alt+drag raises or lowers it.
void StudioAssetsPage::_drag_reference(const Ref<InputEventMouseMotion> &p_motion) {
	const Vector3 origin = viewport->get_ray_origin(p_motion->get_position());
	const Vector3 direction = viewport->get_ray_direction(p_motion->get_position());
	Vector3 hit;
	if (p_motion->is_alt_pressed()) {
		reference_position.y -= p_motion->get_relative().y * viewport->get_camera_distance_to(reference_position) * real_t(0.0015);
		if (Plane(Vector3(0, 1, 0), reference_position.y).intersects_ray(origin, direction, &hit)) {
			reference_grab = reference_position - hit;
		}
	} else if (Plane(Vector3(0, 1, 0), reference_position.y).intersects_ray(origin, direction, &hit)) {
		const Vector3 to = hit + reference_grab;
		reference_position = Vector3(Math::snapped(to.x, real_t(0.01)), reference_position.y, Math::snapped(to.z, real_t(0.01)));
	}
	_update_reference();
}

void StudioAssetsPage::_night_toggled(bool p_pressed) {
	viewport->set_lighting(p_pressed ? StudioPropViewport::LIGHT_NIGHT : StudioPropViewport::LIGHT_DAY);
}

// ---------------------------------------------------------------------------------------------
// Click tools.

void StudioAssetsPage::_set_tool(int p_tool) {
	tool = Tool(CLAMP(p_tool, int(TOOL_NONE), int(TOOL_BUCKET)));
	scatter_stroke = false;
	if (tool == TOOL_SCATTER) {
		scatter_sources = _selected_parts().duplicate(true);
		if (scatter_sources.is_empty()) {
			tool = TOOL_NONE;
			_set_status(TTR("Select the unlocked part(s) to scatter first, then turn on Scatter."));
		}
	}
	for (int i = TOOL_SURFACE; i <= TOOL_BUCKET; i++) {
		tool_buttons[i]->set_pressed_no_signal(i == tool);
	}
	switch (tool) {
		case TOOL_SURFACE:
			_set_status(TTR("Surface Snap: click a face to add a part there; Ctrl+click moves the selection there. Esc turns it off."));
			break;
		case TOOL_SCATTER:
			_set_status(vformat(TTR("Scatter: click or drag over faces to stamp copies of %d part(s). Esc turns it off."), scatter_sources.size()));
			break;
		case TOOL_EYEDROPPER:
			_set_status(TTR("Eyedropper: click a part to copy its material."));
			break;
		case TOOL_BUCKET:
			_set_status(material_clipboard.is_empty() ? TTR("Paint Bucket: pick a material with the Eyedropper first.") : TTR("Paint Bucket: click parts to paint them. Esc turns it off."));
			break;
		default:
			break;
	}
}

void StudioAssetsPage::_tool_toggled(bool p_pressed, int p_tool) {
	if (p_pressed) {
		_set_tool(p_tool);
	} else if (tool == p_tool) {
		_set_tool(TOOL_NONE);
	}
}

// The part face under the mouse (exact faces, unlike click selection's boxes). p_limit >= 0 only considers
// the first p_limit parts.
int StudioAssetsPage::_raycast(const Point2 &p_pos, bool p_include_locked, int p_limit, Vector3 &r_point, Vector3 &r_normal, real_t &r_distance) const {
	const Vector3 origin = viewport->get_ray_origin(p_pos);
	const Vector3 direction = viewport->get_ray_direction(p_pos);
	const Array parts = _parts();
	const int count = p_limit >= 0 ? MIN(p_limit, parts.size()) : parts.size();
	int best = -1;
	r_distance = Math::INF;
	for (int i = 0; i < count; i++) {
		if (!p_include_locked && _is_part_locked(i)) {
			continue;
		}
		real_t distance = 0;
		Vector3 normal;
		if (StudioPropTools::raycast_part(parts[i], origin, direction, distance, normal) && distance < r_distance) {
			r_distance = distance;
			r_normal = normal;
			best = i;
		}
	}
	if (best >= 0) {
		r_point = origin + direction * r_distance;
	}
	return best;
}

// True when the active tool used the click. Surfaces may belong to locked parts (building on a locked floor
// doesn't change it); the Paint Bucket changes its target, so it goes through locked parts.
bool StudioAssetsPage::_tool_press(const Ref<InputEventMouseButton> &p_button) {
	if (tool == TOOL_NONE) {
		return false;
	}
	Vector3 point;
	Vector3 normal;
	real_t distance = 0;
	const int hit = _raycast(p_button->get_position(), tool != TOOL_BUCKET, -1, point, normal, distance);
	if (hit < 0) {
		return tool == TOOL_EYEDROPPER || tool == TOOL_BUCKET;
	}
	if (tool == TOOL_SURFACE) {
		_surface_click(point, normal, p_button->is_command_or_control_pressed());
	} else if (tool == TOOL_SCATTER) {
		_push_undo(); // One step for the whole stroke.
		last_undo_key = String();
		scatter_stroke = true;
		scatter_limit = _parts().size();
		AABB bounds;
		for (int i = 0; i < scatter_sources.size(); i++) {
			const Dictionary source = scatter_sources[i];
			const AABB box = StudioPropBuilder::part_transform(source).xform(StudioPropBuilder::part_local_aabb(source));
			bounds = i == 0 ? box : bounds.merge(box);
		}
		scatter_spacing = MAX(MAX(bounds.size.x, bounds.size.z), real_t(0.1));
		_scatter_stamp(point, normal);
	} else if (tool == TOOL_EYEDROPPER) {
		material_clipboard = Dictionary(_part(hit).get("material", Dictionary())).duplicate(true);
		_set_tool(TOOL_BUCKET);
	} else {
		_paint_part(hit);
	}
	return true;
}

void StudioAssetsPage::_surface_click(const Vector3 &p_point, const Vector3 &p_normal, bool p_move_selection) {
	// Snap to the grid, then back onto the face's plane.
	const real_t snap = _grid_snap();
	Vector3 point(Math::snapped(p_point.x, snap), Math::snapped(p_point.y, snap), Math::snapped(p_point.z, snap));
	point -= p_normal * p_normal.dot(point - p_point);
	if (p_move_selection) {
		const Vector<int> movable = _unlocked_selection();
		if (movable.is_empty()) {
			_set_status(TTR("Select the unlocked part(s) to move first."));
			return;
		}
		Array sources;
		for (const int index : movable) {
			sources.push_back(_part(index));
		}
		const int primary = movable.has(selected) ? movable.find(selected) : movable.size() - 1;
		const Array moved = StudioPropTools::parts_snapped_to_surface(sources, primary, point, p_normal);
		_push_undo();
		const Vector<int> twins = _find_twins(movable);
		for (int k = 0; k < movable.size() && k < moved.size(); k++) {
			Dictionary target = _part(movable[k]);
			const Dictionary result = moved[k];
			target["position"] = result["position"];
			target["rotation_deg"] = result["rotation_deg"];
		}
		_sync_twins(movable, twins, true, false);
		_set_dirty(true);
		_rebuild_preview();
		_fill_part_fields();
		return;
	}
	const PackedStringArray shapes = StudioPropBuilder::get_shapes();
	const String shape = shapes[CLAMP(surface_shape_option->get_selected(), 0, shapes.size() - 1)];
	_push_undo();
	Array parts = _parts();
	parts.push_back(StudioPropTools::part_on_surface(shape, _unique_part_name(shape.capitalize()), SURFACE_PART_SIZE, point, p_normal));
	prop["parts"] = parts;
	const int added = parts.size() - 1;
	Vector<int> fresh;
	fresh.push_back(added);
	_spawn_twins(fresh);
	_set_dirty(true);
	_rebuild_tree();
	_select(added);
	_rebuild_preview();
}

void StudioAssetsPage::_scatter_stamp(const Vector3 &p_point, const Vector3 &p_normal) {
	const Array stamped = StudioPropTools::parts_stamped(scatter_sources, p_point, p_normal, Math::random(0.0, double(Math::TAU)), Math::random(0.8, 1.2));
	Array parts = _parts();
	Vector<int> fresh;
	for (int i = 0; i < stamped.size(); i++) {
		Dictionary copy = stamped[i];
		copy["name"] = _unique_part_name(String(copy.get("name", "Part")) + " Scatter");
		parts.push_back(copy);
		prop["parts"] = parts;
		fresh.push_back(parts.size() - 1);
	}
	_spawn_twins(fresh);
	scatter_last = p_point;
	_set_dirty(true);
	_rebuild_tree();
	_rebuild_preview();
}

void StudioAssetsPage::_paint_part(int p_index) {
	if (material_clipboard.is_empty()) {
		_set_status(TTR("Pick a material with the Eyedropper first."));
		return;
	}
	_push_undo();
	Vector<int> painted;
	painted.push_back(p_index);
	const Vector<int> twins = _find_twins(painted);
	Dictionary target = _part(p_index);
	target["material"] = material_clipboard.duplicate(true);
	_sync_twins(painted, twins, false, true);
	_set_dirty(true);
	_rebuild_preview();
	_fill_part_fields();
}

bool StudioAssetsPage::_has_pivot_snap() const {
	return pivot_snap_option && pivot_snap_option->get_selected() > 0 && _has_selection();
}

Vector3 StudioAssetsPage::_pivot_world() const {
	const Dictionary primary = _part(selected);
	return StudioPropBuilder::part_transform(primary).xform(StudioPropTools::get_pivot_offset(pivot_snap_option->get_selected(), StudioPropBuilder::part_size(primary)));
}

void StudioAssetsPage::_pivot_snap_selected(int p_index) {
	_update_overlays();
}

// ---------------------------------------------------------------------------------------------
// Materials.

void StudioAssetsPage::_preset_selected(int p_index) {
	const int count = int(std_size(MATERIAL_PRESETS));
	if (updating || p_index <= 0 || p_index > count) {
		return;
	}
	const Vector<int> targets = _unlocked_selection();
	if (targets.is_empty()) {
		return;
	}
	const _MaterialPreset &preset = MATERIAL_PRESETS[p_index - 1];
	_push_undo();
	const Vector<int> twins = _find_twins(targets);
	for (const int index : targets) {
		Dictionary part = _part(index);
		Dictionary part_mat = part["material"];
		part_mat["tint"] = preset.tint;
		part_mat["roughness"] = preset.roughness;
		part_mat["metallic"] = preset.metallic;
		part_mat["alpha"] = preset.alpha;
		part_mat["emission_color"] = preset.emission_color;
		part_mat["emission_energy"] = preset.emission_energy;
	}
	_sync_twins(targets, twins, false, true);
	_set_dirty(true);
	_rebuild_preview();
	_fill_part_fields();
}

void StudioAssetsPage::_metallic_changed(double p_value) {
	_set_material_value("metallic", p_value, "metallic");
}

void StudioAssetsPage::_alpha_changed(double p_value) {
	_set_material_value("alpha", p_value, "alpha");
}

void StudioAssetsPage::_uv_offset_changed(double p_value, int p_axis) {
	if (updating || !_has_selection()) {
		return;
	}
	Vector3 offset = StudioPropTools::get_vec3(_part(selected).get("material", Dictionary()), "uv_offset");
	offset[p_axis] = p_value;
	Array out;
	out.push_back(offset.x);
	out.push_back(offset.y);
	out.push_back(offset.z);
	_set_material_value("uv_offset", out, vformat("uv_offset_%d", p_axis));
}

// ---------------------------------------------------------------------------------------------
// Parametric tools.

void StudioAssetsPage::_punch_pressed() {
	if (_has_selection() && !_is_part_locked(selected)) {
		punch_dialog->popup_centered(Size2(380, 0) * EDSCALE);
	}
}

void StudioAssetsPage::_punch_confirmed() {
	if (!_has_selection() || _is_part_locked(selected)) {
		return;
	}
	String error;
	const Array pieces = StudioPropTools::punch_opening(_part(selected), punch_type_option->get_selected() == 1, punch_axis_option->get_selected() == 1 ? 0 : 2,
			punch_spins[0]->get_value(), punch_spins[1]->get_value(), punch_spins[2]->get_value(), punch_spins[3]->get_value(), error);
	if (pieces.is_empty()) {
		_set_status(error);
		return;
	}
	_replace_with_pieces(pieces);
	_set_status(vformat(TTR("Opening punched: %d part(s)."), pieces.size()));
}

void StudioAssetsPage::_hollow_pressed() {
	if (_has_selection() && !_is_part_locked(selected)) {
		hollow_dialog->popup_centered(Size2(340, 0) * EDSCALE);
	}
}

void StudioAssetsPage::_hollow_confirmed() {
	if (!_has_selection() || _is_part_locked(selected)) {
		return;
	}
	String error;
	const Array pieces = StudioPropTools::hollow_box(_part(selected), hollow_spin->get_value(), hollow_floor_check->is_pressed(), hollow_ceiling_check->is_pressed(), error);
	if (pieces.is_empty()) {
		_set_status(error);
		return;
	}
	_replace_with_pieces(pieces);
	_set_status(vformat(TTR("Hollowed into %d part(s)."), pieces.size()));
}

// The primary part (and its mirror twin) becomes p_pieces, which are selected.
void StudioAssetsPage::_replace_with_pieces(const Array &p_pieces) {
	_push_undo();
	const int original = selected;
	Vector<int> edited;
	edited.push_back(original);
	const int twin = _find_twins(edited)[0];
	Array parts = _parts();
	if (twin > original) {
		parts.remove_at(twin);
		parts.remove_at(original);
	} else {
		parts.remove_at(original);
		if (twin >= 0) {
			parts.remove_at(twin);
		}
	}
	prop["parts"] = parts;
	selection.clear();
	selected = -1;
	Vector<int> fresh;
	for (int i = 0; i < p_pieces.size(); i++) {
		Dictionary piece = p_pieces[i];
		piece["name"] = _unique_part_name(String(piece.get("name", "Part")));
		parts.push_back(piece);
		prop["parts"] = parts;
		fresh.push_back(parts.size() - 1);
	}
	_spawn_twins(fresh);
	_set_dirty(true);
	_rebuild_tree();
	_set_selection(fresh);
	_rebuild_preview();
}

// The primary part stays put; the other selected parts close small gaps to it or are trimmed back from it.
void StudioAssetsPage::_flush_pressed() {
	if (!_has_selection()) {
		return;
	}
	Vector<int> changed;
	Vector<Dictionary> results;
	int unsupported = 0;
	for (const int index : _unlocked_selection()) {
		if (index == selected) {
			continue;
		}
		Dictionary copy = _part(index).duplicate(true);
		const int result = StudioPropTools::flush_trim(_part(selected), copy, _grid_snap());
		if (result > 0) {
			changed.push_back(index);
			results.push_back(copy);
		} else if (result < 0) {
			unsupported++;
		}
	}
	if (changed.is_empty()) {
		_set_status(unsupported > 0 ? TTR("Nothing trimmed: only boxes and quads turned in 90 degree steps of each other can be.") : TTR("Nothing to do: no gaps within the grid step and no overlaps."));
		return;
	}
	_push_undo();
	const Vector<int> twins = _find_twins(changed);
	for (int k = 0; k < changed.size(); k++) {
		Dictionary target = _part(changed[k]);
		target["position"] = results[k]["position"];
		target["scale"] = results[k]["scale"];
	}
	_sync_twins(changed, twins, true, false);
	_set_dirty(true);
	_rebuild_preview();
	_fill_part_fields();
	_set_status(vformat(TTR("Flushed %d part(s), %d unsupported."), changed.size(), unsupported));
}

// ---------------------------------------------------------------------------------------------
// Construction.

void StudioAssetsPage::_build_tool_row() {
	HFlowContainer *row = memnew(HFlowContainer);
	add_child(StudioUI::frame(row));

	Label *reference_label = memnew(Label);
	reference_label->set_text(TTRC("Character Reference"));
	row->add_child(reference_label);
	character_option = memnew(OptionButton);
	character_option->set_tooltip_text(TTRC("Shows a character from res://data/characters.json in the viewport for scale. Drag it to move it (Alt+drag: up and down). Never saved with the prop."));
	character_option->add_item(TTRC("None"));
	character_option->set_item_metadata(0, String());
	character_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_character_selected));
	row->add_child(character_option);
	sheet_option = memnew(OptionButton);
	sheet_option->add_item(TTRC("Side Scroll"));
	sheet_option->add_item(TTRC("RPG"));
	sheet_option->set_tooltip_text(TTRC("Sheet"));
	sheet_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_reference_option_selected));
	row->add_child(sheet_option);
	facing_option = memnew(OptionButton);
	facing_option->add_item(TTRC("Left"));
	facing_option->add_item(TTRC("Right"));
	facing_option->add_item(TTRC("Down"));
	facing_option->add_item(TTRC("Up"));
	facing_option->select(1);
	facing_option->set_tooltip_text(TTRC("Facing"));
	facing_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_reference_option_selected));
	row->add_child(facing_option);
	reference_pixel_spin = _make_spin(0.001, 1.0, 0.001, REFERENCE_PIXEL_SIZE);
	reference_pixel_spin->set_suffix("m/px");
	reference_pixel_spin->set_tooltip_text(TTRC("The reference's size: match the Pixel Size of your scene characters."));
	reference_pixel_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_reference_scale_changed));
	row->add_child(reference_pixel_spin);
	Button *reset = memnew(Button);
	reset->set_text(TTRC("Reset Position"));
	reset->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_reset_reference));
	row->add_child(reset);
	CheckBox *night = memnew(CheckBox);
	night->set_text(TTRC("Night Preview"));
	night->set_tooltip_text(TTRC("Dims the viewport so the prop's own lights and glow read clearly."));
	night->connect(SceneStringName(toggled), callable_mp(this, &StudioAssetsPage::_night_toggled));
	row->add_child(night);
	row->add_child(memnew(VSeparator));

	const char *tool_labels[5] = { "", TTRC("Surface Snap"), TTRC("Scatter"), TTRC("Eyedropper"), TTRC("Paint Bucket") };
	const char *tool_tips[5] = { "", TTRC("Click a part's face to add a part flush on it; Ctrl+click moves the selection there."), TTRC("Select parts, turn this on, then click or drag over faces to stamp copies with a random turn and 0.8x to 1.2x size."), TTRC("Click a part to copy its material."), TTRC("Click parts to paint them with the copied material.") };
	for (int i = TOOL_SURFACE; i <= TOOL_BUCKET; i++) {
		tool_buttons[i] = memnew(Button);
		tool_buttons[i]->set_text(TTRGET(tool_labels[i]));
		tool_buttons[i]->set_tooltip_text(TTRGET(tool_tips[i]));
		tool_buttons[i]->set_toggle_mode(true);
		tool_buttons[i]->connect(SceneStringName(toggled), callable_mp(this, &StudioAssetsPage::_tool_toggled).bind(i));
		row->add_child(tool_buttons[i]);
		if (i == TOOL_SURFACE) {
			surface_shape_option = memnew(OptionButton);
			for (const String &shape : StudioPropBuilder::get_shapes()) {
				surface_shape_option->add_item(shape.capitalize());
			}
			surface_shape_option->set_tooltip_text(TTRC("The shape Surface Snap adds."));
			row->add_child(surface_shape_option);
		}
	}
	row->add_child(memnew(VSeparator));

	symmetry_option = memnew(OptionButton);
	symmetry_option->add_item(TTRC("Symmetry Off"));
	symmetry_option->add_item(TTRC("Mirror X"));
	symmetry_option->add_item(TTRC("Mirror Z"));
	symmetry_option->set_tooltip_text(TTRC("Live symmetry: new, moved, resized and painted parts are mirrored across the origin. Deleting isn't."));
	row->add_child(symmetry_option);
	pivot_snap_option = memnew(OptionButton);
	for (int i = 0; i < StudioPropTools::get_pivot_count(); i++) {
		pivot_snap_option->add_item(i == 0 ? String("Rotate About: Centre") : StudioPropTools::get_pivot_label(i));
	}
	pivot_snap_option->set_tooltip_text(TTRC("Rotate the selection about a corner or edge of the primary part, so doors, lids and roofs turn on their seam."));
	pivot_snap_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_pivot_snap_selected));
	row->add_child(pivot_snap_option);
}

void StudioAssetsPage::_build_light_inspector(Control *p_inspector) {
	Label *heading = memnew(Label);
	heading->set_text(TTRC("Lights"));
	StudioTheme::make_header(heading);
	p_inspector->add_child(heading);
	lights_tree = memnew(Tree);
	lights_tree->set_hide_root(true);
	lights_tree->set_custom_minimum_size(Size2(0, 70) * EDSCALE);
	lights_tree->set_tooltip_text(TTRC("Lights saved with the prop. Add them from + Add or the right-click menu."));
	lights_tree->set_allow_rmb_select(true);
	lights_tree->connect("item_selected", callable_mp(this, &StudioAssetsPage::_light_tree_selected));
	lights_tree->connect("item_mouse_selected", callable_mp(this, &StudioAssetsPage::_tree_menu_requested).bind(true));
	p_inspector->add_child(lights_tree);

	VBoxContainer *content = memnew(VBoxContainer);
	light_box = content;
	content->hide();
	p_inspector->add_child(content);
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	content->add_child(StudioUI::frame(grid));

	light_name_edit = memnew(LineEdit);
	light_name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioAssetsPage::_light_name_changed));
	_grid_row(grid, TTRC("Name"), light_name_edit);
	light_type_option = memnew(OptionButton);
	light_type_option->add_item(TTRC("Omni"));
	light_type_option->add_item(TTRC("Spot"));
	light_type_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_light_type_selected));
	_grid_row(grid, TTRC("Type"), light_type_option);
	const char *group_labels[2] = { TTRC("Position"), TTRC("Rotation") };
	for (int group = 0; group < 2; group++) {
		HBoxContainer *row = memnew(HBoxContainer);
		for (int axis = 0; axis < 3; axis++) {
			StudioDragNumber *spin = _make_spin(group == 0 ? -1000 : -360, group == 0 ? 1000 : 360, group == 0 ? 0.01 : 0.1, 0);
			spin->set_h_size_flags(SIZE_EXPAND_FILL);
			spin->set_prefix(String::chr('X' + axis));
			spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_light_vec_changed).bind(group, axis));
			row->add_child(spin);
			light_spins[group][axis] = spin;
		}
		_grid_row(grid, group_labels[group], row);
	}
	light_color_picker = memnew(ColorPickerButton);
	light_color_picker->set_custom_minimum_size(Size2(0, 24) * EDSCALE);
	light_color_picker->connect("color_changed", callable_mp(this, &StudioAssetsPage::_light_color_changed));
	_grid_row(grid, TTRC("Color"), light_color_picker);
	light_energy_spin = _make_spin(0, 64, 0.05, 1);
	light_energy_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_light_number_changed).bind(String("energy")));
	_grid_row(grid, TTRC("Energy"), light_energy_spin);
	light_range_spin = _make_spin(0.05, 200, 0.05, 5);
	light_range_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_light_number_changed).bind(String("range")));
	_grid_row(grid, TTRC("Range"), light_range_spin);
	light_angle_spin = _make_spin(1, 89, 0.5, 30);
	light_angle_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_light_number_changed).bind(String("spot_angle")));
	_grid_row(grid, TTRC("Spot Angle"), light_angle_spin);
	light_ray_check = memnew(CheckBox);
	light_ray_check->set_text(TTRC("God Ray"));
	light_ray_check->connect(SceneStringName(toggled), callable_mp(this, &StudioAssetsPage::_light_flag_toggled).bind(String("god_ray")));
	_grid_row(grid, TTRC("Beam"), light_ray_check);
	light_opacity_spin = _make_spin(0, 1, 0.01, 0.25);
	light_opacity_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_light_number_changed).bind(String("ray_opacity")));
	_grid_row(grid, TTRC("Ray Opacity"), light_opacity_spin);
	light_shadow_check = memnew(CheckBox);
	light_shadow_check->set_text(TTRC("Shadows"));
	light_shadow_check->connect(SceneStringName(toggled), callable_mp(this, &StudioAssetsPage::_light_flag_toggled).bind(String("shadow_enabled")));
	_grid_row(grid, TTRC("Shadow"), light_shadow_check);
	light_shadow_blur_spin = _make_spin(0, 10, 0.1, 1);
	light_shadow_blur_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_light_number_changed).bind(String("shadow_blur")));
	_grid_row(grid, TTRC("Shadow Blur"), light_shadow_blur_spin);
}

void StudioAssetsPage::_build_material_extras(GridContainer *p_grid) {
	metallic_spin = _make_spin(0, 1, 0.01, 0);
	metallic_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_metallic_changed));
	_grid_row(p_grid, TTRC("Metallic"), metallic_spin);
	alpha_spin = _make_spin(0, 1, 0.01, 1);
	alpha_spin->set_tooltip_text(TTRC("Below 1 the part is see-through (glass)."));
	alpha_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_alpha_changed));
	_grid_row(p_grid, TTRC("Alpha"), alpha_spin);
	HBoxContainer *offset_row = memnew(HBoxContainer);
	for (int axis = 0; axis < 3; axis++) {
		StudioDragNumber *spin = _make_spin(-64, 64, 0.01, 0);
		spin->set_h_size_flags(SIZE_EXPAND_FILL);
		spin->set_prefix(String::chr('X' + axis));
		spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_uv_offset_changed).bind(axis));
		offset_row->add_child(spin);
		uv_offset_spins[axis] = spin;
	}
	_grid_row(p_grid, TTRC("UV Offset"), offset_row);
	preset_option = memnew(OptionButton);
	preset_option->add_item(TTRC("Apply a Preset..."));
	for (const _MaterialPreset &preset : MATERIAL_PRESETS) {
		preset_option->add_item(TTRGET(preset.label));
	}
	preset_option->set_tooltip_text(TTRC("Sets tint, roughness, metallic, alpha and glow on every selected part. Textures stay."));
	preset_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_preset_selected));
	_grid_row(p_grid, TTRC("Preset"), preset_option);
}

void StudioAssetsPage::_build_parametric_tools(Control *p_content) {
	HFlowContainer *row = memnew(HFlowContainer);
	p_content->add_child(row);
	punch_button = memnew(Button);
	punch_button->set_text(TTRC("Punch Opening..."));
	punch_button->set_tooltip_text(TTRC("Cut a doorway or window through the selected Box, splitting it into boxes."));
	punch_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_punch_pressed));
	row->add_child(punch_button);
	hollow_button = memnew(Button);
	hollow_button->set_text(TTRC("Hollow Box..."));
	hollow_button->set_tooltip_text(TTRC("Turn the selected Box into walls, with an optional floor and ceiling."));
	hollow_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_hollow_pressed));
	row->add_child(hollow_button);
	flush_button = memnew(Button);
	flush_button->set_text(TTRC("Flush / Trim Seams"));
	flush_button->set_tooltip_text(TTRC("Select two or more boxes: the others close gaps up to one grid step to the primary part, or are trimmed so they stop overlapping it."));
	flush_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_flush_pressed));
	row->add_child(flush_button);

	punch_dialog = memnew(ConfirmationDialog);
	punch_dialog->set_title(TTRC("Punch Opening"));
	GridContainer *punch_grid = memnew(GridContainer);
	punch_grid->set_columns(2);
	punch_dialog->add_child(punch_grid);
	punch_type_option = memnew(OptionButton);
	punch_type_option->add_item(TTRC("Doorway"));
	punch_type_option->add_item(TTRC("Window"));
	_grid_row(punch_grid, TTRC("Opening"), punch_type_option);
	punch_axis_option = memnew(OptionButton);
	punch_axis_option->add_item(TTRC("Front to Back (local Z)"));
	punch_axis_option->add_item(TTRC("Left to Right (local X)"));
	_grid_row(punch_grid, TTRC("Through"), punch_axis_option);
	const char *punch_labels[4] = { TTRC("Width (m)"), TTRC("Height (m)"), TTRC("Horizontal Offset"), TTRC("Vertical Offset") };
	const double punch_defaults[4] = { 0.9, 2.0, 0.0, 0.0 };
	for (int i = 0; i < 4; i++) {
		punch_spins[i] = _make_spin(i < 2 ? 0.01 : -1000, 1000, 0.01, punch_defaults[i]);
		_grid_row(punch_grid, punch_labels[i], punch_spins[i]);
	}
	punch_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioAssetsPage::_punch_confirmed));
	add_child(punch_dialog);

	hollow_dialog = memnew(ConfirmationDialog);
	hollow_dialog->set_title(TTRC("Hollow Box"));
	GridContainer *hollow_grid = memnew(GridContainer);
	hollow_grid->set_columns(2);
	hollow_dialog->add_child(hollow_grid);
	hollow_spin = _make_spin(0.01, 100, 0.01, 0.1);
	_grid_row(hollow_grid, TTRC("Wall Thickness (m)"), hollow_spin);
	hollow_floor_check = memnew(CheckBox);
	hollow_floor_check->set_pressed(true);
	_grid_row(hollow_grid, TTRC("Floor"), hollow_floor_check);
	hollow_ceiling_check = memnew(CheckBox);
	_grid_row(hollow_grid, TTRC("Ceiling"), hollow_ceiling_check);
	hollow_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioAssetsPage::_hollow_confirmed));
	add_child(hollow_dialog);
}
