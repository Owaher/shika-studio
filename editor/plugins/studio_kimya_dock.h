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
#include "scene/main/node.h"

class Button;
class Control;
class HBoxContainer;
class Label;
class PanelContainer;
class VBoxContainer;

// Kimya's rearrangeable workspace (see KIMYA_SPEC.md, "Panels and layout"). A page builds its splits, puts named
// slots in them and gives each panel a home slot. Dragging a panel's tab onto another panel's body swaps the two;
// onto its header, stacks it there as a tab. The arrangement is saved per page in res://data/kimya_layout.json;
// divider positions stay with the editor (see the plugin's _persist_splits).
class StudioKimyaDock : public Node {
	GDCLASS(StudioKimyaDock, Node);

public:
	static constexpr const char *PATH = "res://data/kimya_layout.json";

private:
	struct Slot {
		String id;
		PanelContainer *frame = nullptr; // Carries the border.
		HBoxContainer *header = nullptr;
		VBoxContainer *stack = nullptr;
		Control *catcher = nullptr; // Over the slot while a tab is being dragged.
		Vector<String> tabs; // Panel IDs, in tab order.
		String active;
	};

	struct Panel {
		String id;
		String home; // Its default slot.
		Control *content = nullptr;
		Button *tab = nullptr;
		bool hidden = false;
		bool default_hidden = false;
	};

	String page;
	Vector<Slot> slots;
	Vector<Panel> panels;
	Vector<Control *> groups; // Splits that collapse when none of their slots shows; inner ones first.
	Callable changed;
	int active_slot = -1; // The one with the blue border.
	int hover_slot = -1;
	bool hover_header = false;
	bool dragging = false;

	int _find_slot(const String &p_id) const;
	int _find_panel(const String &p_id) const;
	int _slot_of(const String &p_panel) const;
	void _apply();
	void _set_active(int p_slot);
	void _restyle();
	void _assign_defaults();
	void _save() const;
	void _changed();
	void _tab_pressed(const String &p_panel);
	Variant _tab_drag(const Point2 &p_position, const String &p_panel);
	bool _can_drop(const Point2 &p_position, const Variant &p_data, int p_slot);
	void _drop(const Point2 &p_position, const Variant &p_data, int p_slot);
	void _move(const String &p_panel, int p_target, bool p_stack);
	void _draw_catcher(int p_slot);
	void _focus_changed(Control *p_control);

protected:
	void _notification(int p_what);
	virtual void input(const Ref<InputEvent> &p_event) override; // A click makes a panel the focused one.

public:
	// p_changed is called after the arrangement changes.
	void setup(const String &p_page, const Callable &p_changed);
	Control *add_slot(const String &p_id, Control *p_parent); // Returns its frame, for stretch ratios.
	void add_group(Control *p_container);
	void add_panel(const String &p_id, const String &p_title, Control *p_content, const String &p_slot, bool p_hidden = false);
	void load(); // Call once every slot and panel is added.
	void reset(); // Back to the default arrangement.
	void set_panel_hidden(const String &p_id, bool p_hidden);
	bool is_panel_hidden(const String &p_id) const;

	StudioKimyaDock();
};
