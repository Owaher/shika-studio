/**************************************************************************/
/*  studio_kimya_import_dialog.h                                          */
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

#include "core/templates/hash_map.h"
#include "scene/main/node.h"

class AcceptDialog;
class CheckBox;
class ConfirmationDialog;
class EditorFileDialog;
class Label;
class LineEdit;
class Tree;
class TreeItem;

// Import from Project (see KIMYA_SPEC.md): pick another project's folder, tick its characters, props and sets
// (a set ticks what it uses), and they are copied in by StudioKimyaProject::import_items(). A Node owning its three
// windows side by side, so each can show while the others are hidden.
class StudioKimyaImportDialog : public Node {
	GDCLASS(StudioKimyaImportDialog, Node);

	String source_dir;
	Array items; // From StudioKimyaProject::scan_project().
	HashMap<String, TreeItem *> rows; // "kind:id" -> its row.
	bool updating = false;
	Callable imported_callback;

	EditorFileDialog *folder_dialog = nullptr;
	ConfirmationDialog *list_dialog = nullptr;
	AcceptDialog *result_dialog = nullptr;
	Label *source_label = nullptr;
	LineEdit *search_edit = nullptr;
	Tree *tree = nullptr;
	CheckBox *replace_check = nullptr;
	Label *count_label = nullptr;

	void _folder_selected(const String &p_dir);
	void _filter_changed(const String &p_text);
	void _item_edited();
	void _update_count();
	void _import();

public:
	void set_imported_callback(const Callable &p_callback) { imported_callback = p_callback; }
	void start(); // Asks for the folder first.

	StudioKimyaImportDialog();
};
