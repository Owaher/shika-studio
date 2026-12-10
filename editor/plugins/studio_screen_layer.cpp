/**************************************************************************/
/*  studio_screen_layer.cpp                                               */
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

#include "studio_screen_layer.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/texture_rect.h"

static constexpr real_t SCREEN_FPS = 60.0; // Event "frames".
static const Size2 DESIGN_VIEW = Size2(1920, 1080);
static constexpr int MAX_SLOT = 99;

static double _screen_number(const Dictionary &p_dict, const String &p_key, double p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : p_default;
}

// The overlay color of a fade "style". Only "black" so far.
static Color _style_color(const String &) {
	return Color(0, 0, 0);
}

bool StudioScreenLayer::is_screen_command(const String &p_cmd) {
	return p_cmd == "screen_fade_out" || p_cmd == "screen_fade_in" || p_cmd == "show_image" || p_cmd == "hide_image";
}

real_t StudioScreenLayer::_blend(real_t p_from, real_t p_to, real_t p_time, real_t p_duration) {
	return p_duration <= 0 ? p_to : Math::lerp(p_from, p_to, CLAMP(p_time / p_duration, real_t(0), real_t(1)));
}

void StudioScreenLayer::_remove_picture(int p_index) {
	TextureRect *rect = pictures[p_index].rect;
	pictures.remove_at(p_index);
	remove_child(rect);
	rect->queue_free();
}

void StudioScreenLayer::_fade_out_picture(int p_index, real_t p_seconds) {
	Picture &picture = pictures.write[p_index];
	picture.from = _blend(picture.from, picture.to, picture.time, picture.duration);
	picture.to = 0;
	picture.time = 0;
	picture.duration = p_seconds;
}

static Ref<Texture2D> _screen_texture(const String &p_path) {
	Ref<Texture2D> texture;
	if (!p_path.is_empty() && ResourceLoader::exists(p_path, "Texture2D")) {
		texture = ResourceLoader::load(p_path, "Texture2D");
	}
	return texture;
}

