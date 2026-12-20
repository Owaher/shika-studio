/**************************************************************************/
/*  studio_scene3d_tree.cpp                                               */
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

// StudioScene3DEditor's two lists: the area browser (files, in browser folders) and the scene hierarchy
// (items, in hierarchy folders) with its drag and drop and right-click menu.

#include "studio_scene3d_editor.h"

#include "editor/plugins/studio_edit_timing.h"

#include "core/io/dir_access.h"
#include "core/input/input.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioAreas, StudioAreaActions.
#include "editor/plugins/studio_folder_tree.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/tree.h"

using namespace StudioScene3D;

static constexpr int TREE_FOLDER = -1; // A hierarchy row's metadata is [type, index], or [TREE_FOLDER, id].
static constexpr const char *DRAG_TYPE = "studio_scene_items";

// ---------------------------------------------------------------------------------------------
// The area browser.

void StudioScene3DEditor::_refresh_scene_list() {
	area_files.clear();
	Array entries;
	const String start_path = StudioAreas::get_start();
	if (DirAccess::dir_exists_absolute(area_folder)) {
		PackedStringArray files = DirAccess::get_files_at(area_folder);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() != "json") {
				continue;
			}
			const String path = area_folder.path_join(file);
			const Dictionary area = StudioAreas::read(path);
			area_files.push_back(path);
			Dictionary entry;
			entry["label"] = file.get_basename();
			entry["key"] = path;
			entry["folder"] = String(area.get("folder", ""));
			entry["created"] = StudioFolders::get_created(area, int64_t(FileAccess::get_modified_time(path)));
			const String title = String(area.get("title", ""));
			String tooltip = title.is_empty() ? path : title + "\n" + path;
			if (area.is_empty()) {
				tooltip = vformat(TTR("%s can't be read."), path);
				entry["color"] = Color(1.0, 0.42, 0.42);
			} else if (!is_3d(area)) {
				tooltip += "\n" + TTR("A 2D file from an earlier version. It still plays, but has no editor.");
				entry["color"] = Color(0.6, 0.6, 0.6);
			}
			if (path == start_path) {
				entry["badge"] = "[Start]";
				tooltip += "\n" + TTR("The starting spawn: New Game and the Play tab begin here.");
			}
			entry["tooltip"] = tooltip;
			entries.push_back(entry);
		}
	}
	area_tree->set_entries(entries);
	_select_loaded_area();
}

void StudioScene3DEditor::_select_loaded_area() {
	area_tree->select_index(loaded_path.is_empty() ? -1 : area_files.find(loaded_path));
}

void StudioScene3DEditor::_scene_list_selected(int p_index) {
	if (p_index < 0 || p_index >= area_files.size()) {
		return;
	}
	const String path = area_files[p_index];
	if (scene_open && path == loaded_path) {
		return;
	}
	const Dictionary area = StudioAreas::read(path);
	if (!area.is_empty() && !is_3d(area)) {
		_set_status(vformat(TTR("%s is a 2D file: it still plays, and can be renamed, duplicated, moved or deleted here, but it has no editor."), path));
		return;
	}
	open_scene(path);
}

PackedStringArray StudioScene3DEditor::_area_paths(const PackedInt32Array &p_indices) const {
	PackedStringArray paths;
	for (int index : p_indices) {
		if (index >= 0 && index < area_files.size()) {
			paths.push_back(area_files[index]);
		}
	}
	return paths;
}

void StudioScene3DEditor::_area_menu_action(int p_id, const PackedInt32Array &p_indices) {
	const PackedStringArray paths = _area_paths(p_indices);
	if (paths.is_empty()) {
		return;
	}
	if (p_id == AREA_SET_START) {
		const String error = StudioAreas::set_start(paths[0]);
		_refresh_scene_list();
		_set_status(error.is_empty() ? vformat(TTR("%s is now the starting spawn."), paths[0]) : error);
	} else if (p_id == AREA_RENAME) {
		area_actions->request_rename(paths[0]);
	} else if (p_id == AREA_DUPLICATE) {
		for (const String &path : paths) {
			area_actions->duplicate(path); // Each copy is reported and listed.
		}
	} else if (p_id == AREA_DELETE) {
		area_actions->request_delete(paths);
	}
}

