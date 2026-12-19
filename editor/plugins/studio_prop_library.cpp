#include "studio_prop_library.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "editor/editor_node.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/option_button.h"
#include "scene/gui/slider.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/plugins/studio_split_dialog.h"
#include "editor/plugins/studio_dock_window.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/node_3d.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "scene/scene_string_names.h"

const StudioPropLibrary::Entry *StudioPropLibrary::_find_entry(const String &p_path) const {
	for (const Entry &entry : entries) {
		if (entry.path == p_path) {
			return &entry;
		}
	}
	return nullptr;
}

void StudioPropLibrary::_refresh_entries() {
	entries.clear();
	for (const String &path : StudioPropBuilder::list_prop_files()) {
		Entry entry;
		entry.path = path;
		entry.glb = path.get_extension().to_lower() == "glb";
		if (entry.glb) {
			entry.name = path.get_file().get_basename();
		} else {
			const Dictionary prop = StudioPropBuilder::read_prop(path);
			entry.name = String(prop.get("name", path.get_file().get_basename()));
			entry.model = StudioPropBuilder::is_model_prop(prop);
			entry.model_path = String(prop.get("model_path", ""));
			const Array tags = prop.get("tags", Array());
			for (const Variant &tag : tags) {
				entry.tags.push_back(String(tag));
			}
		}
		entries.push_back(entry);
	}
}

void StudioPropLibrary::_rebuild_tag_buttons() {
	// Every tag in use, sorted; filters for tags that no longer exist are dropped.
	PackedStringArray all_tags;
	for (const Entry &entry : entries) {
		for (const String &tag : entry.tags) {
			if (!all_tags.has(tag)) {
				all_tags.push_back(tag);
			}
		}
	}
	all_tags.sort();
	PackedStringArray kept;
	for (const String &tag : active_tags) {
		if (all_tags.has(tag)) {
			kept.push_back(tag);
		}
	}
	active_tags = kept;

	while (tag_box->get_child_count() > 0) {
		Node *child = tag_box->get_child(0);
		tag_box->remove_child(child);
		child->queue_free();
	}
	for (const String &tag : all_tags) {
		Button *button = memnew(Button);
		button->set_text(tag);
		button->set_toggle_mode(true);
		button->set_pressed_no_signal(active_tags.has(tag));
		button->connect(SceneStringName(toggled), callable_mp(this, &StudioPropLibrary::_tag_toggled).bind(tag));
		tag_box->add_child(button);
	}
	tag_box->set_visible(!all_tags.is_empty());
}

void StudioPropLibrary::_apply_filter() {
	const String query = search_edit->get_text().strip_edges().to_lower();
	list->clear();
	int selected = -1;
	int shown = 0;
	for (const Entry &entry : entries) {
		bool match = true;
		for (const String &tag : active_tags) {
			match = match && entry.tags.has(tag);
		}
		if (match && !query.is_empty()) {
			const String haystack = (entry.name + " " + entry.path.get_file() + " " + String(" ").join(entry.tags)).to_lower();
			match = haystack.contains(query);
		}
		if (!match) {
			continue;
		}
		const int index = list->add_item(entry.glb ? entry.name + " [glb]" : (entry.model ? entry.name + " [3D]" : entry.name));
		list->set_item_metadata(index, entry.path);
		list->set_item_tooltip(index, entry.path + (entry.tags.is_empty() ? String() : "\n" + String(", ").join(entry.tags)));
		if (entry.path == current_path) {
			selected = index;
		}
		shown++;
	}
	if (selected >= 0) {
		list->select(selected);
	} else if (!current_path.is_empty()) {
		current_path = String(); // Filtered out or gone.
		_show_current(false);
	}
	status_label->set_text(entries.is_empty() ? TTR("No props yet. Make one in the Assets tab, or use Import 3D Model.") : vformat(TTR("%d of %d prop(s)."), shown, entries.size()));
	_update_buttons();
}

void StudioPropLibrary::_item_selected(int p_index) {
	current_path = list->get_item_metadata(p_index);
	_show_current(true);
	_update_buttons();
}

void StudioPropLibrary::_item_multi_selected(int p_index, bool p_selected) {
	if (p_selected) {
		_item_selected(p_index);
	}
}

void StudioPropLibrary::_tag_toggled(bool p_pressed, const String &p_tag) {
	const int at = active_tags.find(p_tag);
	if (p_pressed && at < 0) {
		active_tags.push_back(p_tag);
	} else if (!p_pressed && at >= 0) {
		active_tags.remove_at(at);
	}
	_apply_filter();
}

