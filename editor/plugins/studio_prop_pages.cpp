/**************************************************************************/
/*  studio_prop_pages.cpp                                                 */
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

#include "studio_prop_pages.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/plugins/studio_npc_generator.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/split_container.h"
#include "scene/scene_string_names.h"

static constexpr const char *PAGES_FLAGS_PATH = "res://data/flags.json";

static String _page_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value).strip_edges() : String();
}

static bool _page_bool(const Dictionary &p_dict, const String &p_key, bool p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return value.get_type() == Variant::BOOL ? bool(value) : p_default;
}

// ---------------------------------------------------------------------------
// StudioPropPages.

Dictionary StudioPropPages::load_switch_defaults() {
	if (!FileAccess::exists(PAGES_FLAGS_PATH)) {
		return Dictionary();
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(PAGES_FLAGS_PATH)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const Variant flags = Dictionary(json->get_data()).get("flags", Dictionary());
	return flags.get_type() == Variant::DICTIONARY ? Dictionary(flags) : Dictionary();
}

// Key order here is the order written to the scene or map file.
Array StudioPropPages::normalize_pages(const Variant &p_pages) {
	Array result;
	if (p_pages.get_type() != Variant::ARRAY) {
		return result;
	}
	const Array in = p_pages;
	for (int i = 0; i < in.size(); i++) {
		if (in[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary source = in[i];
		Dictionary page;
		const String condition = _page_string(source, "condition_switch");
		if (!condition.is_empty()) {
			page["condition_switch"] = condition;
			page["condition_state"] = _page_string(source, "condition_state") == "off" ? "off" : "on";
		}
		page["visible"] = _page_bool(source, "visible", true);
		const char *optional_keys[] = { "facing", "npc_preset", "speaker" };
		for (const char *key : optional_keys) {
			const String value = _page_string(source, key);
			if (!value.is_empty()) {
				page[key] = value;
			}
		}
		Array lines;
		const Variant lines_value = source.get("lines", Array());
		if (lines_value.get_type() == Variant::ARRAY) {
			const Array lines_in = lines_value;
			for (int l = 0; l < lines_in.size() && lines.size() < MAX_LINES; l++) {
				if (lines_in[l].get_type() == Variant::STRING && !String(lines_in[l]).strip_edges().is_empty()) {
					lines.push_back(String(lines_in[l]).strip_edges());
				}
			}
		}
		if (!lines.is_empty()) {
			page["lines"] = lines;
		}
		const String set_switch = _page_string(source, "set_switch");
		if (!set_switch.is_empty()) {
			page["set_switch"] = set_switch;
			page["set_switch_state"] = _page_string(source, "set_switch_state") == "off" ? "off" : "on";
		}
		// Unknown keys stay, so later fields survive an older Studio.
		const Array keys = source.keys();
		for (int k = 0; k < keys.size(); k++) {
			const String key = keys[k];
			const bool known = key == "condition_switch" || key == "condition_state" || key == "visible" || key == "facing" || key == "npc_preset" || key == "speaker" || key == "lines" || key == "set_switch" || key == "set_switch_state";
			if (!known) {
				page[key] = source[key];
			}
		}
		result.push_back(page);
	}
	return result;
}

bool StudioPropPages::switch_matches(const Dictionary &p_switches, const String &p_switch, bool p_on) {
	if (p_switch.is_empty()) {
		return true;
	}
	const Variant value = p_switches.get(p_switch, false);
	return (value.get_type() == Variant::BOOL && bool(value)) == p_on;
}

Dictionary StudioPropPages::resolve(const Dictionary &p_prop, const Dictionary &p_switches) {
	Dictionary state;
	state["visible"] = switch_matches(p_switches, _page_string(p_prop, "condition_switch"), _page_string(p_prop, "condition_state") != "off");
	state["facing"] = _page_string(p_prop, "facing");
	state["npc_preset"] = _page_string(p_prop, "npc_preset");
	state["page"] = -1;
	state["speaker"] = String();
	state["lines"] = PackedStringArray();
	state["set_switch"] = String();
	state["set_switch_value"] = true;
	const Variant pages_value = p_prop.get("pages", Array());
	if (pages_value.get_type() != Variant::ARRAY) {
		return state;
	}
	const Array pages = pages_value;
	for (int i = pages.size() - 1; i >= 0; i--) {
		if (pages[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary page = pages[i];
		if (!switch_matches(p_switches, _page_string(page, "condition_switch"), _page_string(page, "condition_state") != "off")) {
			continue;
		}
		state["page"] = i;
		state["visible"] = bool(state["visible"]) && _page_bool(page, "visible", true);
		if (!_page_string(page, "facing").is_empty()) {
			state["facing"] = _page_string(page, "facing");
		}
		if (!_page_string(page, "npc_preset").is_empty()) {
			state["npc_preset"] = _page_string(page, "npc_preset");
		}
		state["speaker"] = _page_string(page, "speaker");
		PackedStringArray lines;
		const Variant lines_value = page.get("lines", Array());
		if (lines_value.get_type() == Variant::ARRAY) {
			const Array lines_in = lines_value;
			for (int l = 0; l < lines_in.size() && lines.size() < MAX_LINES; l++) {
				if (lines_in[l].get_type() == Variant::STRING && !String(lines_in[l]).strip_edges().is_empty()) {
					lines.push_back(String(lines_in[l]).strip_edges());
				}
			}
		}
		state["lines"] = lines;
		state["set_switch"] = _page_string(page, "set_switch");
		state["set_switch_value"] = _page_string(page, "set_switch_state") != "off";
		break;
	}
	return state;
}

String StudioPropPages::describe_page(const Dictionary &p_page, int p_index) {
	const String condition = _page_string(p_page, "condition_switch");
	String text = condition.is_empty() ? vformat(TTR("Page %d: always"), p_index + 1) : vformat(TTR("Page %d: %s %s"), p_index + 1, condition, _page_string(p_page, "condition_state") == "off" ? "OFF" : "ON");
	PackedStringArray parts;
	if (!_page_bool(p_page, "visible", true)) {
		parts.push_back(TTR("hidden"));
	}
	if (!_page_string(p_page, "npc_preset").is_empty()) {
		parts.push_back(_page_string(p_page, "npc_preset"));
	}
	if (!_page_string(p_page, "facing").is_empty()) {
		parts.push_back(_page_string(p_page, "facing"));
	}
	const Variant lines = p_page.get("lines", Array());
	if (lines.get_type() == Variant::ARRAY && !Array(lines).is_empty()) {
		parts.push_back(vformat(TTR("talks (%d)"), Array(lines).size()));
	}
	if (!_page_string(p_page, "set_switch").is_empty()) {
		parts.push_back(vformat(TTR("then %s %s"), _page_string(p_page, "set_switch"), _page_string(p_page, "set_switch_state") == "off" ? "OFF" : "ON"));
	}
	return parts.is_empty() ? text : text + " - " + String(", ").join(parts);
}

// ---------------------------------------------------------------------------
// StudioPropPagesDialog.

Dictionary StudioPropPagesDialog::_get_page() const {
	return (current_page >= 0 && current_page < pages.size() && pages[current_page].get_type() == Variant::DICTIONARY) ? Dictionary(pages[current_page]) : Dictionary();
}

void StudioPropPagesDialog::_rebuild_list() {
	page_list->clear();
	for (int i = 0; i < pages.size(); i++) {
		page_list->add_item(StudioPropPages::describe_page(pages[i], i));
	}
}

void StudioPropPagesDialog::_fill_option(OptionButton *p_option, const String &p_first, const PackedStringArray &p_ids, const String &p_current) {
	p_option->clear();
	p_option->add_item(p_first);
	p_option->set_item_metadata(-1, String());
	for (const String &id : p_ids) {
		p_option->add_item(id);
		p_option->set_item_metadata(-1, id);
	}
	if (!p_current.is_empty() && !p_ids.has(p_current)) {
		p_option->add_item(vformat(TTR("%s (missing)"), p_current));
		p_option->set_item_metadata(-1, p_current);
	}
	int selected = 0;
	for (int i = 0; i < p_option->get_item_count(); i++) {
		if (String(p_option->get_item_metadata(i)) == p_current) {
			selected = i;
		}
	}
	p_option->select(selected);
}

void StudioPropPagesDialog::_select_page(int p_index) {
	current_page = (p_index >= 0 && p_index < pages.size()) ? p_index : -1;
	if (current_page >= 0) {
		page_list->select(current_page);
		page_list->ensure_current_is_visible();
	} else {
		page_list->deselect_all();
	}
	fields->set_visible(current_page >= 0);
	remove_button->set_disabled(current_page < 0);
	up_button->set_disabled(current_page <= 0);
	down_button->set_disabled(current_page < 0 || current_page >= pages.size() - 1);
	const Dictionary page = _get_page();
	if (page.is_empty()) {
		return;
	}
	updating = true;
	const PackedStringArray switches = StudioDatabasePage::list_ids(StudioDatabasePage::REG_FLAGS);
	_fill_option(condition_option, TTR("(always)"), switches, _page_string(page, "condition_switch"));
	state_option->select(_page_string(page, "condition_state") == "off" ? 1 : 0);
	visible_check->set_pressed_no_signal(_page_bool(page, "visible", true));
	const PackedStringArray facings = String(is_map ? "down,up,left,right" : "right,left").split(",");
	_fill_option(facing_option, TTR("(the prop's)"), facings, _page_string(page, "facing"));
	_fill_option(preset_option, TTR("(the prop's)"), StudioNpc::list_ids(), _page_string(page, "npc_preset"));
	speaker_edit->set_text(_page_string(page, "speaker"));
	const Array lines = page.get("lines", Array());
	for (int i = 0; i < StudioPropPages::MAX_LINES; i++) {
		line_edits[i]->set_text(i < lines.size() ? String(lines[i]) : String());
	}
	_fill_option(set_switch_option, TTR("(none)"), switches, _page_string(page, "set_switch"));
	set_state_option->select(_page_string(page, "set_switch_state") == "off" ? 1 : 0);
	state_option->set_disabled(_page_string(page, "condition_switch").is_empty());
	set_state_option->set_disabled(_page_string(page, "set_switch").is_empty());
	updating = false;
}

void StudioPropPagesDialog::_page_selected(int p_index) {
	_select_page(p_index);
}

void StudioPropPagesDialog::_add_page() {
	Dictionary page;
	page["visible"] = true;
	pages.push_back(page);
	_rebuild_list();
	_select_page(pages.size() - 1);
}

void StudioPropPagesDialog::_remove_page() {
	if (current_page < 0 || current_page >= pages.size()) {
		return;
	}
	const int index = current_page;
	pages.remove_at(index);
	_rebuild_list();
	_select_page(MIN(index, pages.size() - 1));
}

void StudioPropPagesDialog::_move_page(int p_offset) {
	const int to = current_page + p_offset;
	if (current_page < 0 || to < 0 || to >= pages.size()) {
		return;
	}
	const Variant moving = pages[current_page];
	pages[current_page] = pages[to];
	pages[to] = moving;
	_rebuild_list();
	_select_page(to);
}

// Every field writes straight into the page being edited.
void StudioPropPagesDialog::_fields_changed() {
	Dictionary page = _get_page();
	if (updating || page.is_empty()) {
		return;
	}
	const auto picked = [](OptionButton *p_option) {
		const int index = p_option->get_selected();
		return index >= 0 ? String(p_option->get_item_metadata(index)) : String();
	};
	page["condition_switch"] = picked(condition_option);
	page["condition_state"] = state_option->get_selected() == 1 ? "off" : "on";
	page["visible"] = visible_check->is_pressed();
	page["facing"] = picked(facing_option);
	page["npc_preset"] = picked(preset_option);
	page["speaker"] = speaker_edit->get_text().strip_edges();
	Array lines;
	for (int i = 0; i < StudioPropPages::MAX_LINES; i++) {
		lines.push_back(line_edits[i]->get_text());
	}
	page["lines"] = lines;
	page["set_switch"] = picked(set_switch_option);
	page["set_switch_state"] = set_state_option->get_selected() == 1 ? "off" : "on";
	state_option->set_disabled(String(page["condition_switch"]).is_empty());
	set_state_option->set_disabled(String(page["set_switch"]).is_empty());
	page_list->set_item_text(current_page, StudioPropPages::describe_page(StudioPropPages::normalize_pages(Array({ page }))[0], current_page));
}

// Self-connections wait for the tree: during the constructor this class isn't in ClassDB yet.
void StudioPropPagesDialog::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		const Callable confirm_callback = callable_mp(this, &StudioPropPagesDialog::_confirmed);
		if (!is_connected(SceneStringName(confirmed), confirm_callback)) {
			connect(SceneStringName(confirmed), confirm_callback);
		}
	}
}

void StudioPropPagesDialog::_confirmed() {
	if (done_callback.is_valid()) {
		done_callback.call(StudioPropPages::normalize_pages(pages));
	}
}

void StudioPropPagesDialog::edit(const Array &p_pages, bool p_map, const String &p_title, const Callable &p_done) {
	pages = StudioPropPages::normalize_pages(p_pages.duplicate(true));
	is_map = p_map;
	done_callback = p_done;
	set_title(p_title);
	_rebuild_list();
	_select_page(pages.is_empty() ? -1 : 0);
	popup_centered(Size2(760, 460) * EDSCALE);
}

static void _pages_row(GridContainer *p_grid, const String &p_label, Control *p_field) {
	Label *label = memnew(Label);
	label->set_text(p_label);
	p_grid->add_child(label);
	p_field->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(p_field);
}

static OptionButton *_on_off_option() {
	OptionButton *option = memnew(OptionButton);
	option->add_item("on");
	option->add_item("off");
	return option;
}

StudioPropPagesDialog::StudioPropPagesDialog() {
	set_ok_button_text(TTRC("Apply Pages"));
	HSplitContainer *split = StudioUI::make_columns();
	add_child(split);

	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(260, 0) * EDSCALE);
	split->add_child(StudioUI::frame(left));
	Label *hint = memnew(Label);
	hint->set_text(TTRC("Checked from the last page up to Page 1: the first page whose Switch matches is used. No match: the prop as placed, without Quick Talk."));
	hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	hint->set_custom_minimum_size(Size2(240, 0) * EDSCALE);
	left->add_child(hint);
	page_list = memnew(ItemList);
	page_list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	page_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioPropPagesDialog::_page_selected));
	left->add_child(page_list);
	HBoxContainer *buttons = memnew(HBoxContainer);
	left->add_child(buttons);
	Button *add_button = memnew(Button);
	add_button->set_text(TTRC("+ Page"));
	add_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropPagesDialog::_add_page));
	buttons->add_child(add_button);
	remove_button = memnew(Button);
	remove_button->set_text(TTRC("Remove"));
	StudioUI::style_delete_button(remove_button);
	remove_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropPagesDialog::_remove_page));
	buttons->add_child(remove_button);
	up_button = memnew(Button);
	up_button->set_text(TTRC("Up"));
	up_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropPagesDialog::_move_page).bind(-1));
	buttons->add_child(up_button);
	down_button = memnew(Button);
	down_button->set_text(TTRC("Down"));
	down_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPropPagesDialog::_move_page).bind(1));
	buttons->add_child(down_button);

	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	split->add_child(StudioUI::frame(right));
	fields = right;
	const Callable changed = callable_mp(this, &StudioPropPagesDialog::_fields_changed);

	Label *condition_heading = memnew(Label);
	condition_heading->set_text(TTRC("Condition"));
	right->add_child(condition_heading);
	GridContainer *condition_grid = memnew(GridContainer);
	condition_grid->set_columns(2);
	right->add_child(condition_grid);
	condition_option = memnew(OptionButton);
	condition_option->connect(SceneStringName(item_selected), changed.unbind(1));
	_pages_row(condition_grid, TTRC("Only When Switch"), condition_option);
	state_option = _on_off_option();
	state_option->connect(SceneStringName(item_selected), changed.unbind(1));
	_pages_row(condition_grid, TTRC("Switch Is"), state_option);

	Label *look_heading = memnew(Label);
	look_heading->set_text(TTRC("While This Page Is Active"));
	right->add_child(look_heading);
	GridContainer *look_grid = memnew(GridContainer);
	look_grid->set_columns(2);
	right->add_child(look_grid);
	visible_check = memnew(CheckBox);
	visible_check->set_text(TTRC("Shown (off hides the prop, and it can't be talked to)"));
	visible_check->connect(SceneStringName(toggled), changed.unbind(1));
	_pages_row(look_grid, TTRC("Visible"), visible_check);
	facing_option = memnew(OptionButton);
	facing_option->connect(SceneStringName(item_selected), changed.unbind(1));
	_pages_row(look_grid, TTRC("Facing"), facing_option);
	preset_option = memnew(OptionButton);
	preset_option->set_tooltip_text(TTRC("Shows another NPC preset's sprite while this page is active."));
	preset_option->connect(SceneStringName(item_selected), changed.unbind(1));
	_pages_row(look_grid, TTRC("NPC Preset"), preset_option);

	Label *talk_heading = memnew(Label);
	talk_heading->set_text(TTRC("Quick Talk (On Interact)"));
	right->add_child(talk_heading);
	GridContainer *talk_grid = memnew(GridContainer);
	talk_grid->set_columns(2);
	right->add_child(talk_grid);
	speaker_edit = memnew(LineEdit);
	speaker_edit->set_placeholder(TTRC("Optional name shown over the lines"));
	speaker_edit->connect(SceneStringName(text_changed), changed.unbind(1));
	_pages_row(talk_grid, TTRC("Speaker"), speaker_edit);
	for (int i = 0; i < StudioPropPages::MAX_LINES; i++) {
		line_edits[i] = memnew(LineEdit);
		line_edits[i]->set_placeholder(i == 0 ? TTRC("Empty lines are skipped; no lines: no Quick Talk") : String());
		line_edits[i]->connect(SceneStringName(text_changed), changed.unbind(1));
		_pages_row(talk_grid, vformat(TTR("Line %d"), i + 1), line_edits[i]);
	}
	set_switch_option = memnew(OptionButton);
	set_switch_option->set_tooltip_text(TTRC("Set when the conversation finishes."));
	set_switch_option->connect(SceneStringName(item_selected), changed.unbind(1));
	_pages_row(talk_grid, TTRC("Then Set Switch"), set_switch_option);
	set_state_option = _on_off_option();
	set_state_option->connect(SceneStringName(item_selected), changed.unbind(1));
	_pages_row(talk_grid, TTRC("To"), set_state_option);
}
