/**************************************************************************/
/*  studio_balloons.cpp                                                   */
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

#include "studio_balloons.h"

#include "editor/plugins/studio_scene3d_builder.h"

#include "core/io/resource_loader.h"
#include "editor/plugins/studio_database_page.h"
#include "scene/3d/node_3d.h"
#include "scene/3d/sprite_3d.h"

static constexpr real_t BALLOON_PIXEL_SIZE = real_t(0.01); // 100 px = 1 m, as character sprites.
static constexpr real_t DEFAULT_CHARACTER_HEIGHT = real_t(1.6);

static double _balloon_number(const Dictionary &p_dict, const String &p_key, double p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : p_default;
}

Dictionary StudioBalloons::find(const String &p_id) {
	return p_id.is_empty() ? Dictionary() : StudioDatabasePage::find_entry(StudioDatabasePage::REG_BALLOONS, "id", p_id);
}

real_t StudioBalloons::duration(const Dictionary &p_balloon) {
	return real_t(CLAMP(_balloon_number(p_balloon, "duration", 1.0), 0.05, 600.0));
}

Ref<Texture2D> StudioBalloons::texture(const Dictionary &p_balloon) {
	const String path = String(p_balloon.get("texture_path", String())).strip_edges();
	if (path.is_empty() || !ResourceLoader::exists(path, "Texture2D")) {
		return Ref<Texture2D>();
	}
	return ResourceLoader::load(path, "Texture2D");
}

Rect2 StudioBalloons::frame_region(const Dictionary &p_balloon, const Ref<Texture2D> &p_texture, real_t p_time) {
	if (p_texture.is_null()) {
		return Rect2();
	}
	const int columns = CLAMP(int(_balloon_number(p_balloon, "hframes", 1)), 1, 256);
	const int rows = CLAMP(int(_balloon_number(p_balloon, "vframes", 1)), 1, 256);
	const int count = CLAMP(int(_balloon_number(p_balloon, "frame_count", 1)), 1, columns * rows);
	int cell = 0;
	if (String(p_balloon.get("mode", "animated")) != "static") {
		cell = int(MAX(p_time, real_t(0)) * MAX(_balloon_number(p_balloon, "fps", 8.0), 0.1)) % count;
	}
	const Size2 frame(p_texture->get_width() / columns, p_texture->get_height() / rows);
	return Rect2(Vector2(cell % columns, cell / columns) * frame, frame);
}

Rect2 StudioBalloons::rect_2d(const Dictionary &p_balloon, const Rect2 &p_region, const Vector2 &p_head, real_t p_view_scale) {
	const Size2 size = p_region.size * real_t(MAX(_balloon_number(p_balloon, "scale", 1.0), 0.01)) * p_view_scale;
	const real_t lift = real_t(_balloon_number(p_balloon, "offset_y", 0.2)) * 100 * p_view_scale;
	return Rect2(p_head - Vector2(size.x * 0.5, size.y + lift), size);
}

Sprite3D *StudioBalloons::make_sprite(const Dictionary &p_balloon) {
	const Ref<Texture2D> sheet = texture(p_balloon);
	if (sheet.is_null()) {
		return nullptr;
	}
	Sprite3D *sprite = memnew(Sprite3D);
	sprite->set_name("Balloon");
	sprite->set_texture(sheet);
	sprite->set_region_enabled(true);
	sprite->set_region_rect(frame_region(p_balloon, sheet, 0));
	sprite->set_pixel_size(BALLOON_PIXEL_SIZE * real_t(MAX(_balloon_number(p_balloon, "scale", 1.0), 0.01)));
	sprite->set_billboard_mode(StandardMaterial3D::BILLBOARD_ENABLED);
	sprite->set_texture_filter(StandardMaterial3D::TEXTURE_FILTER_NEAREST);
	sprite->set_draw_flag(SpriteBase3D::FLAG_SHADED, false);
	sprite->set_draw_flag(SpriteBase3D::FLAG_DISABLE_DEPTH_TEST, true); // Never hidden by walls or props.
	sprite->set_render_priority(10);
	sprite->set_layer_mask(StudioScene3D::SPRITE_LAYER);
	return sprite;
}

void StudioBalloons::update_sprite(Sprite3D *p_sprite, const Dictionary &p_balloon, real_t p_time, const Vector3 &p_head) {
	if (!p_sprite) {
		return;
	}
	const Rect2 region = frame_region(p_balloon, p_sprite->get_texture(), p_time);
	p_sprite->set_region_rect(region);
	const real_t lift = real_t(_balloon_number(p_balloon, "offset_y", 0.2));
	p_sprite->set_position(p_head + Vector3(0, lift + region.size.y * p_sprite->get_pixel_size() * 0.5, 0));
}

real_t StudioBalloons::character_height(const Node3D *p_character) {
	const Sprite3D *sprite = p_character ? Object::cast_to<Sprite3D>(p_character->get_node_or_null(NodePath("Sprite"))) : nullptr;
	if (!sprite || sprite->get_texture().is_null()) {
		return DEFAULT_CHARACTER_HEIGHT;
	}
	real_t pixels = sprite->is_region_enabled() ? sprite->get_region_rect().size.y : real_t(sprite->get_texture()->get_height());
	pixels -= real_t(sprite->get_meta("studio_ground_offset_px", 0.0));
	return pixels * sprite->get_pixel_size() * p_character->get_scale().y;
}
