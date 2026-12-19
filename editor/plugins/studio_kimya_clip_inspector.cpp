/**************************************************************************/
/*  studio_kimya_clip_inspector.                                          */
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

#include "studio_kimya_clip_inspector.h"

#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/plugins/studio_kimya_timeline.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/slider.h"

static Button *_glyph(Control *p_parent, const String &p_text, const String &p_tooltip) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->set_tooltip_text(p_tooltip);
	button->set_flat(true);
	button->set_focus_mode(Control::FOCUS_NONE);
	p_parent->add_child(button);
	return button;
}

VBoxContainer *StudioKimyaClipInspector::_section(const String &p_name, const String &p_title, bool p_audio) {
	Section section;
	section.name = p_name;
	section.title = p_title;
	section.audio = p_audio;
	section.box = memnew(VBoxContainer);
	add_child(section.box);
	HBoxContainer *head = memnew(HBoxContainer);
	section.box->add_child(head);
	section.header = _glyph(head, String::utf8("▾ ") + p_title, TTR("Fold or unfold."));
	section.header->set_h_size_flags(SIZE_EXPAND_FILL);
	section.header->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	section.header->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaClipInspector::_header_pressed).bind(sections.size()));
	section.enabled = memnew(CheckBox);
	section.enabled->set_tooltip_text(vformat(TTR("%s on or off."), p_title));
	section.enabled->set_focus_mode(FOCUS_NONE);
	section.enabled->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaClipInspector::_enabled_toggled).bind(p_name));
	head->add_child(section.enabled);
	section.body = memnew(VBoxContainer);
	section.box->add_child(section.body);
	sections.push_back(section);
	return section.body;
}

HBoxContainer *StudioKimyaClipInspector::_line(VBoxContainer *p_body, const String &p_label) {
	HBoxContainer *line = memnew(HBoxContainer);
	p_body->add_child(line);
	Label *label = memnew(Label);
	label->set_text(p_label);
	label->set_custom_minimum_size(Size2(86, 0) * EDSCALE);
	line->add_child(label);
	return line;
}

void StudioKimyaClipInspector::_field(HBoxContainer *p_line, const String &p_param, bool p_slider, double p_slider_min, double p_slider_max) {
	const StudioKimyaSequence::ClipParam *param = StudioKimyaSequence::clip_param(p_param);
	Field field;
	field.param = p_param;
	if (p_slider) {
		field.slider = memnew(HSlider);
		field.slider->set_min(p_slider_min);
		field.slider->set_max(p_slider_max);
		field.slider->set_step(param->step);
		field.slider->set_h_size_flags(SIZE_EXPAND_FILL);
		field.slider->set_v_size_flags(SIZE_SHRINK_CENTER);
		field.slider->set_focus_mode(FOCUS_NONE);
		field.slider->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaClipInspector::_value_changed).bind(p_param));
		p_line->add_child(field.slider);
	}
	field.number = memnew(StudioDragNumber);
	field.number->set_min(param->min);
	field.number->set_max(param->max);
	field.number->set_step(param->step);
	field.number->set_default_value(param->def);
	field.number->set_custom_minimum_size(Size2(62, 0) * EDSCALE);
	if (!p_slider) {
		field.number->set_h_size_flags(SIZE_EXPAND_FILL);
	}
	field.number->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaClipInspector::_value_changed).bind(p_param));
	p_line->add_child(field.number);
	fields.push_back(field);
}

void StudioKimyaClipInspector::_key_buttons(HBoxContainer *p_line, const PackedStringArray &p_params) {
	Row row;
	row.params = p_params;
	row.key = _glyph(p_line, String::utf8("◆"), TTR("Add or remove a keyframe at the playhead."));
	row.key->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaClipInspector::_key_pressed).bind(rows.size()));
	Button *reset = _glyph(p_line, String::utf8("↺"), TTR("Reset to the default (removes its keys)."));
	reset->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaClipInspector::_reset_pressed).bind(rows.size()));
	rows.push_back(row);
}

