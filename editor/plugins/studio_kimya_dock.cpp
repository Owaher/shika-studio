/**************************************************************************/
/*  studio_kimya_dock.cpp                                               */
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

#include "studio_kimya_dock.h"

#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/style_box_flat.h"

// 1 was the split-and-tab dock; 3 merged Nodes' timeline and curves windows. A page saved with windows that no longer
// exist falls back to its defaults; other pages keep their arrangement.
static constexpr int LAYOUT_SCHEMA_VERSION = 3;
static constexpr int SNAP_DISTANCE = 12;
static constexpr int CORNER_REACH = 14;

static Dictionary _read_layout() {
	if (!FileAccess::exists(StudioKimyaDock::PATH)) {
		return Dictionary();
	}
	const Variant data = JSON::parse_string(FileAccess::get_file_as_string(StudioKimyaDock::PATH));
	return data.get_type() == Variant::DICTIONARY ? Dictionary(data) : Dictionary();
}

// Replaces one page's entry (an empty one removes it), keeping the other pages.
static void _write_page(const String &p_page, const Dictionary &p_entry) {
	Dictionary data = _read_layout();
	const Variant pages_value = data.get("pages", Variant());
	Dictionary pages = pages_value.get_type() == Variant::DICTIONARY ? Dictionary(pages_value) : Dictionary();
	if (p_entry.is_empty()) {
		if (!pages.has(p_page)) {
			return;
		}
		pages.erase(p_page);
	} else {
		pages[p_page] = p_entry;
	}
	data["schema_version"] = LAYOUT_SCHEMA_VERSION;
	data["pages"] = pages;
	DirAccess::make_dir_recursive_absolute("res://data");
	const Ref<FileAccess> file = FileAccess::open(StudioKimyaDock::PATH, FileAccess::WRITE);
	if (file.is_null() || !file->store_string(JSON::stringify(data, "\t", false) + "\n")) {
		ERR_PRINT(vformat("Kimya: couldn't write %s.", StudioKimyaDock::PATH));
	}
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaWindow.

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

real_t StudioKimyaWindow::header_height() {
	return Math::round(8 * EDSCALE);
}

real_t StudioKimyaWindow::frame_width() {
	return Math::round(5 * EDSCALE);
}

void StudioKimyaWindow::setup(StudioKimyaDock *p_dock, const String &p_title, Control *p_content) {
	dock = p_dock;
	grip->set_tooltip_text(p_title); // The only place the name shows.
	body->add_child(p_content);
	p_content->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
}

bool StudioKimyaEdges::has_point(const Point2 &p_point) const {
	return Rect2(Point2(), get_size()).has_point(p_point) && window->_edges_at(p_point) != 0;
}

Control::CursorShape StudioKimyaEdges::get_cursor_shape(const Point2 &p_position) const {
	return window->get_cursor_shape(p_position);
}

void StudioKimyaWindow::set_flush() {
	flush = true;
	edge_overlay->show();
	notification(NOTIFICATION_RESIZED);
}

void StudioKimyaWindow::set_active(bool p_active) {
	if (active != p_active) {
		active = p_active;
		queue_redraw();
	}
}

void StudioKimyaWindow::set_state(bool p_collapsed, bool p_maximized) {
	collapsed = p_collapsed;
	maximized = p_maximized;
	body->set_visible(!collapsed);
	collapse_button->set_text(collapsed ? String(U"\u25BD") : String(U"\u2013"));
	maximize_button->set_text(maximized ? String(U"\u2750") : String(U"\u25A1"));
	queue_redraw();
}

int StudioKimyaWindow::_edges_at(const Point2 &p_position) const {
	if (maximized) {
		return 0;
	}
	const Size2 size = get_size();
	const real_t frame = frame_width();
	const real_t corner = CORNER_REACH * EDSCALE;
	const bool near_x = p_position.x < frame || p_position.x > size.x - frame;
	const bool near_y = p_position.y < frame || p_position.y > size.y - frame;
	if (!near_x && !near_y) {
		return 0;
	}
	int edges = 0;
	if (p_position.x < (near_y ? corner : frame)) {
		edges |= StudioKimyaDock::EDGE_LEFT;
	} else if (p_position.x > size.x - (near_y ? corner : frame)) {
		edges |= StudioKimyaDock::EDGE_RIGHT;
	}
	if (!collapsed) { // A shaded window only changes width.
		if (p_position.y < (near_x ? corner : frame)) {
			edges |= StudioKimyaDock::EDGE_TOP;
		} else if (p_position.y > size.y - (near_x ? corner : frame)) {
			edges |= StudioKimyaDock::EDGE_BOTTOM;
		}
	}
	return edges;
}

void StudioKimyaWindow::gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		const Point2 at = button->get_position();
		if (!button->is_pressed()) {
			dock->window_drag_end();
		} else {
			const int edges = _edges_at(at);
			if (edges != 0) {
				dock->window_drag_begin(this, edges, get_position() + at);
			} else if (at.y <= header_height() + frame_width()) {
				if (button->is_double_click()) {
					dock->window_toggle(this, true);
				} else if (!maximized) {
					dock->window_drag_begin(this, 0, get_position() + at);
				}
			}
		}
		accept_event();
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_null()) {
		return;
	}
	if (motion->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
		dock->window_drag_to(get_position() + motion->get_position());
		accept_event();
		return;
	}
	const int edges = _edges_at(motion->get_position());
	const bool horizontal = edges & (StudioKimyaDock::EDGE_LEFT | StudioKimyaDock::EDGE_RIGHT);
	const bool vertical = edges & (StudioKimyaDock::EDGE_TOP | StudioKimyaDock::EDGE_BOTTOM);
	CursorShape shape = CURSOR_ARROW;
	if (horizontal && vertical) {
		const bool falling = bool(edges & StudioKimyaDock::EDGE_LEFT) == bool(edges & StudioKimyaDock::EDGE_TOP);
		shape = falling ? CURSOR_FDIAGSIZE : CURSOR_BDIAGSIZE;
	} else if (horizontal) {
		shape = CURSOR_HSIZE;
	} else if (vertical) {
		shape = CURSOR_VSIZE;
	}
	set_default_cursor_shape(shape);
}