void StudioPropLibrary::_show_current(bool p_reframe) {
	const Entry *entry = _find_entry(current_path);
	model_box->set_visible(entry && entry->model);
	if (!entry) {
		viewport->set_prop(nullptr);
		info_label->set_text(TTR("Select a prop to preview it. Drag with the left mouse button to turn it, wheel to zoom, right-drag to pan, F to frame."));
		return;
	}
	Node3D *node = nullptr;
	String info = entry->path;
	if (entry->glb) {
		node = StudioPropBuilder::build_glb(entry->path, wireframe_button->is_pressed());
		if (wireframe_button->is_pressed()) {
			info += "  |  " + TTR("Collision: bounding box (glTF models have none)");
		}
	} else {
		const Dictionary prop = StudioPropBuilder::read_prop(entry->path);
		StudioPropBuilder::Options options;
		options.wireframe = wireframe_button->is_pressed();
		node = StudioPropBuilder::build(prop, options);
		const bool has_collision = prop.get("has_collision", true);
		if (entry->model) {
			const String model_path = String(prop.get("model_path", ""));
			const AABB bounds = StudioPropBuilder::prop_bounds(prop);
			info += "  |  " + model_path;
			if (!ResourceLoader::exists(model_path)) {
				info += "  |  " + TTR("Model file is missing");
			} else {
				info += vformat("  |  " + TTR("%.2f x %.2f x %.2f m"), bounds.size.x, bounds.size.y, bounds.size.z);
			}
			if (!updating_blueprint) {
				_populate_blueprint(prop);
			}
		} else {
			info += vformat("  |  " + TTR("%d part(s)"), Array(prop.get("parts", Array())).size());
		}
		info += "  |  " + (has_collision ? TTR("Collision on") : TTR("Collision off"));
		if (!entry->tags.is_empty()) {
			info += "  |  " + String(", ").join(entry->tags);
		}
	}
	if (!node) {
		viewport->set_prop(nullptr);
		info_label->set_text(vformat(TTR("%s couldn't be loaded."), entry->path));
		return;
	}
	viewport->set_prop(node);
	if (p_reframe) {
		viewport->frame_prop();
	}
	info_label->set_text(info);
}

void StudioPropLibrary::_update_buttons() {
	const Entry *entry = _find_entry(current_path);
	open_button->set_disabled(!entry || entry->glb || entry->model);
	open_button->set_tooltip_text(entry && entry->glb ? TTR("glTF models can't be edited in the Prop Maker.") : (entry && entry->model ? TTR("Model props are edited in the Model Blueprint section below.") : TTR("Edit this prop in the Assets tab.")));
	duplicate_button->set_disabled(!entry);
	delete_button->set_disabled(!entry);
	split_button->set_disabled(!entry || (!entry->glb && !entry->model));
}

void StudioPropLibrary::_lighting_pressed(int p_lighting) {
	viewport->set_lighting(StudioPropViewport::Lighting(p_lighting));
}

void StudioPropLibrary::_wireframe_toggled(bool p_pressed) {
	_show_current(false);
}

void StudioPropLibrary::_open_pressed() {
	const Entry *entry = _find_entry(current_path);
	if (entry && !entry->glb && open_callback.is_valid()) {
		open_callback.call(entry->path);
	}
}

void StudioPropLibrary::_duplicate_pressed() {
	const Entry *entry = _find_entry(current_path);
	if (!entry) {
		return;
	}
	const String folder = entry->path.get_base_dir();
	const String base = entry->path.get_file().get_basename();
	String new_base = base + "_copy";
	for (int n = 2; FileAccess::exists(folder.path_join(new_base + "." + entry->path.get_extension())); n++) {
		new_base = vformat("%s_copy_%d", base, n);
	}
	const String new_path = folder.path_join(new_base + "." + entry->path.get_extension());
	Error err = OK;
	if (entry->glb) {
		err = DirAccess::copy_absolute(ProjectSettings::get_singleton()->globalize_path(entry->path), ProjectSettings::get_singleton()->globalize_path(new_path));
	} else {
		Dictionary prop = StudioPropBuilder::read_prop(entry->path);
		prop["id"] = StudioPropBuilder::slugify(new_base);
		prop["name"] = String(prop["name"]) + " " + TTR("Copy");
		err = StudioPropBuilder::write_prop(new_path, prop);
	}
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't duplicate %s (error %d)."), entry->path, err));
		return;
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan();
	}
	refresh(new_path);
}

void StudioPropLibrary::_delete_pressed() {
	const Vector<int> selected = list->get_selected_items();
	if (selected.size() > 1) {
		pending_delete_paths.clear();
		int models = 0;
		for (int index : selected) {
			const String path = list->get_item_metadata(index);
			if (path.get_extension().to_lower() == "glb") {
				models++; // A model file is never deleted in bulk.
			} else {
				pending_delete_paths.push_back(path);
			}
		}
		if (pending_delete_paths.is_empty()) {
			status_label->set_text(TTR("Only model files are selected. Delete those one at a time."));
			return;
		}
		String text = vformat(TTR("Delete %d blueprint(s)? The files are moved to the system trash; model files stay in the project. Scenes and maps that place them keep the names as text."), pending_delete_paths.size());
		if (models > 0) {
			text += "\n" + vformat(TTR("%d selected model file(s) are left alone."), models);
		}
		delete_dialog->set_text(text);
		delete_dialog->popup_centered();
		return;
	}
	const Entry *entry = _find_entry(current_path);
	if (!entry) {
		return;
	}
	pending_delete_paths.clear();
	pending_delete_path = entry->path;
	delete_dialog->set_text(vformat(entry->model ? TTR("Delete the blueprint %s? The file is moved to the system trash; the 3D model file itself stays in the project. Scenes and maps that place it keep the name as text.") : TTR("Delete %s? The file is moved to the system trash. Scenes and maps that place it keep the name as text."), entry->path));
	delete_dialog->popup_centered();
}

