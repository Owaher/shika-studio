/**************************************************************************/
/*  studio_prop_pages.h                                                   */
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
class CheckBox;
class ItemList;
class Label;
class LineEdit;
class OptionButton;

// Prop State Pages and Quick Talk (Stage 4C.5 Part 3, see STUDIO_SPEC.md, "Prop NPCs and State Pages"),
// shared by the Story, Maps and Play tabs. A prop's optional "pages" array holds pages checked from the
// last to the first; the first whose Switch condition matches sets the prop's visibility, facing, NPC
// preset and Quick Talk.
namespace StudioPropPages {
inline constexpr int MAX_LINES = 4;

// Every Switch's default from res://data/flags.json ("flags"), to preview pages in the editors.
Dictionary load_switch_defaults();
// Cleans a pages array: known fields typed, empty optional fields dropped, at most MAX_LINES lines.
Array normalize_pages(const Variant &p_pages);
// True when p_switch is empty or its value in p_switches is p_on.
bool switch_matches(const Dictionary &p_switches, const String &p_switch, bool p_on);
// The prop's state for p_switches: {visible (bool; the prop's own Only When Switch too), facing,
// npc_preset, page (index, -1 for none), speaker, lines (PackedStringArray, without empty lines),
// set_switch, set_switch_value (bool)}.
Dictionary resolve(const Dictionary &p_prop, const Dictionary &p_switches);
// "Page N: always" / "Page N: <switch> ON", plus what it does, for the page list and the prop list.
String describe_page(const Dictionary &p_page, int p_index);
} // namespace StudioPropPages

// The State Pages popup. It edits a copy of a prop's pages; OK hands the cleaned array to the callback.
class StudioPropPagesDialog : public ConfirmationDialog {
	GDCLASS(StudioPropPagesDialog, ConfirmationDialog);

	Array pages;
	int current_page = -1;
	bool is_map = false;
	bool updating = false;
	Callable done_callback; // (Array pages)

	ItemList *page_list = nullptr;
	Button *remove_button = nullptr;
	Button *up_button = nullptr;
	Button *down_button = nullptr;
	Control *fields = nullptr;
	OptionButton *condition_option = nullptr;
	OptionButton *state_option = nullptr;
	CheckBox *visible_check = nullptr;
	OptionButton *facing_option = nullptr;
	OptionButton *preset_option = nullptr;
	LineEdit *speaker_edit = nullptr;
	LineEdit *line_edits[StudioPropPages::MAX_LINES] = {};
	OptionButton *set_switch_option = nullptr;
	OptionButton *set_state_option = nullptr;

	Dictionary _get_page() const;
	void _rebuild_list();
	void _select_page(int p_index);
	void _page_selected(int p_index);
	void _add_page();
	void _remove_page();
	void _move_page(int p_offset);
	void _fill_option(OptionButton *p_option, const String &p_first, const PackedStringArray &p_ids, const String &p_current);
	void _fields_changed();
	void _confirmed();

protected:
	void _notification(int p_what);

public:
	// p_map: maps offer down / up / left / right facings, scenes right / left.
	void edit(const Array &p_pages, bool p_map, const String &p_title, const Callable &p_done);

	StudioPropPagesDialog();
};
