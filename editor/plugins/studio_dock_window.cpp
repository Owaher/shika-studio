/**************************************************************************/
/*  studio_dock_window.cpp                                              */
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

#include "studio_dock_window.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/scroll_container.h"
#include "scene/main/viewport.h"
#include "scene/resources/style_box_flat.h"

static const char *LAYOUT_PATH = "res://data/studio_layout.json";
static constexpr real_t BORDER = 5; // Resize border, in unscaled pixels.
static constexpr real_t CORNER = 14; // Corner grab size.
static constexpr real_t SNAP_DISTANCE = 12; // Magnetic snapping range.

// The buttons float over the content, so they carry their own flat dark box.
static void _style_window_button(Button *p_button) {
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(Color(0.07, 0.075, 0.09, 0.92));
	box->set_corner_radius_all(2 * EDSCALE);
	for (const char *state : { "normal", "hover", "pressed" }) {
		p_button->add_theme_style_override(state, box);
	}
	p_button->add_theme_font_size_override("font_size", int(10 * EDSCALE));
	p_button->set_focus_mode(Control::FOCUS_NONE);
	p_button->set_default_cursor_shape(Control::CURSOR_ARROW);
	p_button->hide();
}

// ---------------------------------------------------------------------------
// StudioDockWindow

StudioDockWindow::StudioDockWindow() {
	set_clip_contents(true);
	set_mouse_filter(MOUSE_FILTER_STOP);
	set_focus_mode(FOCUS_NONE);

	frame_style.instantiate();
	frame_style->set_bg_color(Color(0.11, 0.115, 0.145));
	frame_style->set_border_color(Color(0.32, 0.34, 0.4));
	frame_style->set_border_width_all(Math::round(1 * EDSCALE));
	frame_style->set_corner_radius_all(Math::round(3 * EDSCALE));

	inner = memnew(VBoxContainer);
	inner->add_theme_constant_override("separation", 0);
	add_child(inner);

	header = memnew(Control);
	header->set_mouse_filter(MOUSE_FILTER_PASS); // Presses on the grip drag the window.
	header->set_custom_minimum_size(Size2(0, _header_height()));
	inner->add_child(header);

	shade_button = memnew(Button);
	shade_button->set_tooltip_text(TTRC("Collapse to the title bar, or expand."));
	shade_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDockWindow::_shade_pressed));

	maximize_button = memnew(Button);
	maximize_button->set_tooltip_text(TTRC("Fill the workspace, or restore (also: double-click the title bar)."));
	maximize_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDockWindow::_maximize_pressed));

	scroll = memnew(ScrollContainer);
	scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_AUTO);
	scroll->set_vertical_scroll_mode(ScrollContainer::SCROLL_MODE_AUTO);
	inner->add_child(scroll);

	// After the content, so they draw over it.
	for (Button *button : { shade_button, maximize_button }) {
		_style_window_button(button);
		add_child(button);
	}
	set_process_input(true);
	_update_buttons();
}

void StudioDockWindow::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_RESIZED: {
			_layout_inner();
			queue_redraw();
		} break;
		case NOTIFICATION_DRAW: {
			const Size2 size = get_size();
			draw_style_box(frame_style, Rect2(Point2(), size)); // The same flat edge whether focused or not.
			const Point2 grip(size.x * 0.5, BORDER * EDSCALE + _header_height() * 0.5);
			for (int i = -2; i <= 2; i++) {
				draw_circle(grip + Vector2(i * 6 * EDSCALE, 0), 1.3 * EDSCALE, Color(1, 1, 1, 0.3));
			}
		} break;
	}
}

real_t StudioDockWindow::_header_height() const {
	return 8 * EDSCALE;
}

real_t StudioDockWindow::_shaded_height() const {
	return _header_height() + 2 * BORDER * EDSCALE;
}