void StudioScreenLayer::preload_images(const String &p_events_dir) {
	preloaded.clear();
	if (!DirAccess::dir_exists_absolute(p_events_dir)) {
		return;
	}
	const PackedStringArray files = DirAccess::get_files_at(p_events_dir);
	for (const String &file : files) {
		if (file.get_extension().to_lower() != "json") {
			continue;
		}
		const Variant data = JSON::parse_string(FileAccess::get_file_as_string(p_events_dir.path_join(file)));
		if (data.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Variant commands = Dictionary(data).get("commands", Variant());
		if (commands.get_type() != Variant::ARRAY) {
			continue;
		}
		const Array list = commands;
		for (int i = 0; i < list.size(); i++) {
			if (list[i].get_type() != Variant::DICTIONARY || String(Dictionary(list[i]).get("cmd", String())) != "show_image") {
				continue;
			}
			const Ref<Texture2D> texture = _screen_texture(String(Dictionary(list[i]).get("path", String())).strip_edges());
			if (texture.is_valid() && !preloaded.has(texture)) {
				preloaded.push_back(texture);
			}
		}
	}
}

void StudioScreenLayer::begin_boot() {
	booting = true;
	boot_used = false;
}

bool StudioScreenLayer::end_boot() {
	booting = false;
	return boot_used;
}

real_t StudioScreenLayer::run(const Dictionary &p_command, String &r_error) {
	r_error = String();
	const String cmd = p_command.get("cmd", String());
	if (booting) {
		boot_used = true;
		// A fade in that opens the game has nothing to fade from yet: it starts from black.
		if (cmd == "screen_fade_in" && fade_from == 0 && fade_to == 0 && fade_duration == 0) {
			fade_from = fade_to = 1;
			fade_rect->set_color(Color(_style_color(p_command.get("style", "black")), 1));
		}
	}
	const bool image_command = cmd == "show_image" || cmd == "hide_image";
	const real_t seconds = real_t(MAX(_screen_number(p_command, "frames", image_command ? 15 : 30), 0.0)) / SCREEN_FPS;
	const int slot = CLAMP(int(_screen_number(p_command, "slot", 1)), 1, MAX_SLOT);

	if (cmd == "screen_fade_out" || cmd == "screen_fade_in") {
		fade_from = _blend(fade_from, fade_to, fade_time, fade_duration);
		fade_to = cmd == "screen_fade_out" ? real_t(1) : real_t(0);
		fade_time = 0;
		fade_duration = seconds;
		if (cmd == "screen_fade_out") {
			fade_rect->set_color(Color(_style_color(p_command.get("style", "black")), fade_rect->get_color().a));
		}
	} else if (cmd == "show_image") {
		const String path = String(p_command.get("path", String())).strip_edges();
		const Ref<Texture2D> texture = _screen_texture(path);
		if (texture.is_null()) {
			r_error = vformat(TTR("Show Image: can't load \"%s\"."), path);
			return 0;
		}
		for (int i = pictures.size() - 1; i >= 0; i--) {
			if (pictures[i].slot == slot) {
				_remove_picture(i); // The new image replaces the slot.
			}
		}
		Picture picture;
		picture.slot = slot;
		picture.layout = p_command.get("layout", "centered");
		const Variant offset = p_command.get("offset", Variant());
		if (offset.get_type() == Variant::ARRAY && Array(offset).size() >= 2) {
			picture.offset = Vector2(double(Array(offset)[0]), double(Array(offset)[1]));
		}
		picture.scale = real_t(MAX(_screen_number(p_command, "scale", 1.0), 0.01));
		picture.duration = seconds;
		picture.rect = memnew(TextureRect);
		picture.rect->set_texture(texture);
		picture.rect->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
		picture.rect->set_stretch_mode(TextureRect::STRETCH_SCALE);
		picture.rect->set_mouse_filter(MOUSE_FILTER_IGNORE);
		int at = 0;
		while (at < pictures.size() && pictures[at].slot < slot) {
			at++;
		}
		add_child(picture.rect);
		move_child(picture.rect, at);
		pictures.insert(at, picture);
		_layout();
	} else if (cmd == "hide_image") {
		const bool all = p_command.get("all", false).booleanize();
		bool found = false;
		for (int i = 0; i < pictures.size(); i++) {
			if (all || pictures[i].slot == slot) {
				_fade_out_picture(i, seconds);
				found = true;
			}
		}
		if (!found) {
			_apply();
			return 0; // Nothing showing there: nothing to wait for.
		}
	}
	_apply();
	return seconds;
}

void StudioScreenLayer::_apply() {
	fade_rect->set_color(Color(fade_rect->get_color(), _blend(fade_from, fade_to, fade_time, fade_duration)));
	fade_rect->set_visible(fade_rect->get_color().a > 0);
	for (int i = pictures.size() - 1; i >= 0; i--) {
		const Picture &picture = pictures[i];
		if (picture.to <= 0 && picture.time >= picture.duration) {
			_remove_picture(i);
			continue;
		}
		picture.rect->set_modulate(Color(1, 1, 1, _blend(picture.from, picture.to, picture.time, picture.duration)));
	}
}

// Positions are in the 1920x1080 design view, fitted into this control.
void StudioScreenLayer::_layout() {
	const Size2 view = get_size();
	const real_t unit = MIN(view.x / DESIGN_VIEW.x, view.y / DESIGN_VIEW.y);
	for (const Picture &picture : pictures) {
		const Ref<Texture2D> texture = picture.rect->get_texture();
		Size2 size = texture->get_size();
		Vector2 centre = view * 0.5;
		if (picture.layout == "fit") {
			size *= MIN(view.x / MAX(size.x, real_t(1)), view.y / MAX(size.y, real_t(1)));
		} else if (picture.layout == "custom") {
			size *= picture.scale * unit;
			centre += picture.offset * unit;
		} else {
			size *= unit;
		}
		picture.rect->set_position(centre - size * 0.5);
		picture.rect->set_size(size);
	}
}

void StudioScreenLayer::update(real_t p_delta) {
	if (!is_animating()) {
		return;
	}
	fade_time = MIN(fade_time + p_delta, fade_duration);
	for (int i = 0; i < pictures.size(); i++) {
		pictures.write[i].time = MIN(pictures[i].time + p_delta, pictures[i].duration);
	}
	_apply();
}

void StudioScreenLayer::finish() {
	fade_time = fade_duration;
	for (int i = 0; i < pictures.size(); i++) {
		pictures.write[i].time = pictures[i].duration;
	}
	_apply();
}

void StudioScreenLayer::reset() {
	for (int i = pictures.size() - 1; i >= 0; i--) {
		_remove_picture(i);
	}
	fade_from = fade_to = fade_time = fade_duration = 0;
	_apply();
}

bool StudioScreenLayer::is_animating() const {
	if (fade_time < fade_duration) {
		return true;
	}
	for (const Picture &picture : pictures) {
		if (picture.time < picture.duration) {
			return true;
		}
	}
	return false;
}

void StudioScreenLayer::_notification(int p_what) {
	if (p_what == NOTIFICATION_RESIZED) {
		_layout();
	}
}

StudioScreenLayer::StudioScreenLayer() {
	set_mouse_filter(MOUSE_FILTER_IGNORE);
	set_clip_contents(true);
	fade_rect = memnew(ColorRect);
	fade_rect->set_color(Color(0, 0, 0, 0));
	fade_rect->set_mouse_filter(MOUSE_FILTER_IGNORE);
	add_child(fade_rect);
	fade_rect->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	fade_rect->hide();
}
