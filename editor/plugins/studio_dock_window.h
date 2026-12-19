/**************************************************************************/
/*  studio_dock_window.h                                                */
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

#pragma once

#include "scene/gui/control.h"

class Button;
class HBoxContainer;
class Label;
class ScrollContainer;
class StyleBoxFlat;
class VBoxContainer;
class StudioDockCanvas;

// FL Studio-style sub-windows (see STUDIO_SPEC.md, "Dock windows"). A StudioDockCanvas holds free-floating,
// draggable, resizable StudioDockWindows that snap to each other's edges. Each window keeps its rectangle as
// fractions (0..1) of the canvas, so the layout scales with the editor window.
class StudioDockWindow : public Control {
	GDCLASS(StudioDockWindow, Control);

	friend class StudioDockCanvas;

	enum DragMode {
		DRAG_NONE,
		DRAG_MOVE,
		DRAG_RESIZE,
	};
	enum Edge {
		EDGE_LEFT = 1,
		EDGE_RIGHT = 2,
		EDGE_TOP = 4,
		EDGE_BOTTOM = 8,
	};

	StudioDockCanvas *canvas = nullptr;
	String window_id;
	Rect2 fraction; // The normal (not maximized) rectangle, as fractions of the canvas.
	Rect2 default_fraction;
	bool shaded = false;
	bool maximized = false;
	bool focused = false;
	int z_hint = 0;
	int default_z = 0;
	Size2 min_px = Size2(120, 80);

	VBoxContainer *inner = nullptr;
	Control *header = nullptr; // The drag grip.
	String title_text;
	Button *shade_button = nullptr;
	Button *maximize_button = nullptr;
	ScrollContainer *scroll = nullptr;
	Ref<StyleBoxFlat> frame_style;

	DragMode drag_mode = DRAG_NONE;
	int drag_edges = 0;
	Point2 drag_start_mouse;
	Rect2 drag_start_rect;
	bool applying = false;

	int _edges_at(const Point2 &p_pos) const;
	real_t _header_height() const;
	real_t _shaded_height() const;
	void _layout_inner();
	void _update_buttons();
	void _store_rect(const Rect2 &p_px_rect);
	void _shade_pressed();
	void _maximize_pressed();
	void _drag_motion(const Ref<InputEventMouse> &p_event);
	void _end_drag();

protected:
	void _notification(int p_what);

public:
	virtual void input(const Ref<InputEvent> &p_event) override;
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual CursorShape get_cursor_shape(const Point2 &p_pos = Point2()) const override;

	String get_window_id() const { return window_id; }
	int get_z_hint() const { return z_hint; }
	void set_title(const String &p_title);
	String get_title() const;
	// The window's content (any Control). It fills the window and scrolls when the window is smaller than its minimum size.
	void set_content(Control *p_content);
	void set_min_pixel_size(const Size2 &p_size) { min_px = p_size; }
	void set_fraction(const Rect2 &p_fraction);
	Rect2 get_fraction() const { return fraction; }
	bool is_shaded() const { return shaded; }
	bool is_maximized() const { return maximized; }
	void set_shaded(bool p_shaded);
	void set_maximized(bool p_maximized);
	void set_focused(bool p_focused);
	void apply_layout();
	void reset_layout();

	StudioDockWindow();
};

// The workspace that holds a page's StudioDockWindows.
class StudioDockCanvas : public Control {
	GDCLASS(StudioDockCanvas, Control);

	friend class StudioDockWindow;

	struct Guide {
		bool vertical = true;
		real_t pos = 0;
		real_t from = 0;
		real_t to = 0;
	};
	struct Target {
		real_t value = 0;
		real_t from = 0;
		real_t to = 0;
	};

	class Overlay : public Control {
		GDCLASS(Overlay, Control);

	public:
		Vector<Guide> guides;

	protected:
		void _notification(int p_what);

	public:
		Overlay();
	};

	static Vector<StudioDockCanvas *> canvases;

	String page_id;
	Overlay *overlay = nullptr;
	Dictionary saved_page; // This page's entry in studio_layout.json: {window id: {x, y, w, h, shaded, maximized, z}}.
	bool saved_loaded = false;
	StudioDockWindow *focused_window = nullptr;

	void _load_saved();
	void _reorder();
	void _apply_saved(StudioDockWindow *p_window);
	void _windows(Vector<StudioDockWindow *> &r_windows) const;
	void _build_targets(const StudioDockWindow *p_skip, Vector<Target> &r_x, Vector<Target> &r_y) const;

protected:
	void _notification(int p_what);
	virtual void input(const Ref<InputEvent> &p_event) override;

public:

	// Window ids are unique per page; p_page_id keys the saved layout (for example "events").
	void set_page_id(const String &p_page_id);
	String get_page_id() const { return page_id; }
	// Adds a window with p_default (fractions of the canvas) unless a saved layout has the window.
	StudioDockWindow *add_window(const String &p_id, const String &p_title, Control *p_content, const Rect2 &p_default, const Size2 &p_min_size = Size2(140, 90));
	StudioDockWindow *get_window(const String &p_id) const;
	void raise_window(StudioDockWindow *p_window);
	// Snaps p_rect (pixels, canvas space) to the canvas bounds and other windows. p_edges 0 moves the whole
	// rectangle, otherwise only the edges in the StudioDockWindow::Edge mask move. Also records the guides.
	Rect2 snap_rect(const StudioDockWindow *p_window, Rect2 p_rect, int p_edges, const Size2 &p_min_size);
	void clear_guides();
	void reset_layout();
	void save_layout();

	// Resets every canvas that is showing (the active Studio tab's windows).
	static void reset_visible_layouts();

	StudioDockCanvas();
	~StudioDockCanvas();
};