void StudioDockWindow::_layout_inner() {
	const real_t b = BORDER * EDSCALE;
	inner->set_position(Point2(b, b));
	inner->set_size(get_size() - Size2(2 * b, 2 * b));
	const Size2 button(18 * EDSCALE, 16 * EDSCALE);
	maximize_button->set_position(Point2(get_size().x - b - button.x, b));
	maximize_button->set_size(button);
	shade_button->set_position(Point2(get_size().x - b - button.x * 2 - 2 * EDSCALE, b));
	shade_button->set_size(button);
}

void StudioDockWindow::_update_buttons() {
	shade_button->set_text(shaded ? U"\u25B8" : U"\u2013");
	maximize_button->set_text(maximized ? U"\u2750" : U"\u25A1");
}

void StudioDockWindow::set_title(const String &p_title) {
	title_text = p_title;
	header->set_tooltip_text(p_title); // The only place the name shows.
}

String StudioDockWindow::get_title() const {
	return title_text;
}

void StudioDockWindow::set_content(Control *p_content) {
	p_content->set_h_size_flags(SIZE_EXPAND_FILL);
	p_content->set_v_size_flags(SIZE_EXPAND_FILL);
	scroll->add_child(p_content);
}

void StudioDockWindow::set_fraction(const Rect2 &p_fraction) {
	fraction = p_fraction;
	apply_layout();
}

void StudioDockWindow::apply_layout() {
	if (!canvas) {
		return;
	}
	const Size2 cs = canvas->get_size();
	if (cs.x < 2 || cs.y < 2) {
		return;
	}
	Rect2 r;
	if (maximized) {
		r = Rect2(Point2(), cs);
	} else {
		r = Rect2(fraction.position * cs, fraction.size * cs);
		r.size = r.size.max(min_px * EDSCALE).min(cs);
		if (shaded) {
			r.size.y = _shaded_height();
		}
		// Keep the title bar reachable after the canvas shrinks.
		r.position.x = CLAMP(r.position.x, MIN(0.0, cs.x - r.size.x), MAX(0.0, cs.x - r.size.x));
		r.position.y = CLAMP(r.position.y, 0.0, MAX(0.0, cs.y - r.size.y));
	}
	applying = true;
	set_position(r.position);
	set_size(r.size);
	applying = false;
	scroll->set_visible(!shaded);
	_layout_inner();
}

void StudioDockWindow::reset_layout() {
	fraction = default_fraction;
	shaded = false;
	maximized = false;
	_update_buttons();
	apply_layout();
}

// Shade and maximize show only while the pointer is over the top of this window.
void StudioDockWindow::input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_null() || !is_visible_in_tree()) {
		return;
	}
	const Point2 at = motion->get_global_position() - get_global_position();
	const Control *hovered = get_viewport()->gui_get_hovered_control();
	const bool show = hovered && (hovered == this || is_ancestor_of(hovered)) && Rect2(0, 0, get_size().x, 30 * EDSCALE).has_point(at);
	for (Button *button : { shade_button, maximize_button }) {
		button->set_visible(show);
	}
}

void StudioDockWindow::set_focused(bool p_focused) {
	if (focused != p_focused) {
		focused = p_focused;
		queue_redraw();
	}
}

void StudioDockWindow::set_shaded(bool p_shaded) {
	if (shaded == p_shaded) {
		return;
	}
	shaded = p_shaded;
	_update_buttons();
	apply_layout();
}

void StudioDockWindow::set_maximized(bool p_maximized) {
	if (maximized == p_maximized) {
		return;
	}
	maximized = p_maximized;
	_update_buttons();
	apply_layout();
	if (canvas) {
		canvas->raise_window(this);
	}
}

void StudioDockWindow::_shade_pressed() {
	set_shaded(!shaded);
	if (canvas) {
		canvas->save_layout();
	}
}

void StudioDockWindow::_maximize_pressed() {
	set_maximized(!maximized);
	if (canvas) {
		canvas->save_layout();
	}
}

void StudioDockWindow::_store_rect(const Rect2 &p_px_rect) {
	if (!canvas) {
		return;
	}
	const Size2 cs = canvas->get_size();
	if (cs.x < 2 || cs.y < 2) {
		return;
	}
	fraction.position = p_px_rect.position / cs;
	fraction.size.x = p_px_rect.size.x / cs.x;
	if (!shaded) {
		fraction.size.y = p_px_rect.size.y / cs.y;
	}
}

