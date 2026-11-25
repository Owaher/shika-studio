/**************************************************************************/
/*  studio_editor_plugin.cpp                                              */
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

#include "studio_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/editor_main_screen.h"
#include "editor/editor_node.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/control.h"
#include "scene/gui/label.h"
#include "scene/gui/tab_bar.h"
#include "scene/scene_string_names.h"

void StudioEditorPlugin::_nav_tab_changed(int p_tab) {
	for (int i = 0; i < pages.size(); i++) {
		pages[i]->set_visible(i == p_tab);
	}
}

void StudioEditorPlugin::_apply_studio_docks() {
	if (!studio_active) {
		return;
	}
	// "Godot Advanced" off hides the side docks. Uses distraction-free mode so the
	// editor's own toggle and shortcut stay in sync. The bottom panel is never hidden.
	EditorNode::get_singleton()->set_distraction_free_mode(!advanced_button->is_pressed());
}

void StudioEditorPlugin::_advanced_toggled(bool p_pressed) {
	_apply_studio_docks();
}

void StudioEditorPlugin::_distraction_free_mode_changed(bool p_enabled) {
	// Keep the button in sync if distraction-free mode is toggled another way while in Studio.
	if (studio_active) {
		advanced_button->set_pressed_no_signal(!p_enabled);
	}
}

void StudioEditorPlugin::make_visible(bool p_visible) {
	main_vbox->set_visible(p_visible);

	if (p_visible) {
		studio_active = true;
		distraction_free_before_studio = EditorNode::get_singleton()->is_distraction_free_mode_enabled();
		// Deferred: EditorMainScreen::select() calls update_distraction_free_mode() after this.
		callable_mp(this, &StudioEditorPlugin::_apply_studio_docks).call_deferred();
	} else if (studio_active) {
		studio_active = false;
		EditorNode::get_singleton()->set_distraction_free_mode(distraction_free_before_studio);
	}
}

StudioEditorPlugin::StudioEditorPlugin() {
	main_vbox = memnew(VBoxContainer);
	main_vbox->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	EditorNode::get_singleton()->get_editor_main_screen()->get_control()->add_child(main_vbox);
	main_vbox->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	main_vbox->hide();

	// Top navigation bar: sub-tabs on the left, "Godot Advanced" toggle on the right.
	HBoxContainer *nav_bar = memnew(HBoxContainer);
	main_vbox->add_child(nav_bar);

	nav_tabs = memnew(TabBar);
	nav_tabs->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	nav_bar->add_child(nav_tabs);

	advanced_button = memnew(Button);
	advanced_button->set_text(TTRC("Godot Advanced"));
	advanced_button->set_toggle_mode(true);
	advanced_button->set_tooltip_text(TTRC("Show Godot's side docks (Scene, Inspector, FileSystem) while in the Studio tab."));
	advanced_button->connect(SceneStringName(toggled), callable_mp(this, &StudioEditorPlugin::_advanced_toggled));
	nav_bar->add_child(advanced_button);

	// Page host: one placeholder panel per sub-tab, stacked; only the current one is visible.
	Control *page_host = memnew(Control);
	page_host->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main_vbox->add_child(page_host);

	const char *page_names[] = {
		TTRC("Story"),
		TTRC("Maps"),
		TTRC("Database"),
		TTRC("Characters"),
		TTRC("Assets"),
		TTRC("Cutscenes"),
		TTRC("Play"),
	};
	for (const char *page_name : page_names) {
		nav_tabs->add_tab(page_name);

		Label *page = memnew(Label);
		page->set_text(String(page_name) + "\n(placeholder)");
		page->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		page->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
		page_host->add_child(page);
		page->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		pages.push_back(page);
	}
	nav_tabs->connect("tab_changed", callable_mp(this, &StudioEditorPlugin::_nav_tab_changed));
	// Show only page 0 (Story) at launch, matching the TabBar's initial current tab.
	_nav_tab_changed(nav_tabs->get_current_tab());

	EditorNode::get_singleton()->connect("distraction_free_mode_changed", callable_mp(this, &StudioEditorPlugin::_distraction_free_mode_changed));
}
