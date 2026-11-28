/**************************************************************************/
/*  studio_canvas_fx.h                                                    */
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

#include "scene/gui/control.h"

// Canvas drawing shared by the Story, Maps and Play tabs (Stage 4D Part 1, see STUDIO_SPEC.md,
// "Hover nameplates", "Lights and god rays" and "Atmosphere effects").
namespace StudioFx {
// A hover nameplate next to the mouse: white text with a thin dark outline, no background, offset
// (+14, +16) px from p_cursor (canvas pixels) and kept inside p_bounds (the visible part of the canvas).
// p_alpha scales the text and its outline.
void draw_nameplate(Control *p_canvas, const Vector2 &p_cursor, const String &p_text, real_t p_alpha, const Rect2 &p_bounds);

// A color field ("#rrggbb"), or p_default.
Color get_color(const Dictionary &p_entity, const String &p_key, const Color &p_default);
// A light's flicker multiplier (0-1) at p_time; 1 when flicker_amount or flicker_speed is 0.
real_t light_flicker(const Dictionary &p_light, real_t p_time, int p_seed);
// Lights and god rays are drawn per pixel by shaders (smooth, add-blended): each one is a single quad
// on a layer made by add_light_layer(), with its settings packed into the quad's UVs.
// p_rays: the god ray shader, else the point light shader. The layer is a full-rect child of p_parent
// that ignores the mouse; the caller connects its draw signal and draws quads with the calls below.
Control *add_light_layer(Control *p_parent, bool p_rays);
// Light styles, as stored in a light's "style".
int get_light_style(const Dictionary &p_light); // 0 smooth, 1 warm_glow, 2 spotlight.
// A point light around p_center (canvas pixels): p_softness 0.1-2.0 widens the falloff, p_intensity 0-2.
void draw_light(CanvasItem *p_layer, const Vector2 &p_center, real_t p_radius, const Color &p_color, real_t p_intensity, real_t p_softness, int p_style);
// A god ray from p_origin, p_angle_degrees from straight down (positive leans right): widening from 30%
// of p_width at the origin to p_width, fading exponentially along p_length, with feathered sides
// (p_softness), drifting dust and streaks (p_dust 0-1) and a slow shimmer (p_shimmer 0-1).
void draw_god_ray(CanvasItem *p_layer, const Vector2 &p_origin, real_t p_angle_degrees, real_t p_width, real_t p_length, const Color &p_color, real_t p_intensity, real_t p_softness, real_t p_dust, real_t p_shimmer);
// A ray's shimmer multiplier (0-1) at p_time.
real_t ray_shimmer(const Dictionary &p_ray, real_t p_time, int p_seed);
// How the lights with affect_characters tint something standing at p_world (same units as the lights'
// x / y): white when no light reaches it.
Color light_tint_at(const Array &p_lights, const Vector2 &p_world, real_t p_time);

// Blur, Heat Shimmer and Film Grain: a full-rect child of p_parent that redraws what's under it through
// a screen-texture shader. Hidden while all three are 0.
Control *add_atmosphere_overlay(Control *p_parent);
void set_atmosphere(Control *p_overlay, real_t p_blur, real_t p_heat, real_t p_grain);
} // namespace StudioFx