// Shade and maximize show only while the pointer is over the top of this window.
void StudioKimyaWindow::input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_null() || !is_visible_in_tree()) {
		return;
	}
	const Point2 at = motion->get_global_position() - get_global_position();
	const Control *hovered = get_viewport()->gui_get_hovered_control();
	const bool show = hovered && (hovered == this || is_ancestor_of(hovered)) && Rect2(0, 0, get_size().x, 30 * EDSCALE).has_point(at);
	for (Button *button : { collapse_button, maximize_button }) {
		button->set_visible(show);
	}
}

void StudioKimyaWindow::_collapse_pressed() {
	dock->window_toggle(this, false);
}

void StudioKimyaWindow::_maximize_pressed() {
	dock->window_toggle(this, true);
}

void StudioKimyaWindow::_notification(int p_what) {
	const real_t frame = frame_width();
	const real_t header = header_height();
	if (p_what == NOTIFICATION_RESIZED || p_what == NOTIFICATION_ENTER_TREE || p_what == NOTIFICATION_THEME_CHANGED) {
		const Size2 size = get_size();
		const Size2 button(18 * EDSCALE, 16 * EDSCALE);
		maximize_button->set_position(Point2(size.x - frame - button.x, frame));
		maximize_button->set_size(button);
		collapse_button->set_position(Point2(size.x - frame - button.x * 2 - 2 * EDSCALE, frame));
		collapse_button->set_size(button);
		grip->set_position(Point2(frame, frame));
		grip->set_size(Size2(MAX(size.x - frame * 2, real_t(1)), header));
		const real_t side = flush ? MAX(1, int(EDSCALE)) : frame; // Flush: only the 1 px border stays.
		body->set_position(Point2(side, frame + header));
		body->set_size(Size2(MAX(size.x - side * 2, real_t(0)), MAX(size.y - frame - header - side, real_t(0))));
		edge_overlay->set_position(Point2());
		edge_overlay->set_size(size);
		queue_redraw();
	} else if (p_what == NOTIFICATION_DRAW) {
		const Size2 size = get_size();
		draw_rect(Rect2(Point2(), size), Color(0.13, 0.14, 0.17));
		const real_t width = MAX(1, int(EDSCALE));
		draw_rect(Rect2(Point2(), size).grow(-width * 0.5), Color(1, 1, 1, 0.16), false, width); // Active or not.
		const Point2 centre(size.x * 0.5, frame + header * 0.5);
		for (int i = -2; i <= 2; i++) {
			draw_circle(centre + Vector2(i * 6 * EDSCALE, 0), 1.3 * EDSCALE, Color(1, 1, 1, 0.3));
		}
	}
}

