/**************************************************************************/
/*  studio_theme.cpp                                                      */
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

#include "studio_theme.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/control.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/text_edit.h"
#include "scene/main/viewport.h"
#include "scene/resources/style_box.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/theme.h"

static int _size(double p_points) {
	return int(Math::round(p_points * EDSCALE));
}

int StudioTheme::header_font_size() {
	return _size(13.5);
}

int StudioTheme::value_font_size() {
	return _size(12);
}

int StudioTheme::meta_font_size() {
	return _size(10.5);
}

Color StudioTheme::header_color() {
	return Color::hex(0xF2F4F8FF);
}

Color StudioTheme::label_color() {
	return Color::hex(0xB4BAC6FF);
}

Color StudioTheme::value_color() {
	return Color::hex(0xE6EAF0FF);
}

Color StudioTheme::meta_color() {
	return Color::hex(0x788091FF);
}

void StudioTheme::make_header(Label *p_label) {
	p_label->set_theme_type_variation("StudioHeader");
}

void StudioTheme::make_value(Label *p_label) {
	p_label->set_theme_type_variation("StudioValue");
}

void StudioTheme::make_meta(Label *p_label) {
	p_label->set_theme_type_variation("StudioMeta");
}

// A neutral 1 px edge over the control, in place of the editor's blue one.
static Ref<StyleBoxFlat> _edge_style(const Color &p_color) {
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_draw_center(false);
	style->set_border_color(p_color);
	style->set_border_width_all(MAX(1, int(Math::round(EDSCALE))));
	style->set_corner_radius_all(3 * EDSCALE);
	return style;
}

// No default font or default size is set on purpose: either would also answer every font lookup below this root,
// including the editor's monospace "source" font.
void StudioTheme::apply(Control *p_root) {
	Ref<Theme> theme;
	theme.instantiate();

	Ref<StyleBoxEmpty> empty;
	empty.instantiate();
	for (const char *type : { "Button", "OptionButton", "MenuButton", "CheckBox", "CheckButton", "ColorPickerButton", "LinkButton", "Tree", "ItemList", "TabContainer", "HSlider", "VSlider", "SpinBox", "GraphEdit", "GraphNode" }) {
		theme->set_stylebox("focus", type, empty);
	}
	theme->set_stylebox("tab_focus", "TabBar", empty);
	theme->set_stylebox("tab_focus", "TabContainer", empty);
	theme->set_stylebox("panel_focus", "GraphEdit", empty);
	theme->set_stylebox("panel_focus", "GraphNode", empty);
	for (const char *type : { "Tree", "ItemList" }) {
		theme->set_stylebox("cursor", type, empty);
		theme->set_stylebox("cursor_unfocused", type, empty);
	}
	// Text fields still show where the caret is, in grey.
	const Ref<StyleBoxFlat> field = _edge_style(Color(1, 1, 1, 0.3));
	for (const char *type : { "LineEdit", "TextEdit", "CodeEdit" }) {
		theme->set_stylebox("focus", type, field);
	}
	// A selected graph card: the editor's own box with a light neutral border.
	for (const char *name : { "panel_selected", "titlebar_selected" }) {
		const Ref<StyleBoxFlat> original = p_root->get_theme_stylebox(name, "GraphNode");
		if (original.is_valid()) {
			const Ref<StyleBoxFlat> neutral = original->duplicate();
			neutral->set_border_color(Color(0.85, 0.87, 0.9));
			theme->set_stylebox(name, "GraphNode", neutral);
		}
	}

	// Text tiers.
	for (const char *type : { "Label", "Button", "OptionButton", "MenuButton", "CheckBox", "CheckButton", "LineEdit", "TextEdit", "Tree", "ItemList", "PopupMenu", "TabBar", "TabContainer" }) {
		theme->set_font_size("font_size", type, _size(12));
	}
	theme->set_color("font_color", "Label", label_color());
	for (const char *type : { "TabBar", "TabContainer" }) {
		theme->set_color("font_unselected_color", type, label_color());
		theme->set_color("font_selected_color", type, header_color());
	}

	const StringName fonts = EditorStringName(EditorFonts);
	theme->set_type_variation("StudioHeader", "Label");
	theme->set_font("font", "StudioHeader", p_root->get_theme_font(SNAME("bold"), fonts));
	theme->set_font_size("font_size", "StudioHeader", header_font_size());
	theme->set_color("font_color", "StudioHeader", header_color());
	theme->set_type_variation("StudioValue", "Label");
	theme->set_font("font", "StudioValue", p_root->get_theme_font(SNAME("source"), fonts));
	theme->set_font_size("font_size", "StudioValue", value_font_size());
	theme->set_color("font_color", "StudioValue", value_color());
	theme->set_type_variation("StudioMeta", "Label");
	theme->set_font_size("font_size", "StudioMeta", meta_font_size());
	theme->set_color("font_color", "StudioMeta", meta_color());

	p_root->set_theme(theme);
}

// ---------------------------------------------------------------------------------------------
// StudioFocusRelease.

void StudioFocusRelease::set_root(const Control *p_root) {
	root_id = p_root->get_instance_id();
}

// Runs before the GUI, so the release is deferred: the field handles Enter / Esc first.
void StudioFocusRelease::input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed()) {
		return;
	}
	const Key code = key->get_keycode();
	const bool enter = code == Key::ENTER || code == Key::KP_ENTER;
	if (!enter && code != Key::ESCAPE) {
		return;
	}
	const Control *root = Object::cast_to<Control>(ObjectDB::get_instance(root_id));
	Control *focus = get_viewport()->gui_get_focus_owner();
	if (!root || !focus || !root->is_ancestor_of(focus)) {
		return;
	}
	if (Object::cast_to<LineEdit>(focus) || (code == Key::ESCAPE && Object::cast_to<TextEdit>(focus))) {
		callable_mp(focus, &Control::release_focus).call_deferred();
	}
}

StudioFocusRelease::StudioFocusRelease() {
	set_process_input(true);
}
