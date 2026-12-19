/**************************************************************************/
/*  studio_folder_tree.cpp                                                */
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

#include "studio_folder_tree.h"

#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/time.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/tree.h"
#include "scene/scene_string_names.h"

static constexpr const char *FOLDERS_PATH = "res://data/studio_folders.json";
static constexpr const char *DRAG_TYPE = "studio_folder_entries";
static const Color DELETE_COLOR = Color(1.0, 0.42, 0.42); // Red, like every Studio Delete.

// ---------------------------------------------------------------------------
// StudioFolders: the folder lists in res://data/studio_folders.json.

static Dictionary _read_folders_file() {
	if (!FileAccess::exists(FOLDERS_PATH)) {
		return Dictionary();
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(FOLDERS_PATH)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return json->get_data();
}

PackedStringArray StudioFolders::load_folders(const String &p_list_key) {
	PackedStringArray result;
	const Dictionary data = _read_folders_file();
	const Variant lists = data.get("lists", Dictionary());
	if (lists.get_type() != Variant::DICTIONARY) {
		return result;
	}
	const Variant list = Dictionary(lists).get(p_list_key, Array());
	if (list.get_type() != Variant::ARRAY) {
		return result;
	}
	const Array names = list;
	for (int i = 0; i < names.size(); i++) {
		const String name = names[i].get_type() == Variant::STRING ? String(names[i]).strip_edges() : String();
		if (!name.is_empty() && !result.has(name)) {
			result.push_back(name);
		}
	}
	return result;
}

void StudioFolders::save_folders(const String &p_list_key, const PackedStringArray &p_folders) {
	if (!DirAccess::dir_exists_absolute(String(FOLDERS_PATH).get_base_dir())) {
		return; // No installment yet; folders then live only in the entries' "folder" fields.
	}
	Dictionary data = _read_folders_file();
	data["schema_version"] = 1;
	const Variant lists_value = data.get("lists", Dictionary());
	Dictionary lists = lists_value.get_type() == Variant::DICTIONARY ? Dictionary(lists_value) : Dictionary();
	Array names;
	for (const String &name : p_folders) {
		names.push_back(name);
	}
	lists[p_list_key] = names;
	data["lists"] = lists;
	Ref<FileAccess> file = FileAccess::open(FOLDERS_PATH, FileAccess::WRITE);
	if (file.is_null()) {
		return;
	}
	file->store_string(JSON::stringify(data, "\t", false) + "\n");
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(FOLDERS_PATH);
	}
}

String StudioFolders::set_file_folder(const String &p_path, const String &p_folder) {
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return vformat(TTR("%s can't be read."), p_path);
	}
	Dictionary data = json->get_data();
	if (p_folder.is_empty()) {
		data.erase("folder");
	} else {
		data["folder"] = p_folder;
	}
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return vformat(TTR("Couldn't write %s (error %d)."), p_path, err);
	}
	file->store_string(JSON::stringify(data, "\t", false) + "\n");
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
	return String();
}

int64_t StudioFolders::get_created(const Dictionary &p_entry, int64_t p_fallback) {
	const Variant value = p_entry.get("created", Variant());
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? int64_t(value) : p_fallback;
}

int64_t StudioFolders::now() {
	return int64_t(Time::get_singleton()->get_unix_time_from_system());
}

// ---------------------------------------------------------------------------
// StudioFolderTree.

namespace {
struct FolderTreeRow {
	String sort_key; // Lowercase label.
	int64_t created = 0;
	int index = 0;
	bool recent = false;

	bool operator<(const FolderTreeRow &p_other) const {
		if (recent && created != p_other.created) {
			return created > p_other.created; // Newest first.
		}
		if (sort_key != p_other.sort_key) {
			return sort_key < p_other.sort_key;
		}
		return index < p_other.index;
	}
};
} // namespace

