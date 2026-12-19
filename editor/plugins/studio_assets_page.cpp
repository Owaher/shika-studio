#include "studio_assets_page.h"

#include "editor/plugins/studio_material_presets.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/math/math_funcs.h"
#include "core/math/plane.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/plugins/studio_god_rays.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_shapes.h"
#include "editor/plugins/studio_prop_tools.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/plugins/studio_scene3d_builder.h" // Walk solids, for ray occlusion.
#include "editor/plugins/studio_snap_choice.h"
#include "editor/plugins/studio_dock_window.h"
#include "editor/plugins/studio_theme.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/sprite_3d.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/scene_string_names.h"

static constexpr double GRID_SNAPS[] = { 0.05, 0.1, 0.25 };
static constexpr double ROTATION_SNAPS[] = { 15.0, 45.0 };
static constexpr int UNDO_LIMIT = 100;
static constexpr uint64_t UNDO_COALESCE_MSEC = 800;
static constexpr const char *SHAPE_LABELS[] = { TTRC("Box"), TTRC("Wedge"), TTRC("Cylinder"), TTRC("Sphere"), TTRC("Cone"), TTRC("Quad"), TTRC("Frame"), TTRC("Tube"), TTRC("Elbow"), TTRC("Arch"), TTRC("Stairs"), TTRC("Railing"), TTRC("Path") };
static constexpr const char *PIVOT_LABELS[] = { TTRC("Bottom-Center"), TTRC("Center"), TTRC("Back-Center") };
static constexpr const char *PIVOT_VALUES[] = { "bottom_center", "center", "back_center" };

// ---------------------------------------------------------------------------------------------
// Small helpers.

static Vector3 _get_vec3(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Variant());
	Vector3 out;
	if (value.get_type() == Variant::ARRAY) {
		const Array array = value;
		if (array.size() >= 3) {
			out = Vector3(double(array[0]), double(array[1]), double(array[2]));
		}
	}
	return out;
}

static void _set_vec3(Dictionary &r_dict, const String &p_key, const Vector3 &p_value) {
	Array array;
	array.push_back(Math::snapped(p_value.x, 0.0001));
	array.push_back(Math::snapped(p_value.y, 0.0001));
	array.push_back(Math::snapped(p_value.z, 0.0001));
	r_dict[p_key] = array;
}

static bool _is_round_shape(const String &p_shape) {
	return p_shape == "cylinder" || p_shape == "sphere" || p_shape == "cone" || StudioPropShapes::is_round(p_shape);
}

static Ref<StandardMaterial3D> _make_overlay_material(const Color &p_color, bool p_vertex_color) {
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	mat->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	mat->set_render_priority(100);
	mat->set_albedo(p_color);
	if (p_vertex_color) {
		mat->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	}
	return mat;
}

static void _add_line(const Ref<ImmediateMesh> &p_mesh, const Vector3 &p_from, const Vector3 &p_to, const Color &p_color) {
	p_mesh->surface_set_color(p_color);
	p_mesh->surface_add_vertex(p_from);
	p_mesh->surface_set_color(p_color);
	p_mesh->surface_add_vertex(p_to);
}

// ---------------------------------------------------------------------------------------------
// Data.

Array StudioAssetsPage::_parts() const {
	return prop.get("parts", Array());
}

Dictionary StudioAssetsPage::_part(int p_index) const {
	const Array parts = _parts();
	return p_index >= 0 && p_index < parts.size() ? Dictionary(parts[p_index]) : Dictionary();
}

bool StudioAssetsPage::_has_selection() const {
	return selected >= 0 && selected < _parts().size();
}

String StudioAssetsPage::_unique_part_name(const String &p_base) const {
	const Array parts = _parts();
	String name = p_base;
	for (int n = 2;; n++) {
		bool taken = false;
		for (int i = 0; i < parts.size(); i++) {
			taken = taken || String(Dictionary(parts[i]).get("name", "")) == name;
		}
		if (!taken) {
			return name;
		}
		name = vformat("%s %d", p_base, n);
	}
}

real_t StudioAssetsPage::_grid_snap() const {
	return grid_snap->get_value();
}

real_t StudioAssetsPage::_rotation_snap() const {
	return rotation_snap->get_value();
}

void StudioAssetsPage::_set_dirty(bool p_dirty) {
	if (dirty == p_dirty) {
		return;
	}
	dirty = p_dirty;
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioAssetsPage::_set_status(const String &p_text) {
	status_label->set_text(p_text);
}

// ---------------------------------------------------------------------------------------------
// Undo and redo.

void StudioAssetsPage::_push_undo(const String &p_key) {
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (!p_key.is_empty() && p_key == last_undo_key && now - last_undo_ticks < UNDO_COALESCE_MSEC) {
		last_undo_ticks = now; // Typing or dragging the same field is one undo step.
		return;
	}
	last_undo_key = p_key;
	last_undo_ticks = now;
	undo_stack.push_back(prop.duplicate(true));
	if (undo_stack.size() > UNDO_LIMIT) {
		undo_stack.remove_at(0);
	}
	redo_stack.clear();
	_update_undo_buttons();
}

void StudioAssetsPage::_restore(const Dictionary &p_prop) {
	prop = p_prop;
	last_undo_key = String();
	group_start_parts.clear();
	_validate_selection(); // Drops parts that no longer exist.
	_set_dirty(true);
	_refresh_all();
}

void StudioAssetsPage::_undo() {
	if (undo_stack.is_empty()) {
		return;
	}
	redo_stack.push_back(prop.duplicate(true));
	const Dictionary snapshot = undo_stack[undo_stack.size() - 1];
	undo_stack.remove_at(undo_stack.size() - 1);
	_restore(snapshot);
}

void StudioAssetsPage::_redo() {
	if (redo_stack.is_empty()) {
		return;
	}
	undo_stack.push_back(prop.duplicate(true));
	const Dictionary snapshot = redo_stack[redo_stack.size() - 1];
	redo_stack.remove_at(redo_stack.size() - 1);
	_restore(snapshot);
}

void StudioAssetsPage::_update_undo_buttons() {
	undo_button->set_disabled(undo_stack.is_empty());
	redo_button->set_disabled(redo_stack.is_empty());
}

// ---------------------------------------------------------------------------------------------
// Loading and saving.

// _refresh_all() rebuilds both lists and the inspector.
void StudioAssetsPage::_refresh_all() {
	updating = true;
	name_edit->set_text(prop.get("name", ""));
	id_edit->set_text(prop.get("id", ""));
	Array tags = prop.get("tags", Array());
	PackedStringArray tag_texts;
	for (int i = 0; i < tags.size(); i++) {
		tag_texts.push_back(String(tags[i]));
	}
	tags_edit->set_text(String(", ").join(tag_texts));
	collision_check->set_pressed_no_signal(prop.get("has_collision", true));
	prop_opacity_spin->set_value_no_signal(StudioPropBuilder::read_opacity(prop));
	_fill_physics_fields();
	const String pivot = prop.get("pivot_preset", "bottom_center");
	for (int i = 0; i < 3; i++) {
		if (pivot == PIVOT_VALUES[i]) {
			pivot_option->select(i);
		}
	}
	updating = false;
	_rebuild_tree();
	_fill_part_fields();
	_rebuild_preview();
	_update_undo_buttons();
}

void StudioAssetsPage::_new_prop() {
	Dictionary fresh;
	fresh["name"] = TTR("New Prop");
	fresh["parts"] = Array();
	prop = StudioPropBuilder::normalize(fresh);
	loaded_path = String();
	selection.clear();
	selected = -1;
	selected_light = -1;
	undo_stack.clear();
	redo_stack.clear();
	last_undo_key = String();
	_set_dirty(false);
	_refresh_all();
	viewport->frame_aabb(AABB(Vector3(-1, 0, -1), Vector3(2, 1.5, 2)));
	_set_status(TTR("New prop. Add a part from the toolbar."));
}

bool StudioAssetsPage::_load_prop(const String &p_path) {
	const Dictionary loaded = StudioPropBuilder::read_prop(p_path);
	if (loaded.is_empty()) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s isn't a prop file Studio can read."), p_path));
		return false;
	}
	prop = loaded;
	loaded_path = p_path;
	selection.clear();
	selected_light = -1;
	if (!_parts().is_empty()) {
		selection.push_back(0);
	}
	_validate_selection();
	undo_stack.clear();
	redo_stack.clear();
	last_undo_key = String();
	_set_dirty(false);
	_refresh_all();
	const AABB bounds = StudioPropBuilder::prop_bounds(prop);
	viewport->frame_aabb(bounds.size == Vector3() ? AABB(Vector3(-1, 0, -1), Vector3(2, 1.5, 2)) : bounds);
	_set_status(vformat(TTR("Opened %s."), p_path));
	return true;
}

bool StudioAssetsPage::_save() {
	String id = StudioPropBuilder::slugify(id_edit->get_text());
	if (id.is_empty()) {
		id = StudioPropBuilder::slugify(name_edit->get_text());
	}
	if (id.is_empty()) {
		EditorNode::get_singleton()->show_warning(TTR("Give the prop a name or an ID (a-z, 0-9 and _) before saving."));
		return false;
	}
	const String folder = loaded_path.is_empty() ? String("res://props") : loaded_path.get_base_dir();
	const String new_path = folder.path_join(id + ".json");
	if (new_path != loaded_path && FileAccess::exists(new_path)) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("A prop with the ID %s already exists (%s). Pick another ID."), id, new_path));
		return false;
	}
	prop["id"] = id;
	String name = name_edit->get_text().strip_edges();
	prop["name"] = name.is_empty() ? id : name;
	// Linked parts save their preset's current values too, so the file still looks right without it.
	const Array saved_parts = _parts();
	for (int i = 0; i < saved_parts.size(); i++) {
		Dictionary material = Dictionary(saved_parts[i])["material"];
		StudioMaterialPresets::refresh_snapshot(material);
	}
	const Error err = StudioPropBuilder::write_prop(new_path, prop);
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), new_path, err));
		return false;
	}
	if (!loaded_path.is_empty() && loaded_path != new_path) {
		DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(loaded_path)); // The ID changed: the file is renamed.
	}
	loaded_path = new_path;
	updating = true;
	id_edit->set_text(id);
	name_edit->set_text(prop["name"]);
	updating = false;
	_set_dirty(false);
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan();
	}
	_set_status(vformat(TTR("Saved %s."), new_path));
	return true;
}

void StudioAssetsPage::_save_pressed() {
	_save();
}

bool StudioAssetsPage::save_if_dirty(String &r_summary) {
	if (!dirty) {
		return true;
	}
	if (!_save()) {
		return false;
	}
	r_summary = vformat(TTR("Prop %s saved."), String(prop.get("id", "")));
	return true;
}

void StudioAssetsPage::request_open(const String &p_path) {
	pending_open_path = p_path;
	pending_new = p_path.is_empty();
	if (dirty) {
		discard_dialog->set_text(vformat(TTR("%s has unsaved changes. Discard them?"), String(prop.get("name", "This prop"))));
		discard_dialog->popup_centered();
		return;
	}
	_discard_confirmed();
}

