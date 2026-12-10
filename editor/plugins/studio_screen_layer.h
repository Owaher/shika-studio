/**************************************************************************/
/*  studio_screen_layer.h                                                 */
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
#include "core/variant/dictionary.h"
#include "scene/gui/control.h"
#include "scene/resources/texture.h"

class ColorRect;
class TextureRect;

// Screen images and the screen fade (see STUDIO_SPEC.md, "Screen fades and images"): Show Image, Hide Image,
// Screen Fade Out and Screen Fade In, over the view and under the dialogue box. Shared by the Event Previewer
// and the Play tab; res://runtime/core/screen_layer.gd is its runtime twin. The owner drives update().
class StudioScreenLayer : public Control {
	GDCLASS(StudioScreenLayer, Control);

	struct Picture {
		int slot = 1;
		TextureRect *rect = nullptr;
		String layout;
		Vector2 offset; // "custom": from the centre of the 1920x1080 design view.
		real_t scale = 1.0; // "custom".
		real_t from = 0.0;
		real_t to = 1.0;
		real_t time = 0.0;
		real_t duration = 0.0;
	};

	Vector<Picture> pictures; // In slot order, which is the drawing order.
	ColorRect *fade_rect = nullptr; // Always the last child: the fade covers the images.
	real_t fade_from = 0.0;
	real_t fade_to = 0.0;
	real_t fade_time = 0.0;
	real_t fade_duration = 0.0;

	static real_t _blend(real_t p_from, real_t p_to, real_t p_time, real_t p_duration);
	void _apply(); // Alphas now; images whose fade-out ended are removed.
	void _layout();
	void _remove_picture(int p_index);
	void _fade_out_picture(int p_index, real_t p_seconds);

protected:
	// Launch: textures held so a Show Image never waits on the disk, and the boot step's state.
	Vector<Ref<Texture2D>> preloaded;
	bool booting = false;
	bool boot_used = false;

	void _notification(int p_what);

public:
	static bool is_screen_command(const String &p_cmd);
	// Starts a screen command and returns the seconds it takes. r_error is set when nothing could be shown.
	real_t run(const Dictionary &p_command, String &r_error);
	void update(real_t p_delta);
	void finish(); // Completes every running fade.
	void reset(); // No images and no fade.
	bool is_animating() const;
	// Loads every Show Image texture named by the events in p_events_dir and keeps them.
	void preload_images(const String &p_events_dir);
	// Between these, commands are the game's opening: a Screen Fade In starts from black. end_boot() is true
	// when any screen command ran.
	void begin_boot();
	bool end_boot();

	StudioScreenLayer();
};