static String _entry_string(const Dictionary &p_entry, const String &p_key) {
	const Variant value = p_entry.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

String StudioFolderTree::_get_entry_folder(int p_index) const {
	if (p_index < 0 || p_index >= entries.size()) {
		return String();
	}
	return _entry_string(entries[p_index], "folder").strip_edges();
}

String StudioFolderTree::_get_entry_key(int p_index) const {
	if (p_index < 0 || p_index >= entries.size() || entries[p_index].get_type() != Variant::DICTIONARY) {
		return String();
	}
	const String key = _entry_string(entries[p_index], "key");
	return key.is_empty() ? _entry_string(entries[p_index], "label") : key;
}

PackedStringArray StudioFolderTree::_get_keys(const PackedInt32Array &p_indices) const {
	PackedStringArray keys;
	for (int index : p_indices) {
		const String key = _get_entry_key(index);
		if (!key.is_empty() && !keys.has(key)) {
			keys.push_back(key);
		}
	}
	return keys;
}

PackedInt32Array StudioFolderTree::_resolve_keys(const PackedStringArray &p_keys) const {
	PackedInt32Array indices;
	for (int i = 0; i < entries.size(); i++) {
		if (p_keys.has(_get_entry_key(i))) {
			indices.push_back(i);
		}
	}
	return indices;
}

int StudioFolderTree::_get_item_index(const TreeItem *p_item) const {
	if (!p_item) {
		return -1;
	}
	const Variant meta = p_item->get_metadata(0);
	if (meta.get_type() != Variant::INT) {
		return -1;
	}
	const int index = meta;
	return (index >= 0 && index < entries.size()) ? index : -1;
}

TreeItem *StudioFolderTree::_find_entry_item(int p_index) const {
	TreeItem *root = tree->get_root();
	if (!root || p_index < 0) {
		return nullptr;
	}
	for (TreeItem *item = root->get_first_child(); item; item = item->get_next_in_tree()) {
		const Variant meta = item->get_metadata(0);
		if (meta.get_type() == Variant::INT && int(meta) == p_index) {
			return item;
		}
	}
	return nullptr;
}

PackedInt32Array StudioFolderTree::_get_indices_in_folder(const String &p_folder) const {
	PackedInt32Array result;
	for (int i = 0; i < entries.size(); i++) {
		if (_get_entry_folder(i) == p_folder) {
			result.push_back(i);
		}
	}
	return result;
}

void StudioFolderTree::_add_folder_to_list(const String &p_folder) {
	if (!p_folder.is_empty() && !folders.has(p_folder)) {
		folders.push_back(p_folder);
		folders.sort();
	}
}

void StudioFolderTree::_save_folder_list() {
	if (!list_key.is_empty()) {
		StudioFolders::save_folders(list_key, folders);
	}
}

// Folds are editor state, not project data: kept beside the sort choice in the editor's project metadata.
void StudioFolderTree::_load_collapsed() {
	if (!fold_controls || !EditorSettings::get_singleton()) {
		return;
	}
	collapsed.clear();
	const PackedStringArray saved = EditorSettings::get_singleton()->get_project_metadata("studio_collapsed", list_key, PackedStringArray());
	for (const String &folder : saved) {
		collapsed.insert(folder);
	}
}

void StudioFolderTree::_save_collapsed() {
	if (!fold_controls || list_key.is_empty() || !EditorSettings::get_singleton()) {
		return;
	}
	PackedStringArray saved;
	for (const String &folder : collapsed) {
		saved.push_back(folder);
	}
	saved.sort();
	EditorSettings::get_singleton()->set_project_metadata("studio_collapsed", list_key, saved);
}

void StudioFolderTree::_set_all_collapsed(bool p_collapsed) {
	collapsed.clear();
	if (p_collapsed) {
		for (const String &folder : folders) {
			collapsed.insert(folder);
		}
	}
	_save_collapsed();
	// Folded in place, so the selection stays.
	TreeItem *root = tree->get_root();
	updating = true;
	for (TreeItem *item = root ? root->get_first_child() : nullptr; item; item = item->get_next()) {
		if (item->get_metadata(0).get_type() == Variant::STRING) {
			item->set_collapsed(p_collapsed);
			item->set_icon(0, p_collapsed ? folder_icon : folder_open_icon);
		}
	}
	updating = false;
}

void StudioFolderTree::enable_fold_controls() {
	if (fold_controls) {
		return;
	}
	fold_controls = true;
	HBoxContainer *bar = memnew(HBoxContainer);
	expand_all_button = memnew(Button);
	expand_all_button->set_flat(true);
	expand_all_button->set_text(TTRC("Expand All"));
	expand_all_button->connect(SceneStringName(pressed), callable_mp(this, &StudioFolderTree::_set_all_collapsed).bind(false));
	bar->add_child(expand_all_button);
	collapse_all_button = memnew(Button);
	collapse_all_button->set_flat(true);
	collapse_all_button->set_text(TTRC("Collapse All"));
	collapse_all_button->connect(SceneStringName(pressed), callable_mp(this, &StudioFolderTree::_set_all_collapsed).bind(true));
	bar->add_child(collapse_all_button);
	add_child(bar);
	move_child(bar, 1); // Under + New Folder and the sort toggle.
}

void StudioFolderTree::set_list_key(const String &p_list_key) {
	if (list_key != p_list_key) {
		clipboard_keys.clear(); // Another list (the Database's registries share one tree).
	}
	list_key = p_list_key;
	_load_collapsed();
	folders = StudioFolders::load_folders(list_key);
	folders.sort();
	if (EditorSettings::get_singleton()) {
		sort_mode = SortMode(int(EditorSettings::get_singleton()->get_project_metadata("studio_sort", list_key, SORT_ALPHABETICAL)));
	}
	_update_sort_button();
	_rebuild();
}

void StudioFolderTree::set_entries(const Array &p_entries) {
	entries = p_entries;
	emitted_index = -1;
	for (int i = 0; i < entries.size(); i++) {
		_add_folder_to_list(_get_entry_folder(i)); // A folder named in a file is shown even if it isn't stored.
	}
	_rebuild();
}

void StudioFolderTree::_rebuild() {
	updating = true;
	tree->clear();
	TreeItem *root = tree->create_item();

	HashMap<String, TreeItem *> folder_items;
	for (const String &folder : folders) {
		TreeItem *item = tree->create_item(root);
		item->set_text(0, vformat("%s  (%d)", folder, _get_indices_in_folder(folder).size()));
		item->set_metadata(0, folder);
		item->set_icon(0, collapsed.has(folder) ? folder_icon : folder_open_icon);
		item->set_tooltip_text(0, TTR("Folder. Drag entries here to move them; right-click to rename or delete it."));
		item->set_collapsed(collapsed.has(folder));
		folder_items[folder] = item;
	}

	Vector<FolderTreeRow> rows;
	for (int i = 0; i < entries.size(); i++) {
		FolderTreeRow row;
		row.sort_key = _entry_string(entries[i], "label").to_lower();
		row.created = StudioFolders::get_created(entries[i], 0);
		row.index = i;
		row.recent = sort_mode == SORT_RECENT;
		rows.push_back(row);
	}
	rows.sort();

	for (const FolderTreeRow &row : rows) {
		const Dictionary entry = entries[row.index];
		const String folder = _get_entry_folder(row.index);
		TreeItem *parent = folder_items.has(folder) ? folder_items[folder] : root;
		TreeItem *item = tree->create_item(parent);
		const String badge = _entry_string(entry, "badge"); // Such as [Start]; names and sorting ignore it.
		item->set_text(0, badge.is_empty() ? _entry_string(entry, "label") : _entry_string(entry, "label") + "  " + badge);
		item->set_metadata(0, row.index);
		const String tooltip = _entry_string(entry, "tooltip");
		if (!tooltip.is_empty()) {
			item->set_tooltip_text(0, tooltip);
		}
		const bool has_color = entry.get("color", Variant()).get_type() == Variant::COLOR;
		Color color = has_color ? Color(entry["color"]) : get_theme_color(SceneStringName(font_color), SNAME("Tree"));
		const bool is_cut = clipboard_keys.has(_get_entry_key(row.index));
		if (is_cut) {
			color.a *= 0.45; // Cut, waiting for Paste.
			item->set_tooltip_text(0, TTR("Cut: right-click a folder (or empty space) and choose Paste, or press Ctrl+V."));
		}
		if (has_color || is_cut) {
			item->set_custom_color(0, color);
		}
	}
	updating = false;
}

void StudioFolderTree::select_index(int p_index) {
	tree->deselect_all();
	emitted_index = p_index;
	if (p_index < 0) {
		return;
	}
	TreeItem *item = _find_entry_item(p_index);
	if (!item) {
		return;
	}
	TreeItem *parent = item->get_parent();
	if (parent && parent != tree->get_root() && parent->is_collapsed()) {
		collapsed.erase(String(parent->get_metadata(0)));
		_save_collapsed();
		updating = true;
		parent->set_collapsed(false);
		parent->set_icon(0, folder_open_icon);
		updating = false;
	}
	updating = true; // select() emits multi_selected; this selection isn't the user's.
	item->select(0);
	updating = false;
	tree->scroll_to_item(item);
}

void StudioFolderTree::set_entry_label(int p_index, const String &p_label) {
	if (p_index < 0 || p_index >= entries.size() || entries[p_index].get_type() != Variant::DICTIONARY) {
		return;
	}
	Dictionary entry = entries[p_index]; // Shared, so this edits entries.
	entry["label"] = p_label;
	TreeItem *item = _find_entry_item(p_index);
	if (item) {
		const String badge = _entry_string(entry, "badge");
		item->set_text(0, badge.is_empty() ? p_label : p_label + "  " + badge);
	}
}

PackedInt32Array StudioFolderTree::get_selected_indices() const {
	PackedInt32Array result;
	if (!tree->get_root()) {
		return result;
	}
	for (TreeItem *item = tree->get_next_selected(nullptr); item; item = tree->get_next_selected(item)) {
		const int index = _get_item_index(item);
		if (index >= 0) {
			result.push_back(index);
		}
	}
	return result;
}

void StudioFolderTree::add_menu_item(int p_id, const String &p_text, const StringName &p_icon, bool p_destructive, bool p_single_only) {
	ExtraItem extra;
	extra.id = p_id;
	extra.text = p_text;
	extra.icon = p_icon;
	extra.destructive = p_destructive;
	extra.single_only = p_single_only;
	extra_items.push_back(extra);
}

// ---------------------------------------------------------------------------
// Sorting.

void StudioFolderTree::_update_sort_button() {
	if (sort_mode == SORT_RECENT) {
		sort_button->set_text(TTR("Recent"));
		sort_button->set_tooltip_text(TTR("Sorted by Most Recent Created (newest first). Click for A -> Z."));
	} else {
		sort_button->set_text(TTR("A -> Z"));
		sort_button->set_tooltip_text(TTR("Sorted Alphabetically (A -> Z). Click for Most Recent Created."));
	}
}

void StudioFolderTree::_sort_pressed() {
	sort_mode = sort_mode == SORT_RECENT ? SORT_ALPHABETICAL : SORT_RECENT;
	if (EditorSettings::get_singleton() && !list_key.is_empty()) {
		EditorSettings::get_singleton()->set_project_metadata("studio_sort", list_key, int(sort_mode));
	}
	_update_sort_button();
	_rebuild_keeping_selection();
}

void StudioFolderTree::_rebuild_keeping_selection() {
	const PackedInt32Array selected = get_selected_indices();
	_rebuild();
	updating = true;
	for (int index : selected) {
		TreeItem *item = _find_entry_item(index);
		if (item) {
			item->select(0);
		}
	}
	updating = false;
}

// ---------------------------------------------------------------------------
// Selection and activation.

void StudioFolderTree::_multi_selected(TreeItem *p_item, int p_column, bool p_selected) {
	if (updating || selection_pending) {
		return;
	}
	selection_pending = true;
	callable_mp(this, &StudioFolderTree::_emit_selection).call_deferred();
}

// After a click settles: one selected entry opens it. Several (Ctrl / Shift) only select.
void StudioFolderTree::_emit_selection() {
	selection_pending = false;
	if (!is_inside_tree()) {
		return; // The tab was closed or switched away before the click settled.
	}
	const PackedInt32Array selected = get_selected_indices();
	if (selected.size() == 1 && selected[0] != emitted_index) {
		emitted_index = selected[0];
		emit_signal(SNAME("entry_selected"), emitted_index);
	}
}

void StudioFolderTree::_item_activated() {
	TreeItem *item = tree->get_selected();
	if (!item) {
		return;
	}
	const int index = _get_item_index(item);
	if (index >= 0) {
		callable_mp(this, &StudioFolderTree::_emit_activated).call_deferred(_get_entry_key(index));
	} else if (item->get_metadata(0).get_type() == Variant::STRING) {
		item->set_collapsed(!item->is_collapsed()); // Double-clicking a folder folds or unfolds it.
	}
}

void StudioFolderTree::_emit_activated(const String &p_key) {
	const PackedInt32Array indices = _resolve_keys(PackedStringArray({ p_key }));
	if (!indices.is_empty()) {
		emit_signal(SNAME("entry_activated"), indices[0]);
	}
}

void StudioFolderTree::_emit_move(const PackedStringArray &p_keys, const String &p_folder) {
	const PackedInt32Array indices = _resolve_keys(p_keys);
	if (!indices.is_empty()) {
		emit_signal(SNAME("move_requested"), indices, p_folder);
	}
}

void StudioFolderTree::_item_collapsed(TreeItem *p_item) {
	if (updating || !p_item) {
		return;
	}
	const Variant meta = p_item->get_metadata(0);
	if (meta.get_type() != Variant::STRING) {
		return;
	}
	if (p_item->is_collapsed()) {
		collapsed.insert(String(meta));
	} else {
		collapsed.erase(String(meta));
	}
	_save_collapsed();
	p_item->set_icon(0, p_item->is_collapsed() ? folder_icon : folder_open_icon);
}

// ---------------------------------------------------------------------------
// Right-click menu.

void StudioFolderTree::_item_mouse_selected(const Vector2 &p_position, MouseButton p_button) {
	if (p_button == MouseButton::RIGHT && tree->get_root()) {
		_popup_menu(p_position);
	}
}

void StudioFolderTree::_empty_clicked(const Vector2 &p_position, MouseButton p_button) {
	tree->deselect_all();
	if (p_button == MouseButton::RIGHT && tree->get_root()) {
		_popup_menu(p_position);
	}
}

void StudioFolderTree::_popup_menu(const Vector2 &p_position) {
	if (!menu || !move_menu || !is_inside_tree()) {
		return;
	}
	if (menu->is_visible()) {
		menu->hide();
	}
	// Keep move_menu: PopupMenu::clear() frees submenus by default, which left move_menu dangling.
	menu->clear(false);
	move_menu->clear(false);
	menu_keys.clear();
	menu_folder = String();
	// Nothing from the TreeItem is kept past this call: entries are kept by key and folders by name.
	TreeItem *item = tree->get_item_at_position(p_position);
	const int clicked = _get_item_index(item);
	const Variant meta = item ? item->get_metadata(0) : Variant();

	if (clicked >= 0) {
		PackedInt32Array menu_indices = get_selected_indices();
		if (!menu_indices.has(clicked)) {
			menu_indices.clear();
			menu_indices.push_back(clicked);
		}
		menu_keys = _get_keys(menu_indices);
		for (const ExtraItem &extra : extra_items) {
			if (extra.icon != StringName()) {
				menu->add_icon_item(get_editor_theme_icon(extra.icon), extra.text, extra.id);
			} else {
				menu->add_item(extra.text, extra.id);
			}
			if (extra.destructive) {
				menu->set_item_icon_modulate(-1, DELETE_COLOR);
			}
			menu->set_item_disabled(-1, extra.single_only && menu_indices.size() > 1);
		}
		const String count_suffix = menu_indices.size() > 1 ? vformat(" (%d)", menu_indices.size()) : String();
		if (has_connections(SNAME("duplicate_requested"))) {
			menu->add_icon_item(get_editor_theme_icon(SNAME("Duplicate")), TTR("Duplicate") + count_suffix, MENU_DUPLICATE);
		}
		menu->add_icon_item(get_editor_theme_icon(SNAME("ActionCut")), TTR("Cut") + count_suffix, MENU_CUT);
		if (!_resolve_keys(clipboard_keys).is_empty()) {
			const String folder = _get_entry_folder(clicked);
			menu->add_icon_item(get_editor_theme_icon(SNAME("ActionPaste")), folder.is_empty() ? TTR("Paste Here (No Folder)") : vformat(TTR("Paste Into \"%s\""), folder), MENU_PASTE);
			menu_folder = folder;
		}
		if (has_connections(SNAME("delete_requested"))) {
			menu->add_icon_item(get_editor_theme_icon(SNAME("Remove")), TTR("Delete...") + count_suffix, MENU_DELETE);
			menu->set_item_icon_modulate(-1, DELETE_COLOR);
		}
		menu->add_separator();
		bool all_root = true;
		for (int index : menu_indices) {
			all_root = all_root && _get_entry_folder(index).is_empty();
		}
		move_menu->add_item(TTR("(No Folder)"), MENU_MOVE_ROOT);
		move_menu->set_item_disabled(-1, all_root);
		for (int i = 0; i < folders.size(); i++) {
			move_menu->add_icon_item(folder_icon, folders[i], MENU_MOVE_ROOT + 1 + i);
		}
		move_menu->add_separator();
		move_menu->add_icon_item(get_editor_theme_icon(SNAME("FolderCreate")), TTR("New Folder..."), MENU_MOVE_NEW);
		if (move_menu->get_parent() != menu) {
			return; // Shouldn't happen; never hand the menu a submenu it doesn't own.
		}
		menu->add_submenu_node_item(menu_indices.size() > 1 ? vformat(TTR("Move %d Entries to Folder"), menu_indices.size()) : TTR("Move to Folder"), move_menu);
	} else if (item && meta.get_type() == Variant::STRING) {
		menu_folder = String(meta);
		if (!_resolve_keys(clipboard_keys).is_empty()) {
			menu->add_icon_item(get_editor_theme_icon(SNAME("ActionPaste")), vformat(TTR("Paste Into \"%s\""), menu_folder), MENU_PASTE);
			menu->add_separator();
		}
		menu->add_icon_item(get_editor_theme_icon(SNAME("Rename")), TTR("Rename Folder..."), MENU_RENAME_FOLDER);
		menu->add_icon_item(get_editor_theme_icon(SNAME("Remove")), TTR("Delete Folder..."), MENU_DELETE_FOLDER);
		menu->set_item_icon_modulate(-1, DELETE_COLOR);
		menu->add_separator();
		menu->add_icon_item(get_editor_theme_icon(SNAME("FolderCreate")), TTR("New Folder..."), MENU_NEW_FOLDER);
	} else {
		if (!_resolve_keys(clipboard_keys).is_empty()) {
			menu->add_icon_item(get_editor_theme_icon(SNAME("ActionPaste")), TTR("Paste Here (No Folder)"), MENU_PASTE);
			menu->add_separator();
		}
		menu->add_icon_item(get_editor_theme_icon(SNAME("FolderCreate")), TTR("New Folder..."), MENU_NEW_FOLDER);
	}
	menu->set_position(tree->get_screen_position() + p_position);
	menu->reset_size();
	menu->popup();
}

void StudioFolderTree::_menu_id_pressed(int p_id) {
	switch (p_id) {
		case MENU_NEW_FOLDER:
			pending_move.clear();
			_popup_name_dialog(String());
			break;
		case MENU_RENAME_FOLDER:
			if (folders.has(menu_folder)) {
				_popup_name_dialog(menu_folder);
			}
			break;
		case MENU_DELETE_FOLDER: {
			if (!folders.has(menu_folder)) {
				break; // The folder went away while the menu was open.
			}
			deleting_folder = menu_folder;
			const int count = _get_indices_in_folder(deleting_folder).size();
			delete_folder_dialog->set_text(count > 0 ? vformat(TTR("Delete the folder \"%s\"?\nIts %d entries move back to the top level; nothing is deleted from disk."), deleting_folder, count) : vformat(TTR("Delete the empty folder \"%s\"?"), deleting_folder));
			delete_folder_dialog->popup_centered();
		} break;
		case MENU_DUPLICATE:
			_emit_duplicate(menu_keys);
			break;
		case MENU_CUT:
			_cut(menu_keys);
			break;
		case MENU_PASTE:
			_paste(menu_folder);
			break;
		case MENU_DELETE:
			_request_delete(menu_keys);
			break;
		default: {
			const PackedInt32Array indices = _resolve_keys(menu_keys);
			if (!indices.is_empty()) {
				emit_signal(SNAME("menu_action"), p_id, indices);
			}
		} break;
	}
}

void StudioFolderTree::_move_menu_id_pressed(int p_id) {
	if (p_id == MENU_MOVE_NEW) {
		pending_move = menu_keys;
		_popup_name_dialog(String());
		return;
	}
	if (p_id != MENU_MOVE_ROOT && (p_id <= MENU_MOVE_ROOT || p_id - MENU_MOVE_ROOT - 1 >= folders.size())) {
		return; // A folder that no longer exists.
	}
	const int folder_index = p_id - MENU_MOVE_ROOT - 1;
	const String folder = folder_index >= 0 ? folders[folder_index] : String();
	_emit_move(menu_keys, folder);
}

// ---------------------------------------------------------------------------
// Duplicate, Cut, Paste and Delete.

void StudioFolderTree::set_delete_confirmation(bool p_confirm, const String &p_note) {
	delete_confirmation = p_confirm;
	delete_note = p_note;
}

void StudioFolderTree::_emit_duplicate(const PackedStringArray &p_keys) {
	const PackedInt32Array indices = _resolve_keys(p_keys);
	if (!indices.is_empty()) {
		emit_signal(SNAME("duplicate_requested"), indices);
	}
}

void StudioFolderTree::_cut(const PackedStringArray &p_keys) {
	clipboard_keys = p_keys;
	_rebuild_keeping_selection();
}

void StudioFolderTree::_paste(const String &p_folder) {
	const PackedStringArray keys = clipboard_keys;
	clipboard_keys.clear();
	if (!p_folder.is_empty() && !folders.has(p_folder)) {
		_rebuild_keeping_selection();
		return; // The folder went away.
	}
	PackedStringArray to_move;
	for (int index : _resolve_keys(keys)) {
		if (_get_entry_folder(index) != p_folder) {
			to_move.push_back(_get_entry_key(index));
		}
	}
	if (to_move.is_empty()) {
		_rebuild_keeping_selection(); // Undim the cut entries.
		return;
	}
	_emit_move(to_move, p_folder); // The owner rebuilds the list.
}

void StudioFolderTree::_request_delete(const PackedStringArray &p_keys) {
	const PackedInt32Array indices = _resolve_keys(p_keys);
	if (indices.is_empty() || !has_connections(SNAME("delete_requested"))) {
		return;
	}
	if (!delete_confirmation) {
		emit_signal(SNAME("delete_requested"), indices);
		return;
	}
	delete_keys = p_keys;
	PackedStringArray labels;
	for (int i = 0; i < indices.size() && i < 8; i++) {
		labels.push_back(_entry_string(entries[indices[i]], "label"));
	}
	if (indices.size() > 8) {
		labels.push_back("...");
	}
	String text = indices.size() == 1 ? vformat(TTR("Delete \"%s\"?"), labels[0]) : vformat(TTR("Delete these %d entries?\n%s"), indices.size(), String("\n").join(labels));
	if (!delete_note.is_empty()) {
		text += "\n\n" + delete_note;
	}
	delete_entries_dialog->set_text(text);
	delete_entries_dialog->popup_centered();
}

void StudioFolderTree::_delete_entries_confirmed() {
	const PackedInt32Array indices = _resolve_keys(delete_keys);
	delete_keys.clear();
	if (!indices.is_empty()) {
		emit_signal(SNAME("delete_requested"), indices);
	}
}

String StudioFolderTree::_get_target_folder() const {
	TreeItem *item = tree->get_root() ? tree->get_selected() : nullptr;
	if (!item) {
		return String();
	}
	const Variant meta = item->get_metadata(0);
	if (meta.get_type() == Variant::STRING) {
		return meta;
	}
	const int index = _get_item_index(item);
	return index >= 0 ? _get_entry_folder(index) : String();
}

// Ctrl+X cuts the selected entries, Ctrl+V pastes them into the selected folder (or the selected entry's
// folder), Ctrl+D duplicates and Delete deletes. Each is deferred out of the Tree's input handling.
void StudioFolderTree::_tree_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo() || key->is_shift_pressed() || key->is_alt_pressed()) {
		return;
	}
	const bool command = key->is_command_or_control_pressed();
	const PackedStringArray selected = _get_keys(get_selected_indices());
	if (command && key->get_keycode() == Key::X && !selected.is_empty()) {
		callable_mp(this, &StudioFolderTree::_cut).call_deferred(selected);
	} else if (command && key->get_keycode() == Key::V && !clipboard_keys.is_empty()) {
		callable_mp(this, &StudioFolderTree::_paste).call_deferred(_get_target_folder());
	} else if (command && key->get_keycode() == Key::D && !selected.is_empty() && has_connections(SNAME("duplicate_requested"))) {
		callable_mp(this, &StudioFolderTree::_emit_duplicate).call_deferred(selected);
	} else if (!command && key->get_keycode() == Key::KEY_DELETE && !selected.is_empty() && has_connections(SNAME("delete_requested"))) {
		callable_mp(this, &StudioFolderTree::_request_delete).call_deferred(selected);
	} else {
		return;
	}
	tree->accept_event();
}