void StudioAssetsPage::edit_inline(const Dictionary &p_prop, const Callable &p_on_apply, const Callable &p_on_cancel) {
	inline_mode = true;
	pending_cancel = false;
	apply_callback = p_on_apply;
	cancel_callback = p_on_cancel;
	new_button->hide();
	save_button->hide();
	apply_button->show();
	cancel_button->show();
	id_label->hide();
	id_edit->hide();
	prop = StudioPropBuilder::normalize(p_prop.duplicate(true));
	if (prop.is_empty()) {
		Dictionary fresh;
		fresh["name"] = TTR("Inline Prop");
		fresh["parts"] = Array();
		prop = StudioPropBuilder::normalize(fresh);
	}
	loaded_path = String();
	selection.clear();
	selected_light = -1;
	if (!_parts().is_empty()) {
		selection.push_back(0);
	}
	_validate_selection();
	undo_stack.clear();
	redo_stack.clear();
	last_undo_key = String();
	_set_dirty(false);
	_refresh_all();
	const AABB bounds = StudioPropBuilder::prop_bounds(prop);
	viewport->frame_aabb(bounds.size == Vector3() ? AABB(Vector3(-1, 0, -1), Vector3(2, 1.5, 2)) : bounds);
	_set_status(TTR("Editing this object's own parts. Apply keeps them on the object."));
}

void StudioAssetsPage::_apply_pressed() {
	Dictionary out = prop.duplicate(true);
	out.erase("id"); // Inline parts have no file.
	const String name = name_edit->get_text().strip_edges();
	if (!name.is_empty()) {
		out["name"] = name;
	}
	_set_dirty(false);
	if (apply_callback.is_valid()) {
		apply_callback.call(out);
	}
}

void StudioAssetsPage::request_cancel() {
	if (dirty) {
		pending_cancel = true;
		discard_dialog->set_text(TTR("Discard the changes to these parts?"));
		discard_dialog->popup_centered();
		return;
	}
	if (cancel_callback.is_valid()) {
		cancel_callback.call();
	}
}

void StudioAssetsPage::_discard_confirmed() {
	if (inline_mode) {
		if (pending_cancel) {
			pending_cancel = false;
			_set_dirty(false);
			if (cancel_callback.is_valid()) {
				cancel_callback.call();
			}
		}
		return;
	}
	if (pending_new) {
		_new_prop();
	} else {
		_load_prop(pending_open_path);
	}
	pending_open_path = String();
	pending_new = false;
}

void StudioAssetsPage::_new_pressed() {
	request_open(String());
}

// ---------------------------------------------------------------------------------------------
// Part operations.

void StudioAssetsPage::_part_edited(const String &p_undo_key) {
	_set_dirty(true);
	_rebuild_preview();
}

