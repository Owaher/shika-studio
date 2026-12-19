/**************************************************************************/
/*  studio_sprite_outline.h                                               */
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

#include "scene/3d/sprite_3d.h"
#include "scene/resources/material.h"

// The optional outline around a Sprite3D cutout: a child node that puts a small shader on the sprite's
// material_overlay while its "highlight" mode calls for it. The shader paints only transparent texels that
// touch an opaque one inside the current frame, so the sprite itself is untouched and sheets never bleed
// into each other. GDScript twin: runtime/core/sprite_outline.gd (same shader).
//
// Modes: "none" (no node), "hover" (the pointer is over it), "interact" (the player is within reach), "always".
class StudioSpriteOutline : public Node {
	GDCLASS(StudioSpriteOutline, Node);

	Ref<ShaderMaterial> material;
	String mode;
	Color color;
	bool hovered = false;
	bool in_reach = false;

	void _sync();

protected:
	void _notification(int p_what);
	static void _bind_methods() {}

public:
	// Adds, updates or removes the sprite's "Outline" child.
	static void apply(Sprite3D *p_sprite, const String &p_mode, const Color &p_color);
	// What the player is doing with the sprite; does nothing for a sprite without an outline.
	static void set_state(Sprite3D *p_sprite, bool p_hovered, bool p_in_reach);

	StudioSpriteOutline();
};