// ---------------------------------------------------------------------------
// New Folder, Rename Folder and Delete Folder.

void StudioFolderTree::_popup_name_dialog(const String &p_renaming) {
	renaming_folder = p_renaming;
	name_dialog->set_title(p_renaming.is_empty() ? TTR("New Folder") : TTR("Rename Folder"));
	name_dialog->set_ok_button_text(p_renaming.is_empty() ? TTR("Create") : TTR("Rename"));
	name_edit->set_text(p_renaming.is_empty() ? TTR("New Folder") : p_renaming);
	_name_text_changed(name_edit->get_text());
	name_dialog->popup_centered(Size2(320, 0) * EDSCALE);
	name_edit->grab_focus();
	name_edit->select_all();
}

String StudioFolderTree::_check_folder_name(const String &p_name) const {
	const String name = p_name.strip_edges();
	if (name.is_empty()) {
		return TTR("Type a folder name.");
	}
	if (name.contains_char('/') || name.contains_char('\\')) {
		return TTR("Folders can't be nested, so a name can't contain / or \\.");
	}
	for (const String &folder : folders) {
		if (folder.nocasecmp_to(name) == 0 && folder != renaming_folder) {
			return vformat(TTR("There's already a folder named \"%s\"."), folder);
		}
	}
	return String();
}

