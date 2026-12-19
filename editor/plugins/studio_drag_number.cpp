/**************************************************************************/
/*  studio_drag_number.cpp                                                */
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

#include "studio_drag_number.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/math/expression.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/plugins/studio_theme.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/slider.h"
#include "scene/main/viewport.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"

static constexpr real_t DRAG_THRESHOLD = 3.0; // Pixels before a press becomes a scrub.

static int dragging_count = 0;

bool StudioDragNumber::is_dragging_any() {
	return dragging_count > 0;
}

String StudioDragNumber::_value_text() const {
	const double step = get_step();
	return String::num(get_value(), step > 0 ? Math::range_step_decimals(step) : 3);
}

void StudioDragNumber::set_prefix(const String &p_prefix) {
	prefix = p_prefix;
	update_minimum_size();
	queue_redraw();
}

void StudioDragNumber::set_suffix(const String &p_suffix) {
	suffix = p_suffix;
	update_minimum_size();
	queue_redraw();
}

void StudioDragNumber::set_default_value(double p_value) {
	default_value = p_value;
	has_default = true;
}

void StudioDragNumber::set_editable(bool p_editable) {
	editable = p_editable;
	if (!editable) {
		_end_drag();
		_close_editor(false);
	}
	set_default_cursor_shape(editable ? CURSOR_HSIZE : CURSOR_ARROW);
	queue_redraw();
}

Size2 StudioDragNumber::get_minimum_size() const {
	return Size2(58, 22) * EDSCALE;
}

void StudioDragNumber::_reset_to_default() {
	_close_editor(false);
	pressed = false;
	if (has_default) {
		set_value(default_value);
	}
}

void StudioDragNumber::_open_editor() {
	edit_text = _value_text();
	edit->set_text(edit_text);
	edit->show();
	edit->grab_focus();
	edit->edit();
	edit->select_all();
	queue_redraw();
}

void StudioDragNumber::_close_editor(bool p_commit) {
	if (!edit->is_visible()) {
		return;
	}
	const String text = edit->get_text().strip_edges();
	edit->hide(); // First: losing the focus calls back here.
	edit->release_focus();
	queue_redraw();
	if (!p_commit || text == edit_text) {
		return;
	}
	String number = text;
	if (!prefix.is_empty()) {
		number = number.trim_prefix(prefix);
	}
	if (!suffix.is_empty()) {
		number = number.trim_suffix(suffix);
	}
	Ref<Expression> expression;
	expression.instantiate();
	if (expression->parse(number.strip_edges()) != OK) {
		return;
	}
	const Variant result = expression->execute(Array(), nullptr, false);
	if (!expression->has_execute_failed() && (result.get_type() == Variant::INT || result.get_type() == Variant::FLOAT)) {
		set_value(result); // Last: a handler may rebuild the panel this sits in.
	}
}

void StudioDragNumber::_edit_submitted(const String &p_text) {
	_close_editor(true);
}

void StudioDragNumber::_edit_focus_exited() {
	_close_editor(true);
}

void StudioDragNumber::_edit_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && key->get_keycode() == Key::ESCAPE) {
		edit->accept_event();
		_close_editor(false);
		return;
	}
	// The first click of a double-click opened the editor, so the second one lands here.
	const Ref<InputEventMouseButton> button = p_event;
	if (has_default && button.is_valid() && button->is_pressed() && button->is_double_click() && button->get_button_index() == MouseButton::LEFT) {
		edit->accept_event();
		_reset_to_default();
	}
}

void StudioDragNumber::_end_drag() {
	pressed = false;
	if (!dragging) {
		return;
	}
	dragging = false;
	dragging_count--;
	Input::get_singleton()->set_mouse_mode(InputClassEnums::MOUSE_MODE_VISIBLE);
	if (is_inside_tree()) {
		get_viewport()->warp_mouse(press_position); // Releasing the capture leaves it elsewhere.
		queue_redraw();
	}
	emit_signal(SNAME("drag_ended"));
}