void StudioScene3DEditor::_area_request(const PackedInt32Array &p_indices, int p_id) {
	_area_menu_action(p_id, p_indices);
}

void StudioScene3DEditor::_area_button_pressed(int p_id) {
	PackedInt32Array indices = area_tree->get_selected_indices();
	if (indices.is_empty() && scene_open && area_files.has(loaded_path)) {
		indices.push_back(area_files.find(loaded_path));
	}
	if (indices.is_empty()) {
		_set_status(TTR("Select a file in the list first."));
		return;
	}
	_area_menu_action(p_id, indices);
}

bool StudioScene3DEditor::_is_area_unsaved(const String &p_path) const {
	return scene_open && dirty && loaded_path == p_path;
}

// Moving writes the "folder" field straight to each file. The open scene gets it in memory too (and in
// its undo history), so its unsaved edits stay unsaved and a later save keeps the folder.
void StudioScene3DEditor::_move_areas(const PackedInt32Array &p_indices, const String &p_folder) {
	PackedStringArray errors;
	int moved = 0;
	for (const String &path : _area_paths(p_indices)) {
		if (scene_open && path == loaded_path) {
			Vector<Dictionary> snapshots = undo_stack;
			snapshots.append_array(redo_stack);
			snapshots.push_back(scene);
			for (int i = 0; i < snapshots.size(); i++) {
				Dictionary snapshot = snapshots[i]; // Shared, so this edits the stored snapshot.
				if (p_folder.is_empty()) {
					snapshot.erase("folder");
				} else {
					snapshot["folder"] = p_folder;
				}
			}
		}
		const String error = StudioAreas::set_folder(path, p_folder);
		if (error.is_empty()) {
			moved++;
		} else {
			errors.push_back(error);
		}
	}
	_refresh_scene_list();
	String status = p_folder.is_empty() ? vformat(TTR("Moved %d file(s) out of their folder."), moved) : vformat(TTR("Moved %d file(s) to %s."), moved, p_folder);
	if (!errors.is_empty()) {
		status += "\n" + String("\n").join(errors);
	}
	_set_status(status);
}

// After Rename (old -> new), Duplicate ("" -> new) or Delete (old -> "").
void StudioScene3DEditor::_area_action_done(const String &p_old_path, const String &p_new_path, const String &p_status) {
	if (!p_old_path.is_empty() && scene_open && p_old_path == loaded_path) {
		if (p_new_path.is_empty()) {
			_close_scene();
		} else {
			_open_file(p_new_path); // Renamed: it had no unsaved edits, so reopen it under its new name.
		}
	} else if (p_old_path.is_empty() && !p_new_path.is_empty() && !dirty && is_3d(StudioAreas::read(p_new_path))) {
		_open_file(p_new_path); // Show the new copy.
	}
	_refresh_scene_list();
	if (!p_status.is_empty()) {
		_set_status(p_status);
	}
}

// ---------------------------------------------------------------------------------------------
// The scene hierarchy.