// Adds a part sitting on the right-clicked surface point (snapped to the grid), or on the prop's origin
// when the part comes from the toolbar's "+ Add" menu.
void StudioAssetsPage::_add_part(const String &p_shape) {
	_push_undo();
	Array parts = _parts();
	Dictionary new_part = StudioPropBuilder::default_part(p_shape, _unique_part_name(p_shape.capitalize()));
	const Vector3 base = has_place_point ? place_point : Vector3();
	has_place_point = false;
	const real_t half_height = StudioPropBuilder::part_size(new_part).y * 0.5;
	_set_vec3(new_part, "position", Vector3(base.x, base.y + half_height, base.z));
	parts.push_back(new_part);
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

// Appends p_sources as new parts (offset so they're visible), named from p_suffix, and selects them.
void StudioAssetsPage::_append_copies(const Array &p_sources, const String &p_suffix, const Vector3 &p_offset) {
	if (p_sources.is_empty()) {
		return;
	}
	_push_undo();
	Array parts = _parts();
	Vector<int> copies;
	for (int k = 0; k < p_sources.size(); k++) {
		Dictionary copy = Dictionary(p_sources[k]).duplicate(true);
		copy["name"] = _unique_part_name(String(copy.get("name", "Part")) + p_suffix);
		copy["editor_locked"] = false;
		_set_vec3(copy, "position", _get_vec3(copy, "position") + p_offset);
		parts.push_back(copy);
		prop["parts"] = parts; // _unique_part_name() reads prop, so later copies see this one.
		copies.push_back(parts.size() - 1);
	}
	_spawn_twins(copies);
	_set_dirty(true);
	_rebuild_tree();
	_set_selection(copies);
	_rebuild_preview();
}

// The selection's unlocked parts in selection order (the primary last): what duplicate, copy and mirror use.
Array StudioAssetsPage::_selected_parts() const {
	Array out;
	for (const int index : _unlocked_selection()) {
		out.push_back(_part(index));
	}
	return out;
}

void StudioAssetsPage::_duplicate_selected() {
	if (_has_light()) {
		_duplicate_light();
		return;
	}
	_append_copies(_selected_parts(), " Copy", Vector3(0.5, 0, 0));
}

// Mirrored copies of every selected part, which become the selection (one undo step).
void StudioAssetsPage::_mirror_selected(int p_axis) {
	const Array sources = _selected_parts();
	Array mirrored;
	for (int k = 0; k < sources.size(); k++) {
		mirrored.push_back(StudioPropTools::mirrored_part(sources[k], CLAMP(p_axis, 0, 2)));
	}
	_append_copies(mirrored, "_mirror", Vector3());
}

void StudioAssetsPage::_delete_selected() {
	if (_has_light()) {
		_delete_light();
		return;
	}
	Vector<int> doomed = _unlocked_selection();
	if (doomed.is_empty()) {
		if (!selection.is_empty()) {
			_set_status(TTR("Locked parts can't be deleted. Unlock them first (Ctrl+Shift+L)."));
		}
		return;
	}
	_push_undo();
	Array parts = _parts();
	doomed.sort();
	for (int k = doomed.size() - 1; k >= 0; k--) {
		if (doomed[k] >= 0 && doomed[k] < parts.size()) {
			parts.remove_at(doomed[k]);
		}
	}
	prop["parts"] = parts;
	selection.clear();
	selected = -1;
	_set_dirty(true);
	_rebuild_tree();
	_set_selection(Vector<int>());
	_rebuild_preview();
}

// ---------------------------------------------------------------------------------------------
// Selection: a list of part indices; the last one is the primary (selected), which the gizmo sits on and
// the inspector edits.

void StudioAssetsPage::_validate_selection() {
	const int count = _parts().size();
	Vector<int> kept;
	for (const int index : selection) {
		if (index >= 0 && index < count && !kept.has(index)) {
			kept.push_back(index);
		}
	}
	selection = kept;
	selected = selection.is_empty() ? -1 : selection[selection.size() - 1];
	if (selected_light >= _lights().size() || !selection.is_empty()) {
		selected_light = -1;
	}
}

void StudioAssetsPage::_set_selection(const Vector<int> &p_parts) {
	selection = p_parts;
	selected_light = -1;
	group_start_parts.clear();
	_validate_selection();
	_sync_tree_selection();
	_fill_part_fields();
	_update_overlays();
}

void StudioAssetsPage::_select(int p_index) {
	Vector<int> picked;
	if (p_index >= 0 && p_index < _parts().size()) {
		picked.push_back(p_index);
	}
	_set_selection(picked);
}

void StudioAssetsPage::_toggle_selected(int p_index) {
	Vector<int> picked = selection;
	const int at = picked.find(p_index);
	if (at >= 0) {
		picked.remove_at(at);
	} else {
		picked.push_back(p_index);
	}
	_set_selection(picked);
}

bool StudioAssetsPage::_is_selected(int p_index) const {
	return selection.has(p_index);
}

// Mirrors the selection in the Parts list without re-entering _tree_multi_selected().
void StudioAssetsPage::_sync_tree_selection() {
	updating_tree = true;
	parts_tree->deselect_all();
	TreeItem *root = parts_tree->get_root();
	if (root) {
		for (int i = 0; i < root->get_child_count(); i++) {
			if (_is_selected(i)) {
				root->get_child(i)->select(0);
			}
		}
	}
	updating_tree = false;
}

void StudioAssetsPage::_tree_multi_selected(Object *p_item, int p_column, bool p_selected) {
	if (updating_tree) {
		return;
	}
	Vector<int> picked;
	int clicked = -1;
	for (TreeItem *item = parts_tree->get_next_selected(nullptr); item; item = parts_tree->get_next_selected(item)) {
		const int index = item->get_metadata(0);
		if (item == Object::cast_to<TreeItem>(p_item) && p_selected) {
			clicked = index;
		} else {
			picked.push_back(index);
		}
	}
	if (clicked >= 0) {
		picked.push_back(clicked); // The clicked part becomes the primary.
	}
	selection = picked;
	selected_light = -1;
	group_start_parts.clear();
	_validate_selection();
	_fill_part_fields();
	_update_overlays();
}

AABB StudioAssetsPage::_part_world_aabb(int p_index) const {
	const Dictionary source = _part(p_index);
	if (source.is_empty()) {
		return AABB();
	}
	return StudioPropBuilder::part_transform(source).xform(StudioPropBuilder::part_local_aabb(source));
}

// Box select: a part is picked when its projected screen rectangle overlaps the marquee, or its centre
// falls inside it. Points behind the camera are ignored.
void StudioAssetsPage::_box_select() {
	const Rect2 rect = Rect2(marquee_from, Vector2()).expand(marquee_to);
	const Camera3D *cam = viewport->get_camera();
	Vector<int> picked = marquee_additive ? selection : Vector<int>();
	const int count = _parts().size();
	for (int i = 0; i < count; i++) {
		if (_is_part_locked(i)) {
			continue;
		}
		const AABB box = _part_world_aabb(i);
		bool any = false;
		Rect2 screen;
		for (int c = 0; c < 8; c++) {
			const Vector3 corner = box.get_endpoint(c);
			if (cam->is_position_behind(corner)) {
				continue;
			}
			const Point2 point = cam->unproject_position(corner);
			screen = any ? screen.expand(point) : Rect2(point, Vector2());
			any = true;
		}
		if (!any) {
			continue;
		}
		const Vector3 center = box.get_center();
		const bool center_inside = !cam->is_position_behind(center) && rect.has_point(cam->unproject_position(center));
		if ((screen.intersects(rect, true) || center_inside) && !picked.has(i)) {
			picked.push_back(i);
		}
	}
	_set_selection(picked);
}

void StudioAssetsPage::_draw_marquee() {
	if (!marquee_active) {
		return;
	}
	const Rect2 rect = Rect2(marquee_from, Vector2()).expand(marquee_to);
	marquee_overlay->draw_rect(rect, Color(0.4, 0.6, 1.0, 0.15), true);
	marquee_overlay->draw_rect(rect, Color(0.5, 0.7, 1.0, 0.9), false, 1.0);
}

// ---------------------------------------------------------------------------------------------
// Preview, overlays and gizmos.

void StudioAssetsPage::_rebuild_preview() {
	StudioPropBuilder::Options options;
	options.apply_pivot = false; // Parts are edited where they're stored; the pivot is shown as a marker.
	Node3D *built = StudioPropBuilder::build(prop, options);
	// The prop's own solid parts shorten its god rays. Placed at its pivot, the object's parts land
	// where they're stored.
	const Vector3 pivot = StudioPropBuilder::pivot_point(prop);
	Array position;
	position.push_back(pivot.x);
	position.push_back(pivot.y);
	position.push_back(pivot.z);
	Dictionary object;
	object["kind"] = "prop_3d";
	object["prop"] = prop;
	object["position"] = position;
	Vector<StudioScene3D::WalkSolid> solids;
	StudioScene3D::append_walk_solids(object, solids);
	StudioGodRays::apply_occlusion(built, solids);
	viewport->set_prop(built);
	_update_overlays();
}

void StudioAssetsPage::_update_overlays() {
	// Pivot marker.
	Ref<ImmediateMesh> marker;
	marker.instantiate();
	if (!_parts().is_empty()) {
		const Vector3 p = StudioPropBuilder::pivot_point(prop);
		const Color color(1.0, 0.35, 0.9);
		const real_t r = 0.15;
		marker->surface_begin(Mesh::PRIMITIVE_LINES);
		_add_line(marker, p - Vector3(r, 0, 0), p + Vector3(r, 0, 0), color);
		_add_line(marker, p - Vector3(0, r, 0), p + Vector3(0, r, 0), color);
		_add_line(marker, p - Vector3(0, 0, r), p + Vector3(0, 0, r), color);
		marker->surface_end();
	}
	pivot_marker->set_mesh(marker);

	// Selection outlines: every selected part's box, the primary brighter. Built in prop space.
	Ref<ImmediateMesh> outline;
	outline.instantiate();
	if (!selection.is_empty()) {
		outline->surface_begin(Mesh::PRIMITIVE_LINES);
		for (const int index : selection) {
			const Dictionary source = _part(index);
			const AABB box = StudioPropBuilder::part_local_aabb(source);
			const Transform3D xform = StudioPropBuilder::part_transform(source);
			const Color color = _is_part_locked(index) ? Color(0.6, 0.62, 0.68) : (index == selected ? Color(1.0, 0.85, 0.25) : Color(0.95, 0.55, 0.2, 0.85));
			for (int i = 0; i < 8; i++) {
				for (int bit = 1; bit <= 4; bit <<= 1) {
					const int j = i ^ bit;
					if (j > i) {
						_add_line(outline, xform.xform(box.get_endpoint(i)), xform.xform(box.get_endpoint(j)), color);
					}
				}
			}
		}
		// The snapped rotation pivot: a small cyan cross.
		if (_has_pivot_snap()) {
			const Vector3 p = _pivot_world();
			const Color color(0.3, 1.0, 1.0);
			_add_line(outline, p - Vector3(0.1, 0, 0), p + Vector3(0.1, 0, 0), color);
			_add_line(outline, p - Vector3(0, 0.1, 0), p + Vector3(0, 0.1, 0), color);
			_add_line(outline, p - Vector3(0, 0, 0.1), p + Vector3(0, 0, 0.1), color);
		}
		_path_overlay(outline);
		outline->surface_end();
	}
	selection_box->set_transform(Transform3D());
	selection_box->set_mesh(outline);
	_update_light_overlay();
	gizmo.update();
}

void StudioAssetsPage::_set_mode(int p_mode) {
	const StudioGizmo3D::Mode mode = StudioGizmo3D::Mode(CLAMP(p_mode, 0, 4));
	for (int i = 0; i < 5; i++) {
		mode_buttons[i]->set_pressed_no_signal(i == mode);
	}
	gizmo.set_mode(mode);
	_update_overlays();
}

StudioGizmo3D::State StudioAssetsPage::gizmo_get_state() const {
	StudioGizmo3D::State state;
	if (_path_gizmo_state(state)) {
		return state;
	}
	if (_has_light()) {
		if (_is_light_locked(selected_light)) {
			return state;
		}
		const Dictionary light = _light(selected_light);
		state.valid = true;
		state.position = _get_vec3(light, "position");
		state.rotation_deg = _get_vec3(light, "rotation_deg");
		state.scalable = false;
		return state;
	}
	if (!_has_selection() || _is_part_locked(selected)) {
		return state;
	}
	const Dictionary primary = _part(selected);
	state.valid = true;
	state.position = (gizmo.get_mode() == StudioGizmo3D::MODE_ROTATE && _has_pivot_snap()) ? _pivot_world() : _get_vec3(primary, "position");
	state.rotation_deg = _get_vec3(primary, "rotation_deg");
	state.extent = StudioPropBuilder::part_size(primary);
	state.size = _get_vec3(primary, "scale");
	state.lock_xz = _is_round_shape(String(primary["shape"]));
	if (String(primary["shape"]) == "path") {
		// Its box is what's swept, which needn't be centred; "scale" multiplies the points.
		const AABB bounds = StudioPropBuilder::part_local_aabb(primary);
		state.extent = bounds.size;
		state.center_offset = bounds.get_center();
		state.relative = true;
	}
	return state;
}

static Basis _degrees_basis(const Vector3 &p_degrees) {
	return Basis::from_euler(Vector3(Math::deg_to_rad(p_degrees.x), Math::deg_to_rad(p_degrees.y), Math::deg_to_rad(p_degrees.z)));
}

static Vector3 _basis_degrees(const Basis &p_basis) {
	const Vector3 euler = p_basis.orthonormalized().get_euler();
	return Vector3(Math::rad_to_deg(euler.x), Math::rad_to_deg(euler.y), Math::rad_to_deg(euler.z));
}

// The primary part takes the gizmo's state; the rest of the selection follows: Move adds the same offset,
// Rotate turns them about the primary's position, Scale multiplies each one's own size and anchors each one's
// end opposite the dragged handle (its centre with Alt).
void StudioAssetsPage::gizmo_set_state(const StudioGizmo3D::State &p_state) {
	const StudioGizmo3D::Mode mode = gizmo.get_mode();
	if (_has_light()) {
		Dictionary light = _light(selected_light);
		_set_vec3(light, "position", p_state.position);
		_set_vec3(light, "rotation_deg", p_state.rotation_deg);
		_set_dirty(true);
		_rebuild_preview();
		_fill_light_fields();
		return;
	}
	if (!_has_selection() || _path_drag(p_state.position)) {
		return;
	}
	const Vector3 offset = p_state.position - group_start_state.position;
	const Basis turn = _degrees_basis(p_state.rotation_deg) * _degrees_basis(group_start_state.rotation_deg).inverse();
	const Vector3 start_size = group_start_state.size;
	const Vector3 ratio(p_state.size.x / MAX(start_size.x, 0.0001), p_state.size.y / MAX(start_size.y, 0.0001), p_state.size.z / MAX(start_size.z, 0.0001));
	for (int k = 0; k < selection.size(); k++) {
		const int index = selection[k];
		Dictionary target_part = _part(index);
		if (target_part.is_empty() || _is_part_locked(index)) {
			continue;
		}
		if (index == selected) {
			Vector3 position = p_state.position;
			Vector3 size = p_state.size;
			if (mode == StudioGizmo3D::MODE_ROTATE && k < group_start_parts.size()) {
				// The gizmo sits on the pivot (the part's centre unless one is snapped), so the part orbits it.
				position = group_start_state.position + turn.xform(_get_vec3(group_start_parts[k], "position") - group_start_state.position);
			}
			if ((mode == StudioGizmo3D::MODE_FACE || mode == StudioGizmo3D::MODE_SCALE) && String(target_part.get("shape", "")) == "quad" && !Math::is_equal_approx(size.z, group_start_state.size.z)) {
				continue; // A quad has no thickness to pull on.
			}
			_set_vec3(target_part, "position", position);
			_set_vec3(target_part, "rotation_deg", p_state.rotation_deg);
			_set_vec3(target_part, "scale", size);
			continue;
		}
		if (k >= group_start_parts.size()) {
			continue;
		}
		const Dictionary start_part = group_start_parts[k];
		const Vector3 start_position = _get_vec3(start_part, "position");
		if (mode == StudioGizmo3D::MODE_MOVE) {
			_set_vec3(target_part, "position", start_position + offset);
		} else if (mode == StudioGizmo3D::MODE_ROTATE) {
			_set_vec3(target_part, "position", group_start_state.position + turn.xform(start_position - group_start_state.position));
			_set_vec3(target_part, "rotation_deg", _basis_degrees(turn * _degrees_basis(_get_vec3(start_part, "rotation_deg"))));
		} else if (mode == StudioGizmo3D::MODE_SCALE) {
			Vector3 new_size = (_get_vec3(start_part, "scale") * ratio).maxf(0.01);
			if (_is_round_shape(String(start_part.get("shape", "")))) {
				new_size.z = new_size.x; // Round shapes keep one diameter.
			}
			StudioGizmo3D::State follower;
			follower.position = start_position;
			follower.rotation_deg = _get_vec3(start_part, "rotation_deg");
			follower.extent = StudioPropBuilder::part_size(start_part);
			Dictionary resized = start_part.duplicate();
			_set_vec3(resized, "scale", new_size);
			Vector3 grown = StudioPropBuilder::part_size(resized); // A quad's thickness never changes.
			if (String(start_part.get("shape", "")) == "path") {
				const AABB bounds = StudioPropBuilder::part_local_aabb(start_part);
				follower.extent = bounds.size;
				follower.center_offset = bounds.get_center();
				follower.relative = true;
				grown = StudioPropBuilder::part_local_aabb(resized).size;
			}
			_set_vec3(target_part, "scale", new_size);
			_set_vec3(target_part, "position", gizmo.resize_position(follower, Vector3(grown.x / MAX(follower.extent.x, 0.0001), grown.y / MAX(follower.extent.y, 0.0001), grown.z / MAX(follower.extent.z, 0.0001))));
		}
	}
	_sync_twins(selection, group_twins, true, false);
	_set_dirty(true);
	_rebuild_preview();
	_fill_part_fields();
}

void StudioAssetsPage::gizmo_drag_begin() {
	_push_undo();
	group_start_state = gizmo_get_state();
	group_start_parts.clear();
	for (const int index : selection) {
		group_start_parts.push_back(_part(index).duplicate(true));
	}
	group_twins = _find_twins(selection);
}

int StudioAssetsPage::_pick_part(const Point2 &p_pos) const {
	const Vector3 ray_origin = viewport->get_ray_origin(p_pos);
	const Vector3 ray_dir = viewport->get_ray_direction(p_pos);
	const Array parts = _parts();
	int best = -1;
	real_t best_distance = Math::INF;
	for (int i = 0; i < parts.size(); i++) {
		if (_is_part_locked(i)) {
			continue; // Clicks go through locked parts.
		}
		const Dictionary candidate = parts[i];
		if (StudioPropShapes::get_shapes().has(String(candidate.get("shape", "box")))) {
			// Its real pieces, not its box: a click goes through a doorway.
			real_t hit_distance = 0;
			Vector3 hit_normal;
			if (StudioPropTools::raycast_part(candidate, ray_origin, ray_dir, hit_distance, hit_normal) && hit_distance < best_distance) {
				best_distance = hit_distance;
				best = i;
			}
			continue;
		}
		const Transform3D inverse = StudioPropBuilder::part_transform(candidate).affine_inverse();
		const Vector3 local_origin = inverse.xform(ray_origin);
		const Vector3 local_dir = inverse.basis.xform(ray_dir);
		Vector3 clip;
		bool inside = false;
		if (StudioPropBuilder::part_local_aabb(candidate).find_intersects_ray(local_origin, local_dir, inside, &clip)) {
			const real_t distance = local_origin.distance_to(clip);
			if (distance < best_distance) {
				best_distance = distance;
				best = i;
			}
		}
	}
	return best;
}

// Where a right-click adds a part: the nearest part surface under the cursor, else the y = 0 ground,
// with x and z snapped to the grid. The prop origin when the ray misses both.
Vector3 StudioAssetsPage::_surface_point_at(const Point2 &p_pos) const {
	const Vector3 ray_origin = viewport->get_ray_origin(p_pos);
	const Vector3 ray_dir = viewport->get_ray_direction(p_pos);
	const Array parts = _parts();
	bool found = false;
	real_t best_distance = Math::INF;
	Vector3 hit;
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary candidate = parts[i];
		const Transform3D xform = StudioPropBuilder::part_transform(candidate);
		const Transform3D inverse = xform.affine_inverse();
		Vector3 clip;
		bool inside = false;
		if (StudioPropShapes::get_shapes().has(String(candidate.get("shape", "box")))) {
			real_t hit_distance = 0;
			Vector3 hit_normal;
			if (StudioPropTools::raycast_part(candidate, ray_origin, ray_dir, hit_distance, hit_normal) && hit_distance < best_distance) {
				best_distance = hit_distance;
				hit = ray_origin + ray_dir * hit_distance;
				found = true;
			}
			continue;
		}
		if (StudioPropBuilder::part_local_aabb(candidate).find_intersects_ray(inverse.xform(ray_origin), inverse.basis.xform(ray_dir), inside, &clip)) {
			const Vector3 world_hit = xform.xform(clip);
			const real_t distance = ray_origin.distance_to(world_hit);
			if (distance < best_distance) {
				best_distance = distance;
				hit = world_hit;
				found = true;
			}
		}
	}
	if (!found && !Plane(Vector3(0, 1, 0), 0).intersects_ray(ray_origin, ray_dir, &hit)) {
		return Vector3();
	}
	const real_t snap = _grid_snap();
	return Vector3(Math::snapped(hit.x, snap), hit.y, Math::snapped(hit.z, snap));
}