int StudioDockWindow::_edges_at(const Point2 &p_pos) const {
	const Size2 s = get_size();
	if (p_pos.x < 0 || p_pos.y < 0 || p_pos.x > s.x || p_pos.y > s.y) {
		return 0;
	}
	const real_t b = BORDER * EDSCALE;
	const real_t c = CORNER * EDSCALE;
	const bool near_y = p_pos.y < b || p_pos.y > s.y - b;
	const bool near_x = p_pos.x < b || p_pos.x > s.x - b;
	int edges = 0;
	if (p_pos.x < b || (near_y && p_pos.x < c)) {
		edges |= EDGE_LEFT;
	}
	if (p_pos.x > s.x - b || (near_y && p_pos.x > s.x - c)) {
		edges |= EDGE_RIGHT;
	}
	if (!shaded) {
		if (p_pos.y < b || (near_x && p_pos.y < c)) {
			edges |= EDGE_TOP;
		}
		if (p_pos.y > s.y - b || (near_x && p_pos.y > s.y - c)) {
			edges |= EDGE_BOTTOM;
		}
	}
	return edges;
}

Control::CursorShape StudioDockWindow::get_cursor_shape(const Point2 &p_pos) const {
	if (maximized || drag_mode == DRAG_MOVE) {
		return CURSOR_ARROW;
	}
	const int edges = drag_mode == DRAG_RESIZE ? drag_edges : _edges_at(p_pos);
	const bool h = edges & (EDGE_LEFT | EDGE_RIGHT);
	const bool v = edges & (EDGE_TOP | EDGE_BOTTOM);
	if (h && v) {
		const bool main_diagonal = ((edges & EDGE_LEFT) && (edges & EDGE_TOP)) || ((edges & EDGE_RIGHT) && (edges & EDGE_BOTTOM));
		return main_diagonal ? CURSOR_FDIAGSIZE : CURSOR_BDIAGSIZE;
	}
	if (h) {
		return CURSOR_HSIZE;
	}
	if (v) {
		return CURSOR_VSIZE;
	}
	return CURSOR_ARROW;
}

void StudioDockWindow::gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->get_button_index() == MouseButton::LEFT) {
		if (mb->is_pressed()) {
			if (canvas) {
				canvas->raise_window(this);
			}
			const Point2 pos = mb->get_position();
			const int edges = maximized ? 0 : _edges_at(pos);
			const bool in_header = pos.y <= BORDER * EDSCALE + _header_height();
			if (in_header && edges == 0 && mb->is_double_click()) {
				_maximize_pressed();
				accept_event();
				return;
			}
			if (!canvas || (edges == 0 && (!in_header || maximized))) {
				return;
			}
			drag_mode = edges ? DRAG_RESIZE : DRAG_MOVE;
			drag_edges = edges;
			drag_start_mouse = canvas->get_local_mouse_position();
			drag_start_rect = Rect2(get_position(), get_size());
			accept_event();
		} else if (drag_mode != DRAG_NONE) {
			_end_drag();
			accept_event();
		}
		return;
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid() && drag_mode != DRAG_NONE) {
		_drag_motion(mm);
		accept_event();
	}
}

