/**************************************************************************/
/*  studio_sprite_media.h                                                 */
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

#include "core/templates/vector.h"
#include "scene/3d/sprite_3d.h"

// A Sprite Media object: a spritesheet (hframes x vframes) that plays a list of cells at an FPS, looping or
// holding the last one. It animates itself (internal process), so the editor viewport, the Event Previewer
// and the Play tab need no ticker. GDScript twin: runtime/core/sprite_media.gd (same cell_at() formula).
class StudioSpriteMedia : public Sprite3D {
	GDCLASS(StudioSpriteMedia, Sprite3D);

	Vector<int> cells;
	real_t fps = 8.0;
	bool loop = true;
	double time = 0.0;

protected:
	void _notification(int p_what);
	static void _bind_methods() {}

public:
	// The cell shown t seconds in: cells[int(t * fps) % n] when looping, else the last one is held.
	static int cell_at(const Vector<int> &p_cells, real_t p_fps, bool p_loop, double p_time);

	void setup(int p_hframes, int p_vframes, const Vector<int> &p_cells, real_t p_fps, bool p_loop);
	double get_media_time() const { return time; }
	// Jumps the clock (the smoke test and previews step playback with it).
	void set_media_time(double p_time);

	StudioSpriteMedia();
};
