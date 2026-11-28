/**************************************************************************/
/*  studio_canvas_fx.cpp                                                  */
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

#include "studio_canvas_fx.h"

#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "editor/themes/editor_scale.h"
#include "scene/resources/font.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"
#include "scene/scene_string_names.h"

static double _fx_float(const Dictionary &p_dict, const String &p_key, double p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : p_default;
}

static bool _fx_bool(const Dictionary &p_dict, const String &p_key, bool p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return value.get_type() == Variant::BOOL ? bool(value) : p_default;
}

void StudioFx::draw_nameplate(Control *p_canvas, const Vector2 &p_cursor, const String &p_text, real_t p_alpha, const Rect2 &p_bounds) {
	if (!p_canvas || p_text.is_empty() || p_alpha <= 0.01) {
		return;
	}
	const Ref<Font> font = p_canvas->get_theme_font(SceneStringName(font), SNAME("Label"));
	if (font.is_null()) {
		return;
	}
	const int font_size = p_canvas->get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	const int outline_size = MAX(2, int(Math::round(2 * EDSCALE)));
	const Size2 text_size = font->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size);
	const real_t margin = outline_size + 2;
	// Below-right of the cursor, pushed back inside the bounds near their right and bottom edges.
	Vector2 top_left = p_cursor + Vector2(14, 16) * EDSCALE;
	top_left.x = MIN(top_left.x, p_bounds.get_end().x - text_size.x - margin);
	top_left.y = MIN(top_left.y, p_bounds.get_end().y - text_size.y - margin);
	top_left.x = MAX(top_left.x, p_bounds.position.x + margin);
	top_left.y = MAX(top_left.y, p_bounds.position.y + margin);
	const Vector2 baseline = top_left + Vector2(0, font->get_ascent(font_size));
	p_canvas->draw_string_outline(font, baseline, p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, outline_size, Color(0, 0, 0, p_alpha));
	p_canvas->draw_string(font, baseline, p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1, p_alpha));
}

Color StudioFx::get_color(const Dictionary &p_entity, const String &p_key, const Color &p_default) {
	const Variant value = p_entity.get(p_key, Variant());
	if (value.get_type() == Variant::STRING && Color::html_is_valid(value)) {
		return Color::html(value);
	}
	return p_default;
}

real_t StudioFx::light_flicker(const Dictionary &p_light, real_t p_time, int p_seed) {
	const real_t amount = CLAMP(real_t(_fx_float(p_light, "flicker_amount", 0.0)), real_t(0), real_t(1));
	const real_t speed = MAX(real_t(0), real_t(_fx_float(p_light, "flicker_speed", 0.0)));
	if (amount <= 0 || speed <= 0) {
		return 1;
	}
	// Two out-of-step waves, so the flicker doesn't look like a metronome.
	const real_t wave = 0.5 + 0.25 * Math::sin(p_time * speed * 6.1 + p_seed * 1.3) + 0.25 * Math::sin(p_time * speed * 13.7 + p_seed * 2.9);
	return 1 - amount * wave;
}

// Per-light settings ride in the quad's UVs: UV = local (0-1) + 10 * a code that is the same on all four
// corners, so it survives interpolation. Intensity (0-2) is halved into the vertex alpha.
static const char *LIGHT_SHADER = R"(
shader_type canvas_item;
render_mode blend_add, unshaded;

void fragment() {
	float style = floor(UV.x / 10.0);
	float softness = max(floor(UV.y / 10.0) / 10.0, 0.1);
	vec2 local = vec2(UV.x - style * 10.0, UV.y - floor(UV.y / 10.0) * 10.0);
	vec2 p = local * 2.0 - 1.0;
	float d = length(p);
	float intensity = COLOR.a * 2.0;
	vec3 tint = COLOR.rgb;
	float falloff;
	if (style < 0.5) {
		// Smooth: an inverse-square-like falloff that reaches exactly zero at the radius.
		float t = clamp(1.0 - d, 0.0, 1.0);
		falloff = pow(t, 2.0 / softness);
	} else if (style < 1.5) {
		// Warm glow: a wide exponential halo, warmer toward its edge.
		falloff = exp(-d * d * 3.5 / softness) * (1.0 - smoothstep(0.8, 1.0, d));
		tint = mix(COLOR.rgb, COLOR.rgb * vec3(1.0, 0.78, 0.55), smoothstep(0.0, 1.0, d));
	} else {
		// Spotlight: an even pool with a soft rim.
		falloff = 1.0 - smoothstep(1.0 - 0.35 * softness, 1.0, d);
		falloff *= 0.75 + 0.25 * (1.0 - d);
	}
	// A soft hotspot in the middle.
	float core = exp(-d * d * 45.0 / softness);
	vec3 color = mix(tint, vec3(1.0), core * 0.35);
	float alpha = clamp((falloff * 0.8 + core * 0.35) * intensity, 0.0, 1.0);
	COLOR = vec4(color, alpha);
}
)";

static const char *RAY_SHADER = R"(
shader_type canvas_item;
render_mode blend_add, unshaded;