void StudioFolderTree::_name_text_changed(const String &p_text) {
	const String problem = _check_folder_name(p_text);
	name_error->set_text(problem);
	name_error->set_visible(!problem.is_empty());
	name_dialog->get_ok_button()->set_disabled(!problem.is_empty());
}

void StudioFolderTree::_name_confirmed() {
	const String name = name_edit->get_text().strip_edges();
	if (!_check_folder_name(name).is_empty()) {
		return;
	}
	if (renaming_folder.is_empty()) {
		_add_folder_to_list(name);
		_save_folder_list();
		_rebuild();
		const PackedStringArray to_move = pending_move;
		pending_move.clear();
		_emit_move(to_move, name);
		return;
	}
	if (name == renaming_folder) {
		return;
	}
	const String old_name = renaming_folder;
	const PackedInt32Array to_move = _get_indices_in_folder(old_name);
	folders.erase(old_name);
	_add_folder_to_list(name);
	if (collapsed.has(old_name)) {
		collapsed.erase(old_name);
		collapsed.insert(name);
		_save_collapsed();
	}
	_save_folder_list();
	if (!to_move.is_empty()) {
		emit_signal(SNAME("move_requested"), to_move, name); // The owner calls set_entries(), which rebuilds.
	}
	if (_get_indices_in_folder(old_name).is_empty()) {
		folders.erase(old_name); // Every entry moved, so the old name is gone for good.
		_save_folder_list();
	}
	_rebuild();
}

