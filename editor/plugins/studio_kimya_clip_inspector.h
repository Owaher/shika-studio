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

#pragma once

#include "scene/gui/box_container.h"

class Button;
class CheckBox;
class HSlider;
class StudioDragNumber;

// The Timeline's clip properties: Transform and Cropping for picture clips, Volume and Pan for audio. It edits
// the clip's dictionary in place (see StudioKimyaSequence) and reports each change.
class StudioKimyaClipInspector : public VBoxContainer {
	GDCLASS(StudioKimyaClipInspector, VBoxContainer);

	struct Section {
		String name; // "transform", "crop", "volume" or "pan".
		bool audio = false;
		VBoxContainer *box = nullptr;
		VBoxContainer *body = nullptr;
		Button *header = nullptr;
		Button *enabled = nullptr;
		String title;
	};
	struct Field {
		String param;
		StudioDragNumber *number = nullptr;
		HSlider *slider = nullptr;
	};
	struct Row {
		PackedStringArray params;
		Button *key = nullptr;
	};

	Dictionary clip; // Shared with the page; empty when nothing is selected.
	double time = 0.0; // The clip's source time at the playhead.
	double tolerance = 0.02;
	bool updating = false;
	Callable changed;

	Vector<Section> sections;
	Vector<Field> fields;
	Vector<Row> rows;
	Button *zoom_link = nullptr;
	Button *flip_h = nullptr;
	Button *flip_v = nullptr;
	CheckBox *retain = nullptr;

	VBoxContainer *_section(const String &p_name, const String &p_title, bool p_audio);
	HBoxContainer *_line(VBoxContainer *p_body, const String &p_label);
	void _field(HBoxContainer *p_line, const String &p_param, bool p_slider, double p_slider_min = 0.0, double p_slider_max = 0.0);
	void _key_buttons(HBoxContainer *p_line, const PackedStringArray &p_params);
	Button *_toggle(HBoxContainer *p_line, const String &p_text, const String &p_tooltip, const String &p_section, const String &p_field);

	void _value_changed(double p_value, const String &p_param);
	void _key_pressed(int p_row);
	void _reset_pressed(int p_row);
	void _enabled_toggled(bool p_on, const String &p_section);
	void _flag_toggled(bool p_on, const String &p_section, const String &p_field);
	void _header_pressed(int p_section);
	void _edited();
	void _refresh();

public:
	void set_changed_callback(const Callable &p_callback) { changed = p_callback; }
	void show_clip(const Dictionary &p_clip, double p_source_time, double p_fps);

	StudioKimyaClipInspector();
};
