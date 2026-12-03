/**************************************************************************/
/*  studio_event_picker.h                                                 */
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

#include "scene/gui/dialogs.h"

class Button;
class ItemList;
class Label;
class LineEdit;
class TextEdit;

// Select Event... (Milestone 3 QoL, see STUDIO_SPEC.md, "Event picker"): a searchable list of the saved
// events in res://events with a preview of the selected one (title, notes and its commands), like the
// Dialogues & Text picker. Select (or a double-click) hands the event ID to the caller; Open in Events shows
// it on the Events tab.
class StudioEventPicker : public ConfirmationDialog {
	GDCLASS(StudioEventPicker, ConfirmationDialog);

	struct Entry {
		String id;
		String title;
		String path;
	};

	Vector<Entry> entries; // Every event, by ID.
	Vector<int> shown; // Indices into entries, parallel to event_list's items.
	Callable picked_callback; // (event_id)
	Callable open_callback; // (event_id, legacy dialogue_id): the Events tab's open-or-prepare.

	LineEdit *search_edit = nullptr;
	ItemList *event_list = nullptr;
	Label *title_label = nullptr;
	TextEdit *preview = nullptr;
	Button *open_button = nullptr;

	void _load_entries();
	void _fill_list(const String &p_select_id);
	String _selected_id() const;
	void _search_changed(const String &p_text);
	void _item_selected(int p_index);
	void _item_activated(int p_index);
	void _picked();
	void _open_pressed();
	void _show_preview(const String &p_id);

protected:
	void _notification(int p_what);

public:
	// Shows the picker with p_current selected; p_picked is called with the chosen event ID.
	void open(const String &p_current, const Callable &p_picked);
	void set_open_callback(const Callable &p_callback) { open_callback = p_callback; }

	StudioEventPicker();
};
