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
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/main/viewport.h"
#include "scene/resources/style_box_flat.h"

static constexpr int LAYOUT_SCHEMA_VERSION = 1;
static constexpr int HEADER_HEIGHT = 30; // A drop this far down or less stacks; lower swaps.

static Ref<StyleBoxFlat> _frame_style(bool p_active) {
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_bg_color(Color(0, 0, 0, 0.18));
	style->set_border_width_all(MAX(1, int((p_active ? 2 : 1) * EDSCALE)));
	style->set_border_color(p_active ? Color(0.3, 0.6, 1.0) : Color(1, 1, 1, 0.16));
	style->set_content_margin_all(4 * EDSCALE);
	return style;
}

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

int StudioKimyaDock::_find_slot(const String &p_id) const {
	for (int i = 0; i < slots.size(); i++) {
		if (slots[i].id == p_id) {
			return i;
		}
	}
	return -1;
}

int StudioKimyaDock::_find_panel(const String &p_id) const {
	for (int i = 0; i < panels.size(); i++) {
		if (panels[i].id == p_id) {
			return i;
		}
	}
	return -1;
}

int StudioKimyaDock::_slot_of(const String &p_panel) const {
	for (int i = 0; i < slots.size(); i++) {
		if (slots[i].tabs.has(p_panel)) {
			return i;
		}
	}
	return -1;
}

void StudioKimyaDock::setup(const String &p_page, const Callable &p_changed) {
	page = p_page;
	changed = p_changed;
}

Control *StudioKimyaDock::add_slot(const String &p_id, Control *p_parent) {
	Slot slot;
	slot.id = p_id;
	slot.frame = memnew(PanelContainer);
	slot.frame->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	slot.frame->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	slot.frame->set_clip_contents(true);
	slot.frame->add_theme_style_override("panel", _frame_style(false));
	p_parent->add_child(slot.frame);
	VBoxContainer *box = memnew(VBoxContainer);
	slot.frame->add_child(box);
	slot.header = memnew(HBoxContainer);
	box->add_child(slot.header);
	slot.stack = memnew(VBoxContainer);
	slot.stack->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	box->add_child(slot.stack);
	slot.catcher = memnew(Control);
	slot.catcher->set_mouse_filter(Control::MOUSE_FILTER_STOP);
	slot.catcher->hide();
	const int index = slots.size();
	slot.catcher->set_drag_forwarding(Callable(), callable_mp(this, &StudioKimyaDock::_can_drop).bind(index), callable_mp(this, &StudioKimyaDock::_drop).bind(index));
	slot.catcher->connect(SceneStringName(draw), callable_mp(this, &StudioKimyaDock::_draw_catcher).bind(index));
	slot.frame->add_child(slot.catcher);
	slots.push_back(slot);
	return slot.frame;
}

void StudioKimyaDock::add_group(Control *p_container) {
	groups.push_back(p_container);
}

void StudioKimyaDock::add_panel(const String &p_id, const String &p_title, Control *p_content, const String &p_slot, bool p_hidden) {
	const int slot = _find_slot(p_slot);
	ERR_FAIL_COND(slot < 0 || !p_content);
	Panel panel;
	panel.id = p_id;
	panel.home = p_slot;
	panel.content = p_content;
	panel.hidden = p_hidden;
	panel.default_hidden = p_hidden;
	panel.tab = memnew(Button);
	panel.tab->set_text(p_title);
	panel.tab->set_flat(true);
	panel.tab->set_toggle_mode(true);
	panel.tab->set_focus_mode(Control::FOCUS_NONE);
	panel.tab->set_tooltip_text(TTR("Drag onto another panel to swap places, or onto its header to stack them as tabs."));
	panel.tab->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaDock::_tab_pressed).bind(p_id));
	panel.tab->set_drag_forwarding(callable_mp(this, &StudioKimyaDock::_tab_drag).bind(p_id), Callable(), Callable());
	slots[slot].header->add_child(panel.tab);
	p_content->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	p_content->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	slots[slot].stack->add_child(p_content);
	panels.push_back(panel);
	slots.write[slot].tabs.push_back(p_id);
}

void StudioKimyaDock::_assign_defaults() {
	for (int i = 0; i < slots.size(); i++) {
		slots.write[i].tabs.clear();
		slots.write[i].active = String();
	}
	for (int i = 0; i < panels.size(); i++) {
		slots.write[_find_slot(panels[i].home)].tabs.push_back(panels[i].id);
		panels.write[i].hidden = panels[i].default_hidden;
	}
}