StudioKimyaWindow::StudioKimyaWindow() {
	set_clip_contents(true);
	grip = memnew(Control);
	grip->set_mouse_filter(MOUSE_FILTER_PASS); // Presses on it drag the window.
	add_child(grip);
	collapse_button = memnew(Button);
	collapse_button->set_tooltip_text(TTR("Shade: keep only the header."));
	collapse_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaWindow::_collapse_pressed));
	maximize_button = memnew(Button);
	maximize_button->set_tooltip_text(TTR("Maximize / restore (or double-click the header)."));
	maximize_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaWindow::_maximize_pressed));
	body = memnew(Control);
	body->set_clip_contents(true);
	add_child(body);
	edge_overlay = memnew(StudioKimyaEdges);
	edge_overlay->window = this;
	edge_overlay->set_mouse_filter(MOUSE_FILTER_PASS); // The window handles the press, in the same coordinates.
	edge_overlay->hide();
	add_child(edge_overlay);
	// After the content, so they draw over it.
	for (Button *button : { collapse_button, maximize_button }) {
		_style_window_button(button);
		add_child(button);
	}
	set_process_input(true);
	set_state(false, false);
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaDock.

int StudioKimyaDock::_find_panel(const String &p_id) const {
	for (int i = 0; i < panels.size(); i++) {
		if (panels[i].id == p_id) {
			return i;
		}
	}
	return -1;
}

int StudioKimyaDock::_find_window(const StudioKimyaWindow *p_window) const {
	for (int i = 0; i < panels.size(); i++) {
		if (panels[i].window == p_window) {
			return i;
		}
	}
	return -1;
}

void StudioKimyaDock::setup(const String &p_page, const Callable &p_changed) {
	page = p_page;
	changed = p_changed;
}

void StudioKimyaDock::set_panel_flush(const String &p_id) {
	const int index = _find_panel(p_id);
	if (index >= 0) {
		panels[index].window->set_flush();
	}
}

void StudioKimyaDock::add_panel(const String &p_id, const String &p_title, Control *p_content, const Rect2 &p_rect, bool p_hidden) {
	ERR_FAIL_NULL(p_content);
	Panel panel;
	panel.id = p_id;
	panel.window = memnew(StudioKimyaWindow);
	panel.rect = p_rect;
	panel.default_rect = p_rect;
	panel.hidden = p_hidden;
	panel.default_hidden = p_hidden;
	add_child(panel.window);
	panel.window->setup(this, p_title, p_content);
	panels.push_back(panel);
	move_child(guides, -1);
}

// Both edges are rounded from the canvas size, so windows that share an edge stay flush at any size.
Rect2 StudioKimyaDock::_pixel_rect(const Rect2 &p_fraction) const {
	const Size2 size = get_size();
	const Point2 from = (p_fraction.position * size).round();
	const Point2 to = (p_fraction.get_end() * size).round();
	return Rect2(from, to - from);
}

void StudioKimyaDock::_apply_panel(int p_panel) {
	const Panel &panel = panels[p_panel];
	StudioKimyaWindow *window = panel.window;
	window->set_visible(!panel.hidden);
	window->set_state(panel.collapsed, panel.maximized);
	Rect2 rect = panel.maximized ? Rect2(Point2(), get_size()) : _pixel_rect(panel.rect);
	if (panel.collapsed) {
		rect.size.y = StudioKimyaWindow::header_height() + StudioKimyaWindow::frame_width() * 2;
	}
	window->set_position(rect.position);
	window->set_size(rect.size);
}

void StudioKimyaDock::_apply() {
	for (int i = 0; i < panels.size(); i++) {
		_apply_panel(i);
	}
}