void StudioDragNumber::gui_input(const Ref<InputEvent> &p_event) {
	if (!editable) {
		return;
	}
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		accept_event();
		if (button->is_pressed()) {
			if (button->is_double_click() && has_default) {
				_reset_to_default();
				return;
			}
			pressed = true;
			drag_distance = 0;
			drag_value = get_value();
			press_position = button->get_global_position();
		} else if (dragging) {
			_end_drag();
		} else if (pressed) {
			pressed = false;
			_open_editor();
		}
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_null() || !pressed) {
		return;
	}
	accept_event();
	double moved = motion->get_relative().x;
	if (!dragging) {
		drag_distance += moved;
		if (Math::abs(drag_distance) < DRAG_THRESHOLD * EDSCALE) {
			return;
		}
		dragging = true;
		dragging_count++;
		moved = drag_distance;
		Input::get_singleton()->set_mouse_mode(InputClassEnums::MOUSE_MODE_CAPTURED);
		emit_signal(SNAME("drag_started"));
	}
	double per_pixel = drag_speed > 0 ? drag_speed : (get_step() > 0 ? get_step() : 0.01);
	if (motion->is_shift_pressed()) {
		per_pixel *= 0.1;
	} else if (motion->is_command_or_control_pressed()) {
		per_pixel *= 10.0;
	}
	// Kept unsnapped, so fine movements add up across steps.
	drag_value += moved * per_pixel;
	if (!is_greater_allowed()) {
		drag_value = MIN(drag_value, get_max());
	}
	if (!is_lesser_allowed()) {
		drag_value = MAX(drag_value, get_min());
	}
	set_value(drag_value);
	queue_redraw();
}

void StudioDragNumber::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_RESIZED: {
			edit->set_position(Point2());
			edit->set_size(get_size());
		} break;
		case NOTIFICATION_EXIT_TREE:
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (p_what == NOTIFICATION_EXIT_TREE || !is_visible_in_tree()) {
				_end_drag();
			}
		} break;
		case NOTIFICATION_DRAW: {
			const Size2 size = get_size();
			draw_rect(Rect2(Point2(), size), dragging ? Color(0.13, 0.14, 0.17) : Color(0.07, 0.075, 0.09));
			draw_rect(Rect2(Point2(), size).grow(-0.5), Color(1, 1, 1, dragging ? 0.28 : 0.1), false, 1.0);
			if (edit->is_visible()) {
				break;
			}
			const Ref<Font> font = get_theme_font(SNAME("source"), EditorStringName(EditorFonts));
			if (font.is_null()) {
				break;
			}
			const int font_size = StudioTheme::value_font_size();
			const real_t baseline = Math::round((size.y - font->get_height(font_size)) * 0.5 + font->get_ascent(font_size));
			real_t left = 4 * EDSCALE;
			if (!prefix.is_empty()) {
				draw_string(font, Point2(left, baseline), prefix, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, StudioTheme::meta_color());
				left += font->get_string_size(prefix, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x + 3 * EDSCALE;
			}
			const String text = suffix.is_empty() ? _value_text() : _value_text() + " " + suffix;
			Color color = StudioTheme::value_color();
			if (!editable) {
				color.a = 0.4;
			}
			draw_string(font, Point2(left, baseline), text, HORIZONTAL_ALIGNMENT_CENTER, MAX(size.x - left - 4 * EDSCALE, real_t(1)), font_size, color);
		} break;
	}
}

void StudioDragNumber::_bind_methods() {
	ADD_SIGNAL(MethodInfo("drag_started"));
	ADD_SIGNAL(MethodInfo("drag_ended"));
}

HBoxContainer *StudioDragNumber::make_slider_row(StudioDragNumber *p_number) {
	HBoxContainer *row = memnew(HBoxContainer);
	row->set_h_size_flags(SIZE_EXPAND_FILL);
	HSlider *slider = memnew(HSlider);
	slider->set_h_size_flags(SIZE_EXPAND_FILL);
	slider->set_v_size_flags(SIZE_SHRINK_CENTER);
	slider->set_focus_mode(FOCUS_NONE); // Left / Right stay with the playhead.
	p_number->share(slider); // The slider takes the box's range and value.
	p_number->set_custom_minimum_size(Size2(70, 0) * EDSCALE);
	row->add_child(slider);
	row->add_child(p_number);
	return row;
}

StudioDragNumber::StudioDragNumber() {
	set_focus_mode(FOCUS_NONE);
	set_mouse_filter(MOUSE_FILTER_STOP);
	set_default_cursor_shape(CURSOR_HSIZE);
	set_clip_contents(true);
	edit = memnew(LineEdit);
	edit->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	edit->set_context_menu_enabled(false);
	edit->hide();
	add_child(edit, false, INTERNAL_MODE_FRONT);
	edit->connect("text_submitted", callable_mp(this, &StudioDragNumber::_edit_submitted));
	edit->connect(SceneStringName(focus_exited), callable_mp(this, &StudioDragNumber::_edit_focus_exited));
	edit->connect(SceneStringName(gui_input), callable_mp(this, &StudioDragNumber::_edit_input));
}

StudioDragNumber::~StudioDragNumber() {
	if (dragging) {
		dragging_count--;
	}
}
