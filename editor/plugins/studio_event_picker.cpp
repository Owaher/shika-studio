/**************************************************************************/
/*  studio_event_picker.cpp                                               */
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

#include "studio_event_picker.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_events_page.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/split_container.h"
#include "scene/gui/text_edit.h"
#include "scene/scene_string_names.h"

static constexpr const char *PICKER_EVENTS_DIR = "res://events";
static constexpr int PICKER_PREVIEW_ROWS = 60;

static Dictionary _picker_read(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return Dictionary();
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(p_path));
	return parsed.get_type() == Variant::DICTIONARY ? Dictionary(parsed) : Dictionary();
}

static String _picker_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Variant());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

void StudioEventPicker::_load_entries() {
	entries.clear();
	if (!DirAccess::dir_exists_absolute(PICKER_EVENTS_DIR)) {
		return;
	}
	PackedStringArray files = DirAccess::get_files_at(PICKER_EVENTS_DIR);
	files.sort();
	for (const String &file : files) {
		if (file.get_extension().to_lower() != "json") {
			continue;
		}
		Entry entry;
		entry.path = String(PICKER_EVENTS_DIR).path_join(file);
		entry.id = file.get_basename();
		entry.title = _picker_string(_picker_read(entry.path), "title");
		entries.push_back(entry);
	}
}

void StudioEventPicker::_fill_list(const String &p_select_id) {
	const String filter = search_edit->get_text().strip_edges().to_lower();
	event_list->clear();
	shown.clear();
	int select = -1;
	for (int i = 0; i < entries.size(); i++) {
		const Entry &entry = entries[i];
		if (!filter.is_empty() && !entry.id.to_lower().contains(filter) && !entry.title.to_lower().contains(filter)) {
			continue;
		}
		event_list->add_item(entry.title.is_empty() ? entry.id : vformat("%s  (%s)", entry.title, entry.id));
		shown.push_back(i);
		if (entry.id == p_select_id) {
			select = shown.size() - 1;
		}
	}
	if (select >= 0) {
		event_list->select(select);
		event_list->ensure_current_is_visible();
	}
	_show_preview(select >= 0 ? p_select_id : String());
}

String StudioEventPicker::_selected_id() const {
	const PackedInt32Array selected = event_list->get_selected_items();
	if (selected.is_empty() || selected[0] < 0 || selected[0] >= shown.size()) {
		return String();
	}
	return entries[shown[selected[0]]].id;
}

void StudioEventPicker::_search_changed(const String &p_text) {
	_fill_list(_selected_id());
}

void StudioEventPicker::_item_selected(int p_index) {
	_show_preview(_selected_id());
}

void StudioEventPicker::_item_activated(int p_index) {
	_picked();
	hide();
}

void StudioEventPicker::_picked() {
	const String id = _selected_id();
	if (!id.is_empty() && picked_callback.is_valid()) {
		picked_callback.call(id);
	}
}

void StudioEventPicker::_open_pressed() {
	const String id = _selected_id();
	if (id.is_empty() || !open_callback.is_valid()) {
		return;
	}
	hide();
	open_callback.call(id, String());
}

// The title, notes and commands of the event, indented by block like Event Contents.
void StudioEventPicker::_show_preview(const String &p_id) {
	open_button->set_disabled(p_id.is_empty() || !open_callback.is_valid());
	get_ok_button()->set_disabled(p_id.is_empty());
	if (p_id.is_empty()) {
		title_label->set_text(TTR("Pick an event on the left."));
		preview->set_text(String());
		return;
	}
	const Dictionary event_data = _picker_read(String(PICKER_EVENTS_DIR).path_join(p_id + ".json"));
	const String event_title = _picker_string(event_data, "title");
	title_label->set_text(event_title.is_empty() ? p_id : vformat("%s  (%s)", event_title, p_id));
	PackedStringArray lines;
	const String notes = _picker_string(event_data, "notes");
	if (!notes.is_empty()) {
		lines.push_back(notes);
		lines.push_back(String());
	}
	const Variant list = event_data.get("commands", Variant());
	const Array commands = list.get_type() == Variant::ARRAY ? Array(list) : Array();
	int depth = 0;
	for (int i = 0; i < commands.size() && i < PICKER_PREVIEW_ROWS; i++) {
		if (commands[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary command = commands[i];
		const String cmd = _picker_string(command, "cmd");
		if (cmd == "end") {
			depth = MAX(depth - 1, 0);
			lines.push_back(String("    ").repeat(depth) + ": " + TTR("End"));
			continue;
		}
		if (cmd == "else" || cmd == "when") {
			lines.push_back(String("    ").repeat(MAX(depth - 1, 0)) + ": " + (cmd == "else" ? TTR("Else") : TTR("When")));
			continue;
		}
		PackedStringArray parts;
		const Array keys = command.keys();
		for (int k = 0; k < keys.size() && parts.size() < 4; k++) {
			const String key = keys[k];
			if (key != "cmd") {
				parts.push_back(vformat("%s %s", key, String(command[keys[k]]).left(32)));
			}
		}
		lines.push_back(String("    ").repeat(depth) + String::utf8("◆ ") + StudioEventsPage::command_label(cmd) + (parts.is_empty() ? String() : ": " + String(", ").join(parts)));
		if (cmd == "if" || cmd == "choice" || cmd == "random_branch") {
			depth++;
		}
	}
	if (commands.size() > PICKER_PREVIEW_ROWS) {
		lines.push_back(vformat(TTR("... and %d more rows"), commands.size() - PICKER_PREVIEW_ROWS));
	}
	if (commands.is_empty()) {
		lines.push_back(TTR("(This event has no commands yet.)"));
	}
	preview->set_text(String("\n").join(lines));
}

void StudioEventPicker::open(const String &p_current, const Callable &p_picked) {
	picked_callback = p_picked;
	_load_entries();
	search_edit->set_text(String());
	_fill_list(p_current);
	popup_centered_clamped(Size2(820, 520) * EDSCALE, 0.85);
	search_edit->grab_focus();
}

void StudioEventPicker::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		// Not in the constructor: this class isn't in ClassDB until memnew() returns.
		const Callable confirm_callback = callable_mp(this, &StudioEventPicker::_picked);
		if (!is_connected(SceneStringName(confirmed), confirm_callback)) {
			connect(SceneStringName(confirmed), confirm_callback);
		}
	}
}

StudioEventPicker::StudioEventPicker() {
	set_title(TTRC("Select Event"));
	set_ok_button_text(TTRC("Select"));
	HSplitContainer *split = memnew(HSplitContainer);
	add_child(split);

	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(280, 0) * EDSCALE);
	split->add_child(left);
	search_edit = memnew(LineEdit);
	search_edit->set_placeholder(TTRC("Search events by ID or title"));
	search_edit->set_clear_button_enabled(true);
	search_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioEventPicker::_search_changed));
	left->add_child(search_edit);
	event_list = memnew(ItemList);
	event_list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	event_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioEventPicker::_item_selected));
	event_list->connect("item_activated", callable_mp(this, &StudioEventPicker::_item_activated));
	left->add_child(event_list);

	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	split->add_child(right);
	title_label = memnew(Label);
	title_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	right->add_child(title_label);
	preview = memnew(TextEdit);
	preview->set_editable(false);
	preview->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	preview->set_custom_minimum_size(Size2(420, 320) * EDSCALE);
	right->add_child(preview);
	open_button = memnew(Button);
	open_button->set_text(TTRC("Open in Events"));
	open_button->set_tooltip_text(TTRC("Show this event on the Events tab."));
	open_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventPicker::_open_pressed));
	right->add_child(open_button);
}