float hash(vec2 p) {
	return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453);
}

void fragment() {
	float k1 = floor(UV.x / 10.0);
	float k2 = floor(UV.y / 10.0);
	float u = UV.x - k1 * 10.0; // Across the beam, 0-1.
	float v = UV.y - k2 * 10.0; // Along the beam, 0 at the origin.
	float softness = max(k1 / 10.0, 0.1);
	float shimmer = floor(k2 / 11.0) / 10.0;
	float dust = (k2 - floor(k2 / 11.0) * 11.0) / 10.0;
	float intensity = COLOR.a * 2.0;

	// The beam widens from 30% to 100% of the quad and feathers at its sides.
	float x = abs(u - 0.5) * 2.0;
	float half_width = mix(0.3, 1.0, v);
	float feather = clamp(0.45 * softness, 0.02, 0.98) * half_width;
	float side = 1.0 - smoothstep(half_width - feather, half_width, x);
	side *= side;
	// Fades into the air: a soft start, then exponential falloff.
	float along = smoothstep(0.0, 0.08, v) * exp(-v * 2.6 / softness);
	// Streaks of light down the shaft, drifting slowly.
	float across = u / max(half_width, 0.05);
	float streaks = 0.7 + 0.3 * sin(across * 37.0 + sin(across * 11.0 + TIME * 0.35) * 2.5);
	streaks = mix(1.0, streaks, dust);
	// Dust motes floating through the light.
	vec2 cell = vec2(u * 26.0, v * 14.0 - TIME * 0.25);
	vec2 id = floor(cell);
	vec2 f = fract(cell) - 0.5 + (vec2(hash(id), hash(id + 7.0)) - 0.5) * 0.6;
	float motes = step(0.93, hash(id + 3.0)) * smoothstep(0.18, 0.0, length(f)) * dust;
	// A slow shimmer, as if the light passes through moving leaves or glass.
	float flicker = 1.0 - shimmer * 0.45 * (0.5 + 0.5 * sin(TIME * 1.3 + u * 5.0 + v * 2.0));

	float alpha = clamp((side * along * streaks * flicker * 0.55 + motes * along * side) * intensity, 0.0, 1.0);
	COLOR = vec4(COLOR.rgb, alpha);
}
)";

static void _quad(CanvasItem *p_layer, const Vector2 *p_points, const Color &p_color, real_t p_code_u, real_t p_code_v) {
	PackedVector2Array points;
	PackedColorArray colors;
	PackedVector2Array uvs;
	const Vector2 local[] = { Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 1) };
	for (int i = 0; i < 4; i++) {
		points.push_back(p_points[i]);
		colors.push_back(p_color);
		uvs.push_back(local[i] + Vector2(p_code_u, p_code_v) * 10.0);
	}
	p_layer->draw_polygon(points, colors, uvs);
}

Control *StudioFx::add_light_layer(Control *p_parent, bool p_rays) {
	Control *layer = memnew(Control);
	layer->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code(p_rays ? RAY_SHADER : LIGHT_SHADER);
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(shader);
	layer->set_material(material);
	p_parent->add_child(layer);
	layer->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	return layer;
}

int StudioFx::get_light_style(const Dictionary &p_light) {
	const Variant style = p_light.get("style", String());
	const String name = style.get_type() == Variant::STRING ? String(style) : String();
	return name == "spotlight" ? 2 : (name == "warm_glow" ? 1 : 0);
}

void StudioFx::draw_light(CanvasItem *p_layer, const Vector2 &p_center, real_t p_radius, const Color &p_color, real_t p_intensity, real_t p_softness, int p_style) {
	if (!p_layer || p_radius <= 0 || p_intensity <= 0) {
		return;
	}
	const Vector2 points[] = { p_center + Vector2(-p_radius, -p_radius), p_center + Vector2(p_radius, -p_radius), p_center + Vector2(p_radius, p_radius), p_center + Vector2(-p_radius, p_radius) };
	const real_t softness = Math::round(CLAMP(p_softness, real_t(0.1), real_t(2.0)) * 10);
	_quad(p_layer, points, Color(p_color.r, p_color.g, p_color.b, CLAMP(p_intensity * 0.5, real_t(0), real_t(1))), CLAMP(p_style, 0, 2), softness);
}

void StudioFx::draw_god_ray(CanvasItem *p_layer, const Vector2 &p_origin, real_t p_angle_degrees, real_t p_width, real_t p_length, const Color &p_color, real_t p_intensity, real_t p_softness, real_t p_dust, real_t p_shimmer) {
	if (!p_layer || p_width <= 0 || p_length <= 0 || p_intensity <= 0) {
		return;
	}
	const real_t angle = Math::deg_to_rad(p_angle_degrees);
	const Vector2 direction(-Math::sin(angle), Math::cos(angle)); // 0: straight down; positive leans right.
	const Vector2 across(direction.y, -direction.x);
	const Vector2 end = p_origin + direction * p_length;
	const Vector2 half = across * p_width * 0.5;
	// A rectangle the full width; the shader tapers it, so the gradients don't distort.
	const Vector2 points[] = { p_origin + half, p_origin - half, end - half, end + half };
	const real_t softness = Math::round(CLAMP(p_softness, real_t(0.1), real_t(2.0)) * 10);
	const real_t code_v = Math::round(CLAMP(p_dust, real_t(0), real_t(1)) * 10) + 11 * Math::round(CLAMP(p_shimmer, real_t(0), real_t(1)) * 10);
	_quad(p_layer, points, Color(p_color.r, p_color.g, p_color.b, CLAMP(p_intensity * 0.5, real_t(0), real_t(1))), softness, code_v);
}