void StudioPropLibrary::_delete_confirmed() {
	if (!pending_delete_paths.is_empty()) {
		// Bulk: trash only, never a permanent delete.
		int failed = 0;
		for (const String &target : pending_delete_paths) {
			if (OS::get_singleton()->move_to_trash(ProjectSettings::get_singleton()->globalize_path(target)) != OK) {
				failed++;
			}
		}
		const int moved = pending_delete_paths.size() - failed;
		pending_delete_paths.clear();
		StudioPropBuilder::clear_prop_cache();
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->scan();
		}
		refresh();
		_show_current(false);
		status_label->set_text(vformat(TTR("Moved %d prop file(s) to the trash (%d failed)."), moved, failed));
		return;
	}
	const String path = pending_delete_path;
	pending_delete_path = String();
	if (path.is_empty()) {
		return;
	}
	const String absolute = ProjectSettings::get_singleton()->globalize_path(path);
	Error err = OS::get_singleton()->move_to_trash(absolute);
	if (err != OK) {
		err = DirAccess::remove_absolute(absolute);
	}
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't delete %s (error %d)."), path, err));
		return;
	}
	if (path.get_extension().to_lower() == "glb" && FileAccess::exists(path + ".import")) {
		DirAccess::remove_absolute(absolute + ".import");
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan();
	}
	if (current_path == path) {
		current_path = String();
		_show_current(false);
	}
	refresh();
}

// ---------------------------------------------------------------------------------------------
// 3D model import (Import 3D Model...) and the Model Blueprint inspector.

static constexpr const char *MODEL_FOLDER = "res://assets/models";

static String _unique_path(const String &p_folder, const String &p_base, const String &p_extension) {
	String path = p_folder.path_join(p_base + "." + p_extension);
	for (int n = 2; FileAccess::exists(path); n++) {
		path = p_folder.path_join(vformat("%s_%d.%s", p_base, n, p_extension));
	}
	return path;
}

// The files a .gltf points at (its .bin buffers and images), as the relative paths written in the file.
static PackedStringArray _gltf_companions(const String &p_gltf_path) {
	PackedStringArray companions;
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_gltf_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return companions;
	}
	const Dictionary data = json->get_data();
	for (const char *key : { "buffers", "images" }) {
		if (data.get(key, Variant()).get_type() != Variant::ARRAY) {
			continue;
		}
		const Array list = data[String(key)];
		for (const Variant &item : list) {
			if (item.get_type() != Variant::DICTIONARY) {
				continue;
			}
			const String uri = String(Dictionary(item).get("uri", ""));
			if (!uri.is_empty() && !uri.begins_with("data:") && !uri.contains("://")) {
				companions.push_back(uri.uri_decode());
			}
		}
	}
	return companions;
}

void StudioPropLibrary::_import_pressed() {
	import_dialog->popup_file_dialog();
}

void StudioPropLibrary::_import_file_selected(const String &p_path) {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const String local = settings->localize_path(p_path);
	if (local.begins_with("res://")) {
		// Already in the project: no copy; the model is imported already or is waiting to be.
		pending_model_path = local;
	} else {
		const String extension = p_path.get_extension().to_lower();
		const String base = p_path.get_file().get_basename();
		DirAccess::make_dir_recursive_absolute(settings->globalize_path(MODEL_FOLDER));
		String target;
		if (extension == "gltf") {
			// A .gltf keeps its .bin and textures beside it, so it gets a folder of its own.
			String folder = String(MODEL_FOLDER).path_join(base);
			for (int n = 2; DirAccess::dir_exists_absolute(folder); n++) {
				folder = String(MODEL_FOLDER).path_join(vformat("%s_%d", base, n));
			}
			DirAccess::make_dir_recursive_absolute(settings->globalize_path(folder));
			target = folder.path_join(p_path.get_file());
			Error err = DirAccess::copy_absolute(p_path, settings->globalize_path(target));
			for (const String &companion : _gltf_companions(p_path)) {
				if (err != OK) {
					break;
				}
				const String destination = settings->globalize_path(folder.path_join(companion));
				DirAccess::make_dir_recursive_absolute(destination.get_base_dir());
				err = DirAccess::copy_absolute(p_path.get_base_dir().path_join(companion), destination);
			}
			if (err != OK) {
				EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't copy %s into the project (error %d)."), p_path.get_file(), err));
				return;
			}
		} else {
			target = _unique_path(MODEL_FOLDER, base, extension);
			const Error err = DirAccess::copy_absolute(p_path, settings->globalize_path(target));
			if (err != OK) {
				EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't copy %s into the project (error %d)."), p_path.get_file(), err));
				return;
			}
		}
		pending_model_path = target;
	}
	EditorFileSystem *efs = EditorFileSystem::get_singleton();
	if (!efs || ResourceLoader::exists(pending_model_path)) {
		const String path = pending_model_path;
		pending_model_path = String();
		_finish_import(path);
		return;
	}
	status_label->set_text(vformat(TTR("Importing %s..."), pending_model_path.get_file()));
	efs->scan();
	_wait_for_import();
}