void StudioAssetsPage::_frame_selection() {
	AABB box;
	bool any = false;
	for (const int index : selection) {
		const AABB box_node = _part_world_aabb(index);
		if (any) {
			box.merge_with(box_node);
		} else {
			box = box_node;
			any = true;
		}
	}
	if (!any && _has_light()) {
		box = AABB(_get_vec3(_light(selected_light), "position") - Vector3(0.5, 0.5, 0.5), Vector3(1, 1, 1));
		any = true;
	}
	if (!any) {
		box = StudioPropBuilder::prop_bounds(prop);
		if (box.size == Vector3()) {
			box = AABB(Vector3(-1, 0, -1), Vector3(2, 1.5, 2));
		}
	}
	viewport->frame_aabb(box);
}

// Left button: gizmo handles first, then click to select (Shift+click adds or removes), or drag on empty
// space to box-select (Shift adds). The right button and the fly keys belong to StudioPropViewport.
void StudioAssetsPage::_viewport_input(const Ref<InputEvent> &p_event) {
	gizmo.set_snaps(_grid_snap(), _rotation_snap());
	Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		if (button->get_button_index() != MouseButton::LEFT) {
			return;
		}
		if (button->is_pressed()) {
			viewport->grab_focus();
		}
		if (gizmo.handle_button(button)) {
			viewport->accept_event();
			return;
		}
		if (!button->is_pressed() && (reference_dragging || scatter_stroke)) {
			reference_dragging = false;
			scatter_stroke = false;
			viewport->accept_event();
			return;
		}
		if (button->is_pressed() && tool == TOOL_NONE && _path_press(button->get_position())) {
			viewport->accept_event();
			return;
		}
		if (button->is_pressed() && _tool_press(button)) {
			marquee_pending = false;
			marquee_active = false;
			viewport->accept_event();
			return;
		}
		if (button->is_pressed()) {
			const bool shift = button->is_shift_pressed();
			marquee_pending = false;
			marquee_active = false;
			const int hit_index = _pick_part(button->get_position());
			// The Character Reference and the lights compete with the part under the cursor by distance.
			real_t part_distance = Math::INF;
			if (hit_index >= 0) {
				const Dictionary hit_part = _part(hit_index);
				const Transform3D inverse = StudioPropBuilder::part_transform(hit_part).affine_inverse();
				const Vector3 local_origin = inverse.xform(viewport->get_ray_origin(button->get_position()));
				Vector3 clip;
				bool inside = false;
				if (StudioPropBuilder::part_local_aabb(hit_part).find_intersects_ray(local_origin, inverse.basis.xform(viewport->get_ray_direction(button->get_position())), inside, &clip)) {
					part_distance = local_origin.distance_to(clip);
				}
			}
			real_t light_distance = Math::INF;
			const int light_index = _pick_light(button->get_position(), light_distance);
			real_t reference_distance = Math::INF;
			if (_reference_hit(button->get_position(), reference_distance) && reference_distance < part_distance && reference_distance < light_distance) {
				const Vector3 origin = viewport->get_ray_origin(button->get_position());
				const Vector3 direction = viewport->get_ray_direction(button->get_position());
				Vector3 on_floor = reference_position;
				Plane(Vector3(0, 1, 0), reference_position.y).intersects_ray(origin, direction, &on_floor);
				reference_grab = reference_position - on_floor;
				reference_dragging = true;
				viewport->accept_event();
				return;
			}
			if (light_index >= 0 && light_distance < part_distance) {
				_select_light(light_index);
				viewport->accept_event();
				return;
			}
			if (hit_index >= 0) {
				if (shift) {
					_toggle_selected(hit_index);
				} else if (_is_selected(hit_index)) {
					Vector<int> picked = selection; // Keep the group; this one becomes the primary.
					picked.erase(hit_index);
					picked.push_back(hit_index);
					_set_selection(picked);
				} else {
					_select(hit_index);
				}
			} else {
				marquee_pending = true;
				marquee_additive = shift;
				marquee_from = button->get_position();
				marquee_to = marquee_from;
			}
		} else {
			if (marquee_active) {
				_box_select();
			} else if (marquee_pending && !marquee_additive) {
				_select(-1);
			}
			marquee_pending = false;
			marquee_active = false;
			marquee_overlay->queue_redraw();
		}
		viewport->accept_event();
		return;
	}

	Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		if (gizmo.handle_motion(motion)) {
			viewport->accept_event();
			return;
		}
		const bool left_held = motion->get_button_mask().has_flag(MouseButtonMask::LEFT);
		if (reference_dragging && left_held) {
			_drag_reference(motion);
			viewport->accept_event();
			return;
		}
		if (scatter_stroke && left_held) {
			Vector3 point;
			Vector3 normal;
			real_t distance = 0;
			if (_raycast(motion->get_position(), true, scatter_limit, point, normal, distance) >= 0 && point.distance_to(scatter_last) >= scatter_spacing) {
				_scatter_stamp(point, normal);
			}
			viewport->accept_event();
			return;
		}
		if (marquee_pending && motion->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
			marquee_to = motion->get_position();
			if (!marquee_active && marquee_from.distance_to(marquee_to) > 4.0) {
				marquee_active = true;
			}
			if (marquee_active) {
				marquee_overlay->queue_redraw();
			}
			viewport->accept_event();
		}
		return;
	}
}

void StudioAssetsPage::shortcut_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo() || !is_visible_in_tree() || viewport->is_flying() || StudioGizmo3D::text_field_has_focus(get_viewport())) {
		return;
	}
	const Key code = key->get_keycode();
	const bool command = key->is_command_or_control_pressed();
	bool handled = true;
	if (command && code == Key::D) {
		_duplicate_selected();
	} else if (command && code == Key::C) {
		_copy_selected();
	} else if (command && code == Key::V) {
		_paste();
	} else if (command && code == Key::Z) {
		if (key->is_shift_pressed()) {
			_redo();
		} else {
			_undo();
		}
	} else if (command && code == Key::Y) {
		_redo();
	} else if (command && code == Key::L) {
		_set_selection_locked(!key->is_shift_pressed());
	} else if (command) {
		handled = false;
	} else if (code == Key::KEY_DELETE || code == Key::BACKSPACE) {
		if (!_path_delete_point()) {
			_delete_selected();
		}
	} else if (code == Key::T) {
		_set_mode(StudioGizmo3D::MODE_FACE);
	} else if (code == Key::V) {
		_set_mode(StudioGizmo3D::MODE_SELECT);
	} else if (code == Key::ESCAPE) {
		if (tool != TOOL_NONE) {
			_set_tool(TOOL_NONE);
		} else if (gizmo.get_mode() == StudioGizmo3D::MODE_SELECT) {
			_select(-1);
		} else {
			_set_mode(StudioGizmo3D::MODE_SELECT);
		}
	} else if (code == Key::M) {
		_set_mode(StudioGizmo3D::MODE_MOVE);
	} else if (code == Key::E) {
		_set_mode(StudioGizmo3D::MODE_SCALE);
	} else if (code == Key::R) {
		_set_mode(StudioGizmo3D::MODE_ROTATE);
	} else if (code == Key::F) {
		_frame_selection();
	} else if (code == Key::END) {
		_snap_to_floor();
	} else {
		handled = false;
	}
	if (handled) {
		get_viewport()->set_input_as_handled();
	}
}

void StudioAssetsPage::_copy_selected() {
	const Array sources = _selected_parts();
	if (sources.is_empty()) {
		return;
	}
	part_clipboard.clear();
	for (int k = 0; k < sources.size(); k++) {
		part_clipboard.push_back(Dictionary(sources[k]).duplicate(true));
	}
	_set_status(vformat(TTR("%d part(s) copied."), part_clipboard.size()));
}

void StudioAssetsPage::_paste() {
	_append_copies(part_clipboard, String(), Vector3(0.5, 0, 0));
}

// Drops the selection, as one block, onto the top of the highest unselected part beneath it, else onto
// y = 0 (one undo step).
void StudioAssetsPage::_snap_to_floor() {
	const Vector<int> movable = _unlocked_selection();
	if (movable.is_empty()) {
		return;
	}
	AABB own;
	bool any = false;
	for (const int index : movable) {
		const AABB box_node = _part_world_aabb(index);
		if (any) {
			own.merge_with(box_node);
		} else {
			own = box_node;
			any = true;
		}
	}
	if (!any) {
		return;
	}
	real_t floor_y = 0.0;
	const int count = _parts().size();
	for (int i = 0; i < count; i++) {
		if (movable.has(i)) {
			continue;
		}
		const AABB other = _part_world_aabb(i);
		const real_t top = other.position.y + other.size.y;
		const bool overlaps = own.position.x < other.position.x + other.size.x && own.position.x + own.size.x > other.position.x && own.position.z < other.position.z + other.size.z && own.position.z + own.size.z > other.position.z;
		if (overlaps && top <= own.position.y + 0.0001 && top > floor_y) {
			floor_y = top;
		}
	}
	const real_t delta = floor_y - own.position.y;
	if (Math::abs(delta) < 0.0001) {
		return;
	}
	_push_undo();
	const Vector<int> twins = _find_twins(movable);
	for (const int index : movable) {
		Dictionary target_part = _part(index);
		Vector3 position = _get_vec3(target_part, "position");
		position.y += delta;
		_set_vec3(target_part, "position", position);
	}
	_sync_twins(movable, twins, true, false);
	_set_dirty(true);
	_rebuild_preview();
	_fill_part_fields();
}

// ---------------------------------------------------------------------------------------------
// Menus: the right-click context menu and the toolbar's "+ Add" menu.

void StudioAssetsPage::_fill_add_items(PopupMenu *p_menu) {
	const PackedStringArray shapes = StudioPropBuilder::get_shapes();
	for (int i = 0; i < shapes.size() && i <= MENU_ADD_PATH - MENU_ADD_BOX; i++) {
		p_menu->add_item(vformat(TTR("Add %s"), TTRGET(SHAPE_LABELS[i])), MENU_ADD_BOX + i);
	}
	p_menu->add_separator();
	p_menu->add_item(TTR("Add Omni Light"), MENU_ADD_OMNI);
	p_menu->add_item(TTR("Add Spot Light"), MENU_ADD_SPOT);
}

