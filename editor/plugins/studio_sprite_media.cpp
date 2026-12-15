/**************************************************************************/
/*  studio_sprite_media.cpp                                               */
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

#include "editor/plugins/studio_sprite_media.h"

int StudioSpriteMedia::cell_at(const Vector<int> &p_cells, real_t p_fps, bool p_loop, double p_time) {
	if (p_cells.is_empty()) {
		return 0;
	}
	const int64_t step = int64_t(MAX(p_time, 0.0) * MAX(p_fps, real_t(1.0)));
	const int64_t at = p_loop ? step % p_cells.size() : MIN(step, int64_t(p_cells.size() - 1));
	return p_cells[int(at)];
}

void StudioSpriteMedia::setup(int p_hframes, int p_vframes, const Vector<int> &p_cells, real_t p_fps, bool p_loop) {
	set_hframes(MAX(p_hframes, 1));
	set_vframes(MAX(p_vframes, 1));
	cells = p_cells;
	fps = p_fps;
	loop = p_loop;
	time = 0.0;
	set_frame(cell_at(cells, fps, loop, 0.0));
}

void StudioSpriteMedia::set_media_time(double p_time) {
	time = MAX(p_time, 0.0);
	set_frame(cell_at(cells, fps, loop, time));
}

void StudioSpriteMedia::_notification(int p_what) {
	if (p_what == NOTIFICATION_INTERNAL_PROCESS) {
		time += get_process_delta_time();
		const int cell = cell_at(cells, fps, loop, time);
		if (cell != get_frame()) {
			set_frame(cell);
		}
	}
}

StudioSpriteMedia::StudioSpriteMedia() {
	set_process_internal(true);
}