void StudioPropLibrary::_wait_for_import() {
	EditorFileSystem *efs = EditorFileSystem::get_singleton();
	const Callable callback = callable_mp(this, &StudioPropLibrary::_import_filesystem_changed);
	if (efs && !efs->is_connected("filesystem_changed", callback)) {
		efs->connect("filesystem_changed", callback, CONNECT_ONE_SHOT);
	}
}

void StudioPropLibrary::_import_filesystem_changed() {
	if (pending_model_path.is_empty()) {
		return;
	}
	EditorFileSystem *efs = EditorFileSystem::get_singleton();
	if (efs && efs->is_scanning()) {
		_wait_for_import(); // The scan isn't over yet.
		return;
	}
	const String path = pending_model_path;
	if (efs && !ResourceLoader::exists(path)) {
		Vector<String> files;
		files.push_back(path);
		efs->reimport_files(files); // Imports it now, so the AABB below can be measured.
	}
	pending_model_path = String();
	if (!ResourceLoader::exists(path)) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Godot couldn't import %s. Check the Import dock for the reason."), path));
		_apply_filter();
		return;
	}
	_finish_import(path);
}

void StudioPropLibrary::_finish_import(const String &p_model_path) {
	StudioPropBuilder::clear_model_cache();
	const String base = p_model_path.get_file().get_basename();
	String id = StudioPropBuilder::slugify(base);
	if (id.is_empty()) {
		id = "model";
	}
	const String root_id = id;
	for (int n = 2; FileAccess::exists(StudioPropBuilder::path_for_id(id)) || !StudioPropBuilder::resolve_prop_id(id).is_empty(); n++) {
		id = vformat("%s_%d", root_id, n);
	}
	const Dictionary prop = StudioPropBuilder::make_model_prop(id, base.capitalize(), p_model_path);
	const String path = StudioPropBuilder::path_for_id(id);
	const Error err = StudioPropBuilder::write_prop(path, prop);
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), path, err));
		return;
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
	refresh(path);
	if (StudioPropBuilder::prop_bounds(prop).size == Vector3()) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s has no meshes to measure, so its collision box is empty. Set a Custom collision size in the blueprint."), p_model_path.get_file()));
	}
}

// ---------------------------------------------------------------------------------------------
// Split GLB into Props.

void StudioPropLibrary::_split_pressed() {
	const Entry *entry = _find_entry(current_path);
	if (!entry || (!entry->glb && !entry->model)) {
		return;
	}
	const String model_path = entry->glb ? entry->path : entry->model_path;
	if (!model_path.is_empty()) {
		split_dialog->open(model_path);
	}
}

void StudioPropLibrary::_split_done(const String &p_last_path, const String &p_status) {
	refresh(p_last_path.is_empty() ? current_path : p_last_path);
	status_label->set_text(p_status);
}

// ---------------------------------------------------------------------------------------------
// Manage / Delete by Source GLB: every blueprint that points at one model file. The model is never touched.

void StudioPropLibrary::_manage_source_pressed() {
	HashMap<String, int> counts;
	for (const Entry &entry : entries) {
		if (entry.model && !entry.model_path.is_empty()) {
			counts[entry.model_path] = counts.has(entry.model_path) ? counts[entry.model_path] + 1 : 1;
		}
	}
	if (counts.is_empty()) {
		status_label->set_text(TTR("No prop uses a 3D model yet."));
		return;
	}
	source_option->clear();
	for (const KeyValue<String, int> &count : counts) {
		source_option->add_item(vformat(TTR("%s  (%d props)"), count.key, count.value));
		source_option->set_item_metadata(source_option->get_item_count() - 1, count.key);
	}
	source_dialog->popup_centered(Size2(520, 120) * EDSCALE);
}

void StudioPropLibrary::_source_chosen() {
	const String source = source_option->get_selected_metadata();
	pending_delete_paths.clear();
	for (const Entry &entry : entries) {
		if (entry.model && entry.model_path == source) {
			pending_delete_paths.push_back(entry.path);
		}
	}
	if (pending_delete_paths.is_empty()) {
		return;
	}
	delete_dialog->set_text(vformat(TTR("Delete %d blueprint(s) made from %s? The files are moved to the system trash; the model file stays in the project. Scenes and maps that place them keep the names as text."), pending_delete_paths.size(), source));
	delete_dialog->popup_centered();
}

