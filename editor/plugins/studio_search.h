/**************************************************************************/
/*  studio_search.h                                                       */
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

#include "scene/gui/box_container.h"

class Label;
class LineEdit;
class PanelContainer;
class Tree;
class TreeItem;

// Studio > search box (Ctrl+F), in the top bar (see STUDIO_SPEC.md, "Studio-wide search"). Finds scenes,
// maps (and their doors, triggers, props and cast), events (IDs, titles and commands), dialogues and
// their lines, characters, and Database Switches / Variables. Picking a result calls the reveal
// callback with the same Dictionary the Problem Checker uses ({tab, path, ...}).
class StudioSearch : public HBoxContainer {
	GDCLASS(StudioSearch, HBoxContainer);

	static constexpr int MAX_RESULTS = 150;

	// One searchable row: {kind (label), text (display), detail (display), haystack (lowercase), target}.
	Array index;
	bool index_ready = false;
	Callable reveal_callback;

	LineEdit *search_edit = nullptr;
	PanelContainer *results_panel = nullptr; // Top-level, so it floats over the page without taking focus.
	Tree *results_tree = nullptr;
	Label *count_label = nullptr;

	void _build_index();
	void _add_row(const String &p_kind, const String &p_text, const String &p_detail, const String &p_haystack, const Dictionary &p_target);
	void _index_areas();
	void _index_events();
	void _index_dialogue();
	void _index_characters();
	void _index_database();

	void _search_focus_entered();
	void _search_text_changed(const String &p_text);
	void _search_submitted(const String &p_text);
	void _search_gui_input(const Ref<InputEvent> &p_event);
	void _results_gui_input(const Ref<InputEvent> &p_event);
	void _result_activated();
	void _result_mouse_selected(const Vector2 &p_position, MouseButton p_button);
	void _focus_exited();
	void _check_focus();
	void _update_results();
	void _place_panel();
	void _hide_results();
	void _jump(TreeItem *p_item);
	void _reveal_target(const Dictionary &p_target); // Deferred from _jump(), outside the Tree's input.

protected:
	void _notification(int p_what);

public:
	// Ctrl+F: focuses the search box and selects its text.
	void focus_search();
	// Called with the picked result's target Dictionary.
	void set_reveal_callback(const Callable &p_callback);

	StudioSearch();
};