Button *StudioKimyaClipInspector::_toggle(HBoxContainer *p_line, const String &p_text, const String &p_tooltip, const String &p_section, const String &p_field) {
	Button *button = _glyph(p_line, p_text, p_tooltip);
	button->set_flat(false);
	button->set_toggle_mode(true);
	button->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaClipInspector::_flag_toggled).bind(p_section, p_field));
	return button;
}

StudioKimyaClipInspector::StudioKimyaClipInspector() {
	set_h_size_flags(SIZE_EXPAND_FILL);

	VBoxContainer *body = _section("transform", TTR("Transform"), false);
	HBoxContainer *line = _line(body, TTR("Zoom"));
	_field(line, "zoom_x", false);
	zoom_link = _toggle(line, String::utf8("∞"), TTR("Keep the X and Y zoom together."), "transform", "zoom_link");
	_field(line, "zoom_y", false);
	_key_buttons(line, { "zoom_x", "zoom_y" });
	line = _line(body, TTR("Position"));
	_field(line, "pos_x", false);
	_field(line, "pos_y", false);
	_key_buttons(line, { "pos_x", "pos_y" });
	line = _line(body, TTR("Rotation Angle"));
	_field(line, "rotation", true, -360, 360);
	_key_buttons(line, { "rotation" });
	line = _line(body, TTR("Anchor Point"));
	_field(line, "anchor_x", false);
	_field(line, "anchor_y", false);
	_key_buttons(line, { "anchor_x", "anchor_y" });
	line = _line(body, TTR("Pitch"));
	_field(line, "pitch", true, -1.5, 1.5);
	_key_buttons(line, { "pitch" });
	line = _line(body, TTR("Yaw"));
	_field(line, "yaw", true, -1.5, 1.5);
	_key_buttons(line, { "yaw" });
	line = _line(body, TTR("Flip"));
	flip_h = _toggle(line, String::utf8("⇋"), TTR("Flip horizontally."), "transform", "flip_h");
	flip_v = _toggle(line, String::utf8("⇅"), TTR("Flip vertically."), "transform", "flip_v");

	body = _section("crop", TTR("Cropping"), false);
	const struct {
		const char *param;
		const char *label;
		double max;
	} crops[] = {
		{ "crop_left", "Crop Left", 4096 },
		{ "crop_right", "Crop Right", 4096 },
		{ "crop_top", "Crop Top", 4096 },
		{ "crop_bottom", "Crop Bottom", 4096 },
		{ "softness", "Softness", 100 },
	};
	for (const auto &crop : crops) {
		line = _line(body, TTR(crop.label));
		_field(line, crop.param, true, 0, crop.max);
		_key_buttons(line, { crop.param });
	}
	retain = memnew(CheckBox);
	retain->set_text(TTR("Retain Image Position"));
	retain->set_tooltip_text(TTR("The crop window stays put in the frame while the picture moves behind it."));
	retain->set_focus_mode(FOCUS_NONE);
	retain->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaClipInspector::_flag_toggled).bind("crop", "retain"));
	body->add_child(retain);

	body = _section("volume", TTR("Volume"), true);
	line = _line(body, TTR("Volume (dB)"));
	_field(line, "volume_db", true, -100, 30);
	_key_buttons(line, { "volume_db" });
	body = _section("pan", TTR("Pan"), true);
	line = _line(body, TTR("Pan"));
	_field(line, "pan", true, -1, 1);
	_key_buttons(line, { "pan" });
	hide();
}

void StudioKimyaClipInspector::show_clip(const Dictionary &p_clip, double p_source_time, double p_fps) {
	clip = p_clip;
	time = p_source_time;
	tolerance = 0.5 / MAX(p_fps, 1.0);
	set_visible(!clip.is_empty());
	_refresh();
}