HBoxContainer *StudioPropLibrary::_make_vec3_row(const String &p_label, StudioDragNumber **r_spins, double p_min, double p_max, double p_step, bool p_is_scale) {
	HBoxContainer *row = memnew(HBoxContainer);
	Label *label = memnew(Label);
	label->set_text(p_label);
	label->set_custom_minimum_size(Size2(86, 0) * EDSCALE);
	row->add_child(label);
	static const char *AXES[] = { "X", "Y", "Z" };
	for (int axis = 0; axis < 3; axis++) {
		StudioDragNumber *spin = memnew(StudioDragNumber);
		spin->set_min(p_min);
		spin->set_max(p_max);
		spin->set_step(p_step);
		spin->set_prefix(AXES[axis]);
		spin->set_default_value(p_is_scale ? 1.0 : 0.0);
		spin->set_h_size_flags(SIZE_EXPAND_FILL);
		if (p_is_scale) {
			spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioPropLibrary::_scale_changed).bind(axis));
		} else {
			spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioPropLibrary::_blueprint_changed).unbind(1));
		}
		row->add_child(spin);
		r_spins[axis] = spin;
	}
	return row;
}

void StudioPropLibrary::_populate_blueprint(const Dictionary &p_prop) {
	const bool was_updating = updating_blueprint;
	updating_blueprint = true;
	model_path_label->set_text(String(p_prop.get("model_path", "")));
	node_path_edit->set_text(String(p_prop.get("node_path", "")));
	model_name_edit->set_text(String(p_prop.get("name", "")));
	const Array tag_array = p_prop.get("tags", Array());
	PackedStringArray tag_list;
	for (int i = 0; i < tag_array.size(); i++) {
		tag_list.push_back(String(tag_array[i]));
	}
	model_tags_edit->set_text(String(", ").join(tag_list));
	const Array scale = p_prop.get("base_scale", Array());
	for (int axis = 0; axis < 3; axis++) {
		scale_spin[axis]->set_value_no_signal(axis < scale.size() ? double(scale[axis]) : 1.0);
	}
	const int pivot = StudioPropBuilder::get_pivot_presets().find(String(p_prop.get("pivot_preset", "bottom_center")));
	pivot_option->select(MAX(pivot, 0));
	collision_check->set_pressed_no_signal(bool(p_prop.get("has_collision", true)));
	const bool custom = String(p_prop.get("collision_mode", "auto")) == "custom";
	collision_mode_option->select(custom ? 1 : 0);
	const Array size = p_prop.get("collision_size", Array());
	const Array offset = p_prop.get("collision_offset", Array());
	for (int axis = 0; axis < 3; axis++) {
		collision_size_spin[axis]->set_value_no_signal(axis < size.size() ? double(size[axis]) : 1.0);
		collision_offset_spin[axis]->set_value_no_signal(axis < offset.size() ? double(offset[axis]) : 0.0);
	}
	custom_size_row->set_visible(custom);
	custom_offset_row->set_visible(custom);
	tint_button->set_pick_color(Color::html(String(p_prop.get("tint", "#ffffff"))));
	opacity_slider->set_value_no_signal(double(p_prop.get("opacity", 1.0)));
	updating_blueprint = was_updating;
}

void StudioPropLibrary::_blueprint_changed() {
	if (updating_blueprint) {
		return;
	}
	const Entry *entry = _find_entry(current_path);
	if (!entry || !entry->model) {
		return;
	}
	Dictionary prop = StudioPropBuilder::read_prop(entry->path);
	Array scale;
	Array size;
	Array offset;
	for (int axis = 0; axis < 3; axis++) {
		scale.push_back(scale_spin[axis]->get_value());
		size.push_back(collision_size_spin[axis]->get_value());
		offset.push_back(collision_offset_spin[axis]->get_value());
	}
	prop["base_scale"] = scale;
	prop["pivot_preset"] = StudioPropBuilder::get_pivot_presets()[MAX(pivot_option->get_selected(), 0)];
	prop["has_collision"] = collision_check->is_pressed();
	prop["collision_mode"] = collision_mode_option->get_selected() == 1 ? String("custom") : String("auto");
	prop["collision_size"] = size;
	prop["collision_offset"] = offset;
	prop["tint"] = "#" + tint_button->get_pick_color().to_html(false);
	prop["opacity"] = opacity_slider->get_value();
	const String node_path = node_path_edit->get_text().strip_edges();
	if (node_path != String(prop.get("node_path", ""))) {
		// A different piece of the model: measure it again for the stored fallback bounds.
		const AABB bounds = StudioPropBuilder::model_bounds(String(prop.get("model_path", "")), Dictionary(), node_path);
		if (bounds.size != Vector3()) {
			Dictionary box;
			Array box_position;
			Array box_size;
			for (int axis = 0; axis < 3; axis++) {
				box_position.push_back(bounds.position[axis]);
				box_size.push_back(bounds.size[axis]);
			}
			box["position"] = box_position;
			box["size"] = box_size;
			prop["model_aabb"] = box;
		}
	}
	prop["node_path"] = node_path;
	const String path = entry->path;
	const Error err = StudioPropBuilder::write_prop(path, StudioPropBuilder::normalize(prop));
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), path, err));
		return;
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
	updating_blueprint = true; // The widgets already show these values.
	_show_current(false);
	updating_blueprint = false;
}

