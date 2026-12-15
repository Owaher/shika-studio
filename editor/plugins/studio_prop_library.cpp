#include "studio_prop_library.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_viewport.h"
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
		const int index = list->add_item(entry.glb ? entry.name + " [glb]" : entry.name);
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
	status_label->set_text(entries.is_empty() ? TTR("No props yet. Make one in the Assets tab, or drop a .glb into res://props.") : vformat(TTR("%d of %d prop(s)."), shown, entries.size()));
	_update_buttons();
}

void StudioPropLibrary::_item_selected(int p_index) {
	current_path = list->get_item_metadata(p_index);
	_show_current(true);
	_update_buttons();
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
		info += vformat("  |  " + TTR("%d part(s)"), Array(prop.get("parts", Array())).size());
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
	open_button->set_disabled(!entry || entry->glb);
	open_button->set_tooltip_text(entry && entry->glb ? TTR("glTF models can't be edited in the Prop Maker.") : TTR("Edit this prop in the Assets tab."));
	duplicate_button->set_disabled(!entry);
	delete_button->set_disabled(!entry);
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
	const Entry *entry = _find_entry(current_path);
	if (!entry) {
		return;
	}
	pending_delete_path = entry->path;
	delete_dialog->set_text(vformat(TTR("Delete %s? The file is moved to the system trash. Scenes and maps that place it keep the name as text."), entry->path));
	delete_dialog->popup_centered();
}

void StudioPropLibrary::_delete_confirmed() {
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
	search_edit = memnew(LineEdit);
	search_edit->set_placeholder(TTRC("Search props"));
	search_edit->set_clear_button_enabled(true);
	search_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioPropLibrary::_apply_filter).unbind(1));
	left->add_child(search_edit);
	tag_box = memnew(HFlowContainer);
	left->add_child(tag_box);
	list = memnew(ItemList);
	list->set_v_size_flags(SIZE_EXPAND_FILL);
	list->connect(SceneStringName(item_selected), callable_mp(this, &StudioPropLibrary::_item_selected));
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