void StudioScene3DEditor::_rebuild_tree() {
	updating_tree = true;
	item_tree->clear();
	TreeItem *root = item_tree->create_item();
	if (scene_open) {
		if (!selected_folder.is_empty() && find_folder(scene, selected_folder).is_empty()) {
			selected_folder = String(); // Gone with an undo or a delete.
		}
		auto add_group = [&](const String &p_title) {
			TreeItem *group = item_tree->create_item(root);
			group->set_text(0, p_title);
			group->set_selectable(0, false);
			return group;
		};
		auto add_item = [&](TreeItem *p_parent, const String &p_text, SelectionType p_type, int p_index) {
			TreeItem *item = item_tree->create_item(p_parent);
			item->set_text(0, _is_locked(p_type, p_index) ? p_text + "  [Locked]" : p_text);
			Array meta;
			meta.push_back(int(p_type));
			meta.push_back(p_index);
			item->set_metadata(0, meta);
		};
		const Array lights = _array("lights");
		const Array objects = _array("objects");
		// Lights, then objects, of one folder ("" for those in none). Characters and tiles in no folder have
		// their own sections, so p_characters picks characters (1), everything else (0) or both (-1), and
		// p_tiles likewise for tile_3d objects.
		auto add_lights = [&](TreeItem *p_parent, const String &p_folder) {
			for (int i = 0; i < lights.size(); i++) {
				const Dictionary light = lights[i];
				if (String(light.get("folder_id", "")) == p_folder) {
					add_item(p_parent, vformat("%s (%s)", String(light.get("name", "")), String(light.get("type", ""))), SEL_LIGHT, i);
				}
			}
		};
		auto add_objects = [&](TreeItem *p_parent, const String &p_folder, int p_characters, int p_tiles = -1) {
			for (int i = 0; i < objects.size(); i++) {
				const Dictionary object = objects[i];
				const String kind = object.get("kind", "");
				const bool character = kind == "player_spawn" || kind == "npc" || kind == "crowd_zone_3d";
				const bool tile = kind == "tile_3d";
				if (String(object.get("folder_id", "")) == p_folder && (p_characters < 0 || character == (p_characters == 1)) && (p_tiles < 0 || tile == (p_tiles == 1))) {
					add_item(p_parent, vformat("%s (%s)", String(object.get("name", "")), String(object.get("kind", ""))), SEL_OBJECT, i);
				}
			}
		};

		TreeItem *camera_group = add_group(TTR("Camera"));
		add_item(camera_group, TTR("Scene Camera"), SEL_CAMERA, 0);
		const Array markers = _camera().get("markers", Array());
		for (int i = 0; i < markers.size(); i++) {
			add_item(camera_group, vformat(TTR("Marker: %s"), String(Dictionary(markers[i]).get("name", ""))), SEL_MARKER, i);
		}
		add_objects(add_group(TTR("Player & NPCs")), String(), 1);
		const Array folders = _array("folders");
		for (int i = 0; i < folders.size(); i++) {
			const Dictionary folder = folders[i];
			const String id = folder.get("id", "");
			TreeItem *row = item_tree->create_item(root);
			String text = vformat(TTR("Folder: %s"), String(folder.get("name", "")));
			if (folder.get("editor_locked", false).booleanize()) {
				text += "  [Locked]";
			}
			row->set_text(0, text);
			Array meta;
			meta.push_back(TREE_FOLDER);
			meta.push_back(id);
			row->set_metadata(0, meta);
			add_lights(row, id);
			add_objects(row, id, -1);
			row->set_collapsed(folder.get("collapsed", false).booleanize());
		}
		add_lights(add_group(TTR("Lights")), String());
		add_objects(add_group(TTR("Objects")), String(), 0, 0);
		// Placed tiles in no folder: their own section, folded by default so the rest stays easy to find.
		int tile_count = 0;
		for (int i = 0; i < objects.size(); i++) {
			const Dictionary object = objects[i];
			if (String(object.get("kind", "")) == "tile_3d" && String(object.get("folder_id", "")).is_empty()) {
				tile_count++;
			}
		}
		if (tile_count > 0) {
			TreeItem *tiles = add_group(vformat(TTR("Tiles (%d)"), tile_count));
			tiles->set_meta(SNAME("studio_tiles_section"), true);
			add_objects(tiles, String(), 0, 1);
			tiles->set_collapsed(tiles_section_collapsed);
		}
	}
	updating_tree = false;
	_sync_tree_selection();
}

void StudioScene3DEditor::_sync_tree_selection() {
	const StudioEditTiming::Scope timer("_sync_tree_selection");
	updating_tree = true;
	item_tree->deselect_all();
	Vector<TreeItem *> rows;
	TreeItem *anchor = nullptr; // The primary item's row, else the selected folder's.
	for (TreeItem *item = item_tree->get_root(); item; item = item->get_next_in_tree()) {
		const Array meta = item->get_metadata(0);
		if (meta.size() != 2) {
			continue;
		}
		if (int(meta[0]) == TREE_FOLDER) {
			if (String(meta[1]) == selected_folder) {
				rows.push_back(item);
				anchor = anchor ? anchor : item;
			}
		} else if (_is_selected(SelectionType(int(meta[0])), int(meta[1]))) {
			rows.push_back(item);
			if (int(meta[0]) == int(sel_type) && int(meta[1]) == sel_index) {
				anchor = item;
			}
		}
	}
	// set_selected() moves the Tree's own anchor; select() alone would leave a stale one after a rebuild,
	// and the next plain click would extend from it.
	if (anchor) {
		// A tile selected in the viewport opens the folded Tiles section, so its row shows.
		TreeItem *parent = anchor->get_parent();
		if (parent && parent->has_meta(SNAME("studio_tiles_section")) && parent->is_collapsed()) {
			parent->set_collapsed(false);
			tiles_section_collapsed = false;
		}
		item_tree->set_selected(anchor, 0);
	}
	for (TreeItem *item : rows) {
		item->select(0);
	}
	updating_tree = false;
}

