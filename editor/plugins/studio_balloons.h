/**************************************************************************/
/*  studio_balloons.h                                                     */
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

#include "core/math/rect2.h"
#include "core/math/vector3.h"
#include "core/string/ustring.h"
#include "core/variant/dictionary.h"
#include "scene/resources/texture.h"

class Node3D;
class Sprite3D;

// Emote balloons (see STUDIO_SPEC.md, "Emote balloons"): the Database's Balloons registry
// (res://data/balloons.json), shared by the Event Previewer and the Play tab. res://runtime/core/balloons.gd
// is its runtime twin.
namespace StudioBalloons {

// The registry row with this ID (empty when there is none).
Dictionary find(const String &p_id);
// Seconds a balloon stays up.
real_t duration(const Dictionary &p_balloon);
Ref<Texture2D> texture(const Dictionary &p_balloon);
// The sheet cell shown p_time seconds after the balloon appeared ("static" mode keeps the first).
Rect2 frame_region(const Dictionary &p_balloon, const Ref<Texture2D> &p_texture, real_t p_time);
// 2D views: where to draw it above the head point p_head (screen pixels); p_view_scale is screen pixels per
// scene pixel (100 scene px = 1 m of offset_y).
Rect2 rect_2d(const Dictionary &p_balloon, const Rect2 &p_region, const Vector2 &p_head, real_t p_view_scale);
// 3D views: a billboard that draws over the world, or nullptr when the texture can't be loaded.
Sprite3D *make_sprite(const Dictionary &p_balloon);
// Shows the current cell, resting offset_y above p_head (world space).
void update_sprite(Sprite3D *p_sprite, const Dictionary &p_balloon, real_t p_time, const Vector3 &p_head);
// The height of a built character node's "Sprite", in metres (1.6 without one).
real_t character_height(const Node3D *p_character);

} // namespace StudioBalloons