void StudioDockWindow::_drag_motion(const Ref<InputEventMouse> &p_event) {
	if (!canvas || !(p_event->get_button_mask().has_flag(MouseButtonMask::LEFT))) {
		_end_drag();
		return;
	}
	const Size2 cs = canvas->get_size();
	const Vector2 delta = canvas->get_local_mouse_position() - drag_start_mouse;
	const bool snap = !p_event->is_alt_pressed(); // Hold Alt to move freely.
	const Size2 min_size = min_px * EDSCALE;
	Rect2 r = drag_start_rect;
	int edges = 0;
	if (drag_mode == DRAG_MOVE) {
		r.position += delta;
		r.position.x = CLAMP(r.position.x, 40 * EDSCALE - r.size.x, cs.x - 40 * EDSCALE);
		r.position.y = CLAMP(r.position.y, 0.0, MAX(0.0, cs.y - _header_height()));
	} else {
		edges = drag_edges;
		if (edges & EDGE_LEFT) {
			const real_t right = drag_start_rect.get_end().x;
			r.position.x = MIN(drag_start_rect.position.x + delta.x, right - min_size.x);
			r.size.x = right - r.position.x;
		}
		if (edges & EDGE_RIGHT) {
			r.size.x = MAX(min_size.x, drag_start_rect.size.x + delta.x);
		}
		if (edges & EDGE_TOP) {
			const real_t bottom = drag_start_rect.get_end().y;
			r.position.y = MIN(drag_start_rect.position.y + delta.y, bottom - min_size.y);
			r.size.y = bottom - r.position.y;
		}
		if (edges & EDGE_BOTTOM) {
			r.size.y = MAX(min_size.y, drag_start_rect.size.y + delta.y);
		}
	}
	if (snap) {
		r = canvas->snap_rect(this, r, edges, min_size);
	} else {
		canvas->clear_guides();
	}
	applying = true;
	set_position(r.position);
	set_size(r.size);
	applying = false;
	_layout_inner();
	_store_rect(r);
}

void StudioDockWindow::_end_drag() {
	drag_mode = DRAG_NONE;
	drag_edges = 0;
	if (canvas) {
		canvas->clear_guides();
		canvas->save_layout();
	}
}

// ---------------------------------------------------------------------------
// StudioDockCanvas

Vector<StudioDockCanvas *> StudioDockCanvas::canvases;

StudioDockCanvas::Overlay::Overlay() {
	set_mouse_filter(MOUSE_FILTER_IGNORE);
	set_anchors_and_offsets_preset(PRESET_FULL_RECT);
}

void StudioDockCanvas::Overlay::_notification(int p_what) {
	if (p_what == NOTIFICATION_DRAW) {
		for (const Guide &guide : guides) {
			const Color color = Color(1.0, 0.82, 0.25, 0.95);
			if (guide.vertical) {
				draw_line(Point2(guide.pos, guide.from), Point2(guide.pos, guide.to), color, MAX(1.0, Math::round(1.5 * EDSCALE)));
			} else {
				draw_line(Point2(guide.from, guide.pos), Point2(guide.to, guide.pos), color, MAX(1.0, Math::round(1.5 * EDSCALE)));
			}
		}
	}
}

StudioDockCanvas::StudioDockCanvas() {
	set_clip_contents(true);
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_v_size_flags(SIZE_EXPAND_FILL);
	set_mouse_filter(MOUSE_FILTER_PASS);
	set_process_input(true);
	overlay = memnew(Overlay);
	add_child(overlay);
	canvases.push_back(this);
}

StudioDockCanvas::~StudioDockCanvas() {
	canvases.erase(this);
}

void StudioDockCanvas::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_RESIZED:
		case NOTIFICATION_VISIBILITY_CHANGED: {
			Vector<StudioDockWindow *> windows;
			_windows(windows);
			for (StudioDockWindow *dock_win : windows) {
				dock_win->apply_layout();
			}
		} break;
		case NOTIFICATION_DRAW: {
			draw_rect(Rect2(Point2(), get_size()), Color(0.07, 0.075, 0.09));
		} break;
	}
}

void StudioDockCanvas::_windows(Vector<StudioDockWindow *> &r_windows) const {
	for (int i = 0; i < get_child_count(); i++) {
		StudioDockWindow *dock_win = Object::cast_to<StudioDockWindow>(get_child(i));
		if (dock_win) {
			r_windows.push_back(dock_win);
		}
	}
}