void StudioKimyaClipInspector::_refresh() {
	if (clip.is_empty()) {
		return;
	}
	updating = true;
	const bool audio = String(clip.get("kind", String())) == "audio";
	for (const Section &section : sections) {
		section.box->set_visible(section.audio == audio);
		if (section.audio == audio) {
			section.enabled->set_pressed_no_signal(StudioKimyaSequence::section_on(clip, section.name));
		}
	}
	for (const Field &field : fields) {
		if (audio != (field.param == "volume_db" || field.param == "pan")) {
			continue;
		}
		const double value = StudioKimyaSequence::param_value(clip, field.param, time);
		field.number->set_value_no_signal(value);
		if (field.slider) {
			field.slider->set_value_no_signal(value);
		}
	}
	for (const Row &row : rows) {
		bool keyed = false;
		bool here = false;
		for (const String &param : row.params) {
			keyed = keyed || StudioKimyaSequence::param_keyed(clip, param);
			here = here || StudioKimyaSequence::has_key_at(clip, param, time, tolerance);
		}
		const Color color = here ? Color(1.0, 0.75, 0.2) : (keyed ? Color(0.75, 0.6, 0.35) : Color(1, 1, 1, 0.35));
		row.key->add_theme_color_override(SceneStringName(font_color), color);
	}
	if (!audio) {
		const Dictionary transform = clip.get("transform", Dictionary());
		const Dictionary crop = clip.get("crop", Dictionary());
		zoom_link->set_pressed_no_signal(transform.get("zoom_link", true));
		flip_h->set_pressed_no_signal(transform.get("flip_h", false));
		flip_v->set_pressed_no_signal(transform.get("flip_v", false));
		retain->set_pressed_no_signal(crop.get("retain", false));
	}
	updating = false;
}

void StudioKimyaClipInspector::_edited() {
	_refresh();
	if (changed.is_valid()) {
		changed.call();
	}
}

void StudioKimyaClipInspector::_value_changed(double p_value, const String &p_param) {
	if (updating || clip.is_empty()) {
		return;
	}
	StudioKimyaSequence::set_param(clip, p_param, p_value, time, tolerance);
	const Dictionary transform = clip.get("transform", Dictionary());
	if ((p_param == "zoom_x" || p_param == "zoom_y") && bool(transform.get("zoom_link", true))) {
		StudioKimyaSequence::set_param(clip, p_param == "zoom_x" ? "zoom_y" : "zoom_x", p_value, time, tolerance);
	}
	_edited();
}

void StudioKimyaClipInspector::_key_pressed(int p_row) {
	if (clip.is_empty()) {
		return;
	}
	bool all = true;
	for (const String &param : rows[p_row].params) {
		all = all && StudioKimyaSequence::has_key_at(clip, param, time, tolerance);
	}
	// With a key on only part of the row, the press completes it.
	for (const String &param : rows[p_row].params) {
		if (StudioKimyaSequence::has_key_at(clip, param, time, tolerance) == all) {
			StudioKimyaSequence::toggle_key(clip, param, time, tolerance);
		}
	}
	_edited();
}

void StudioKimyaClipInspector::_reset_pressed(int p_row) {
	if (clip.is_empty()) {
		return;
	}
	for (const String &param : rows[p_row].params) {
		StudioKimyaSequence::reset_param(clip, param);
	}
	_edited();
}

void StudioKimyaClipInspector::_enabled_toggled(bool p_on, const String &p_section) {
	if (updating || clip.is_empty()) {
		return;
	}
	StudioKimyaSequence::set_section_on(clip, p_section, p_on);
	_edited();
}

void StudioKimyaClipInspector::_flag_toggled(bool p_on, const String &p_section, const String &p_field) {
	if (updating || clip.is_empty()) {
		return;
	}
	if (clip.get(p_section, Variant()).get_type() != Variant::DICTIONARY) {
		clip[p_section] = Dictionary();
	}
	Dictionary section = clip[p_section];
	section[p_field] = p_on;
	_edited();
}

void StudioKimyaClipInspector::_header_pressed(int p_section) {
	const Section &section = sections[p_section];
	const bool open = !section.body->is_visible();
	section.body->set_visible(open);
	section.header->set_text(String::utf8(open ? "▾ " : "▸ ") + section.title);
}