// A click without Shift or Ctrl / Cmd selects just the clicked row.
void StudioScene3DEditor::_apply_tree_click() {
	tree_click_pending = false;
	Array meta = tree_click_meta;
	tree_click_meta = Array();
	if (meta.is_empty() && item_tree->get_selected()) {
		meta = item_tree->get_selected()->get_metadata(0); // Clicked a row that was already selected.
	}
	if (meta.size() != 2) {
		return;
	}
	selection.clear();
	selected_folder = String();
	sel_type = SEL_NONE;
	sel_index = -1;
	if (int(meta[0]) == TREE_FOLDER) {
		selected_folder = meta[1];
	} else if (!_item(SelectionType(int(meta[0])), int(meta[1])).is_empty()) {
		sel_type = SelectionType(int(meta[0]));
		sel_index = int(meta[1]);
		selection.push_back(Vector2i(sel_type, sel_index));
	}
	_track_camera_target();
	_sync_tree_selection();
	_fill_fields();
	_update_selection_box();
	if (camera_mode) {
		_apply_camera_mode();
	}
}

// The hierarchy's own clicks (Ctrl / Shift for several). The clicked item becomes the primary one.
void StudioScene3DEditor::_tree_multi_selected(Object *p_item, int p_column, bool p_selected) {
	if (updating_tree) {
		return;
	}
	const Input *keys = Input::get_singleton();
	// A right click keeps the group, so its menu (Group, Duplicate, ...) applies to all of it.
	if (!keys->is_key_pressed(Key::SHIFT) && !keys->is_key_pressed(Key::CTRL) && !keys->is_key_pressed(Key::META) && !keys->is_mouse_button_pressed(MouseButton::RIGHT)) {
		TreeItem *item = Object::cast_to<TreeItem>(p_item);
		if (item && p_selected) {
			tree_click_meta = item->get_metadata(0);
		}
		if (!tree_click_pending) {
			tree_click_pending = true;
			callable_mp(this, &StudioScene3DEditor::_apply_tree_click).call_deferred();
		}
		return;
	}
	Vector<Vector2i> items;
	Vector2i clicked(SEL_NONE, -1);
	String folder;
	for (TreeItem *item = item_tree->get_next_selected(nullptr); item; item = item_tree->get_next_selected(item)) {
		const Array meta = item->get_metadata(0);
		if (meta.size() != 2) {
			continue;
		}
		const bool is_clicked = item == Object::cast_to<TreeItem>(p_item) && p_selected;
		if (int(meta[0]) == TREE_FOLDER) {
			if (is_clicked || folder.is_empty()) {
				folder = meta[1];
			}
			continue;
		}
		const Vector2i entry = Vector2i(int(meta[0]), int(meta[1]));
		if (is_clicked) {
			clicked = entry;
		} else {
			items.push_back(entry);
		}
	}
	if (clicked.x != SEL_NONE) {
		items.push_back(clicked);
	}
	selected_folder = folder;
	selection = items;
	sel_type = items.is_empty() ? SEL_NONE : SelectionType(items[items.size() - 1].x);
	sel_index = items.is_empty() ? -1 : items[items.size() - 1].y;
	_track_camera_target();
	_fill_fields();
	_update_selection_box();
	if (camera_mode) {
		_apply_camera_mode();
	}
}

