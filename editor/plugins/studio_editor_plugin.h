/**************************************************************************/
/*  studio_editor_plugin.h                                                */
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

#include "editor/plugins/editor_plugin.h"

class Button;
class Control;
class Label;
class LineEdit;
class StudioCharactersPage;
class StudioMapsPage;
class StudioStoryPage;
class TabBar;
class VBoxContainer;

class StudioEditorPlugin : public EditorPlugin {
	GDCLASS(StudioEditorPlugin, EditorPlugin);

	enum Page {
		PAGE_STORY,
		PAGE_MAPS,
		PAGE_DATABASE,
		PAGE_CHARACTERS,
		PAGE_ASSETS,
		PAGE_CUTSCENES,
		PAGE_PLAY,
		PAGE_MAX,
	};

	VBoxContainer *main_vbox = nullptr;
	TabBar *nav_tabs = nullptr;
	Button *advanced_button = nullptr;
	Vector<Control *> pages;

	// Installment status bar.
	Label *installment_label = nullptr;
	LineEdit *installment_id_edit = nullptr;
	Button *initialize_button = nullptr;

	// Assets page: one status line per installment folder.
	Vector<Label *> folder_status_labels;

	// Characters page: Character & Sprite Setup editor.
	StudioCharactersPage *characters_page = nullptr;

	// Story page: Sidescroller Scene & Layer Builder.
	StudioStoryPage *story_page = nullptr;

	// Maps page: 48 px top-down RPG map editor.
	StudioMapsPage *maps_page = nullptr;

	bool studio_active = false;
	bool distraction_free_before_studio = false;

	void _nav_tab_changed(int p_tab);
	void _advanced_toggled(bool p_pressed);
	void _distraction_free_mode_changed(bool p_enabled);
	void _apply_studio_docks();

	Control *_create_assets_page();
	void _refresh_installment_view();
	void _initialize_installment();
	void _installment_id_submitted(const String &p_text);
	void _open_project_folder();
	void _edit_dialogue_from_map(const String &p_dialogue_id, const String &p_map_id);

public:
	virtual String get_plugin_name() const override { return TTRC("Studio"); }
	bool has_main_screen() const override { return true; }
	virtual void make_visible(bool p_visible) override;
	virtual void edit(Object *p_object) override {}
	virtual bool handles(Object *p_object) const override { return false; }

	StudioEditorPlugin();
};