void StudioFolderTree::_delete_folder_confirmed() {
	const String folder = deleting_folder;
	deleting_folder = String();
	const PackedInt32Array to_move = _get_indices_in_folder(folder);
	folders.erase(folder);
	collapsed.erase(folder);
	_save_collapsed();
	_save_folder_list();
	if (!to_move.is_empty()) {
		emit_signal(SNAME("move_requested"), to_move, String());
	}
	if (_get_indices_in_folder(folder).is_empty()) {
		folders.erase(folder);
	}
	_rebuild();
}

// ---------------------------------------------------------------------------
// Drag and drop: entries (one, or every selected one) onto a folder row.

Variant StudioFolderTree::_get_drag_data_fw(const Point2 &p_point, Control *p_from) {
	const int clicked = _get_item_index(tree->get_item_at_position(p_point));
	if (clicked < 0) {
		return Variant();
	}
	PackedInt32Array indices = get_selected_indices();
	if (!indices.has(clicked)) {
		indices.clear();
		indices.push_back(clicked);
	}
	Dictionary data;
	data["type"] = DRAG_TYPE;
	data["list"] = list_key;
	data["keys"] = _get_keys(indices);

	Label *preview = memnew(Label);
	preview->set_text(indices.size() > 1 ? vformat(TTR("%d entries"), indices.size()) : _entry_string(entries[clicked], "label"));
	tree->set_drag_preview(preview);
	return data;
}

