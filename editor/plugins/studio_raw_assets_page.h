/**************************************************************************/
/*  studio_raw_assets_page.h                                                  */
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

#include "scene/gui/box_container.h"

class Button;
class CheckBox;
class EditorFileDialog;
class Label;
class OptionButton;
class Tree;
class VBoxContainer;

// Studio > Database > Raw Assets (moved here from the Assets tab in Milestone 1; see STUDIO_SPEC.md,
// "Raw Assets"): lists the installment folders, imports files from disk into the
// installment's asset folders by preset (characters/, backgrounds/, props/, music/, sfx/, cutscenes/, or
// Auto by file type and name), and Scan Unused Assets lists files in those folders that no scene, map,
// event, dialogue or Database file mentions.
class StudioRawAssetsPage : public VBoxContainer {
	GDCLASS(StudioRawAssetsPage, VBoxContainer);

	OptionButton *preset_option = nullptr;
	CheckBox *overwrite_check = nullptr;
	Button *import_button = nullptr;
	Button *scan_button = nullptr;
	Label *status_label = nullptr;
	Tree *report_tree = nullptr; // Imported files, or the unused-assets report.
	EditorFileDialog *import_dialog = nullptr;
	Vector<Label *> folder_status_labels; // One line per installment folder.

	void _refresh_folders();
	void _open_project_folder();

	static String _auto_folder(const String &p_file);
	void _import_pressed();
	void _files_selected(const PackedStringArray &p_paths);
	void _scan_pressed();

protected:
	void _notification(int p_what);

public:
	// The asset folders the presets route to, and that Scan Unused Assets checks.
	static PackedStringArray get_asset_folders();
	// Every file under the asset folders (and res://shaders) with an asset extension, sorted.
	static PackedStringArray list_asset_files();
	// The files list_asset_files() returns that no project JSON mentions (by res:// path or file name).
	static PackedStringArray find_unused_assets();

	StudioRawAssetsPage();
};
