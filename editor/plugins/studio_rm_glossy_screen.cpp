/**************************************************************************/
/*  studio_rm_glossy_screen.cpp                                           */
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


// rm-studio branch only (Reality's Mirage). Never port this file to main, which stays game-agnostic.

#include "studio_rm_glossy_screen.h"

#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_dialogue_boxes.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/nine_patch_rect.h"
#include "scene/gui/panel_container.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"
#include "scene/resources/style_box.h"
#include "scene/resources/texture.h"
#include "scene/scene_string_names.h"

// Kept in step with glossy_screen_panel.gd.
static constexpr const char *RMGS_SHADER_PATH = "res://runtime/ui/glossy_screen_glow.gdshader";
static constexpr const char *RMGS_NODE_NAME = "RmGlossyScreen";
static const Color RMGS_FALLBACK_FILL(0.027, 0.067, 0.118); // #07111e

static Dictionary _rmgs_glow_defaults() {
	Dictionary d;
	d["glow_color"] = "#3fd2ff";
	d["secondary_color"] = "#2a5cff";
	d["base_opacity"] = 0.22;
	d["pulse_speed"] = 0.35;
	d["drift_speed"] = 0.06;
	d["pattern_mode"] = 0;
	d["edge_softness"] = 0.12;
	return d;
}

static Dictionary _rmgs_grid_defaults() {
	Dictionary d;
	d["cell"] = 24;
	d["double_offset"] = 2;
	d["line_alpha"] = 0.1;
	d["secondary_alpha"] = 0.05;
	d["color"] = "#7f9cc4";
	return d;
}

static double _rmgs_number(const Dictionary &p_dict, const String &p_key, double p_default) {
	const Variant value = p_dict.get(p_key, Variant());
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : p_default;
}

static String _rmgs_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Variant());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static Dictionary _rmgs_dict(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Variant());
	return value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
}

static Color _rmgs_color(const Dictionary &p_dict, const String &p_key, const Color &p_default) {
	const String text = _rmgs_string(p_dict, p_key).strip_edges();
	return Color::html_is_valid(text) ? Color::html(text) : p_default;
}

static Ref<Texture2D> _rmgs_texture(const String &p_path) {
	const String path = p_path.strip_edges();
	if (path.is_empty() || !ResourceLoader::exists(path, "Texture2D")) {
		return Ref<Texture2D>();
	}
	return ResourceLoader::load(path, "Texture2D");
}

static Dictionary _rmgs_merged(const Dictionary &p_defaults, const Variant &p_value) {
	Dictionary out = p_defaults.duplicate();
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary value = p_value;
		const Array keys = value.keys();
		for (int i = 0; i < keys.size(); i++) {
			out[keys[i]] = value[keys[i]];
		}
	}
	return out;
}

bool StudioRmGlossyScreen::is_glossy(const Dictionary &p_record, const String &p_id) {
	if (p_record.has("glossy_screen")) {
		const Variant value = p_record["glossy_screen"];
		return value.get_type() == Variant::BOOL ? bool(value) : (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT ? double(value) != 0.0 : false);
	}
	return p_record.has("front_image") || p_record.has("glow") || p_record.has("grid") || p_id.to_upper() == SCREEN_ID;
}

Dictionary StudioRmGlossyScreen::load_screen_box(const String &p_box_id) {
	const String id = p_box_id.strip_edges().to_upper();
	const Dictionary record = StudioDialogueBoxes::find(id);
	Dictionary result = record.duplicate(true);
	result["id"] = id;
	result["glossy_screen"] = is_glossy(record, id);
	result["glow"] = _rmgs_merged(_rmgs_glow_defaults(), record.get("glow", Variant()));
	result["grid"] = _rmgs_merged(_rmgs_grid_defaults(), record.get("grid", Variant()));
	return result;
}