// Folding is remembered with the next save; on its own it neither dirties the scene nor adds an undo step.
void StudioScene3DEditor::_tree_item_collapsed(Object *p_item) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (updating_tree || !item) {
		return;
	}
	if (item->has_meta(SNAME("studio_tiles_section"))) {
		tiles_section_collapsed = item->is_collapsed();
		return;
	}
	const Array meta = item->get_metadata(0);
	if (meta.size() == 2 && int(meta[0]) == TREE_FOLDER) {
		Dictionary folder = find_folder(scene, meta[1]);
		if (!folder.is_empty()) {
			folder["collapsed"] = item->is_collapsed();
		}
	}
}

// The selected objects and lights that can be changed (the only things folders hold).
Vector<Vector2i> StudioScene3DEditor::_folderable_selection() const {
	Vector<Vector2i> items;
	for (const Vector2i &entry : selection) {
		const SelectionType type = SelectionType(entry.x);
		if ((type == SEL_OBJECT || type == SEL_LIGHT) && !_item(type, entry.y).is_empty() && !_is_locked(type, entry.y)) {
			items.push_back(entry);
		}
	}
	return items;
}

Vector<Vector2i> StudioScene3DEditor::_folder_contents(const String &p_folder_id) const {
	Vector<Vector2i> items;
	const SelectionType types[] = { SEL_LIGHT, SEL_OBJECT };
	for (const SelectionType type : types) {
		const Array list = _array(type == SEL_LIGHT ? "lights" : "objects");
		for (int i = 0; i < list.size(); i++) {
			if (String(Dictionary(list[i]).get("folder_id", "")) == p_folder_id) {
				items.push_back(Vector2i(type, i));
			}
		}
	}
	return items;
}

// Appends a folder named p_name to the scene and returns its ID. The caller pushes undo.
String StudioScene3DEditor::_append_folder(const String &p_name) {
	Array folders = _array("folders");
	String id;
	for (int n = 1;; n++) {
		id = vformat("folder_%d", n);
		if (find_folder(scene, id).is_empty()) {
			break;
		}
	}
	Dictionary folder;
	folder["id"] = id;
	folder["name"] = p_name.is_empty() ? vformat(TTR("Folder %d"), folders.size() + 1) : p_name;
	folder["collapsed"] = false;
	folder["editor_locked"] = false;
	folders.push_back(folder);
	scene["folders"] = folders;
	return id;
}

// Puts p_items into p_folder_id ("" takes them out of any folder).
void StudioScene3DEditor::_assign_folder(const Vector<Vector2i> &p_items, const String &p_folder_id) {
	for (const Vector2i &entry : p_items) {
		Dictionary item = _item(SelectionType(entry.x), entry.y);
		if (p_folder_id.is_empty()) {
			item.erase("folder_id");
		} else {
			item["folder_id"] = p_folder_id;
		}
	}
}

void StudioScene3DEditor::_move_to_folder(const Vector<Vector2i> &p_items, const String &p_folder_id) {
	if (!p_folder_id.is_empty() && find_folder(scene, p_folder_id).get("editor_locked", false).booleanize()) {
		_set_status(TTR("That folder is locked. Unlock it first."));
		return;
	}
	Vector<Vector2i> moving;
	for (const Vector2i &entry : p_items) {
		if (String(_item(SelectionType(entry.x), entry.y).get("folder_id", "")) != p_folder_id) {
			moving.push_back(entry);
		}
	}
	if (moving.is_empty()) {
		return;
	}
	_push_undo();
	_assign_folder(moving, p_folder_id);
	_after_edit(true);
}

void StudioScene3DEditor::_new_folder() {
	if (!scene_open) {
		return;
	}
	_push_undo();
	selected_folder = _append_folder(String());
	selection.clear();
	sel_type = SEL_NONE;
	sel_index = -1;
	_after_edit(true);
	_update_selection_box();
	_rename_pressed();
}

void StudioScene3DEditor::_group_selection() {
	const Vector<Vector2i> items = _folderable_selection();
	if (items.is_empty()) {
		_set_status(TTR("Select unlocked objects or lights to group."));
		return;
	}
	_push_undo();
	selected_folder = _append_folder(String());
	_assign_folder(items, selected_folder);
	selection.clear();
	sel_type = SEL_NONE;
	sel_index = -1;
	_after_edit(true);
	_update_selection_box();
	_rename_pressed();
}