void StudioPropLibrary::_collision_mode_changed(int p_mode) {
	if (updating_blueprint) {
		return;
	}
	const Entry *entry = _find_entry(current_path);
	if (entry && entry->model && p_mode == 1) {
		// Custom starts from what Auto-Fit measured, so the box doesn't jump.
		Dictionary prop = StudioPropBuilder::read_prop(entry->path);
		prop["collision_mode"] = "auto";
		const AABB box = StudioPropBuilder::model_collision_box(prop);
		for (int axis = 0; axis < 3; axis++) {
			collision_size_spin[axis]->set_value_no_signal(MAX(box.size[axis], real_t(0.01)));
			collision_offset_spin[axis]->set_value_no_signal(box.get_center()[axis]);
		}
	}
	custom_size_row->set_visible(p_mode == 1);
	custom_offset_row->set_visible(p_mode == 1);
	_blueprint_changed();
}

void StudioPropLibrary::_scale_changed(double p_value, int p_axis) {
	if (!updating_blueprint && scale_lock->is_pressed()) {
		for (int axis = 0; axis < 3; axis++) {
			if (axis != p_axis) {
				scale_spin[axis]->set_value_no_signal(p_value);
			}
		}
	}
	_blueprint_changed();
}

void StudioPropLibrary::_name_tags_committed() {
	if (updating_blueprint) {
		return;
	}
	const Entry *entry = _find_entry(current_path);
	if (!entry || !entry->model) {
		return;
	}
	Dictionary prop = StudioPropBuilder::read_prop(entry->path);
	const String name = model_name_edit->get_text().strip_edges();
	const Array stored_array = prop.get("tags", Array());
	PackedStringArray stored_list;
	for (int i = 0; i < stored_array.size(); i++) {
		stored_list.push_back(String(stored_array[i]));
	}
	const String stored_tags = String(", ").join(stored_list);
	if ((name.is_empty() || name == String(prop.get("name", ""))) && model_tags_edit->get_text().strip_edges() == stored_tags) {
		return; // Focus left the field without a change.
	}
	if (!name.is_empty()) {
		prop["name"] = name;
	}
	prop["tags"] = model_tags_edit->get_text(); // normalize() splits and trims a comma list.
	const String path = entry->path;
	if (StudioPropBuilder::write_prop(path, StudioPropBuilder::normalize(prop)) != OK) {
		return;
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
	refresh(path);
}

void StudioPropLibrary::refresh(const String &p_select_path) {
	if (!p_select_path.is_empty()) {
		current_path = p_select_path;
	}
	_refresh_entries();
	_rebuild_tag_buttons();
	if (!current_path.is_empty() && !_find_entry(current_path)) {
		current_path = String();
	}
	_apply_filter();
	_show_current(!p_select_path.is_empty());
}

void StudioPropLibrary::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		refresh();
	}
}

