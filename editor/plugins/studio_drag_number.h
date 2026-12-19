/**************************************************************************/
/*  studio_drag_number.h                                                  */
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

#include "scene/gui/range.h"

class HBoxContainer;
class LineEdit;

// The Studio's numeric box: flat and dark, no arrows. Drag left / right to scrub (Shift 0.1x, Ctrl 10x), click to
// type, double-click for the default. It never keeps the keyboard: Enter and Esc release it. A Range, so it takes
// value_changed connections and share()s with a slider like any other.
class StudioDragNumber : public Range {
	GDCLASS(StudioDragNumber, Range);

	LineEdit *edit = nullptr;
	String prefix;
	String suffix;
	String edit_text; // The editor's text as it opened, so an untouched value isn't rounded.
	double default_value = 0.0;
	double drag_speed = 0.0; // Units per pixel; 0 uses the step.
	bool has_default = false;
	bool editable = true;
	bool pressed = false;
	bool dragging = false;
	double drag_distance = 0.0;
	double drag_value = 0.0;
	Point2 press_position;

	String _value_text() const;
	void _open_editor();
	void _close_editor(bool p_commit);
	void _edit_submitted(const String &p_text);
	void _edit_focus_exited();
	void _edit_input(const Ref<InputEvent> &p_event);
	void _end_drag();
	void _reset_to_default();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual Size2 get_minimum_size() const override;

	void set_prefix(const String &p_prefix);
	void set_suffix(const String &p_suffix);
	// The value a double-click returns to. Without one, a double-click does nothing.
	void set_default_value(double p_value);
	void set_drag_speed(double p_per_pixel) { drag_speed = p_per_pixel; }
	void set_editable(bool p_editable);
	bool is_editable() const { return editable; }

	// Whether any box is being scrubbed, so a panel doesn't rebuild under the pointer.
	static bool is_dragging_any();

	// A flat slider and p_number side by side, sharing one range.
	static HBoxContainer *make_slider_row(StudioDragNumber *p_number);

	StudioDragNumber();
	~StudioDragNumber();
};