void StudioRmGlossyScreen::apply(PanelContainer *p_host, const String &p_box_id, real_t p_scale) {
	if (!p_host) {
		return;
	}
	const String id = p_box_id.strip_edges().to_upper();
	StudioRmGlossyScreen *panel = Object::cast_to<StudioRmGlossyScreen>(p_host->get_node_or_null(NodePath(RMGS_NODE_NAME)));
	if (!is_glossy(StudioDialogueBoxes::find(id), id)) {
		if (panel) {
			panel->hide(); // The caller's own style for the box stays.
		}
		return;
	}
	if (!panel) {
		panel = memnew(StudioRmGlossyScreen);
		panel->host = p_host;
		p_host->add_child(panel);
		p_host->connect(SceneStringName(sort_children), callable_mp(panel, &StudioRmGlossyScreen::_fit_to_host));
	}
	p_host->move_child(panel, 0);
	panel->show_box(load_screen_box(id), p_scale);
	Ref<StyleBoxEmpty> style;
	style.instantiate();
	const Dictionary box = panel->box;
	for (int side = 0; side < 4; side++) {
		style->set_content_margin(Side(side), float(MAX(0.0, _rmgs_number(box, StudioDialogueBoxes::MARGIN_KEYS[side], StudioDialogueBoxes::DEFAULT_MARGIN)) * p_scale));
	}
	p_host->add_theme_style_override(SceneStringName(panel), style);
	p_host->notification(Container::NOTIFICATION_SORT_CHILDREN);
	panel->_fit_to_host(); // The notification alone doesn't emit sort_children, so refit the glossy layer here.
}

void StudioRmGlossyScreen::_fit_to_host() {
	if (host && is_visible()) {
		host->fit_child_in_rect(this, Rect2(Vector2(), host->get_size()));
	}
}

void StudioRmGlossyScreen::_set_patch_margins(NinePatchRect *p_patch) {
	p_patch->set_patch_margin(SIDE_LEFT, slices[SIDE_LEFT]);
	p_patch->set_patch_margin(SIDE_TOP, slices[SIDE_TOP]);
	p_patch->set_patch_margin(SIDE_RIGHT, slices[SIDE_RIGHT]);
	p_patch->set_patch_margin(SIDE_BOTTOM, slices[SIDE_BOTTOM]);
}

void StudioRmGlossyScreen::_on_light_resized() {
	if (material.is_valid()) {
		material->set_shader_parameter("rect_size", light->get_size());
	}
}

void StudioRmGlossyScreen::show_box(const Dictionary &p_box, real_t p_scale) {
	box = p_box;
	scale = p_scale;
	for (int side = 0; side < 4; side++) {
		slices[side] = MAX(0, int(_rmgs_number(box, StudioDialogueBoxes::SLICE_KEYS[side], StudioDialogueBoxes::DEFAULT_SLICE)));
	}

	const Color tint = _rmgs_color(box, "tint", Color(1, 1, 1));
	back->set_texture(_rmgs_texture(_rmgs_string(box, "image")));
	_set_patch_margins(back);
	back->set_modulate(back->get_texture().is_valid() ? tint : Color(1, 1, 1));
	queue_redraw();

	light->set_offset(SIDE_LEFT, slices[SIDE_LEFT]);
	light->set_offset(SIDE_TOP, slices[SIDE_TOP]);
	light->set_offset(SIDE_RIGHT, -slices[SIDE_RIGHT]);
	light->set_offset(SIDE_BOTTOM, -slices[SIDE_BOTTOM]);
	Dictionary glow = _rmgs_dict(box, "glow");
	if (glow.is_empty()) {
		glow = _rmgs_glow_defaults();
	}
	light->set_visible(material.is_valid());
	if (material.is_valid()) {
		const Dictionary defaults = _rmgs_glow_defaults();
		material->set_shader_parameter("glow_color", _rmgs_color(glow, "glow_color", Color::html("#3fd2ff")));
		material->set_shader_parameter("secondary_color", _rmgs_color(glow, "secondary_color", Color::html("#2a5cff")));
		for (const char *key : { "base_opacity", "pulse_speed", "drift_speed", "edge_softness" }) {
			material->set_shader_parameter(key, _rmgs_number(glow, key, double(defaults[key])));
		}
		material->set_shader_parameter("pattern_mode", CLAMP(int(_rmgs_number(glow, "pattern_mode", 0)), 0, 2));
		material->set_shader_parameter("seed_offset", 0.0);
		_on_light_resized();
	}

	front_image->set_texture(_rmgs_texture(_rmgs_string(box, "front_image")));
	_set_patch_margins(front_image);
	front_image->set_modulate(tint);
	front_image->set_visible(front_image->get_texture().is_valid());
	front->queue_redraw();
	show();
}

void StudioRmGlossyScreen::_notification(int p_what) {
	if (p_what == NOTIFICATION_DRAW && back->get_texture().is_null()) {
		// The Back Layer with no image: a plain dark navy fill, no frame art.
		draw_rect(Rect2(Vector2(), get_size()), RMGS_FALLBACK_FILL);
	}
}

