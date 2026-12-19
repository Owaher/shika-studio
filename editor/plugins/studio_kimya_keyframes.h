/**************************************************************************/
/*  studio_kimya_keyframes.h                                              */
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

#include "core/input/input_event.h"
#include "core/templates/hash_set.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"

class HFlowContainer;
class OptionButton;
class StudioDragNumber;

// The colour a node type is drawn in, on the graph and on the key rows.
Color studio_kimya_type_color(const String &p_type);

// A square toolbar button with a drawn symbol, so no word or font glyph is needed. The tooltip names it.
class StudioKimyaIconButton : public Button {
	GDCLASS(StudioKimyaIconButton, Button);

public:
	enum Icon {
		ICON_DOPE,
		ICON_CURVES,
		ICON_PLAY,
		ICON_PAUSE,
		ICON_STOP,
		ICON_KEY_POSITION,
		ICON_KEY_ROTATION,
		ICON_KEY_SCALE,
		ICON_KEY_ALL,
		ICON_PREVIOUS_KEY,
		ICON_NEXT_KEY,
		ICON_AUTO_KEY,
		ICON_ALL_NODES,
		ICON_GRAPH,
		ICON_DELETE,
		ICON_ALIGN,
	};

private:
	Icon symbol = ICON_DOPE;

protected:
	void _notification(int p_what);

public:
	void set_symbol(Icon p_symbol);
	StudioKimyaIconButton();
};

// The current frame and time, bright, beside the shot's totals, dimmed.
class StudioKimyaTimecode : public Control {
	GDCLASS(StudioKimyaTimecode, Control);

	String current;
	String total;

protected:
	void _notification(int p_what);

public:
	void set_time(double p_time, double p_duration, double p_fps);
	virtual Size2 get_minimum_size() const override;
};

// The Nodes page's Keyframes window (see KIMYA_SPEC.md, "Keyframes panel"): a dope sheet and a curve editor over one
// ruler, playhead, horizontal view and key selection. It edits the shot's keys itself and reports what changed.
class StudioKimyaKeyframes : public VBoxContainer {
	GDCLASS(StudioKimyaKeyframes, VBoxContainer);

public:
	struct Actions {
		Callable seek; // (seconds)
		Callable select_node; // (node id)
		Callable changed; // () keys were edited.
		Callable status; // (text)
		Callable play;
		Callable stop;
		Callable key; // (param; "" is position, rotation and scale)
		Callable step; // (-1 or 1)
		Callable auto_key;
		Callable graph;
	};

private:
	struct KeyId {
		String node;
		String param;
		double t = 0.0;
	};

	// One line of the dope sheet: a node's summary (param empty) or one of its keyed parameters.
	struct Row {
		String node;
		String param;
	};

	enum DragMode {
		DRAG_NONE,
		DRAG_SCRUB,
		DRAG_PAN,
		DRAG_PRESS, // On empty space: a click, or a box once it moves.
		DRAG_BOX,
		DRAG_KEYS,
		DRAG_HANDLE,
	};

	Actions actions;
	Dictionary shot; // Shared with the page.
	String shot_path;
	String selected_id;
	double duration = 5.0;
	double fps = 12.0;
	double time = 0.0;

	// The shared view and selection.
	bool curves_mode = false;
	bool auto_fit = true; // Until the user zooms or pans, the shot fills the width.
	double time_start = 0.0;
	double pixels_per_second = 100.0;
	Vector<KeyId> selection;
	KeyId primary; // The key the time and interpolation fields and the handles act on.
	bool has_primary = false;

	// Dope sheet.
	HashSet<String> folded;
	bool selected_only = false;
	real_t scroll_y = 0.0;

	// Curves.
	String curve_param;
	String param_signature;
	int curve_component = -1; // -1 draws every component.
	String value_identity; // Node and parameter: another one resets the value view.
	bool value_zoomed = false;
	double value_min = 0.0;
	double value_max = 1.0;

	// The drag in progress.
	DragMode drag = DRAG_NONE;
	MouseButton drag_button = MouseButton::NONE;
	Point2 press;
	Point2 box_to;
	bool moved = false;
	bool box_add = false;
	KeyId anchor; // The dragged key.
	Vector<KeyId> clicked; // What a click without a drag leaves selected.
	int handle_side = 0; // -1 the in handle, 1 the out handle.
	int drag_component = 0;

