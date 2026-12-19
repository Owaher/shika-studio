/**************************************************************************/
/*  studio_folder_tree.h                                                  */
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

#pragma once

#include "core/templates/hash_set.h"
#include "scene/gui/box_container.h"

class Button;
class ConfirmationDialog;
class Label;
class LineEdit;
class PopupMenu;
class Texture2D;
class Tree;
class TreeItem;

// Folders for the Studio lists (see STUDIO_SPEC.md, "Folders and sorting"). Each entry's folder is its
// own optional "folder" field; the folder names of each list (including empty folders) are kept in
// res://data/studio_folders.json: {"schema_version": 1, "lists": {"<list key>": ["Folder", ...]}}.
namespace StudioFolders {
PackedStringArray load_folders(const String &p_list_key);
void save_folders(const String &p_list_key, const PackedStringArray &p_folders);
// Sets "folder" in a tab-indented JSON object file (erased when p_folder is empty) and writes it back.
// For files without a special layout (events, dialogue). Returns an error message, or an empty string.
String set_file_folder(const String &p_path, const String &p_folder);
// A Unix time for the "Most Recent" sort: the entry's "created" field, else p_fallback.
int64_t get_created(const Dictionary &p_entry, int64_t p_fallback);
// Now, as a Unix time, for a new entry's "created" field.
int64_t now();
} // namespace StudioFolders

// A Studio list with collapsible folders: Ctrl+Click / Shift+Click multi-select, drag-and-drop onto
// folder rows, a right-click menu (Move to Folder, plus the owner's own items), + New Folder, folder
// rename and delete, and an A -> Z / Most Recent sort toggle. Entries are addressed by their index in
// the Array given to set_entries(), so owners keep their own parallel file lists.
class StudioFolderTree : public VBoxContainer {
	GDCLASS(StudioFolderTree, VBoxContainer);

public:
	enum SortMode {
		SORT_ALPHABETICAL,
		SORT_RECENT,
	};

private:
	enum MenuId {
		MENU_NEW_FOLDER = 1000,
		MENU_RENAME_FOLDER,
		MENU_DELETE_FOLDER,
		MENU_DUPLICATE = 1010, // Built-in entry actions (Stage 4C.5).
		MENU_CUT,
		MENU_PASTE,
		MENU_DELETE,
		MENU_MOVE_ROOT = 2000, // Move to Folder > (No Folder); MENU_MOVE_ROOT + 1 + n is folder n.
		MENU_MOVE_NEW = 1999, // Move to Folder > New Folder...
	};

	struct ExtraItem {
		int id = 0;
		String text;
		StringName icon;
		bool destructive = false;
		bool single_only = false;
	};

	String list_key;
	Array entries; // {label, folder, created, tooltip, color}.
	PackedStringArray folders; // Every folder of this list, sorted (stored ones and those entries use).
	HashSet<String> collapsed; // Folded folder names (saved per list only with fold controls).
	bool fold_controls = false; // Expand All / Collapse All, and folds kept in the editor metadata.
	Button *expand_all_button = nullptr;
	Button *collapse_all_button = nullptr;
	SortMode sort_mode = SORT_ALPHABETICAL;
	int emitted_index = -1; // The last entry reported by entry_selected (or set with select_index).
	bool selection_pending = false;
	bool updating = false; // Set while the tree is rebuilt, so its signals are ignored.
	Vector<ExtraItem> extra_items;

	// The right-click menu's targets, kept as entry keys (see _get_entry_key()) and turned back into
	// indices when an item is picked, so a list refreshed while the menu is open can't hit the wrong entry.
	PackedStringArray menu_keys;
	String menu_folder;
	PackedStringArray pending_move; // Keys of the entries to move into the folder being created.
	String renaming_folder; // Empty while creating a folder.
	String deleting_folder;
	PackedStringArray clipboard_keys; // Cut entries, waiting for Paste (by key, like the menu targets).
	PackedStringArray delete_keys; // The entries the delete confirmation is asking about.
	bool delete_confirmation = true; // Ask here before delete_requested; false when the owner asks itself.
	String delete_note; // An owner's extra line for the delete confirmation.

	Button *sort_button = nullptr;
	Button *new_folder_button = nullptr;
	Tree *tree = nullptr;
	PopupMenu *menu = nullptr;
	PopupMenu *move_menu = nullptr;
	ConfirmationDialog *name_dialog = nullptr;
	LineEdit *name_edit = nullptr;
	Label *name_error = nullptr;
	ConfirmationDialog *delete_folder_dialog = nullptr;
	ConfirmationDialog *delete_entries_dialog = nullptr;