// With a folder selected, dissolves it; otherwise takes the selected items out of their folders.
void StudioScene3DEditor::_ungroup() {
	if (selection.is_empty() && !selected_folder.is_empty()) {
		_delete_folder(selected_folder);
		return;
	}
	Vector<Vector2i> items;
	for (const Vector2i &entry : _folderable_selection()) {
		if (_item(SelectionType(entry.x), entry.y).has("folder_id")) {
			items.push_back(entry);
		}
	}
	_move_to_folder(items, String());
}

// Removes the folder; what it held moves to the top level.
void StudioScene3DEditor::_delete_folder(const String &p_folder_id) {
	const Dictionary folder = find_folder(scene, p_folder_id);
	if (folder.is_empty()) {
		return;
	}
	if (folder.get("editor_locked", false).booleanize()) {
		_set_status(TTR("That folder is locked. Unlock it first."));
		return;
	}
	_push_undo();
	_assign_folder(_folder_contents(p_folder_id), String());
	Array folders = _array("folders");
	for (int i = folders.size() - 1; i >= 0; i--) {
		if (String(Dictionary(folders[i]).get("id", "")) == p_folder_id) {
			folders.remove_at(i);
		}
	}
	selected_folder = String();
	_after_edit(true);
	_set_status(TTR("Removed the folder. Its contents are at the top level now."));
}

// A copy of the folder with copies of everything in it.
void StudioScene3DEditor::_duplicate_folder(const String &p_folder_id) {
	const Dictionary source = find_folder(scene, p_folder_id);
	if (source.is_empty()) {
		return;
	}
	const Vector<Vector2i> contents = _folder_contents(p_folder_id);
	_push_undo();
	const String id = _append_folder(vformat(TTR("%s Copy"), String(source.get("name", ""))));
	Array objects = _array("objects");
	Array lights = _array("lights");
	for (const Vector2i &entry : contents) {
		Dictionary copy = _item(SelectionType(entry.x), entry.y).duplicate(true);
		if (entry.x == SEL_OBJECT && String(copy.get("kind", "")) == "player_spawn") {
			continue; // One player spawn per scene.
		}
		copy["folder_id"] = id;
		copy.erase("editor_locked");
		set_vec3(copy, "position", get_vec3(copy, "position") + Vector3(0.5, 0, 0));
		if (entry.x == SEL_OBJECT) {
			copy["id"] = _unique_object_id();
			if (copy.has("door_id")) {
				copy["door_id"] = ""; // Door IDs are unique across every area.
			}
			objects.push_back(copy);
			scene["objects"] = objects;
		} else {
			lights.push_back(copy);
			scene["lights"] = lights;
		}
	}
	selected_folder = id;
	selection.clear();
	sel_type = SEL_NONE;
	sel_index = -1;
	_after_edit(true);
	_update_selection_box();
}

void StudioScene3DEditor::_set_folder_locked(const String &p_folder_id, bool p_locked) {
	Dictionary folder = find_folder(scene, p_folder_id);
	if (folder.is_empty() || folder.get("editor_locked", false).booleanize() == p_locked) {
		return;
	}
	_push_undo();
	folder = find_folder(scene, p_folder_id);
	folder["editor_locked"] = p_locked;
	_after_lock_edit();
	_set_status(p_locked ? TTR("Locked the folder and everything in it.") : TTR("Unlocked the folder."));
}

void StudioScene3DEditor::_frame_folder(const String &p_folder_id) {
	AABB box;
	bool any = false;
	for (const Vector2i &entry : _folder_contents(p_folder_id)) {
		const AABB item_box = _world_bounds(SelectionType(entry.x), entry.y);
		if (any) {
			box.merge_with(item_box);
		} else {
			box = item_box;
			any = true;
		}
	}
	if (any) {
		viewport->frame_aabb(box);
	} else {
		_set_status(TTR("That folder is empty."));
	}
}