bool StudioFolderTree::_can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const {
	if (p_data.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary data = p_data;
	if (String(data.get("type", String())) != DRAG_TYPE || String(data.get("list", String())) != list_key) {
		return false;
	}
	tree->set_drop_mode_flags(Tree::DROP_MODE_ON_ITEM);
	return true;
}

// The folder a drop lands in: a folder row, the folder of the entry under the mouse, or the top level.
String StudioFolderTree::_get_drop_folder(const Point2 &p_point) const {
	TreeItem *item = tree->get_item_at_position(p_point);
	if (!item) {
		return String();
	}
	const Variant meta = item->get_metadata(0);
	if (meta.get_type() == Variant::STRING) {
		return String(meta);
	}
	return meta.get_type() == Variant::INT ? _get_entry_folder(int(meta)) : String();
}

void StudioFolderTree::_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) {
	tree->set_drop_mode_flags(Tree::DROP_MODE_DISABLED);
	const Dictionary data = p_data;
	const String folder = _get_drop_folder(p_point);
	const PackedInt32Array indices = _resolve_keys(data.get("keys", PackedStringArray()));
	PackedInt32Array to_move;
	for (int index : indices) {
		if (_get_entry_folder(index) != folder) {
			to_move.push_back(index);
		}
	}
	if (!to_move.is_empty()) {
		// Deferred: the owner rebuilds the list, which must wait until the Tree finishes the drop.
		callable_mp(this, &StudioFolderTree::_emit_move).call_deferred(_get_keys(to_move), folder);
	}
}