void StudioAssetsPage::_clear_place_point() {
	has_place_point = false; // The toolbar menu adds at the prop origin.
}

void StudioAssetsPage::_context_menu_requested(const Vector2 &p_position) {
	has_place_point = true;
	place_point = _surface_point_at(p_position);
	_popup_context_menu(viewport->get_screen_position() + p_position);
}

// The viewport's and the two lists' right-click menu.
void StudioAssetsPage::_popup_context_menu(const Vector2 &p_screen_position) {
	const bool has_parts = !_unlocked_selection().is_empty();
	const bool has_item = has_parts || (_has_light() && !_is_light_locked(selected_light));
	const bool any_selected = !selection.is_empty() || _has_light();
	context_menu->clear(false);
	_fill_add_items(context_menu);
	context_menu->add_separator();
	const char *mirror_labels[3] = { TTRC("Mirror X"), TTRC("Mirror Y"), TTRC("Mirror Z") };
	for (int i = 0; i < 3; i++) {
		context_menu->add_item(TTRGET(mirror_labels[i]), MENU_MIRROR_X + i);
		context_menu->set_item_disabled(context_menu->get_item_count() - 1, !has_parts);
	}
	context_menu->add_separator();
	context_menu->add_item(TTR("Focus (F)"), MENU_FOCUS);
	context_menu->add_item(TTR("Snap to Floor (End)"), MENU_SNAP);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, !has_parts);
	context_menu->add_item(TTR("Duplicate (Ctrl+D)"), MENU_DUPLICATE);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, !has_item);
	context_menu->add_item(TTR("Copy (Ctrl+C)"), MENU_COPY);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, !has_parts);
	context_menu->add_item(TTR("Paste (Ctrl+V)"), MENU_PASTE);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, part_clipboard.is_empty());
	context_menu->add_item(TTR("Delete"), MENU_DELETE);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, !has_item);
	context_menu->add_separator();
	context_menu->add_item(TTR("Lock Selection (Ctrl+L)"), MENU_LOCK);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, !has_item);
	context_menu->add_item(TTR("Unlock Selection (Ctrl+Shift+L)"), MENU_UNLOCK);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, !any_selected);
	context_menu->add_item(TTR("Unlock All"), MENU_UNLOCK_ALL);
	context_menu->set_position(p_screen_position);
	context_menu->reset_size();
	context_menu->popup();
}

void StudioAssetsPage::_menu_id_pressed(int p_id) {
	if (p_id >= MENU_ADD_BOX && p_id <= MENU_ADD_PATH) {
		const PackedStringArray shapes = StudioPropBuilder::get_shapes();
		const int shape_index = p_id - MENU_ADD_BOX;
		if (shape_index < shapes.size()) {
			_add_part(shapes[shape_index]); // Uses (and clears) the right-clicked point.
		}
	} else {
		switch (p_id) {
			case MENU_MIRROR_X:
			case MENU_MIRROR_Y:
			case MENU_MIRROR_Z:
				_mirror_selected(p_id - MENU_MIRROR_X);
				break;
			case MENU_FOCUS:
				_frame_selection();
				break;
			case MENU_SNAP:
				_snap_to_floor();
				break;
			case MENU_DUPLICATE:
				_duplicate_selected();
				break;
			case MENU_COPY:
				_copy_selected();
				break;
			case MENU_PASTE:
				_paste();
				break;
			case MENU_DELETE:
				_delete_selected();
				break;
			case MENU_ADD_OMNI:
				_add_light("omni");
				break;
			case MENU_ADD_SPOT:
				_add_light("spot");
				break;
			case MENU_LOCK:
				_set_selection_locked(true);
				break;
			case MENU_UNLOCK:
				_set_selection_locked(false);
				break;
			case MENU_UNLOCK_ALL:
				_unlock_all();
				break;
			default:
				break;
		}
	}
	has_place_point = false;
}