real_t StudioFx::ray_shimmer(const Dictionary &p_ray, real_t p_time, int p_seed) {
	const real_t shimmer = CLAMP(real_t(_fx_float(p_ray, "shimmer", 0.0)), real_t(0), real_t(1));
	if (shimmer <= 0) {
		return 1;
	}
	return 1 - shimmer * (0.5 + 0.3 * Math::sin(p_time * 1.7 + p_seed) + 0.2 * Math::sin(p_time * 4.3 + p_seed * 2.1)) * 0.6;
}

Color StudioFx::light_tint_at(const Array &p_lights, const Vector2 &p_world, real_t p_time) {
	Color total(0, 0, 0);
	real_t weight = 0;
	for (int i = 0; i < p_lights.size(); i++) {
		if (p_lights[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary light = p_lights[i];
		if (!_fx_bool(light, "affect_characters", true)) {
			continue;
		}
		const real_t radius = MAX(real_t(1), real_t(_fx_float(light, "radius", 240)));
		const real_t distance = p_world.distance_to(Vector2(_fx_float(light, "x", 0), _fx_float(light, "y", 0)));
		if (distance >= radius) {
			continue;
		}
		const real_t falloff = 1 - distance / radius;
		const real_t w = falloff * falloff * real_t(_fx_float(light, "intensity", 1.0)) * light_flicker(light, p_time, i);
		const Color color = get_color(light, "color", Color(1.0, 0.85, 0.6));
		total += Color(color.r, color.g, color.b) * w;
		weight += w;
	}
	if (weight <= 0) {
		return Color(1, 1, 1);
	}
	const Color average = total / weight;
	return Color(1, 1, 1).lerp(Color(average.r, average.g, average.b), CLAMP(weight, real_t(0), real_t(1)) * 0.6);
}

static const char *ATMOSPHERE_SHADER = R"(
shader_type canvas_item;

uniform sampler2D screen_texture : hint_screen_texture, filter_linear_mipmap;
uniform float blur = 0.0;
uniform float heat = 0.0;
uniform float grain = 0.0;

void fragment() {
	vec2 uv = SCREEN_UV;
	if (heat > 0.0) {
		// Rising, wobbling air.
		uv.x += sin(uv.y * 90.0 + TIME * 5.0) * 0.003 * heat;
		uv.y += cos(uv.x * 70.0 - TIME * 3.5) * 0.002 * heat;
	}
	vec3 color = textureLod(screen_texture, uv, blur * 4.0).rgb;
	if (grain > 0.0) {
		float noise = fract(sin(dot(UV * vec2(1280.0, 720.0) + vec2(TIME * 61.0, TIME * 37.0), vec2(12.9898, 78.233))) * 43758.5453);
		color += (noise - 0.5) * 0.3 * grain;
	}
	COLOR = vec4(color, 1.0);
}
)";

static void _draw_overlay_rect(Control *p_overlay) {
	p_overlay->draw_rect(Rect2(Point2(), p_overlay->get_size()), Color(1, 1, 1));
}

Control *StudioFx::add_atmosphere_overlay(Control *p_parent) {
	Control *overlay = memnew(Control);
	overlay->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code(ATMOSPHERE_SHADER);
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(shader);
	overlay->set_material(material);
	// A plain rect that the shader colors from the screen behind it.
	overlay->connect(SceneStringName(draw), callable_mp_static(&_draw_overlay_rect).bind(overlay));
	p_parent->add_child(overlay);
	overlay->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	overlay->hide();
	return overlay;
}

void StudioFx::set_atmosphere(Control *p_overlay, real_t p_blur, real_t p_heat, real_t p_grain) {
	if (!p_overlay) {
		return;
	}
	const bool on = p_blur > 0 || p_heat > 0 || p_grain > 0;
	if (p_overlay->is_visible() != on) {
		p_overlay->set_visible(on);
	}
	const Ref<ShaderMaterial> material = p_overlay->get_material();
	if (on && material.is_valid()) {
		material->set_shader_parameter("blur", CLAMP(p_blur, real_t(0), real_t(1)));
		material->set_shader_parameter("heat", CLAMP(p_heat, real_t(0), real_t(1)));
		material->set_shader_parameter("grain", CLAMP(p_grain, real_t(0), real_t(1)));
		p_overlay->queue_redraw();
	}
}