// ---------------------------------------------------------------------------

void StudioFolderTree::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			folder_icon = get_editor_theme_icon(SNAME("Folder"));
			folder_open_icon = get_editor_theme_icon(SNAME("FolderBrowse"));
			sort_button->set_button_icon(get_editor_theme_icon(SNAME("Sort")));
			new_folder_button->set_button_icon(get_editor_theme_icon(SNAME("FolderCreate")));
			_rebuild();
		} break;
		case NOTIFICATION_DRAG_END: {
			tree->set_drop_mode_flags(Tree::DROP_MODE_DISABLED);
		} break;
	}
}

void StudioFolderTree::_bind_methods() {
	ADD_SIGNAL(MethodInfo("entry_selected", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("entry_activated", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("move_requested", PropertyInfo(Variant::PACKED_INT32_ARRAY, "indices"), PropertyInfo(Variant::STRING, "folder")));
	ADD_SIGNAL(MethodInfo("menu_action", PropertyInfo(Variant::INT, "id"), PropertyInfo(Variant::PACKED_INT32_ARRAY, "indices")));
	ADD_SIGNAL(MethodInfo("duplicate_requested", PropertyInfo(Variant::PACKED_INT32_ARRAY, "indices")));
	ADD_SIGNAL(MethodInfo("delete_requested", PropertyInfo(Variant::PACKED_INT32_ARRAY, "indices")));
}

StudioFolderTree::StudioFolderTree() {
	HBoxContainer *bar = memnew(HBoxContainer);
	add_child(bar);

	new_folder_button = memnew(Button);
	new_folder_button->set_text(TTRC("+ New Folder"));
	new_folder_button->set_tooltip_text(TTRC("Add a folder to this list. Drag entries onto it, or right-click them and use Move to Folder."));
	new_folder_button->connect(SceneStringName(pressed), callable_mp(this, &StudioFolderTree::_menu_id_pressed).bind(int(MENU_NEW_FOLDER)));
	bar->add_child(new_folder_button);

	Control *spacer = memnew(Control);
	spacer->set_h_size_flags(SIZE_EXPAND_FILL);
	bar->add_child(spacer);

	sort_button = memnew(Button);
	sort_button->set_flat(true);
	sort_button->connect(SceneStringName(pressed), callable_mp(this, &StudioFolderTree::_sort_pressed));
	bar->add_child(sort_button);
	_update_sort_button();

	tree = memnew(Tree);
	tree->set_hide_root(true);
	tree->set_select_mode(Tree::SELECT_MULTI);
	tree->set_allow_rmb_select(true);
	tree->set_v_size_flags(SIZE_EXPAND_FILL);
	tree->set_custom_minimum_size(Size2(0, 120) * EDSCALE);
	tree->connect("multi_selected", callable_mp(this, &StudioFolderTree::_multi_selected));
	tree->connect("item_activated", callable_mp(this, &StudioFolderTree::_item_activated));
	tree->connect("item_collapsed", callable_mp(this, &StudioFolderTree::_item_collapsed));
	tree->connect("item_mouse_selected", callable_mp(this, &StudioFolderTree::_item_mouse_selected));
	tree->connect("empty_clicked", callable_mp(this, &StudioFolderTree::_empty_clicked));
	tree->connect(SceneStringName(gui_input), callable_mp(this, &StudioFolderTree::_tree_gui_input));
	tree->set_drag_forwarding(callable_mp(this, &StudioFolderTree::_get_drag_data_fw).bind(tree), callable_mp(this, &StudioFolderTree::_can_drop_data_fw).bind(tree), callable_mp(this, &StudioFolderTree::_drop_data_fw).bind(tree));
	add_child(tree);

	menu = memnew(PopupMenu);
	menu->connect(SceneStringName(id_pressed), callable_mp(this, &StudioFolderTree::_menu_id_pressed));
	add_child(menu);
	move_menu = memnew(PopupMenu);
	move_menu->connect(SceneStringName(id_pressed), callable_mp(this, &StudioFolderTree::_move_menu_id_pressed));
	menu->add_child(move_menu);

	name_dialog = memnew(ConfirmationDialog);
	VBoxContainer *name_box = memnew(VBoxContainer);
	name_dialog->add_child(name_box);
	name_edit = memnew(LineEdit);
	name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioFolderTree::_name_text_changed));
	name_box->add_child(name_edit);
	name_dialog->register_text_enter(name_edit);
	name_error = memnew(Label);
	name_error->add_theme_color_override(SceneStringName(font_color), DELETE_COLOR);
	name_error->set_visible(false);
	name_box->add_child(name_error);
	name_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioFolderTree::_name_confirmed));
	add_child(name_dialog);

	delete_folder_dialog = memnew(ConfirmationDialog);
	delete_folder_dialog->set_title(TTRC("Delete Folder"));
	delete_folder_dialog->set_ok_button_text(TTRC("Delete Folder"));
	StudioUI::style_delete_button(delete_folder_dialog->get_ok_button());
	delete_folder_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioFolderTree::_delete_folder_confirmed));
	add_child(delete_folder_dialog);

	delete_entries_dialog = memnew(ConfirmationDialog);
	delete_entries_dialog->set_title(TTRC("Delete"));
	delete_entries_dialog->set_ok_button_text(TTRC("Delete"));
	StudioUI::style_delete_button(delete_entries_dialog->get_ok_button());
	delete_entries_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioFolderTree::_delete_entries_confirmed));
	add_child(delete_entries_dialog);
}