// The file's arrangement, where it names known slots and panels; anything it leaves out goes home.
void StudioKimyaDock::load() {
	const Variant pages = _read_layout().get("pages", Variant());
	const Variant entry_value = pages.get_type() == Variant::DICTIONARY ? Dictionary(pages).get(page, Variant()) : Variant();
	if (entry_value.get_type() == Variant::DICTIONARY) {
		const Dictionary entry = entry_value;
		const Variant saved_value = entry.get("slots", Variant());
		const Dictionary saved = saved_value.get_type() == Variant::DICTIONARY ? Dictionary(saved_value) : Dictionary();
		Vector<String> placed;
		for (int i = 0; i < slots.size(); i++) {
			Slot &slot = slots.write[i];
			slot.tabs.clear();
			const Variant value = saved.get(slot.id, Variant());
			if (value.get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary data = value;
			const Variant tabs_value = data.get("tabs", Variant());
			const Array tabs = tabs_value.get_type() == Variant::ARRAY ? Array(tabs_value) : Array();
			for (int t = 0; t < tabs.size(); t++) {
				const String id = tabs[t];
				if (_find_panel(id) >= 0 && !placed.has(id)) {
					slot.tabs.push_back(id);
					placed.push_back(id);
				}
			}
			slot.active = data.get("active", String());
		}
		for (int i = 0; i < panels.size(); i++) {
			if (!placed.has(panels[i].id)) {
				slots.write[_find_slot(panels[i].home)].tabs.push_back(panels[i].id);
			}
		}
		const Variant hidden_value = entry.get("hidden", Variant());
		if (hidden_value.get_type() == Variant::ARRAY) {
			const Array hidden = hidden_value;
			for (int i = 0; i < panels.size(); i++) {
				panels.write[i].hidden = hidden.has(panels[i].id);
			}
		}
	}
	_apply();
}

void StudioKimyaDock::_save() const {
	Dictionary saved;
	for (const Slot &slot : slots) {
		Dictionary data;
		Array tabs;
		for (const String &id : slot.tabs) {
			tabs.push_back(id);
		}
		data["tabs"] = tabs;
		data["active"] = slot.active;
		saved[slot.id] = data;
	}
	Array hidden;
	for (const Panel &panel : panels) {
		if (panel.hidden) {
			hidden.push_back(panel.id);
		}
	}
	Dictionary entry;
	entry["slots"] = saved;
	entry["hidden"] = hidden;
	_write_page(page, entry);
}

// Moves tabs and contents to where the arrangement says and shows what should show.
void StudioKimyaDock::_apply() {
	for (int i = 0; i < slots.size(); i++) {
		Slot &slot = slots.write[i];
		String first;
		bool has_active = false;
		for (const String &id : slot.tabs) {
			if (!panels[_find_panel(id)].hidden) {
				first = first.is_empty() ? id : first;
				has_active = has_active || id == slot.active;
			}
		}
		const String shown = has_active ? slot.active : first;
		if (!shown.is_empty()) {
			slot.active = shown;
		}
		for (int t = 0; t < slot.tabs.size(); t++) {
			const Panel &panel = panels[_find_panel(slot.tabs[t])];
			if (panel.tab->get_parent() != slot.header) {
				panel.tab->get_parent()->remove_child(panel.tab);
				slot.header->add_child(panel.tab);
			}
			slot.header->move_child(panel.tab, t);
			if (panel.content->get_parent() != slot.stack) {
				panel.content->get_parent()->remove_child(panel.content);
				slot.stack->add_child(panel.content);
			}
			panel.tab->set_visible(!panel.hidden);
			panel.tab->set_pressed_no_signal(panel.id == shown);
			panel.content->set_visible(!panel.hidden && panel.id == shown);
		}
		slot.frame->set_visible(!shown.is_empty() || dragging);
	}
	for (Control *group : groups) {
		bool any = false;
		for (int c = 0; c < group->get_child_count(); c++) {
			const Control *child = Object::cast_to<Control>(group->get_child(c));
			// Split containers hold internal children too; only the slots and groups count.
			if (!child) {
				continue;
			}
			bool ours = groups.has(const_cast<Control *>(child));
			for (const Slot &slot : slots) {
				ours = ours || slot.frame == child;
			}
			any = any || (ours && child->is_visible());
		}
		group->set_visible(any);
	}
}

void StudioKimyaDock::_changed() {
	_apply();
	_save();
	if (changed.is_valid()) {
		changed.call();
	}
}

void StudioKimyaDock::reset() {
	_assign_defaults();
	_apply();
	_write_page(page, Dictionary());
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
	const int slot = _slot_of(p_id);
	if (!p_hidden && slot >= 0) {
		slots.write[slot].active = p_id; // Showing a panel brings its tab forward.
	}
	_changed();
}

bool StudioKimyaDock::is_panel_hidden(const String &p_id) const {
	const int index = _find_panel(p_id);
	return index < 0 || panels[index].hidden;
}

void StudioKimyaDock::_tab_pressed(const String &p_panel) {
	const int slot = _slot_of(p_panel);
	if (slot < 0) {
		return;
	}
	const bool already = slots[slot].active == p_panel;
	slots.write[slot].active = p_panel;
	_set_active(slot);
	if (already) {
		panels[_find_panel(p_panel)].tab->set_pressed_no_signal(true);
	} else {
		_changed();
	}
}

Variant StudioKimyaDock::_tab_drag(const Point2 &p_position, const String &p_panel) {
	const int index = _find_panel(p_panel);
	if (index < 0) {
		return Variant();
	}
	Label *preview = memnew(Label);
	preview->set_text(panels[index].tab->get_text());
	panels[index].tab->set_drag_preview(preview);
	Dictionary data;
	data["kimya_dock"] = page;
	data["panel"] = p_panel;
	return data;
}

static bool _is_ours(const Variant &p_data, const String &p_page) {
	return p_data.get_type() == Variant::DICTIONARY && String(Dictionary(p_data).get("kimya_dock", String())) == p_page;
}

bool StudioKimyaDock::_can_drop(const Point2 &p_position, const Variant &p_data, int p_slot) {
	if (!_is_ours(p_data, page)) {
		return false;
	}
	hover_slot = p_slot;
	hover_header = p_position.y <= HEADER_HEIGHT * EDSCALE;
	for (const Slot &slot : slots) {
		slot.catcher->queue_redraw();
	}
	return true;
}

void StudioKimyaDock::_drop(const Point2 &p_position, const Variant &p_data, int p_slot) {
	if (!_is_ours(p_data, page)) {
		return;
	}
	// Deferred: the tab being dragged is about to change parents.
	callable_mp(this, &StudioKimyaDock::_move).call_deferred(String(Dictionary(p_data).get("panel", String())), p_slot, p_position.y <= HEADER_HEIGHT * EDSCALE);
}

void StudioKimyaDock::_move(const String &p_panel, int p_target, bool p_stack) {
	const int source = _slot_of(p_panel);
	if (source < 0 || p_target < 0 || p_target >= slots.size() || source == p_target) {
		return;
	}
	const String other = slots[p_target].active;
	const bool occupied = !other.is_empty() && slots[p_target].tabs.has(other) && !panels[_find_panel(other)].hidden;
	if (p_stack || !occupied) {
		slots.write[source].tabs.erase(p_panel);
		slots.write[p_target].tabs.push_back(p_panel);
	} else {
		// The two trade places.
		slots.write[source].tabs.write[slots[source].tabs.find(p_panel)] = other;
		slots.write[p_target].tabs.write[slots[p_target].tabs.find(other)] = p_panel;
		slots.write[source].active = other;
	}
	slots.write[p_target].active = p_panel;
	_set_active(p_target);
	_changed();
}

void StudioKimyaDock::_draw_catcher(int p_slot) {
	Control *catcher = slots[p_slot].catcher;
	const Size2 size = catcher->get_size();
	const Color blue(0.3, 0.6, 1.0);
	catcher->draw_rect(Rect2(Point2(), size), Color(blue, 0.08));
	catcher->draw_rect(Rect2(0, 0, size.x, HEADER_HEIGHT * EDSCALE), Color(blue, 0.14));
	if (p_slot == hover_slot) {
		catcher->draw_rect(Rect2(0, 0, size.x, hover_header ? HEADER_HEIGHT * EDSCALE : size.y), Color(blue, 0.28));
		catcher->draw_rect(Rect2(Point2(), size), blue, false, 2 * EDSCALE);
	}
}

void StudioKimyaDock::_restyle() {
	for (int i = 0; i < slots.size(); i++) {
		slots[i].frame->add_theme_style_override("panel", _frame_style(i == active_slot));
	}
}

void StudioKimyaDock::_set_active(int p_slot) {
	if (p_slot == active_slot) {
		return;
	}
	active_slot = p_slot;
	_restyle();
}

void StudioKimyaDock::_focus_changed(Control *p_control) {
	for (int i = 0; p_control && i < slots.size(); i++) {
		if (slots[i].frame->is_ancestor_of(p_control)) {
			_set_active(i);
			return;
		}
	}
}

void StudioKimyaDock::input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_null() || !button->is_pressed() || (button->get_button_index() != MouseButton::LEFT && button->get_button_index() != MouseButton::RIGHT)) {
		return;
	}
	for (int i = 0; i < slots.size(); i++) {
		if (slots[i].frame->is_visible_in_tree() && slots[i].frame->get_global_rect().has_point(button->get_global_position())) {
			_set_active(i);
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
	} else if (p_what == NOTIFICATION_DRAG_BEGIN) {
		if (!_is_ours(get_viewport()->gui_get_drag_data(), page)) {
			return;
		}
		dragging = true;
		hover_slot = -1;
		_apply(); // Empty slots show, as places to drop.
		for (const Slot &slot : slots) {
			slot.catcher->show();
			slot.catcher->queue_redraw();
		}
	} else if (p_what == NOTIFICATION_DRAG_END && dragging) {
		dragging = false;
		for (const Slot &slot : slots) {
			slot.catcher->hide();
		}
		_apply();
	}
}

StudioKimyaDock::StudioKimyaDock() {
	set_process_input(true);
}