	Ref<Texture2D> folder_icon;
	Ref<Texture2D> folder_open_icon;

	void _rebuild();
	void _update_sort_button();
	void _sort_pressed();
	void _rebuild_keeping_selection();
	PackedInt32Array _get_indices_in_folder(const String &p_folder) const;
	String _get_entry_folder(int p_index) const;
	String _get_entry_key(int p_index) const;
	PackedStringArray _get_keys(const PackedInt32Array &p_indices) const;
	PackedInt32Array _resolve_keys(const PackedStringArray &p_keys) const;
	int _get_item_index(const TreeItem *p_item) const; // The entry index of an entry row, else -1.
	TreeItem *_find_entry_item(int p_index) const;
	void _add_folder_to_list(const String &p_folder);
	void _save_folder_list();
	void _load_collapsed();
	void _save_collapsed();
	void _set_all_collapsed(bool p_collapsed);

	void _multi_selected(TreeItem *p_item, int p_column, bool p_selected);
	void _emit_selection();
	void _item_activated();
	// Deferred emissions: the owner may rebuild the list, which must not happen inside the Tree's own
	// input handling (its TreeItems would be freed while it still uses them).
	void _emit_activated(const String &p_key);
	void _emit_move(const PackedStringArray &p_keys, const String &p_folder);
	// Duplicate, Cut, Paste and Delete (menu items and Ctrl+D / Ctrl+X / Ctrl+V / Delete).
	void _emit_duplicate(const PackedStringArray &p_keys);
	void _cut(const PackedStringArray &p_keys);
	void _paste(const String &p_folder);
	void _request_delete(const PackedStringArray &p_keys);
	void _delete_entries_confirmed();
	void _tree_gui_input(const Ref<InputEvent> &p_event);
	String _get_target_folder() const; // The folder of the selected row (a folder row, or an entry's folder).
	void _item_collapsed(TreeItem *p_item);
	void _item_mouse_selected(const Vector2 &p_position, MouseButton p_button);
	void _empty_clicked(const Vector2 &p_position, MouseButton p_button);
	void _popup_menu(const Vector2 &p_position);
	void _menu_id_pressed(int p_id);
	void _move_menu_id_pressed(int p_id);

	void _popup_name_dialog(const String &p_renaming);
	void _name_text_changed(const String &p_text);
	String _check_folder_name(const String &p_name) const;
	void _name_confirmed();
	void _delete_folder_confirmed();

	Variant _get_drag_data_fw(const Point2 &p_point, Control *p_from);
	bool _can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const;
	void _drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from);
	String _get_drop_folder(const Point2 &p_point) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The list's name in res://data/studio_folders.json and the editor metadata (sort choice), such as
	// "story" or "database_items". Reloads the folder list.
	void set_list_key(const String &p_list_key);
	// Opt-in: Expand All / Collapse All buttons, and each list's folds remembered across restarts (in the
	// project's editor metadata; studio_folders.json isn't touched). Call before set_list_key().
	void enable_fold_controls();
	// Rebuilds the tree. Each entry: {label (String), key (String, optional: a stable ID such as the file
	// path; the label when missing), folder (String, "" for none), created (int, Unix time for the Most
	// Recent sort), tooltip (String, optional), color (Color, optional)}.
	void set_entries(const Array &p_entries);
	// Selects one entry (or none for -1) without emitting entry_selected.
	void select_index(int p_index);
	PackedInt32Array get_selected_indices() const;
	// Adds an item above "Move to Folder" in the entry right-click menu; picking it emits
	// menu_action(id, indices). p_single_only items are disabled while more than one entry is selected.
	void add_menu_item(int p_id, const String &p_text, const StringName &p_icon, bool p_destructive = false, bool p_single_only = false);
	PackedStringArray get_folders() const { return folders; }
	// Changes one entry's label in place (while its name is typed), without rebuilding or re-sorting.
	void set_entry_label(int p_index, const String &p_label);
	// The inner Tree, for owners that handle keys on the list.
	Tree *get_tree_control() const { return tree; }
	// Built-in entry actions. Duplicate and Delete show only when the owner connects duplicate_requested
	// / delete_requested; Cut and Paste are always there and move entries between folders (move_requested).
	// With confirmation on (the default) the tree asks before emitting delete_requested; p_note is an
	// extra line for that question. Owners that ask themselves (Story, Maps) turn it off.
	void set_delete_confirmation(bool p_confirm, const String &p_note = String());

	StudioFolderTree();
};