// The Front Layer's grid: thin primary lines every `cell` pixels (x the editor scale), each doubled by a
// fainter line `double_offset` pixels on, inside the slice insets, on whole screen pixels.
void StudioRmGlossyScreen::_draw_grid() {
	if (front_image->is_visible()) {
		return;
	}
	Dictionary grid = _rmgs_dict(box, "grid");
	if (grid.is_empty()) {
		grid = _rmgs_grid_defaults();
	}
	const real_t cell = MAX(4, int(_rmgs_number(grid, "cell", 24))) * scale;
	const real_t offset = int(_rmgs_number(grid, "double_offset", 2)) * scale;
	const Color base = _rmgs_color(grid, "color", Color::html("#7f9cc4"));
	const Color primary(base, _rmgs_number(grid, "line_alpha", 0.1));
	const Color secondary(base, _rmgs_number(grid, "secondary_alpha", 0.05));
	const Rect2 inner(Vector2(slices[SIDE_LEFT], slices[SIDE_TOP]), front->get_size() - Vector2(slices[SIDE_LEFT] + slices[SIDE_RIGHT], slices[SIDE_TOP] + slices[SIDE_BOTTOM]));
	if (inner.size.x <= 0 || inner.size.y <= 0) {
		return;
	}
	const Vector2 shift = front->get_global_transform_with_canvas().get_origin().posmodv(Vector2(1, 1));
	for (real_t x = inner.position.x + cell; x < inner.get_end().x; x += cell) {
		const Vector2 from = Vector2(Math::floor(x) + 0.5, inner.position.y) - Vector2(shift.x, 0);
		front->draw_line(from, from + Vector2(0, inner.size.y), primary, 1.0);
		if (offset > 0 && x + offset < inner.get_end().x) {
			const Vector2 from2 = Vector2(Math::floor(x + offset) + 0.5, inner.position.y) - Vector2(shift.x, 0);
			front->draw_line(from2, from2 + Vector2(0, inner.size.y), secondary, 1.0);
		}
	}
	for (real_t y = inner.position.y + cell; y < inner.get_end().y; y += cell) {
		const Vector2 from = Vector2(inner.position.x, Math::floor(y) + 0.5) - Vector2(0, shift.y);
		front->draw_line(from, from + Vector2(inner.size.x, 0), primary, 1.0);
		if (offset > 0 && y + offset < inner.get_end().y) {
			const Vector2 from2 = Vector2(inner.position.x, Math::floor(y + offset) + 0.5) - Vector2(0, shift.y);
			front->draw_line(from2, from2 + Vector2(inner.size.x, 0), secondary, 1.0);
		}
	}
}

StudioRmGlossyScreen::StudioRmGlossyScreen() {
	set_name(RMGS_NODE_NAME);
	set_mouse_filter(MOUSE_FILTER_IGNORE);
	set_clip_contents(true);

	back = memnew(NinePatchRect);
	back->set_name("BackLayer");
	back->set_h_axis_stretch_mode(NinePatchRect::AXIS_STRETCH_MODE_TILE);
	back->set_v_axis_stretch_mode(NinePatchRect::AXIS_STRETCH_MODE_TILE);

	// The project's own glow shader; without it (a project that isn't RM) the Light Layer stays hidden.
	if (ResourceLoader::exists(RMGS_SHADER_PATH)) {
		const Ref<Shader> shader = ResourceLoader::load(RMGS_SHADER_PATH);
		if (shader.is_valid()) {
			material.instantiate();
			material->set_shader(shader);
		}
	}
	light = memnew(ColorRect);
	light->set_name("LightLayer");
	light->set_color(Color(1, 1, 1));
	light->set_material(material);
	light->connect(SceneStringName(resized), callable_mp(this, &StudioRmGlossyScreen::_on_light_resized));

	front = memnew(Control);
	front->set_name("FrontLayer");
	front->set_clip_contents(true);
	front->connect(SceneStringName(draw), callable_mp(this, &StudioRmGlossyScreen::_draw_grid));
	front->connect(SceneStringName(resized), callable_mp((CanvasItem *)front, &CanvasItem::queue_redraw));

	for (Control *layer : { (Control *)back, (Control *)light, front }) {
		layer->set_mouse_filter(MOUSE_FILTER_IGNORE);
		layer->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
		add_child(layer);
	}
	front_image = memnew(NinePatchRect);
	front_image->set_name("FrontImage");
	front_image->set_h_axis_stretch_mode(NinePatchRect::AXIS_STRETCH_MODE_TILE);
	front_image->set_v_axis_stretch_mode(NinePatchRect::AXIS_STRETCH_MODE_TILE);
	front_image->set_mouse_filter(MOUSE_FILTER_IGNORE);
	front_image->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	front_image->hide();
	front->add_child(front_image);
}