void StudioKimyaDock::_raise(int p_panel) {
	move_child(panels[p_panel].window, -1);
	move_child(guides, -1);
	for (int i = 0; i < panels.size(); i++) {
		panels[i].window->set_active(i == p_panel);
	}
}

// The windows are listed bottom to top, so the stacking comes back too.
void StudioKimyaDock::_save() const {
	Array windows;
	for (int c = 0; c < get_child_count(); c++) {
		const int index = _find_window(Object::cast_to<StudioKimyaWindow>(get_child(c)));
		if (index < 0) {
			continue;
		}
		const Panel &panel = panels[index];
		Array rect;
		rect.push_back(panel.rect.position.x);
		rect.push_back(panel.rect.position.y);
		rect.push_back(panel.rect.size.x);
		rect.push_back(panel.rect.size.y);
		Dictionary data;
		data["id"] = panel.id;
		data["rect"] = rect;
		data["collapsed"] = panel.collapsed;
		data["maximized"] = panel.maximized;
		data["hidden"] = panel.hidden;
		windows.push_back(data);
	}
	Dictionary entry;
	entry["windows"] = windows;
	_write_page(page, entry);
}

// The file's arrangement, where it names known panels; anything it leaves out keeps its default.
void StudioKimyaDock::load() {
	const Variant pages = _read_layout().get("pages", Variant());
	const Variant entry = pages.get_type() == Variant::DICTIONARY ? Dictionary(pages).get(page, Variant()) : Variant();
	const Variant list = entry.get_type() == Variant::DICTIONARY ? Dictionary(entry).get("windows", Variant()) : Variant();
	if (list.get_type() == Variant::ARRAY) {
		Array windows = list;
		for (int i = 0; i < windows.size(); i++) {
			if (windows[i].get_type() == Variant::DICTIONARY && _find_panel(Dictionary(windows[i]).get("id", String())) < 0) {
				windows = Array(); // From before the windows changed: use the defaults.
				break;
			}
		}
		for (int i = 0; i < windows.size(); i++) {
			if (windows[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary data = windows[i];
			const int index = _find_panel(data.get("id", String()));
			if (index < 0) {
				continue;
			}
			Panel &panel = panels.write[index];
			const Variant rect_value = data.get("rect", Variant());
			const Array rect = rect_value.get_type() == Variant::ARRAY ? Array(rect_value) : Array();
			if (rect.size() == 4) {
				const Size2 size(CLAMP(double(rect[2]), 0.05, 1.0), CLAMP(double(rect[3]), 0.05, 1.0));
				panel.rect = Rect2(Point2(CLAMP(double(rect[0]), 0.0, 1.0 - size.x), CLAMP(double(rect[1]), 0.0, 0.98)), size);
			}
			panel.collapsed = data.get("collapsed", false);
			panel.maximized = data.get("maximized", false);
			panel.hidden = data.get("hidden", panel.default_hidden);
			move_child(panel.window, -1);
		}
	}
	move_child(guides, -1);
	_apply();
}

void StudioKimyaDock::reset() {
	for (int i = 0; i < panels.size(); i++) {
		Panel &panel = panels.write[i];
		panel.rect = panel.default_rect;
		panel.hidden = panel.default_hidden;
		panel.collapsed = false;
		panel.maximized = false;
		panel.window->set_active(false);
		move_child(panel.window, -1);
	}
	move_child(guides, -1);
	_apply();
	_write_page(page, Dictionary());
	if (changed.is_valid()) {
		changed.call();
	}
}

void StudioKimyaDock::_changed() {
	_save();
	if (changed.is_valid()) {
		changed.call();
	}
}

void StudioKimyaDock::set_panel_hidden(const String &p_id, bool p_hidden) {
	const int index = _find_panel(p_id);
	if (index < 0 || panels[index].hidden == p_hidden) {
		return;
	}
	panels.write[index].hidden = p_hidden;
	_apply_panel(index);
	if (!p_hidden) {
		_raise(index); // A window just shown comes to the front.
	}
	_changed();
}

bool StudioKimyaDock::is_panel_hidden(const String &p_id) const {
	const int index = _find_panel(p_id);
	return index < 0 || panels[index].hidden;
}

void StudioKimyaDock::window_toggle(StudioKimyaWindow *p_window, bool p_maximize) {
	const int index = _find_window(p_window);
	if (index < 0) {
		return;
	}
	Panel &panel = panels.write[index];
	if (p_maximize) {
		panel.maximized = !panel.maximized;
		panel.collapsed = false;
	} else {
		panel.collapsed = !panel.collapsed;
		panel.maximized = false;
	}
	drag_panel = -1;
	_apply_panel(index);
	_raise(index);
	_save();
}

void StudioKimyaDock::window_drag_begin(StudioKimyaWindow *p_window, int p_edges, const Point2 &p_at) {
	drag_panel = _find_window(p_window);
	drag_edges = p_edges;
	drag_from = p_at;
	drag_start = Rect2(p_window->get_position(), p_window->get_size());
	drag_moved = false;
}

real_t StudioKimyaDock::_snap(real_t p_value, bool p_vertical, const Rect2 &p_span, real_t &r_distance) const {
	const real_t reach = SNAP_DISTANCE * EDSCALE;
	const int axis = p_vertical ? 0 : 1; // A vertical edge has an x.
	const int other = 1 - axis;
	real_t best = p_value;
	r_distance = reach + 1;
	const auto consider = [&](real_t p_edge) {
		if (Math::abs(p_edge - p_value) < r_distance && Math::abs(p_edge - p_value) <= reach) {
			r_distance = Math::abs(p_edge - p_value);
			best = p_edge;
		}
	};
	consider(0);
	consider(get_size()[axis]);
	for (int i = 0; i < panels.size(); i++) {
		if (i == drag_panel || panels[i].hidden) {
			continue;
		}
		const Rect2 rect(panels[i].window->get_position(), panels[i].window->get_size());
		// Only windows beside the dragged one (or about to be) pull it.
		if (p_span.position[other] > rect.get_end()[other] + reach || p_span.get_end()[other] < rect.position[other] - reach) {
			continue;
		}
		consider(rect.position[axis]);
		consider(rect.get_end()[axis]);
	}
	return best;
}

void StudioKimyaDock::window_drag_to(const Point2 &p_at) {
	if (drag_panel < 0) {
		return;
	}
	const Vector2 delta = p_at - drag_from;
	if (!drag_moved && delta.length() < 2) {
		return;
	}
	drag_moved = true;
	const Size2 canvas = get_size();
	const Size2 smallest = Size2(160, 80) * EDSCALE;
	Rect2 rect = drag_start;
	guide_x = -1;
	guide_y = -1;
	if (drag_edges == 0) {
		rect.position += delta;
		for (int axis = 0; axis < 2; axis++) {
			// Either edge of the window may catch; the closer one wins.
			real_t near_distance = 0;
			real_t far_distance = 0;
			const real_t near_edge = _snap(rect.position[axis], axis == 0, rect, near_distance);
			const real_t far_edge = _snap(rect.get_end()[axis], axis == 0, rect, far_distance);
			const real_t reach = SNAP_DISTANCE * EDSCALE;
			real_t guide = -1;
			if (near_distance <= reach && near_distance <= far_distance) {
				rect.position[axis] = near_edge;
				guide = near_edge;
			} else if (far_distance <= reach) {
				rect.position[axis] = far_edge - rect.size[axis];
				guide = far_edge;
			}
			(axis == 0 ? guide_x : guide_y) = guide;
		}
		const real_t shown = panels[drag_panel].collapsed ? rect.size.y : StudioKimyaWindow::header_height();
		rect.position.x = CLAMP(rect.position.x, real_t(0), MAX(canvas.x - rect.size.x, real_t(0)));
		rect.position.y = CLAMP(rect.position.y, real_t(0), MAX(canvas.y - shown, real_t(0)));
	} else {
		for (int axis = 0; axis < 2; axis++) {
			const int low = axis == 0 ? EDGE_LEFT : EDGE_TOP;
			const int high = axis == 0 ? EDGE_RIGHT : EDGE_BOTTOM;
			if (!(drag_edges & (low | high))) {
				continue;
			}
			const bool moving_low = drag_edges & low;
			const real_t start = moving_low ? drag_start.position[axis] : drag_start.get_end()[axis];
			real_t distance = 0;
			real_t edge = _snap(start + delta[axis], axis == 0, drag_start, distance);
			const bool caught = distance <= SNAP_DISTANCE * EDSCALE;
			if (moving_low) {
				const real_t end = drag_start.get_end()[axis];
				edge = CLAMP(edge, real_t(0), MAX(end - smallest[axis], real_t(0)));
				rect.position[axis] = edge;
				rect.size[axis] = end - edge;
			} else {
				edge = CLAMP(edge, MIN(drag_start.position[axis] + smallest[axis], canvas[axis]), canvas[axis]);
				rect.size[axis] = edge - drag_start.position[axis];
			}
			(axis == 0 ? guide_x : guide_y) = caught ? edge : -1;
		}
	}
	Panel &panel = panels.write[drag_panel];
	if (canvas.x > 0 && canvas.y > 0) {
		const real_t height = panel.collapsed ? panel.rect.size.y : rect.size.y / canvas.y;
		panel.rect = Rect2(rect.position / canvas, Size2(rect.size.x / canvas.x, height));
	}
	_apply_panel(drag_panel);
	guides->queue_redraw();
}

void StudioKimyaDock::window_drag_end() {
	if (drag_panel >= 0 && drag_moved) {
		_save();
	}
	drag_panel = -1;
	guide_x = -1;
	guide_y = -1;
	guides->queue_redraw();
}

void StudioKimyaDock::_draw_guides() {
	const Color color(0.3, 0.8, 1.0);
	const Size2 size = get_size();
	// Kept a pixel inside, so a line on the canvas edge still shows.
	if (guide_x >= 0) {
		const real_t x = CLAMP(guide_x, real_t(1), size.x - 1);
		guides->draw_line(Point2(x, 0), Point2(x, size.y), color, 2 * EDSCALE);
	}
	if (guide_y >= 0) {
		const real_t y = CLAMP(guide_y, real_t(1), size.y - 1);
		guides->draw_line(Point2(0, y), Point2(size.x, y), color, 2 * EDSCALE);
	}
}

void StudioKimyaDock::_focus_changed(Control *p_control) {
	for (int i = 0; p_control && i < panels.size(); i++) {
		if (panels[i].window->is_ancestor_of(p_control)) {
			_raise(i);
			return;
		}
	}
}

void StudioKimyaDock::input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_null() || !button->is_pressed() || (button->get_button_index() != MouseButton::LEFT && button->get_button_index() != MouseButton::RIGHT)) {
		return;
	}
	if (!is_visible_in_tree() || get_window()->get_exclusive_child()) {
		return;
	}
	const Point2 at = button->get_global_position();
	// Topmost first.
	for (int c = get_child_count() - 1; c >= 0; c--) {
		StudioKimyaWindow *window = Object::cast_to<StudioKimyaWindow>(get_child(c));
		if (window && window->is_visible() && window->get_global_rect().has_point(at)) {
			const int index = _find_window(window);
			if (index >= 0) {
				_raise(index);
			}
			return;
		}
	}
}

void StudioKimyaDock::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		const Callable focus = callable_mp(this, &StudioKimyaDock::_focus_changed);
		if (!get_viewport()->is_connected("gui_focus_changed", focus)) {
			get_viewport()->connect("gui_focus_changed", focus);
		}
	} else if (p_what == NOTIFICATION_RESIZED) {
		_apply();
	} else if (p_what == NOTIFICATION_VISIBILITY_CHANGED && !is_visible_in_tree()) {
		window_drag_end();
	}
}

StudioKimyaDock::StudioKimyaDock() {
	set_clip_contents(true);
	set_v_size_flags(SIZE_EXPAND_FILL);
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_custom_minimum_size(Size2(0, 420) * EDSCALE);
	guides = memnew(Control);
	guides->set_mouse_filter(MOUSE_FILTER_IGNORE);
	guides->connect(SceneStringName(draw), callable_mp(this, &StudioKimyaDock::_draw_guides));
	add_child(guides);
	guides->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	set_process_input(true);
}
