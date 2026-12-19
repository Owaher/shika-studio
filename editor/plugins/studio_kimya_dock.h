/**************************************************************************/
/*  studio_kimya_dock.h                                                 */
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

#include "core/templates/vector.h"
#include "scene/gui/control.h"

class Button;
class Label;
class StudioKimyaDock;
class StudioKimyaWindow;

// Lies over a flush window's content and answers only near the window's edges, so they still resize it.
class StudioKimyaEdges : public Control {
	GDCLASS(StudioKimyaEdges, Control);

public:
	StudioKimyaWindow *window = nullptr;
	virtual bool has_point(const Point2 &p_point) const override;
	virtual CursorShape get_cursor_shape(const Point2 &p_position) const override; // The window's resize arrows.
};

// One sub-window of a StudioKimyaDock: a header bar (drag to move, double-click to maximize), a shade and a
// maximize button, and 8 resize handles around the content.
class StudioKimyaWindow : public Control {
	GDCLASS(StudioKimyaWindow, Control);

	friend class StudioKimyaEdges;

	StudioKimyaDock *dock = nullptr;
	Control *grip = nullptr; // The drag handle.
	Button *collapse_button = nullptr;
	Button *maximize_button = nullptr;
	Control *body = nullptr; // Clips the content.
	StudioKimyaEdges *edge_overlay = nullptr; // Shown on a flush window.
	bool flush = false; // The content runs to the frame.
	bool active = false; // The last clicked window.
	bool collapsed = false;
	bool maximized = false;

	int _edges_at(const Point2 &p_position) const; // StudioKimyaDock::EDGE_*, 0 away from the frame.
	void _collapse_pressed();
	void _maximize_pressed();

protected:
	void _notification(int p_what);

public:
	virtual void input(const Ref<InputEvent> &p_event) override;
	virtual void gui_input(const Ref<InputEvent> &p_event) override;

	static real_t header_height();
	static real_t frame_width();

	void setup(StudioKimyaDock *p_dock, const String &p_title, Control *p_content);
	void set_active(bool p_active);
	void set_flush();
	void set_state(bool p_collapsed, bool p_maximized);

	StudioKimyaWindow();
};

// Kimya's workspace (see KIMYA_SPEC.md, "Panels and layout"): a canvas of free sub-windows that move, resize and
// snap to each other and to the canvas edges. Positions are kept as fractions of the canvas, per page, in
// res://data/kimya_layout.json.
class StudioKimyaDock : public Control {
	GDCLASS(StudioKimyaDock, Control);

public:
	static constexpr const char *PATH = "res://data/kimya_layout.json";

	enum {
		EDGE_LEFT = 1,
		EDGE_RIGHT = 2,
		EDGE_TOP = 4,
		EDGE_BOTTOM = 8,
	};

private:
	struct Panel {
		String id;
		StudioKimyaWindow *window = nullptr;
		Rect2 rect; // Fractions of the canvas, expanded.
		Rect2 default_rect;
		bool hidden = false;
		bool default_hidden = false;
		bool collapsed = false;
		bool maximized = false;
	};

	String page;
	Vector<Panel> panels;
	Callable changed;
	Control *guides = nullptr; // Snap lines, above every window.
	real_t guide_x = -1;
	real_t guide_y = -1;

	// The window being dragged (edges 0) or resized.
	int drag_panel = -1;
	int drag_edges = 0;
	Point2 drag_from;
	Rect2 drag_start;
	bool drag_moved = false;

	int _find_panel(const String &p_id) const;
	int _find_window(const StudioKimyaWindow *p_window) const;
	Rect2 _pixel_rect(const Rect2 &p_fraction) const;
	void _apply();
	void _apply_panel(int p_panel);
	void _raise(int p_panel);
	void _save() const;
	void _changed();
	// The nearest window or canvas edge within reach of p_value; r_guide gets it. p_span is the dragged rect.
	real_t _snap(real_t p_value, bool p_vertical, const Rect2 &p_span, real_t &r_distance) const;
	void _draw_guides();
	void _focus_changed(Control *p_control);

protected:
	void _notification(int p_what);
	virtual void input(const Ref<InputEvent> &p_event) override; // A click raises and focuses a window.

public:
	// p_changed is called after panels are shown, hidden or reset.
	void setup(const String &p_page, const Callable &p_changed);
	// p_rect is the default place, as fractions of the canvas. Later panels start above earlier ones.
	void set_panel_flush(const String &p_id);
	void add_panel(const String &p_id, const String &p_title, Control *p_content, const Rect2 &p_rect, bool p_hidden = false);
	void load(); // Call once every panel is added.
	void reset(); // Back to the default arrangement.
	void set_panel_hidden(const String &p_id, bool p_hidden);
	bool is_panel_hidden(const String &p_id) const;

	// Used by the windows. Positions are in the canvas.
	void window_drag_begin(StudioKimyaWindow *p_window, int p_edges, const Point2 &p_at);
	void window_drag_to(const Point2 &p_at);
	void window_drag_end();
	void window_toggle(StudioKimyaWindow *p_window, bool p_maximize); // False shades instead.

	StudioKimyaDock();
};