void StudioAssetsPage::_notification(int p_what) {
	if (p_what == NOTIFICATION_PROCESS && is_visible_in_tree()) {
		gizmo.update(); // Keeps the handles a constant size on screen as the camera moves.
		if (!reference_id.is_empty()) {
			reference_time += get_process_delta_time();
			_update_reference(); // The idle animation.
		}
	} else if ((p_what == NOTIFICATION_ENTER_TREE || p_what == NOTIFICATION_VISIBILITY_CHANGED) && is_visible_in_tree()) {
		_refresh_characters();
		// A preset may have changed on disk while another tab was open.
		_refresh_material_presets(true);
		if (p_what == NOTIFICATION_VISIBILITY_CHANGED) {
			_rebuild_preview();
			_fill_part_fields();
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Inspector.

void StudioAssetsPage::_rebuild_tree() {
	updating_tree = true;
	parts_tree->clear();
	TreeItem *root = parts_tree->create_item();
	const Array parts = _parts();
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary part = parts[i];
		TreeItem *item = parts_tree->create_item(root);
		item->set_text(0, vformat("%s  (%s)%s", String(part["name"]), String(part["shape"]), _is_part_locked(i) ? "  [Locked]" : ""));
		item->set_metadata(0, i);
	}
	updating_tree = false;
	_sync_tree_selection();
	_rebuild_light_tree();
}

void StudioAssetsPage::_fill_part_fields() {
	updating = true;
	const bool has = _has_selection();
	part_box->set_visible(has);
	if (has) {
		const Dictionary part = _part(selected);
		const String shape = part["shape"];
		part_name_edit->set_text(part["name"]);
		shape_label->set_text(shape.capitalize());
		_fill_shape_fields(part);
		const char *keys[3] = { "position", "rotation_deg", "scale" };
		for (int group = 0; group < 3; group++) {
			const Vector3 v = _get_vec3(part, keys[group]);
			for (int axis = 0; axis < 3; axis++) {
				vec_spins[group][axis]->set_value_no_signal(v[axis]);
			}
		}
		// Round shapes are sized by one diameter (x and z move together).
		const bool round = _is_round_shape(shape);
		vec_spins[GROUP_SCALE][2]->set_editable(!round);

		part_opacity_spin->set_value_no_signal(StudioPropBuilder::read_opacity(part));

		const Dictionary part_mat = StudioPropBuilder::effective_material(part["material"]);
		texture_edit->set_text(part_mat["texture_path"]);
		normal_edit->set_text(part_mat.get("normal_texture_path", ""));
		normal_scale_spin->set_value_no_signal(double(part_mat.get("normal_scale", 1.0)));
		roughness_map_edit->set_text(part_mat.get("roughness_texture_path", ""));
		triplanar_check->set_pressed_no_signal(part_mat["triplanar"]);
		tint_picker->set_pick_color(Color::html(String(part_mat["tint"])));
		const Array uv = part_mat["uv_scale"];
		uv_spin->set_value_no_signal(uv.size() > 0 ? double(uv[0]) : 1.0);
		roughness_spin->set_value_no_signal(part_mat["roughness"]);
		metallic_spin->set_value_no_signal(part_mat["metallic"]);
		alpha_spin->set_value_no_signal(part_mat["alpha"]);
		const Vector3 uv_offset = _get_vec3(part_mat, "uv_offset");
		for (int axis = 0; axis < 3; axis++) {
			uv_offset_spins[axis]->set_value_no_signal(uv_offset[axis]);
		}
		_fill_preset_fields(part["material"], part_mat);
		emission_picker->set_pick_color(Color::html(String(part_mat["emission_color"])));
		emission_energy_spin->set_value_no_signal(part_mat["emission_energy"]);
		filter_option->select(bool(part_mat["filter_nearest"]) ? 0 : 1);

		const PackedStringArray faces = StudioPropBuilder::get_faces(shape);
		const Dictionary face_textures = part_mat["face_textures"];
		faces_box->set_visible(!faces.is_empty());
		for (const FaceRow &row : face_rows) {
			row.row->set_visible(faces.has(row.face));
			row.edit->set_text(face_textures.get(row.face, ""));
		}
	}
	updating = false;
	_update_lock_state();
	_fill_light_fields();
}

void StudioAssetsPage::_name_changed(const String &p_text) {
	if (updating) {
		return;
	}
	_push_undo("prop_name");
	prop["name"] = p_text;
	_set_dirty(true);
}

void StudioAssetsPage::_id_changed(const String &p_text) {
	if (updating) {
		return;
	}
	_set_dirty(true); // The ID is cleaned up and checked when saving.
}

void StudioAssetsPage::_tags_changed(const String &p_text) {
	if (updating) {
		return;
	}
	_push_undo("tags");
	Array tags;
	for (const String &raw : p_text.split(",")) {
		const String tag = raw.strip_edges();
		if (!tag.is_empty() && !tags.has(tag)) {
			tags.push_back(tag);
		}
	}
	prop["tags"] = tags;
	_set_dirty(true);
}

void StudioAssetsPage::_collision_toggled(bool p_pressed) {
	if (updating) {
		return;
	}
	_push_undo();
	prop["has_collision"] = p_pressed;
	_set_dirty(true);
}

// Physics defaults. Index 0 of physics_spins is mass; see PHYSICS_NUMBER_KEYS.
static constexpr const char *PHYSICS_NUMBER_KEYS[5] = { "mass", "friction", "bounce", "gravity_scale", "push_impulse" };

void StudioAssetsPage::_fill_physics_fields() {
	const Dictionary physics = StudioPropBuilder::resolve_physics(prop);
	const String mode = physics["physics_mode"];
	physics_mode_option->select(MAX(0, StudioPropBuilder::get_physics_modes().find(mode)));
	for (int i = 0; i < 5; i++) {
		physics_spins[i]->set_value_no_signal(double(physics[PHYSICS_NUMBER_KEYS[i]]));
		// Push Impulse only matters to pushable props; the rest to anything that moves.
		physics_spins[i]->set_editable(i == 4 ? mode == "pushable" : mode != "static");
	}
}

void StudioAssetsPage::_store_physics_value(const String &p_key, const Variant &p_value) {
	const Variant value = StudioPropBuilder::clamp_physics_value(p_key, p_value);
	const Variant fallback = StudioPropBuilder::physics_defaults()[p_key];
	if (value.get_type() == Variant::NIL || value == fallback) {
		prop.erase(p_key); // Props without physics keep their files as they are.
	} else {
		prop[p_key] = value;
	}
}

void StudioAssetsPage::_physics_mode_selected(int p_index) {
	if (updating) {
		return;
	}
	_push_undo();
	_store_physics_value("physics_mode", StudioPropBuilder::get_physics_modes()[CLAMP(p_index, 0, 2)]);
	updating = true;
	_fill_physics_fields();
	updating = false;
	_set_dirty(true);
}

void StudioAssetsPage::_physics_value_changed(double p_value, int p_field) {
	if (updating || p_field < 0 || p_field >= 5) {
		return;
	}
	_push_undo(String("prop_physics_") + PHYSICS_NUMBER_KEYS[p_field]);
	_store_physics_value(PHYSICS_NUMBER_KEYS[p_field], p_value);
	_set_dirty(true);
}

void StudioAssetsPage::_prop_opacity_changed(double p_value) {
	if (updating) {
		return;
	}
	_push_undo("prop_opacity");
	prop["opacity"] = p_value;
	_set_dirty(true);
	_rebuild_preview();
}

void StudioAssetsPage::_part_opacity_changed(double p_value) {
	if (updating || !_has_selection() || _is_part_locked(selected)) {
		return;
	}
	_push_undo("part_opacity");
	Vector<int> edited;
	edited.push_back(selected);
	const Vector<int> twins = _find_twins(edited);
	Dictionary part = _part(selected);
	part["opacity"] = p_value;
	_sync_twins(edited, twins, false, true);
	_set_dirty(true);
	_rebuild_preview();
}

void StudioAssetsPage::_pivot_selected(int p_index) {
	if (updating) {
		return;
	}
	_push_undo();
	prop["pivot_preset"] = PIVOT_VALUES[CLAMP(p_index, 0, 2)];
	_set_dirty(true);
	_update_overlays();
}

void StudioAssetsPage::_part_name_changed(const String &p_text) {
	if (updating || !_has_selection() || _is_part_locked(selected)) {
		return;
	}
	_push_undo("part_name");
	Dictionary part = _part(selected);
	part["name"] = p_text.strip_edges().is_empty() ? String(part["shape"]).capitalize() : p_text.strip_edges();
	_set_dirty(true);
	_rebuild_tree();
	_rebuild_preview();
}

void StudioAssetsPage::_vec_changed(double p_value, int p_group, int p_axis) {
	if (updating || !_has_selection() || _is_part_locked(selected)) {
		return;
	}
	_push_undo(vformat("vec_%d_%d", p_group, p_axis));
	Vector<int> edited;
	edited.push_back(selected);
	const Vector<int> twins = _find_twins(edited);
	Dictionary part = _part(selected);
	const char *keys[3] = { "position", "rotation_deg", "scale" };
	Vector3 v = _get_vec3(part, keys[p_group]);
	v[p_axis] = p_value;
	if (p_group == GROUP_SCALE) {
		v = v.maxf(0.01);
		if (_is_round_shape(String(part["shape"])) && p_axis != 1) {
			v.x = v[p_axis];
			v.z = v[p_axis];
		}
	}
	if (p_group == GROUP_ROTATION && _has_pivot_snap()) {
		// Typed angles turn about the snapped pivot too.
		const Vector3 pivot = _pivot_world();
		const Basis turn = _degrees_basis(v) * _degrees_basis(_get_vec3(part, "rotation_deg")).inverse();
		_set_vec3(part, "position", pivot + turn.xform(_get_vec3(part, "position") - pivot));
	}
	_set_vec3(part, keys[p_group], v);
	_sync_twins(edited, twins, true, false);
	_set_dirty(true);
	_rebuild_preview();
	_fill_part_fields();
}

void StudioAssetsPage::_set_material_value(const String &p_key, const Variant &p_value, const String &p_undo_key) {
	if (updating || !_has_selection() || _is_part_locked(selected)) {
		return;
	}
	_push_undo(p_undo_key);
	Vector<int> edited;
	edited.push_back(selected);
	const Vector<int> twins = _find_twins(edited);
	Dictionary part = _part(selected);
	Dictionary part_mat = part["material"];
	part_mat[p_key] = p_value;
	StudioMaterialPresets::mark_override(part_mat, p_key);
	_sync_twins(edited, twins, false, true);
	_set_dirty(true);
	_rebuild_preview();
}

void StudioAssetsPage::_texture_text_changed(const String &p_text) {
	_set_material_value("texture_path", p_text.strip_edges(), "texture");
}

void StudioAssetsPage::_triplanar_toggled(bool p_pressed) {
	_set_material_value("triplanar", p_pressed, String());
}

void StudioAssetsPage::_tint_changed(const Color &p_color) {
	_set_material_value("tint", "#" + p_color.to_html(false), "tint");
}

void StudioAssetsPage::_uv_changed(double p_value) {
	Array uv;
	uv.push_back(p_value);
	uv.push_back(p_value);
	uv.push_back(p_value);
	_set_material_value("uv_scale", uv, "uv_scale");
}

void StudioAssetsPage::_roughness_changed(double p_value) {
	_set_material_value("roughness", p_value, "roughness");
}

void StudioAssetsPage::_emission_color_changed(const Color &p_color) {
	_set_material_value("emission_color", "#" + p_color.to_html(false), "emission_color");
}

void StudioAssetsPage::_emission_energy_changed(double p_value) {
	_set_material_value("emission_energy", p_value, "emission_energy");
}

void StudioAssetsPage::_filter_selected(int p_index) {
	_set_material_value("filter_nearest", p_index == 0, String());
}

void StudioAssetsPage::_face_text_changed(const String &p_text, int p_row) {
	if (updating || !_has_selection() || _is_part_locked(selected) || p_row < 0 || p_row >= face_rows.size()) {
		return;
	}
	_push_undo("face_" + face_rows[p_row].face);
	Vector<int> edited;
	edited.push_back(selected);
	const Vector<int> twins = _find_twins(edited);
	Dictionary part = _part(selected);
	Dictionary part_mat = part["material"];
	Dictionary faces = part_mat["face_textures"];
	const String path = p_text.strip_edges();
	if (path.is_empty()) {
		faces.erase(face_rows[p_row].face);
	} else {
		faces[face_rows[p_row].face] = path;
	}
	_sync_twins(edited, twins, false, true);
	_set_dirty(true);
	_rebuild_preview();
}

void StudioAssetsPage::_texture_browse(int p_face) {
	texture_dialog_face = p_face;
	texture_dialog->popup_file_dialog();
}

void StudioAssetsPage::_normal_text_changed(const String &p_text) {
	_set_material_value("normal_texture_path", p_text.strip_edges(), "normal_texture");
}

void StudioAssetsPage::_normal_scale_changed(double p_value) {
	_set_material_value("normal_scale", CLAMP(p_value, -4.0, 4.0), "normal_scale");
}

void StudioAssetsPage::_roughness_map_text_changed(const String &p_text) {
	_set_material_value("roughness_texture_path", p_text.strip_edges(), "roughness_texture");
}

void StudioAssetsPage::_texture_clear(int p_face) {
	if (p_face == -2) {
		_set_material_value("normal_texture_path", "", String());
	} else if (p_face == -3) {
		_set_material_value("roughness_texture_path", "", String());
	} else if (!_map_key_for_code(p_face).is_empty()) {
		_set_material_value(_map_key_for_code(p_face), "", String());
	} else if (p_face < 0) {
		_set_material_value("texture_path", "", String());
	} else if (p_face < face_rows.size()) {
		face_rows[p_face].edit->set_text(String());
		_face_text_changed(String(), p_face);
	}
	_fill_part_fields();
}

void StudioAssetsPage::_texture_selected(const String &p_path) {
	if (texture_dialog_face == -2) {
		_set_material_value("normal_texture_path", p_path, String());
	} else if (texture_dialog_face == -3) {
		_set_material_value("roughness_texture_path", p_path, String());
	} else if (!_map_key_for_code(texture_dialog_face).is_empty()) {
		_set_material_value(_map_key_for_code(texture_dialog_face), p_path, String());
	} else if (texture_dialog_face < 0) {
		_set_material_value("texture_path", p_path, String());
	} else if (texture_dialog_face < face_rows.size()) {
		face_rows[texture_dialog_face].edit->set_text(p_path);
		_face_text_changed(p_path, texture_dialog_face);
	}
	_fill_part_fields();
}

// ---------------------------------------------------------------------------------------------
// Construction.

static void _add_row(GridContainer *p_grid, const char *p_label, Control *p_control) {
	Label *label = memnew(Label);
	label->set_text(TTRGET(p_label));
	p_grid->add_child(label);
	p_control->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(p_control);
}

StudioAssetsPage::StudioAssetsPage() {
	// Toolbar: one row, matching Side Scroll's.
	HBoxContainer *toolbar = memnew(HBoxContainer);
	add_child(StudioUI::frame(toolbar));

	add_menu_button = memnew(MenuButton);
	add_menu_button->set_text(TTRC("+ Add"));
	add_menu_button->set_flat(false);
	add_menu_button->set_tooltip_text(TTRC("Add a part at the prop's origin. Right-click the viewport to add it where you click."));
	_fill_add_items(add_menu_button->get_popup());
	add_menu_button->get_popup()->connect("id_pressed", callable_mp(this, &StudioAssetsPage::_menu_id_pressed));
	add_menu_button->get_popup()->connect("about_to_popup", callable_mp(this, &StudioAssetsPage::_clear_place_point));
	toolbar->add_child(add_menu_button);
	toolbar->add_child(memnew(VSeparator));

	Ref<ButtonGroup> mode_group;
	mode_group.instantiate();
	// By StudioGizmo3D::Mode (Move, Scale, Rotate, Select, Face); shown Select first.
	const char *mode_labels[5] = { TTRC("Move (M)"), TTRC("Scale (E)"), TTRC("Rotate (R)"), TTRC("Select (V)"), TTRC("Face (T)") };
	const char *mode_tips[5] = { TTRC("Move gizmo (M). Drag an arrow; the whole selection moves."), TTRC("Scale gizmo (E). Drag a cube to resize; every selected part scales in place."), TTRC("Rotate gizmo (R). Drag a ring; the selection turns around the primary part, or its snapped pivot."), TTRC("Select only (V or Esc): click a part, Shift+click to add, drag a box to select several."), TTRC("Face Resize (T). Drag a plate to push or pull that face of the primary part onto a grid line; the opposite face stays put.") };
	const int mode_order[5] = { StudioGizmo3D::MODE_SELECT, StudioGizmo3D::MODE_MOVE, StudioGizmo3D::MODE_SCALE, StudioGizmo3D::MODE_ROTATE, StudioGizmo3D::MODE_FACE };
	for (const int i : mode_order) {
		mode_buttons[i] = memnew(Button);
		mode_buttons[i]->set_text(TTRGET(mode_labels[i]));
		mode_buttons[i]->set_tooltip_text(TTRGET(mode_tips[i]));
		mode_buttons[i]->set_toggle_mode(true);
		mode_buttons[i]->set_button_group(mode_group);
		mode_buttons[i]->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_set_mode).bind(i));
		toolbar->add_child(mode_buttons[i]);
	}
	mode_buttons[StudioGizmo3D::MODE_MOVE]->set_pressed_no_signal(true);
	toolbar->add_child(memnew(VSeparator));

	Label *grid_label = memnew(Label);
	grid_label->set_text(TTRC("Grid"));
	toolbar->add_child(grid_label);
	grid_snap = memnew(StudioSnapChoice);
	grid_snap->setup(GRID_SNAPS, int(std_size(GRID_SNAPS)), 0.01, 100.0, 0.01, " m", 0.5, TTR("Move and Scale snap to this many metres."));
	grid_snap->load("prop_grid", 1);
	toolbar->add_child(grid_snap);
	Label *rotation_label = memnew(Label);
	rotation_label->set_text(TTRC("Angle"));
	toolbar->add_child(rotation_label);
	rotation_snap = memnew(StudioSnapChoice);
	rotation_snap->setup(ROTATION_SNAPS, int(std_size(ROTATION_SNAPS)), 0.5, 180.0, 0.5, String::utf8("°"), 30.0, TTR("Rotate snaps to this angle."));
	rotation_snap->load("prop_rotation", 0);
	toolbar->add_child(rotation_snap);
	toolbar->add_child(memnew(VSeparator));

	const char *mirror_labels[3] = { TTRC("Mirror X"), TTRC("Mirror Y"), TTRC("Mirror Z") };
	for (int i = 0; i < 3; i++) {
		Button *mirror = memnew(Button);
		mirror->set_text(TTRGET(mirror_labels[i]));
		mirror->set_tooltip_text(TTRC("Add mirrored copies of the selected parts, flipped across the prop's origin."));
		mirror->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_mirror_selected).bind(i));
		toolbar->add_child(mirror);
	}
	toolbar->add_child(memnew(VSeparator));

	Button *floor_button = memnew(Button);
	floor_button->set_text(TTRC("Snap to Floor"));
	floor_button->set_tooltip_text(TTRC("Drop the selected parts onto the part beneath them, or onto the ground (End)."));
	floor_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_snap_to_floor));
	toolbar->add_child(floor_button);
	toolbar->add_child(memnew(VSeparator));

	undo_button = memnew(Button);
	undo_button->set_text(TTRC("Undo"));
	undo_button->set_tooltip_text(TTRC("Undo (Ctrl+Z in the viewport)."));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_undo));
	toolbar->add_child(undo_button);
	redo_button = memnew(Button);
	redo_button->set_text(TTRC("Redo"));
	redo_button->set_tooltip_text(TTRC("Redo (Ctrl+Y or Ctrl+Shift+Z in the viewport)."));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_redo));
	toolbar->add_child(redo_button);
	toolbar->add_child(memnew(VSeparator));
	new_button = memnew(Button);
	new_button->set_text(TTRC("New Prop"));
	new_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_new_pressed));
	toolbar->add_child(new_button);
	save_button = memnew(Button);
	save_button->set_text(TTRC("Save Prop"));
	save_button->set_tooltip_text(TTRC("Write res://props/<id>.json. Changing the ID renames the file."));
	save_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_save_pressed));
	toolbar->add_child(save_button);
	apply_button = memnew(Button);
	apply_button->set_text(TTRC("Apply"));
	apply_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_apply_pressed));
	apply_button->hide();
	toolbar->add_child(apply_button);
	cancel_button = memnew(Button);
	cancel_button->set_text(TTRC("Cancel"));
	cancel_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::request_cancel));
	cancel_button->hide();
	toolbar->add_child(cancel_button);

	_build_tool_row();

	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	add_child(status_label);

	// FL Studio-style sub-windows (studio_dock_window.h): the 3D Prop Viewport, the Parts Hierarchy and the
	// Part & Material Inspector.
	dock_canvas = memnew(StudioDockCanvas);
	dock_canvas->set_page_id("assets");
	add_child(dock_canvas);

	viewport = memnew(StudioPropViewport);
	viewport->set_tooltip_text(TTRC("Click a part to select it, Shift+click to add or remove, drag on empty space to box-select. Right-click for the menu; hold the right button and use W A S D, Q / E and Shift to fly; middle-drag orbits; the wheel zooms; F frames the selection."));
	viewport->connect(SceneStringName(gui_input), callable_mp(this, &StudioAssetsPage::_viewport_input));
	viewport->set_context_menu_callback(callable_mp(this, &StudioAssetsPage::_context_menu_requested));
	// The viewport and the box-select overlay share one rect.
	MarginContainer *viewport_host = memnew(MarginContainer);
	viewport_host->set_h_size_flags(viewport->get_h_size_flags());
	viewport_host->set_v_size_flags(viewport->get_v_size_flags());
	viewport_host->set_stretch_ratio(viewport->get_stretch_ratio());
	viewport->set_h_size_flags(SIZE_EXPAND_FILL);
	viewport->set_v_size_flags(SIZE_EXPAND_FILL);
	viewport_host->add_child(viewport);
	marquee_overlay = memnew(Control);
	marquee_overlay->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	marquee_overlay->connect(SceneStringName(draw), callable_mp(this, &StudioAssetsPage::_draw_marquee));
	viewport_host->add_child(marquee_overlay);
	dock_canvas->add_window("viewport", TTR("3D Prop Viewport"), StudioUI::frame(viewport_host), Rect2(0.2, 0, 0.5, 1), Size2(300, 240));

	context_menu = memnew(PopupMenu);
	context_menu->connect("id_pressed", callable_mp(this, &StudioAssetsPage::_menu_id_pressed));
	add_child(context_menu);

	gizmo.setup(viewport, this);
	selection_box = memnew(MeshInstance3D);
	selection_box->set_material_override(_make_overlay_material(Color(1, 1, 1), true));
	selection_box->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	viewport->get_overlay_root()->add_child(selection_box);
	pivot_marker = memnew(MeshInstance3D);
	pivot_marker->set_material_override(_make_overlay_material(Color(1, 1, 1), true));
	pivot_marker->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	viewport->get_overlay_root()->add_child(pivot_marker);
	light_overlay = memnew(MeshInstance3D);
	light_overlay->set_material_override(_make_overlay_material(Color(1, 1, 1), true));
	light_overlay->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	viewport->get_overlay_root()->add_child(light_overlay);
	// The Character Reference lives in the overlay, so it's never part of the prop or its file.
	reference_sprite = memnew(Sprite3D);
	reference_sprite->set_billboard_mode(StandardMaterial3D::BILLBOARD_FIXED_Y);
	reference_sprite->set_texture_filter(StandardMaterial3D::TEXTURE_FILTER_NEAREST);
	reference_sprite->set_centered(true);
	reference_sprite->set_visible(false);
	viewport->get_overlay_root()->add_child(reference_sprite);

	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_AUTO); // Kimya: a narrow panel scrolls.
	scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	PanelContainer *inspector_frame = StudioUI::frame(scroll);
	inspector_frame->set_custom_minimum_size(Size2(340, 0) * EDSCALE);
	dock_canvas->add_window("inspector", TTR("Part & Material Inspector"), inspector_frame, Rect2(0.7, 0, 0.3, 1), Size2(260, 180));
	VBoxContainer *inspector = memnew(VBoxContainer);
	inspector->set_h_size_flags(SIZE_EXPAND_FILL);
	scroll->add_child(inspector);

	// The prop.
	Label *prop_heading = memnew(Label);
	prop_heading->set_text(TTRC("Prop"));
	StudioTheme::make_header(prop_heading);
	inspector->add_child(prop_heading);
	GridContainer *prop_grid = memnew(GridContainer);
	prop_grid->set_columns(2);
	inspector->add_child(StudioUI::frame(prop_grid));
	name_edit = memnew(LineEdit);
	name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioAssetsPage::_name_changed));
	_add_row(prop_grid, TTRC("Name"), name_edit);
	id_edit = memnew(LineEdit);
	id_edit->set_placeholder(TTRC("From the name, a-z 0-9 _"));
	id_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioAssetsPage::_id_changed));
	_add_row(prop_grid, TTRC("ID"), id_edit);
	id_label = Object::cast_to<Label>(prop_grid->get_child(id_edit->get_index() - 1));
	tags_edit = memnew(LineEdit);
	tags_edit->set_placeholder(TTRC("furniture, outdoor, light"));
	tags_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioAssetsPage::_tags_changed));
	_add_row(prop_grid, TTRC("Tags"), tags_edit);
	collision_check = memnew(CheckBox);
	collision_check->set_text(TTRC("Has Collision"));
	collision_check->connect(SceneStringName(toggled), callable_mp(this, &StudioAssetsPage::_collision_toggled));
	_add_row(prop_grid, TTRC("Collision"), collision_check);
	prop_opacity_spin = memnew(StudioDragNumber);
	prop_opacity_spin->set_min(0);
	prop_opacity_spin->set_max(1);
	prop_opacity_spin->set_step(0.05);
	prop_opacity_spin->set_default_value(1.0);
	prop_opacity_spin->set_value_no_signal(1.0);
	prop_opacity_spin->set_tooltip_text(TTRC("How solid the whole prop looks (multiplied with each part's Opacity). Collision doesn't change."));
	prop_opacity_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_prop_opacity_changed));
	_add_row(prop_grid, TTRC("Opacity"), prop_opacity_spin);
	physics_mode_option = memnew(OptionButton);
	physics_mode_option->add_item(TTRC("Static"));
	physics_mode_option->add_item(TTRC("Dynamic (falls and settles)"));
	physics_mode_option->add_item(TTRC("Pushable (the player can push it)"));
	physics_mode_option->set_tooltip_text(TTRC("How the prop behaves in the Play tab and the game. Side Scroll and Maps show moving props frozen; each placed prop can override this."));
	physics_mode_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_physics_mode_selected));
	_add_row(prop_grid, TTRC("Physics"), physics_mode_option);
	{
		static const char *labels[5] = { TTRC("Mass (kg)"), TTRC("Friction"), TTRC("Bounce"), TTRC("Gravity Scale"), TTRC("Push Impulse") };
		static const double ranges[5][3] = { { 0.01, 10000, 0.01 }, { 0, 1, 0.01 }, { 0, 1, 0.01 }, { -10, 10, 0.05 }, { 0, 100, 0.1 } };
		for (int i = 0; i < 5; i++) {
			StudioDragNumber *spin = memnew(StudioDragNumber);
			spin->set_min(ranges[i][0]);
			spin->set_max(ranges[i][1]);
			spin->set_step(ranges[i][2]);
			static const double defaults[5] = { 1.0, 0.8, 0.1, 1.0, 2.5 };
			spin->set_default_value(defaults[i]);
			spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_physics_value_changed).bind(i));
			physics_spins[i] = spin;
			_add_row(prop_grid, labels[i], spin);
		}
	}
	pivot_option = memnew(OptionButton);
	for (const char *label : PIVOT_LABELS) {
		pivot_option->add_item(TTRGET(label));
	}
	pivot_option->set_tooltip_text(TTRC("Where the prop's origin sits when it is placed: the bottom centre, the centre, or the centre of the back (+Z) face. The pink cross shows it."));
	pivot_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_pivot_selected));
	_add_row(prop_grid, TTRC("Pivot"), pivot_option);

	// Parts.
	Label *parts_heading = memnew(Label);
	parts_heading->set_text(TTRC("Parts"));
	StudioTheme::make_header(parts_heading);
	VBoxContainer *parts_box = memnew(VBoxContainer);
	parts_box->add_child(parts_heading);
	dock_canvas->add_window("parts", TTR("Parts Hierarchy"), StudioUI::frame(parts_box), Rect2(0, 0, 0.2, 1), Size2(170, 160));
	parts_tree = memnew(Tree);
	parts_tree->set_hide_root(true);
	parts_tree->set_custom_minimum_size(Size2(0, 150) * EDSCALE);
	parts_tree->set_select_mode(Tree::SELECT_MULTI);
	parts_tree->set_tooltip_text(TTRC("Ctrl or Shift+click to select several parts."));
	parts_tree->connect("multi_selected", callable_mp(this, &StudioAssetsPage::_tree_multi_selected));
	parts_tree->set_allow_rmb_select(true);
	parts_tree->connect("item_mouse_selected", callable_mp(this, &StudioAssetsPage::_tree_menu_requested).bind(false));
	parts_tree->connect("empty_clicked", callable_mp(this, &StudioAssetsPage::_tree_menu_requested).bind(false));
	parts_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	parts_box->add_child(parts_tree);
	_build_light_inspector(inspector);

	// The selected part.
	VBoxContainer *part_content = memnew(VBoxContainer);
	part_box = part_content;
	inspector->add_child(part_content);
	Label *part_heading = memnew(Label);
	part_heading->set_text(TTRC("Selected Part"));
	StudioTheme::make_header(part_heading);
	part_content->add_child(part_heading);
	GridContainer *part_grid = memnew(GridContainer);
	part_grid->set_columns(2);
	part_content->add_child(StudioUI::frame(part_grid));
	part_name_edit = memnew(LineEdit);
	part_name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioAssetsPage::_part_name_changed));
	_add_row(part_grid, TTRC("Name"), part_name_edit);
	shape_label = memnew(Label);
	_add_row(part_grid, TTRC("Shape"), shape_label);

	const char *group_labels[3] = { TTRC("Position"), TTRC("Rotation"), TTRC("Size (m)") };
	const double group_min[3] = { -1000, -360, 0.01 };
	const double group_max[3] = { 1000, 360, 1000 };
	const double group_step[3] = { 0.01, 0.1, 0.01 };
	for (int group = 0; group < 3; group++) {
		HBoxContainer *row = memnew(HBoxContainer);
		for (int axis = 0; axis < 3; axis++) {
			StudioDragNumber *spin = memnew(StudioDragNumber);
			spin->set_min(group_min[group]);
			spin->set_max(group_max[group]);
			spin->set_step(group_step[group]);
			spin->set_default_value(group == 2 ? 1.0 : 0.0);
			spin->set_h_size_flags(SIZE_EXPAND_FILL);
			spin->set_prefix(String::chr('X' + axis));
			spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_vec_changed).bind(group, axis));
			row->add_child(spin);
			vec_spins[group][axis] = spin;
		}
		_add_row(part_grid, group_labels[group], row);
	}

	part_opacity_spin = memnew(StudioDragNumber);
	part_opacity_spin->set_min(0);
	part_opacity_spin->set_max(1);
	part_opacity_spin->set_step(0.05);
	part_opacity_spin->set_default_value(1.0);
	part_opacity_spin->set_value_no_signal(1.0);
	part_opacity_spin->set_tooltip_text(TTRC("How solid this part looks. Collision doesn't change."));
	part_opacity_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_part_opacity_changed));
	_add_row(part_grid, TTRC("Opacity"), part_opacity_spin);
	_build_shape_fields(part_content);

	Label *material_heading = memnew(Label);
	material_heading->set_text(TTRC("Material"));
	StudioTheme::make_header(material_heading);
	part_content->add_child(material_heading);
	GridContainer *material_grid = memnew(GridContainer);
	material_grid->set_columns(2);
	part_content->add_child(StudioUI::frame(material_grid));

	HBoxContainer *texture_row = memnew(HBoxContainer);
	texture_edit = memnew(LineEdit);
	texture_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	texture_edit->set_placeholder(TTRC("res://props/..."));
	texture_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioAssetsPage::_texture_text_changed));
	texture_row->add_child(texture_edit);
	Button *texture_browse = memnew(Button);
	texture_browse->set_text(TTRC("Browse..."));
	texture_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_texture_browse).bind(-1));
	texture_row->add_child(texture_browse);
	Button *texture_clear = memnew(Button);
	texture_clear->set_text(TTRC("Clear"));
	texture_clear->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_texture_clear).bind(-1));
	texture_row->add_child(texture_clear);
	_add_row(material_grid, TTRC("Texture"), texture_row);

	triplanar_check = memnew(CheckBox);
	triplanar_check->set_text(TTRC("Triplanar UV"));
	triplanar_check->set_tooltip_text(TTRC("Maps the texture in metres from the part's own space, so resizing a part never stretches it. UV Scale is then tiles per metre."));
	triplanar_check->connect(SceneStringName(toggled), callable_mp(this, &StudioAssetsPage::_triplanar_toggled));
	_add_row(material_grid, TTRC("Mapping"), triplanar_check);
	tint_picker = memnew(ColorPickerButton);
	tint_picker->set_custom_minimum_size(Size2(0, 24) * EDSCALE);
	tint_picker->connect("color_changed", callable_mp(this, &StudioAssetsPage::_tint_changed));
	_add_row(material_grid, TTRC("Tint"), tint_picker);
	uv_spin = memnew(StudioDragNumber);
	uv_spin->set_min(0.01);
	uv_spin->set_max(64);
	uv_spin->set_step(0.01);
	uv_spin->set_default_value(1.0);
	uv_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_uv_changed));
	_add_row(material_grid, TTRC("UV Scale"), uv_spin);
	roughness_spin = memnew(StudioDragNumber);
	roughness_spin->set_min(0);
	roughness_spin->set_max(1);
	roughness_spin->set_step(0.01);
	roughness_spin->set_default_value(0.8);
	roughness_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_roughness_changed));
	_add_row(material_grid, TTRC("Roughness"), roughness_spin);
	emission_picker = memnew(ColorPickerButton);
	emission_picker->set_custom_minimum_size(Size2(0, 24) * EDSCALE);
	emission_picker->connect("color_changed", callable_mp(this, &StudioAssetsPage::_emission_color_changed));
	_add_row(material_grid, TTRC("Emission"), emission_picker);
	emission_energy_spin = memnew(StudioDragNumber);
	emission_energy_spin->set_min(0);
	emission_energy_spin->set_max(16);
	emission_energy_spin->set_step(0.05);
	emission_energy_spin->set_default_value(0.0);
	emission_energy_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_emission_energy_changed));
	_add_row(material_grid, TTRC("Emission Energy"), emission_energy_spin);
	filter_option = memnew(OptionButton);
	filter_option->add_item(TTRC("Nearest"));
	filter_option->add_item(TTRC("Linear"));
	filter_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_filter_selected));
	_add_row(material_grid, TTRC("Filter"), filter_option);

	// Triplanar normal and roughness maps; they follow Mapping, UV Scale, UV Offset and Filter like the texture.
	HBoxContainer *normal_row = memnew(HBoxContainer);
	normal_edit = memnew(LineEdit);
	normal_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	normal_edit->set_placeholder(TTRC("res://textures/..._Normal.png"));
	normal_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioAssetsPage::_normal_text_changed));
	normal_row->add_child(normal_edit);
	Button *normal_browse = memnew(Button);
	normal_browse->set_text(TTRC("Browse..."));
	normal_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_texture_browse).bind(-2));
	normal_row->add_child(normal_browse);
	Button *normal_clear = memnew(Button);
	normal_clear->set_text(TTRC("Clear"));
	normal_clear->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_texture_clear).bind(-2));
	normal_row->add_child(normal_clear);
	_add_row(material_grid, TTRC("Normal Map"), normal_row);
	normal_scale_spin = memnew(StudioDragNumber);
	normal_scale_spin->set_min(-4.0);
	normal_scale_spin->set_max(4.0);
	normal_scale_spin->set_step(0.05);
	normal_scale_spin->set_default_value(1.0);
	normal_scale_spin->set_value_no_signal(1.0);
	normal_scale_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_normal_scale_changed));
	_add_row(material_grid, TTRC("Normal Scale"), normal_scale_spin);
	HBoxContainer *roughness_row = memnew(HBoxContainer);
	roughness_map_edit = memnew(LineEdit);
	roughness_map_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	roughness_map_edit->set_placeholder(TTRC("res://textures/..._Roughness.png"));
	roughness_map_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioAssetsPage::_roughness_map_text_changed));
	roughness_row->add_child(roughness_map_edit);
	Button *roughness_browse = memnew(Button);
	roughness_browse->set_text(TTRC("Browse..."));
	roughness_browse->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_texture_browse).bind(-3));
	roughness_row->add_child(roughness_browse);
	Button *roughness_clear = memnew(Button);
	roughness_clear->set_text(TTRC("Clear"));
	roughness_clear->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_texture_clear).bind(-3));
	roughness_row->add_child(roughness_clear);
	_add_row(material_grid, TTRC("Roughness Map"), roughness_row);
	_build_material_extras(material_grid);

	// Per-face textures (box and wedge).
	VBoxContainer *faces_content = memnew(VBoxContainer);
	faces_box = faces_content;
	part_content->add_child(faces_content);
	Label *faces_heading = memnew(Label);
	faces_heading->set_text(TTRC("Face Textures and Presets (override the above)"));
	StudioTheme::make_header(faces_heading);
	faces_content->add_child(faces_heading);
	const char *face_names[7] = { "top", "bottom", "front", "back", "left", "right", "slope" };
	for (int i = 0; i < 7; i++) {
		FaceRow face_row;
		face_row.face = face_names[i];
		HBoxContainer *row = memnew(HBoxContainer);
		Label *face_label = memnew(Label);
		face_label->set_text(String(face_names[i]).capitalize());
		face_label->set_custom_minimum_size(Size2(60, 0) * EDSCALE);
		row->add_child(face_label);
		LineEdit *edit = memnew(LineEdit);
		edit->set_h_size_flags(SIZE_EXPAND_FILL);
		edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioAssetsPage::_face_text_changed).bind(i));
		row->add_child(edit);
		Button *browse = memnew(Button);
		browse->set_text(TTRC("..."));
		browse->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_texture_browse).bind(i));
		row->add_child(browse);
		Button *clear = memnew(Button);
		clear->set_text(TTRC("x"));
		clear->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_texture_clear).bind(i));
		row->add_child(clear);
		OptionButton *face_preset = memnew(OptionButton);
		face_preset->set_tooltip_text(TTRC("A material preset for this face only. A face texture still wins over its texture."));
		face_preset->set_fit_to_longest_item(false);
		face_preset->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
		face_preset->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_face_preset_selected).bind(i));
		row->add_child(face_preset);
		faces_content->add_child(row);
		face_row.preset = face_preset;
		face_row.row = row;
		face_row.edit = edit;
		face_rows.push_back(face_row);
	}
	_build_parametric_tools(part_content);

	texture_dialog = memnew(EditorFileDialog);
	texture_dialog->set_title(TTRC("Choose a Texture"));
	texture_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	texture_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	texture_dialog->add_filter("*.png, *.jpg, *.jpeg, *.webp, *.svg", TTRC("Images"));
	texture_dialog->connect("file_selected", callable_mp(this, &StudioAssetsPage::_texture_selected));
	add_child(texture_dialog);

	discard_dialog = memnew(ConfirmationDialog);
	discard_dialog->set_title(TTRC("Unsaved Changes"));
	discard_dialog->set_ok_button_text(TTRC("Discard"));
	StudioUI::style_delete_button(discard_dialog->get_ok_button());
	discard_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioAssetsPage::_discard_confirmed));
	add_child(discard_dialog);

	_set_mode(StudioGizmo3D::MODE_MOVE);
	_new_prop();
	set_process(true);
	set_process_shortcut_input(true);
}