// Renames the selected folder, else the primary item.
void StudioScene3DEditor::_rename_pressed() {
	if (!scene_open) {
		return;
	}
	rename_folder_id = String();
	rename_target = Vector2i(SEL_NONE, -1);
	String current;
	if (selection.is_empty() && !selected_folder.is_empty()) {
		rename_folder_id = selected_folder;
		current = find_folder(scene, selected_folder).get("name", "");
	} else if (sel_type != SEL_NONE && sel_type != SEL_CAMERA && !_is_locked(sel_type, sel_index)) {
		rename_target = Vector2i(sel_type, sel_index);
		current = _selected().get("name", "");
	} else {
		_set_status(TTR("Select a folder or an unlocked item to rename."));
		return;
	}
	rename_edit->set_text(current);
	rename_dialog->popup_centered(Size2(320, 0) * EDSCALE);
	rename_edit->grab_focus();
	rename_edit->select_all();
}

void StudioScene3DEditor::_rename_confirmed() {
	const String name = rename_edit->get_text().strip_edges();
	if (!scene_open || name.is_empty()) {
		return;
	}
	Dictionary target = rename_folder_id.is_empty() ? _item(SelectionType(rename_target.x), rename_target.y) : find_folder(scene, rename_folder_id);
	if (target.is_empty() || String(target.get("name", "")) == name) {
		return;
	}
	_push_undo();
	target["name"] = name;
	_after_edit(true);
}

// ---------------------------------------------------------------------------------------------
// Drag and drop: items onto a folder (or an item in one) join it; anywhere else takes them out.

Variant StudioScene3DEditor::_tree_get_drag_data(const Point2 &p_point) {
	TreeItem *item = item_tree->get_item_at_position(p_point);
	if (!item) {
		return Variant();
	}
	const Array meta = item->get_metadata(0);
	if (meta.size() != 2 || (int(meta[0]) != SEL_OBJECT && int(meta[0]) != SEL_LIGHT)) {
		return Variant();
	}
	const Vector2i grabbed = Vector2i(int(meta[0]), int(meta[1])); // "grabbed(int(meta[0]), ...)" would declare a function.
	Vector<Vector2i> items = _folderable_selection();
	if (!_is_selected(SelectionType(grabbed.x), grabbed.y)) {
		items.clear();
		if (!_is_locked(SelectionType(grabbed.x), grabbed.y)) {
			items.push_back(grabbed);
		}
	}
	if (items.is_empty()) {
		return Variant(); // Locked.
	}
	Array list;
	for (const Vector2i &entry : items) {
		list.push_back(entry);
	}
	Dictionary drag_data;
	drag_data["type"] = DRAG_TYPE;
	drag_data["items"] = list;
	Label *preview = memnew(Label);
	preview->set_text(items.size() == 1 ? item->get_text(0) : vformat(TTR("%d items"), items.size()));
	item_tree->set_drag_preview(preview);
	return drag_data;
}

bool StudioScene3DEditor::_tree_can_drop_data(const Point2 &p_point, const Variant &p_data) const {
	if (!scene_open || p_data.get_type() != Variant::DICTIONARY || String(Dictionary(p_data).get("type", "")) != DRAG_TYPE) {
		return false;
	}
	item_tree->set_drop_mode_flags(Tree::DROP_MODE_ON_ITEM);
	return true;
}

void StudioScene3DEditor::_tree_drop_data(const Point2 &p_point, const Variant &p_data) {
	const bool ours = _tree_can_drop_data(p_point, p_data);
	item_tree->set_drop_mode_flags(Tree::DROP_MODE_DISABLED);
	if (!ours) {
		return;
	}
	String folder;
	if (TreeItem *item = item_tree->get_item_at_position(p_point)) {
		const Array meta = item->get_metadata(0);
		if (meta.size() == 2 && int(meta[0]) == TREE_FOLDER) {
			folder = meta[1];
		} else if (meta.size() == 2) {
			folder = _item(SelectionType(int(meta[0])), int(meta[1])).get("folder_id", "");
		}
	}
	const Array list = Dictionary(p_data).get("items", Array());
	// Deferred: rebuilding the tree here would free rows it is still using.
	callable_mp(this, &StudioScene3DEditor::_apply_drop).call_deferred(list, folder);
}

void StudioScene3DEditor::_apply_drop(const Array &p_items, const String &p_folder_id) {
	Vector<Vector2i> items;
	for (int i = 0; i < p_items.size(); i++) {
		const Vector2i entry = p_items[i];
		if (!_item(SelectionType(entry.x), entry.y).is_empty()) {
			items.push_back(entry);
		}
	}
	_move_to_folder(items, p_folder_id);
}

