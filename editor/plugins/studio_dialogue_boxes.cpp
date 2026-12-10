/**************************************************************************/
/*  studio_dialogue_boxes.cpp                                             */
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

#include "studio_dialogue_boxes.h"

#include "core/io/resource_loader.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/themes/editor_scale.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/style_box_texture.h"
#include "scene/resources/texture.h"

const char *const StudioDialogueBoxes::SLICE_KEYS[4] = { "slice_left", "slice_top", "slice_right", "slice_bottom" };
const char *const StudioDialogueBoxes::MARGIN_KEYS[4] = { "margin_left", "margin_top", "margin_right", "margin_bottom" };

static double _box_number(const Dictionary &p_dict, const String &p_key, double p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : p_default;
}

static String _box_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

Ref<StyleBox> StudioDialogueBoxes::make_editor_default_style() {
	Ref<StyleBoxFlat> box_style;
	box_style.instantiate();
	box_style->set_bg_color(Color(0.05, 0.05, 0.12, 0.92));
	box_style->set_border_color(Color(0.85, 0.85, 0.95));
	box_style->set_border_width_all(2 * EDSCALE);
	box_style->set_corner_radius_all(6 * EDSCALE);
	box_style->set_content_margin_all(12 * EDSCALE);
	return box_style;
}

bool StudioDialogueBoxes::parse_directive(const String &p_line, String &r_id) {
	const String line = p_line.strip_edges();
	if (!line.begins_with("& ")) {
		return false;
	}
	r_id = line.substr(2).strip_edges().to_upper();
	return !r_id.is_empty();
}

Dictionary StudioDialogueBoxes::make_default_row() {
	Dictionary row;
	row["id"] = DEFAULT_ID;
	row["name"] = "Default (code-drawn)";
	row["image"] = "";
	for (int side = 0; side < 4; side++) {
		row[SLICE_KEYS[side]] = DEFAULT_SLICE;
		row[MARGIN_KEYS[side]] = DEFAULT_MARGIN;
	}
	row["tint"] = "#ffffff";
	return row;
}

bool StudioDialogueBoxes::is_valid_id(const String &p_id) {
	return p_id.is_valid_ascii_identifier() && p_id == p_id.to_upper();
}

Dictionary StudioDialogueBoxes::find(const String &p_id) {
	const String wanted = p_id.strip_edges().to_upper();
	if (wanted.is_empty()) {
		return Dictionary();
	}
	const Array rows = StudioDatabasePage::list_entries(StudioDatabasePage::REG_DIALOGUE_BOXES);
	for (int i = 0; i < rows.size(); i++) {
		if (_box_string(rows[i], "id").to_upper() == wanted) {
			return rows[i];
		}
	}
	return Dictionary();
}

bool StudioDialogueBoxes::is_known(const String &p_id) {
	return p_id.strip_edges().to_upper() == DEFAULT_ID || !find(p_id).is_empty();
}

PackedStringArray StudioDialogueBoxes::list_ids() {
	PackedStringArray ids;
	ids.push_back(DEFAULT_ID);
	const Array rows = StudioDatabasePage::list_entries(StudioDatabasePage::REG_DIALOGUE_BOXES);
	for (int i = 0; i < rows.size(); i++) {
		const String id = _box_string(rows[i], "id").to_upper();
		if (!id.is_empty() && !ids.has(id)) {
			ids.push_back(id);
		}
	}
	return ids;
}

Ref<StyleBox> StudioDialogueBoxes::make_style(const Dictionary &p_box, const Ref<StyleBox> &p_default, real_t p_scale) {
	const String path = _box_string(p_box, "image").strip_edges();
	if (path.is_empty() || !ResourceLoader::exists(path, "Texture2D")) {
		return p_default;
	}
	const Ref<Texture2D> texture = ResourceLoader::load(path, "Texture2D");
	if (texture.is_null()) {
		return p_default;
	}
	Ref<StyleBoxTexture> style;
	style.instantiate();
	style->set_texture(texture);
	for (int side = 0; side < 4; side++) {
		style->set_texture_margin(Side(side), float(MAX(0.0, _box_number(p_box, SLICE_KEYS[side], DEFAULT_SLICE))));
		style->set_content_margin(Side(side), float(MAX(0.0, _box_number(p_box, MARGIN_KEYS[side], DEFAULT_MARGIN)) * p_scale));
	}
	const String tint = _box_string(p_box, "tint").strip_edges();
	style->set_modulate(Color::html_is_valid(tint) ? Color::html(tint) : Color(1, 1, 1));
	return style;
}

Ref<StyleBox> StudioDialogueBoxes::style_for(const String &p_id, const Ref<StyleBox> &p_default, real_t p_scale) {
	return make_style(find(p_id), p_default, p_scale);
}
