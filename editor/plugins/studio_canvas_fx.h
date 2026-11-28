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
// A soft round glow around p_center (canvas pixels).
void draw_light(CanvasItem *p_canvas, const Vector2 &p_center, real_t p_radius, const Color &p_color, real_t p_intensity);
// A beam from p_origin, p_angle_degrees from straight down (positive leans right), widening from 30% of
// p_width at the origin to p_width at p_length and fading out (canvas pixels).
void draw_god_ray(CanvasItem *p_canvas, const Vector2 &p_origin, real_t p_angle_degrees, real_t p_width, real_t p_length, const Color &p_color, real_t p_intensity);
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