// ---------------------------------------------------------------------------------------------
// The inline-parts window (Phase 2).

void StudioInlinePropDialog::_applied(const Dictionary &p_prop) {
	hide();
	if (done_callback.is_valid()) {
		done_callback.call(p_prop);
	}
}

void StudioInlinePropDialog::_cancelled() {
	hide();
}

void StudioInlinePropDialog::_close_pressed() {
	page->request_cancel(); // The window's close button is Cancel.
}

void StudioInlinePropDialog::edit(const Dictionary &p_prop, const Callable &p_on_apply) {
	done_callback = p_on_apply;
	popup_centered_ratio(0.85);
	page->edit_inline(p_prop, callable_mp(this, &StudioInlinePropDialog::_applied), callable_mp(this, &StudioInlinePropDialog::_cancelled));
}

StudioInlinePropDialog::StudioInlinePropDialog() {
	set_title(TTRC("Edit Parts"));
	set_visible(false);
	set_exclusive(true);
	set_min_size(Size2(900, 600) * EDSCALE);
	PanelContainer *background = memnew(PanelContainer);
	background->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	add_child(background);
	page = memnew(StudioAssetsPage);
	background->add_child(page);
	connect("close_requested", callable_mp(this, &StudioInlinePropDialog::_close_pressed));
}