// ---------------------------------------------------------------------------------------------
// The right-click menu, shared by the viewport and the hierarchy.

void StudioScene3DEditor::_tree_menu_requested(const Vector2 &p_position, int p_button) {
	if (!scene_open || p_button != int(MouseButton::RIGHT)) {
		return;
	}
	has_place_point = false;
	_popup_context_menu(item_tree->get_screen_position() + p_position);
}

void StudioScene3DEditor::_popup_context_menu(const Vector2 &p_screen_position) {
	const bool folder = selection.is_empty() && !selected_folder.is_empty();
	const bool folder_locked = folder && find_folder(scene, selected_folder).get("editor_locked", false).booleanize();
	bool has_items = false; // Anything that can be changed.
	bool has_object = false;
	bool can_lock = folder && !folder_locked;
	bool can_unlock = folder_locked;
	bool can_ungroup = folder && !folder_locked;
	for (const Vector2i &entry : selection) {
		const SelectionType type = SelectionType(entry.x);
		const bool locked = _is_locked(type, entry.y);
		const bool foldered = type == SEL_OBJECT || type == SEL_LIGHT;
		const bool own_lock = foldered && _item(type, entry.y).get("editor_locked", false).booleanize();
		has_items = has_items || (type != SEL_CAMERA && !locked);
		has_object = has_object || (type == SEL_OBJECT && !locked);
		can_lock = can_lock || (foldered && !own_lock);
		can_unlock = can_unlock || own_lock;
		can_ungroup = can_ungroup || (foldered && !locked && _item(type, entry.y).has("folder_id"));
	}
	const bool can_rename = folder || (sel_type != SEL_NONE && sel_type != SEL_CAMERA && !_is_locked(sel_type, sel_index));

	context_menu->clear(false); // Keep the Lights submenu node for reuse.
	_fill_add_items(context_menu);
	context_menu->add_separator();
	context_menu->add_item(TTR("Set Scene Camera from Current View"), MENU_CAMERA_FROM_VIEW);
	context_menu->set_item_disabled(-1, camera_mode);
	context_menu->add_separator();
	context_menu->add_item(TTR("New Folder"), MENU_NEW_FOLDER);
	context_menu->add_item(TTR("Group Selection into Folder"), MENU_GROUP);
	context_menu->set_item_disabled(-1, _folderable_selection().is_empty());
	context_menu->add_item(TTR("Ungroup"), MENU_UNGROUP);
	context_menu->set_item_disabled(-1, !can_ungroup);
	context_menu->add_item(TTR("Rename..."), MENU_RENAME);
	context_menu->set_item_disabled(-1, !can_rename);
	context_menu->add_separator();
	context_menu->add_item(TTR("Focus Camera on Object (G)"), MENU_FOCUS);
	context_menu->set_item_disabled(-1, selection.is_empty() && !folder);
	context_menu->add_item(TTR("Snap to Floor (End)"), MENU_SNAP);
	context_menu->set_item_disabled(-1, !has_object);
	context_menu->add_item(TTR("Duplicate (Ctrl+D)"), MENU_DUPLICATE);
	context_menu->set_item_disabled(-1, !has_items && !folder);
	context_menu->add_item(TTR("Copy (Ctrl+C)"), MENU_COPY);
	context_menu->set_item_disabled(-1, !has_items);
	context_menu->add_item(TTR("Paste (Ctrl+V)"), MENU_PASTE);
	context_menu->set_item_disabled(-1, clipboard.is_empty());
	context_menu->add_item(TTR("Delete"), MENU_DELETE);
	context_menu->set_item_disabled(-1, !has_items && !(folder && !folder_locked));
	context_menu->add_separator();
	context_menu->add_item(TTR("Lock Selection (Ctrl+L)"), MENU_LOCK);
	context_menu->set_item_disabled(-1, !can_lock);
	context_menu->add_item(TTR("Unlock Selection (Ctrl+Shift+L)"), MENU_UNLOCK);
	context_menu->set_item_disabled(-1, !can_unlock);
	context_menu->add_item(TTR("Unlock All"), MENU_UNLOCK_ALL);
	context_menu->set_position(p_screen_position);
	context_menu->reset_size();
	context_menu->popup();
}