	bool space_armed = false;
	bool space_used = false;

	Array clipboard; // {node, param, key}

	HFlowContainer *bar = nullptr;
	Control *canvas = nullptr;
	StudioKimyaIconButton *dope_button = nullptr;
	StudioKimyaIconButton *curves_button = nullptr;
	StudioKimyaIconButton *play_button = nullptr;
	StudioKimyaIconButton *auto_button = nullptr;
	StudioKimyaIconButton *graph_button = nullptr;
	StudioKimyaIconButton *delete_button = nullptr;
	StudioKimyaIconButton *align_button = nullptr;
	OptionButton *param_option = nullptr;
	OptionButton *component_option = nullptr;
	StudioDragNumber *time_spin = nullptr;
	OptionButton *interp_option = nullptr;
	StudioKimyaTimecode *timecode = nullptr;

	StudioKimyaIconButton *_tool(StudioKimyaIconButton::Icon p_symbol, const String &p_tooltip, const Callable &p_callback);

	// Keys.
	Array _keys(const String &p_node, const String &p_param) const;
	Vector<KeyId> _keys_at(const String &p_node, double p_time) const; // Every parameter's key there.
	Vector<double> _node_times(const String &p_node) const;
	Vector<String> _animated_ids() const; // Nodes with keys or camera moves.
	Vector<Row> _rows() const;
	static bool _same(const KeyId &p_a, const KeyId &p_b);
	bool _is_selected(const KeyId &p_key) const;
	void _select_key(const KeyId &p_key);
	void _deselect_key(const KeyId &p_key);
	void _prune_selection();
	bool _move_selection(double p_dt, const Vector<KeyId> &p_keys);
	void _changed();
	void _status(const String &p_text) const;
	Array _selection_entries() const;
	bool _insert(const Array &p_entries, double p_offset, bool p_retarget);

	// Geometry.
	real_t _gutter() const;
	real_t _ruler_height() const;
	real_t _time_to_x(double p_time) const;
	double _x_to_time(real_t p_x) const;
	double _snap(double p_time) const; // To a frame, inside the shot.
	real_t _row_y(int p_row) const;
	int _row_at(real_t p_y) const;
	real_t _value_to_y(double p_value) const;
	double _y_to_value(real_t p_y) const;
	real_t _max_scroll() const;
	void _fit(double p_from, double p_to);
	void _zoom_time(real_t p_x, double p_factor);
	void _update_value_range();
	bool _is_text_curve(const Array &p_keys) const;
	int _primary_index(const Array &p_keys) const; // In the shown curve, -1 when it isn't there.
	bool _tip(const Array &p_keys, int p_component, bool p_out, Point2 &r_point) const;

	// Drawing.
	void _draw();
	void _draw_ruler();
	void _draw_dope();
	void _draw_curves();

	// Input.
	void _gui_input(const Ref<InputEvent> &p_event);
	void _press_left(const Point2 &p_position, bool p_shift);
	void _press_keys(const Vector<KeyId> &p_keys, bool p_shift);
	void _motion(const Ref<InputEventMouseMotion> &p_motion);
	void _release();
	void _finish_box(const Rect2 &p_box);

	// Toolbar.
	void _set_mode(bool p_curves);
	void _selected_only_toggled(bool p_pressed);
	void _param_selected(int p_index);
	void _component_selected(int p_index);
	void _time_typed(double p_value);
	void _interp_selected(int p_index);
	void _align_pressed();
	void _refresh_toolbar();
	void _redraw();

public:
	void set_actions(const Actions &p_actions); // Builds the toolbar; call once.
	void set_data(const Dictionary &p_shot, const String &p_shot_path, const String &p_selected_id, double p_duration, double p_fps, double p_time);
	void set_param(const String &p_param);
	void set_playing(bool p_playing);
	void set_auto_key(bool p_pressed);
	void set_graph_shown(bool p_shown);

	bool has_key_focus() const;
	bool is_pointed_at() const;
	void arm_space(); // Space went down over the panel: a drag pans, a tap plays.
	bool take_space_tap(); // True once when Space comes up without having panned.

	void delete_selected();
	void copy_selected();
	void cut_selected();
	void paste_at_playhead();
	void duplicate_selected();
	void fit_all();

	StudioKimyaKeyframes();
};