void StudioDockCanvas::_load_saved() {
	if (saved_loaded) {
		return;
	}
	saved_loaded = true;
	saved_page.clear();
	if (page_id.is_empty() || !FileAccess::exists(LAYOUT_PATH)) {
		return;
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(LAYOUT_PATH)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary root = json->get_data();
	if (root.get("pages", Variant()).get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary pages = root["pages"];
	if (pages.has(page_id) && pages[page_id].get_type() == Variant::DICTIONARY) {
		saved_page = pages[page_id];
	}
}

void StudioDockCanvas::_apply_saved(StudioDockWindow *p_window) {
	if (!saved_page.has(p_window->window_id) || saved_page[p_window->window_id].get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary entry = saved_page[p_window->window_id];
	const real_t w = entry.get("w", 0.0);
	const real_t h = entry.get("h", 0.0);
	if (w > 0.02 && h > 0.0) {
		p_window->fraction = Rect2(real_t(entry.get("x", 0.0)), real_t(entry.get("y", 0.0)), w, h);
		p_window->shaded = entry.get("shaded", false);
		p_window->maximized = entry.get("maximized", false);
		p_window->z_hint = entry.get("z", p_window->z_hint);
	}
}

// The page ID can be set after windows were added (a page that learns its kind late): their saved layout loads now.
void StudioDockCanvas::set_page_id(const String &p_page_id) {
	page_id = p_page_id;
	saved_loaded = false;
	_load_saved();
	Vector<StudioDockWindow *> windows;
	_windows(windows);
	for (StudioDockWindow *dock_win : windows) {
		_apply_saved(dock_win);
		dock_win->_update_buttons();
		dock_win->apply_layout();
	}
	_reorder();
}

StudioDockWindow *StudioDockCanvas::get_window(const String &p_id) const {
	Vector<StudioDockWindow *> windows;
	_windows(windows);
	for (StudioDockWindow *dock_win : windows) {
		if (dock_win->window_id == p_id) {
			return dock_win;
		}
	}
	return nullptr;
}

StudioDockWindow *StudioDockCanvas::add_window(const String &p_id, const String &p_title, Control *p_content, const Rect2 &p_default, const Size2 &p_min_size) {
	_load_saved();
	StudioDockWindow *dock_win = memnew(StudioDockWindow);
	dock_win->canvas = this;
	dock_win->window_id = p_id;
	dock_win->default_fraction = p_default;
	dock_win->fraction = p_default;
	dock_win->min_px = p_min_size;
	Vector<StudioDockWindow *> existing;
	_windows(existing);
	dock_win->z_hint = existing.size();
	dock_win->default_z = existing.size();
	dock_win->set_title(p_title);
	if (p_content) {
		dock_win->set_content(p_content);
	}
	_apply_saved(dock_win);
	dock_win->_update_buttons();
	add_child(dock_win);
	_reorder();
	dock_win->apply_layout();
	return dock_win;
}

struct ZOrder {
	bool operator()(const StudioDockWindow *p_a, const StudioDockWindow *p_b) const {
		return p_a->get_z_hint() < p_b->get_z_hint();
	}
};

// Children are kept in z order (the last is in front); the guide overlay stays on top of them all.
void StudioDockCanvas::_reorder() {
	Vector<StudioDockWindow *> windows;
	_windows(windows);
	windows.sort_custom<ZOrder>();
	for (int i = 0; i < windows.size(); i++) {
		move_child(windows[i], i);
	}
	move_child(overlay, get_child_count() - 1);
}

void StudioDockCanvas::raise_window(StudioDockWindow *p_window) {
	if (!p_window) {
		return;
	}
	if (focused_window && focused_window != p_window) {
		focused_window->set_focused(false);
	}
	focused_window = p_window;
	p_window->set_focused(true);
	if (get_child(get_child_count() - 2) != p_window) { // The overlay is the last child.
		move_child(p_window, get_child_count() - 2);
		int z = 0;
		Vector<StudioDockWindow *> windows;
		_windows(windows);
		for (StudioDockWindow *dock_win : windows) {
			dock_win->z_hint = z++;
		}
		save_layout();
	}
}

void StudioDockCanvas::input(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_null() || !mb->is_pressed() || !is_visible_in_tree() || !get_global_rect().has_point(mb->get_position())) {
		return;
	}
	for (int i = get_child_count() - 1; i >= 0; i--) {
		StudioDockWindow *dock_win = Object::cast_to<StudioDockWindow>(get_child(i));
		if (dock_win && dock_win->is_visible() && dock_win->get_global_rect().has_point(mb->get_position())) {
			raise_window(dock_win); // A click anywhere inside a window brings it to the front.
			return;
		}
	}
}

void StudioDockCanvas::_build_targets(const StudioDockWindow *p_skip, Vector<Target> &r_x, Vector<Target> &r_y) const {
	const Size2 cs = get_size();
	r_x.push_back({ 0, 0, cs.y });
	r_x.push_back({ cs.x, 0, cs.y });
	r_y.push_back({ 0, 0, cs.x });
	r_y.push_back({ cs.y, 0, cs.x });
	Vector<StudioDockWindow *> windows;
	_windows(windows);
	for (const StudioDockWindow *dock_win : windows) {
		if (dock_win == p_skip || !dock_win->is_visible()) {
			continue;
		}
		const Rect2 wr(dock_win->get_position(), dock_win->get_size());
		r_x.push_back({ wr.position.x, wr.position.y, wr.get_end().y });
		r_x.push_back({ wr.get_end().x, wr.position.y, wr.get_end().y });
		r_y.push_back({ wr.position.y, wr.position.x, wr.get_end().x });
		r_y.push_back({ wr.get_end().y, wr.position.x, wr.get_end().x });
	}
}

// The best target within SNAP_DISTANCE of p_value, or -1. r_delta is the move that lands on it.
static int _best_target(const Vector<real_t> &p_values, const Vector<real_t> &p_targets, real_t &r_delta, int &r_value_index) {
	const real_t range = SNAP_DISTANCE * EDSCALE;
	int best = -1;
	real_t best_abs = range + 0.001;
	for (int v = 0; v < p_values.size(); v++) {
		for (int t = 0; t < p_targets.size(); t++) {
			const real_t d = p_targets[t] - p_values[v];
			if (Math::abs(d) < best_abs) {
				best_abs = Math::abs(d);
				best = t;
				r_delta = d;
				r_value_index = v;
			}
		}
	}
	return best;
}

Rect2 StudioDockCanvas::snap_rect(const StudioDockWindow *p_window, Rect2 p_rect, int p_edges, const Size2 &p_min_size) {
	Vector<Target> tx, ty;
	_build_targets(p_window, tx, ty);
	Vector<real_t> tx_values, ty_values;
	for (const Target &t : tx) {
		tx_values.push_back(t.value);
	}
	for (const Target &t : ty) {
		ty_values.push_back(t.value);
	}
	overlay->guides.clear();
	const bool move = p_edges == 0;
	real_t delta = 0;
	int which = 0;

	// Horizontal axis (vertical guide lines).
	Vector<real_t> xs;
	if (move || (p_edges & StudioDockWindow::EDGE_LEFT)) {
		xs.push_back(p_rect.position.x);
	}
	if (move || (p_edges & StudioDockWindow::EDGE_RIGHT)) {
		xs.push_back(p_rect.get_end().x);
	}
	if (!xs.is_empty()) {
		const int t = _best_target(xs, tx_values, delta, which);
		if (t >= 0) {
			const bool is_left = (move && which == 0) || (!move && (p_edges & StudioDockWindow::EDGE_LEFT) && !(p_edges & StudioDockWindow::EDGE_RIGHT));
			if (move) {
				p_rect.position.x += delta;
			} else if (is_left) {
				const real_t right = p_rect.get_end().x;
				p_rect.position.x = MIN(p_rect.position.x + delta, right - p_min_size.x);
				p_rect.size.x = right - p_rect.position.x;
			} else {
				p_rect.size.x = MAX(p_min_size.x, p_rect.size.x + delta);
			}
			Guide guide;
			guide.vertical = true;
			guide.pos = tx[t].value;
			guide.from = MIN(tx[t].from, p_rect.position.y);
			guide.to = MAX(tx[t].to, p_rect.get_end().y);
			overlay->guides.push_back(guide);
		}
	}

	// Vertical axis (horizontal guide lines).
	Vector<real_t> ys;
	if (move || (p_edges & StudioDockWindow::EDGE_TOP)) {
		ys.push_back(p_rect.position.y);
	}
	if (move || (p_edges & StudioDockWindow::EDGE_BOTTOM)) {
		ys.push_back(p_rect.get_end().y);
	}
	if (!ys.is_empty()) {
		const int t = _best_target(ys, ty_values, delta, which);
		if (t >= 0) {
			const bool is_top = (move && which == 0) || (!move && (p_edges & StudioDockWindow::EDGE_TOP) && !(p_edges & StudioDockWindow::EDGE_BOTTOM));
			if (move) {
				p_rect.position.y += delta;
			} else if (is_top) {
				const real_t bottom = p_rect.get_end().y;
				p_rect.position.y = MIN(p_rect.position.y + delta, bottom - p_min_size.y);
				p_rect.size.y = bottom - p_rect.position.y;
			} else {
				p_rect.size.y = MAX(p_min_size.y, p_rect.size.y + delta);
			}
			Guide guide;
			guide.vertical = false;
			guide.pos = ty[t].value;
			guide.from = MIN(ty[t].from, p_rect.position.x);
			guide.to = MAX(ty[t].to, p_rect.get_end().x);
			overlay->guides.push_back(guide);
		}
	}
	overlay->queue_redraw();
	return p_rect;
}

void StudioDockCanvas::clear_guides() {
	if (!overlay->guides.is_empty()) {
		overlay->guides.clear();
		overlay->queue_redraw();
	}
}

void StudioDockCanvas::reset_layout() {
	Vector<StudioDockWindow *> windows;
	_windows(windows);
	for (StudioDockWindow *dock_win : windows) {
		dock_win->z_hint = dock_win->default_z;
		dock_win->reset_layout();
	}
	_reorder();
	save_layout();
}

void StudioDockCanvas::save_layout() {
	if (page_id.is_empty() || get_child_count() < 2) {
		return;
	}
	Dictionary root;
	String old_text;
	if (FileAccess::exists(LAYOUT_PATH)) {
		old_text = FileAccess::get_file_as_string(LAYOUT_PATH);
		Ref<JSON> json;
		json.instantiate();
		if (json->parse(old_text) == OK && json->get_data().get_type() == Variant::DICTIONARY) {
			root = json->get_data();
		}
	}
	Dictionary pages;
	if (root.get("pages", Variant()).get_type() == Variant::DICTIONARY) {
		pages = root["pages"];
	}
	Dictionary page;
	Vector<StudioDockWindow *> windows;
	_windows(windows);
	for (int i = 0; i < windows.size(); i++) {
		const StudioDockWindow *dock_win = windows[i];
		Dictionary entry;
		const Rect2 f = dock_win->fraction;
		entry["x"] = Math::snapped(f.position.x, 0.0001);
		entry["y"] = Math::snapped(f.position.y, 0.0001);
		entry["w"] = Math::snapped(f.size.x, 0.0001);
		entry["h"] = Math::snapped(f.size.y, 0.0001);
		entry["shaded"] = dock_win->shaded;
		entry["maximized"] = dock_win->maximized;
		entry["z"] = i;
		page[dock_win->window_id] = entry;
	}
	pages[page_id] = page;
	root["version"] = 1;
	root["pages"] = pages;
	saved_page = page;
	saved_loaded = true;
	const String text = JSON::stringify(root, "\t", false) + "\n";
	if (text == old_text) {
		return;
	}
	Ref<FileAccess> file = FileAccess::open(LAYOUT_PATH, FileAccess::WRITE);
	if (file.is_valid()) {
		file->store_string(text);
	}
}

void StudioDockCanvas::reset_visible_layouts() {
	for (StudioDockCanvas *canvas : canvases) {
		if (canvas->is_visible_in_tree()) {
			canvas->reset_layout();
		}
	}
}
