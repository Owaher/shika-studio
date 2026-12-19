/**************************************************************************/
/*  studio_snap_choice.cpp                                                */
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

#include "studio_snap_choice.h"

#include "core/object/callable_mp.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/option_button.h"
#include "scene/scene_string_names.h"

static constexpr const char *SNAP_SECTION = "studio_snaps";

double StudioSnapChoice::get_value() const {
	const int index = option->get_selected();
	return (index >= 0 && index < presets.size()) ? presets[index] : custom->get_value();
}

void StudioSnapChoice::_remember() {
	if (EditorSettings::get_singleton() && !key.is_empty()) {
		EditorSettings::get_singleton()->set_project_metadata(SNAP_SECTION, key, option->get_selected());
		EditorSettings::get_singleton()->set_project_metadata(SNAP_SECTION, key + "_custom", custom->get_value());
	}
}

void StudioSnapChoice::_option_selected(int p_index) {
	custom->set_visible(p_index == presets.size());
	_remember();
}

void StudioSnapChoice::_custom_changed(double p_value) {
	_remember();
}

void StudioSnapChoice::setup(const double *p_presets, int p_count, double p_min, double p_max, double p_step, const String &p_suffix, double p_custom_default, const String &p_tooltip) {
	for (int i = 0; i < p_count; i++) {
		presets.push_back(p_presets[i]);
		option->add_item(String::num(p_presets[i]) + p_suffix);
	}
	option->add_item(TTR("Custom..."));
	option->set_tooltip_text(p_tooltip);
	custom->set_min(p_min);
	custom->set_max(p_max);
	custom->set_step(p_step);
	custom->set_suffix(p_suffix);
	custom->set_value_no_signal(p_custom_default);
	custom->set_tooltip_text(p_tooltip);
}

void StudioSnapChoice::load(const String &p_key, int p_default_index) {
	key = p_key;
	int index = p_default_index;
	if (EditorSettings::get_singleton()) {
		index = EditorSettings::get_singleton()->get_project_metadata(SNAP_SECTION, key, p_default_index);
		custom->set_value_no_signal(EditorSettings::get_singleton()->get_project_metadata(SNAP_SECTION, key + "_custom", custom->get_value()));
	}
	index = CLAMP(index, 0, presets.size());
	option->select(index);
	custom->set_visible(index == presets.size());
}

StudioSnapChoice::StudioSnapChoice() {
	option = memnew(OptionButton);
	option->connect(SceneStringName(item_selected), callable_mp(this, &StudioSnapChoice::_option_selected));
	add_child(option);
	custom = memnew(StudioDragNumber);
	custom->connect(SceneStringName(value_changed), callable_mp(this, &StudioSnapChoice::_custom_changed));
	custom->hide();
	add_child(custom);
}