StudioPropLibrary::StudioPropLibrary() {
	// Three FL Studio-style sub-windows (studio_dock_window.h): the Catalog List, the 360 degree Turntable
	// Preview and the Prop Inspector.
	dock_canvas = memnew(StudioDockCanvas);
	dock_canvas->set_page_id("prop_library");
	add_child(dock_canvas);

	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(220, 0) * EDSCALE);
	dock_canvas->add_window("catalog", TTR("Catalog List"), StudioUI::frame(left), Rect2(0, 0, 0.27, 1), Size2(200, 160));
	VBoxContainer *inspector_box = memnew(VBoxContainer);
	dock_canvas->add_window("inspector", TTR("Prop Inspector"), StudioUI::frame(inspector_box), Rect2(0.75, 0, 0.25, 1), Size2(200, 140));
	Label *heading = memnew(Label);
	heading->set_text(TTRC("Prop Library"));
	left->add_child(heading);
	import_button = memnew(Button);
	import_button->set_text(TTRC("Import 3D Model..."));
	import_button->set_tooltip_text(TTRC("Pick a .glb or .gltf. It is copied into res://assets/models (when it is outside the project), imported, measured, and wrapped in a prop blueprint in res://props."));
	import_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropLibrary::_import_pressed));
	left->add_child(import_button);
	split_button = memnew(Button);
	split_button->set_text(TTRC("Split GLB into Props..."));
	split_button->set_tooltip_text(TTRC("Turns the nodes of the selected 3D model into separate props. Each one is a blueprint with a node_path into the same .glb, so the model file is not copied."));
	split_button->set_disabled(true);
	split_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropLibrary::_split_pressed));
	left->add_child(split_button);

	split_dialog = memnew(StudioSplitDialog);
	split_dialog->set_done_callback(callable_mp(this, &StudioPropLibrary::_split_done));
	add_child(split_dialog);
	source_dialog = memnew(ConfirmationDialog);
	source_dialog->set_title(TTRC("Manage / Delete by Source GLB"));
	source_dialog->set_ok_button_text(TTRC("Delete Its Props..."));
	StudioUI::style_delete_button(source_dialog->get_ok_button());
	source_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioPropLibrary::_source_chosen));
	source_option = memnew(OptionButton);
	source_dialog->add_child(source_option);
	add_child(source_dialog);
	Button *source_button = memnew(Button);
	source_button->set_text(TTRC("Manage / Delete by Source GLB..."));
	source_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropLibrary::_manage_source_pressed));
	left->add_child(source_button);

	search_edit = memnew(LineEdit);
	search_edit->set_placeholder(TTRC("Search props"));
	search_edit->set_clear_button_enabled(true);
	search_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioPropLibrary::_apply_filter).unbind(1));
	left->add_child(search_edit);
	tag_box = memnew(HFlowContainer);
	left->add_child(tag_box);
	list = memnew(ItemList);
	list->set_v_size_flags(SIZE_EXPAND_FILL);
	list->set_select_mode(ItemList::SELECT_MULTI); // Ctrl / Shift for bulk Delete.
	list->connect("multi_selected", callable_mp(this, &StudioPropLibrary::_item_multi_selected));
	left->add_child(list);
	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	open_button = memnew(Button);
	open_button->set_text(TTRC("Open in Prop Maker"));
	open_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropLibrary::_open_pressed));
	inspector_box->add_child(open_button);
	HBoxContainer *file_row = memnew(HBoxContainer);
	inspector_box->add_child(file_row);
	duplicate_button = memnew(Button);
	duplicate_button->set_text(TTRC("Duplicate"));
	duplicate_button->set_h_size_flags(SIZE_EXPAND_FILL);
	duplicate_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropLibrary::_duplicate_pressed));
	file_row->add_child(duplicate_button);
	delete_button = memnew(Button);
	delete_button->set_text(TTRC("Delete..."));
	delete_button->set_h_size_flags(SIZE_EXPAND_FILL);
	StudioUI::style_delete_button(delete_button);
	delete_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropLibrary::_delete_pressed));
	file_row->add_child(delete_button);

	// Model Blueprint: the settings of the selected 3D model prop, saved to its .json as they change.
	model_box = memnew(VBoxContainer);
	model_box->set_visible(false);
	inspector_box->add_child(model_box);
	Label *model_heading = memnew(Label);
	model_heading->set_text(TTRC("Model Blueprint"));
	model_box->add_child(model_heading);
	model_path_label = memnew(Label);
	model_path_label->set_autowrap_mode(TextServer::AUTOWRAP_ARBITRARY);
	model_box->add_child(model_path_label);
	node_path_edit = memnew(LineEdit);
	node_path_edit->set_placeholder(TTRC("node_path inside the model (empty: the whole model)"));
	node_path_edit->set_tooltip_text(TTRC("Only this node of the .glb (and its children) is the prop. A path that doesn't exist falls back to the whole model and shows up in the Problem Checker."));
	node_path_edit->connect(SceneStringName(text_submitted), callable_mp(this, &StudioPropLibrary::_blueprint_changed).unbind(1));
	node_path_edit->connect(SceneStringName(focus_exited), callable_mp(this, &StudioPropLibrary::_blueprint_changed));
	model_box->add_child(node_path_edit);
	model_name_edit = memnew(LineEdit);
	model_name_edit->set_placeholder(TTRC("Display Name"));
	model_name_edit->connect(SceneStringName(text_submitted), callable_mp(this, &StudioPropLibrary::_name_tags_committed).unbind(1));
	model_name_edit->connect(SceneStringName(focus_exited), callable_mp(this, &StudioPropLibrary::_name_tags_committed));
	model_box->add_child(model_name_edit);
	model_tags_edit = memnew(LineEdit);
	model_tags_edit->set_placeholder(TTRC("Tags (comma separated)"));
	model_tags_edit->connect(SceneStringName(text_submitted), callable_mp(this, &StudioPropLibrary::_name_tags_committed).unbind(1));
	model_tags_edit->connect(SceneStringName(focus_exited), callable_mp(this, &StudioPropLibrary::_name_tags_committed));
	model_box->add_child(model_tags_edit);
	model_box->add_child(_make_vec3_row(TTR("Base Scale"), scale_spin, 0.01, 1000.0, 0.01, true));
	scale_lock = memnew(CheckBox);
	scale_lock->set_text(TTRC("Uniform scale"));
	scale_lock->set_pressed(true);
	model_box->add_child(scale_lock);
	HBoxContainer *pivot_row = memnew(HBoxContainer);
	model_box->add_child(pivot_row);
	Label *pivot_label = memnew(Label);
	pivot_label->set_text(TTRC("Pivot"));
	pivot_label->set_custom_minimum_size(Size2(86, 0) * EDSCALE);
	pivot_row->add_child(pivot_label);
	pivot_option = memnew(OptionButton);
	pivot_option->set_h_size_flags(SIZE_EXPAND_FILL);
	pivot_option->add_item(TTRC("Bottom-Center"));
	pivot_option->add_item(TTRC("Center"));
	pivot_option->add_item(TTRC("Back-Center"));
	pivot_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioPropLibrary::_blueprint_changed).unbind(1));
	pivot_row->add_child(pivot_option);
	collision_check = memnew(CheckBox);
	collision_check->set_text(TTRC("Collision (walk solid)"));
	collision_check->connect(SceneStringName(toggled), callable_mp(this, &StudioPropLibrary::_blueprint_changed).unbind(1));
	model_box->add_child(collision_check);
	collision_mode_option = memnew(OptionButton);
	collision_mode_option->add_item(TTRC("Auto-Fit to Model"));
	collision_mode_option->add_item(TTRC("Custom Box"));
	collision_mode_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioPropLibrary::_collision_mode_changed));
	model_box->add_child(collision_mode_option);
	custom_size_row = _make_vec3_row(TTR("Box Size (m)"), collision_size_spin, 0.01, 1000.0, 0.01, false);
	model_box->add_child(custom_size_row);
	custom_offset_row = _make_vec3_row(TTR("Box Offset (m)"), collision_offset_spin, -1000.0, 1000.0, 0.01, false);
	model_box->add_child(custom_offset_row);
	HBoxContainer *tint_row = memnew(HBoxContainer);
	model_box->add_child(tint_row);
	Label *tint_label = memnew(Label);
	tint_label->set_text(TTRC("Tint"));
	tint_label->set_custom_minimum_size(Size2(86, 0) * EDSCALE);
	tint_row->add_child(tint_label);
	tint_button = memnew(ColorPickerButton);
	tint_button->set_h_size_flags(SIZE_EXPAND_FILL);
	tint_button->set_edit_alpha(false);
	tint_button->connect("color_changed", callable_mp(this, &StudioPropLibrary::_blueprint_changed).unbind(1));
	tint_row->add_child(tint_button);
	HBoxContainer *opacity_row = memnew(HBoxContainer);
	model_box->add_child(opacity_row);
	Label *opacity_label = memnew(Label);
	opacity_label->set_text(TTRC("Opacity"));
	opacity_label->set_custom_minimum_size(Size2(86, 0) * EDSCALE);
	opacity_row->add_child(opacity_label);
	opacity_slider = memnew(HSlider);
	opacity_slider->set_min(0.0);
	opacity_slider->set_max(1.0);
	opacity_slider->set_step(0.01);
	opacity_slider->set_value_no_signal(1.0);
	opacity_slider->set_h_size_flags(SIZE_EXPAND_FILL);
	opacity_slider->connect(SceneStringName(value_changed), callable_mp(this, &StudioPropLibrary::_blueprint_changed).unbind(1));
	opacity_row->add_child(opacity_slider);

	import_dialog = memnew(EditorFileDialog);
	import_dialog->set_title(TTRC("Import 3D Model"));
	import_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	import_dialog->set_access(FileDialog::ACCESS_FILESYSTEM);
	import_dialog->add_filter("*.glb, *.gltf", TTRC("glTF 3D Models"));
	import_dialog->connect("file_selected", callable_mp(this, &StudioPropLibrary::_import_file_selected));
	add_child(import_dialog);

	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(SIZE_EXPAND_FILL);
	dock_canvas->add_window("turntable", TTR("360° Turntable Preview"), StudioUI::frame(right), Rect2(0.27, 0, 0.48, 1), Size2(240, 200));
	HBoxContainer *toolbar = memnew(HBoxContainer);
	right->add_child(toolbar);
	Ref<ButtonGroup> light_group;
	light_group.instantiate();
	day_button = memnew(Button);
	day_button->set_text(TTRC("Daylight"));
	day_button->set_toggle_mode(true);
	day_button->set_button_group(light_group);
	day_button->set_pressed(true);
	day_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropLibrary::_lighting_pressed).bind(int(StudioPropViewport::LIGHT_DAY)));
	toolbar->add_child(day_button);
	night_button = memnew(Button);
	night_button->set_text(TTRC("Night / Dark"));
	night_button->set_tooltip_text(TTRC("No sun and a dim ambient, so emissive parts glow."));
	night_button->set_toggle_mode(true);
	night_button->set_button_group(light_group);
	night_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropLibrary::_lighting_pressed).bind(int(StudioPropViewport::LIGHT_NIGHT)));
	toolbar->add_child(night_button);
	wireframe_button = memnew(Button);
	wireframe_button->set_text(TTRC("Collision Wireframe"));
	wireframe_button->set_toggle_mode(true);
	wireframe_button->connect(SceneStringName(toggled), callable_mp(this, &StudioPropLibrary::_wireframe_toggled));
	toolbar->add_child(wireframe_button);

	viewport = memnew(StudioPropViewport);
	viewport->set_left_orbit(true);
	right->add_child(viewport);
	info_label = memnew(Label);
	info_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	info_label->set_text(TTRC("Select a prop to preview it. Drag with the left mouse button to turn it, wheel to zoom, right-drag to pan, F to frame."));
	inspector_box->add_child(info_label);
	inspector_box->move_child(info_label, 0);

	delete_dialog = memnew(ConfirmationDialog);
	delete_dialog->set_title(TTRC("Delete Prop"));
	delete_dialog->set_ok_button_text(TTRC("Delete"));
	StudioUI::style_delete_button(delete_dialog->get_ok_button());
	delete_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioPropLibrary::_delete_confirmed));
	add_child(delete_dialog);

	_update_buttons();
}
