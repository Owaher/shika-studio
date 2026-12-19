/**************************************************************************/
/*  studio_sprite_outline.cpp                                               */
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

#include "studio_sprite_outline.h"

#include "scene/resources/shader.h"
#include "scene/resources/texture.h"

static const char *OUTLINE_SHADER = R"(shader_type spatial;
render_mode unshaded, cull_disabled, shadows_disabled;

uniform sampler2D sprite_texture : filter_nearest, repeat_disable;
uniform vec4 frame_uv = vec4(0.0, 0.0, 1.0, 1.0); // The current frame: min.xy, max.xy.
uniform vec4 outline_color : source_color = vec4(1.0);
uniform float threshold = 0.5;
uniform float fade = 1.0;
uniform int billboard = 0; // BaseMaterial3D.BillboardMode: 1 enabled, 2 fixed Y.
uniform bool two_sided = true;

void vertex() {
	mat4 keep_scale = mat4(vec4(length(MODEL_MATRIX[0].xyz), 0.0, 0.0, 0.0), vec4(0.0, length(MODEL_MATRIX[1].xyz), 0.0, 0.0),
			vec4(0.0, 0.0, length(MODEL_MATRIX[2].xyz), 0.0), vec4(0.0, 0.0, 0.0, 1.0));
	if (billboard == 1) {
		MODELVIEW_MATRIX = VIEW_MATRIX * mat4(MAIN_CAM_INV_VIEW_MATRIX[0], MAIN_CAM_INV_VIEW_MATRIX[1], MAIN_CAM_INV_VIEW_MATRIX[2], MODEL_MATRIX[3]) * keep_scale;
	} else if (billboard == 2) {
		MODELVIEW_MATRIX = VIEW_MATRIX * mat4(vec4(normalize(cross(vec3(0.0, 1.0, 0.0), MAIN_CAM_INV_VIEW_MATRIX[2].xyz)), 0.0), vec4(0.0, 1.0, 0.0, 0.0),
				vec4(normalize(cross(MAIN_CAM_INV_VIEW_MATRIX[0].xyz, vec3(0.0, 1.0, 0.0))), 0.0), MODEL_MATRIX[3]) * keep_scale;
	}
}

float opaque_at(vec2 texel, vec2 size) {
	return step(threshold, textureLod(sprite_texture, texel / size, 0.0).a);
}

void fragment() {
	if (!two_sided && !FRONT_FACING) {
		discard;
	}
	vec2 size = vec2(textureSize(sprite_texture, 0));
	vec2 low = floor(frame_uv.xy * size + 0.01) + 0.5;
	vec2 high = floor(frame_uv.zw * size + 0.01) - 0.5;
	vec2 texel = clamp(floor(UV * size) + 0.5, low, high);
	if (opaque_at(texel, size) > 0.5) {
		discard;
	}
	float near = opaque_at(clamp(texel + vec2(1.0, 0.0), low, high), size) + opaque_at(clamp(texel - vec2(1.0, 0.0), low, high), size)
			+ opaque_at(clamp(texel + vec2(0.0, 1.0), low, high), size) + opaque_at(clamp(texel - vec2(0.0, 1.0), low, high), size);
	if (near < 0.5) {
		discard;
	}
	ALBEDO = outline_color.rgb;
	ALPHA = outline_color.a * fade;
}
)";

// One Shader for every outline, freed with its last user.
static Ref<Shader> _outline_shader() {
	static ObjectID cached;
	Ref<Shader> shader = Ref<Shader>(ObjectDB::get_instance<Shader>(cached));
	if (shader.is_null()) {
		shader.instantiate();
		shader->set_code(OUTLINE_SHADER);
		cached = shader->get_instance_id();
	}
	return shader;
}

void StudioSpriteOutline::_sync() {
	Sprite3D *sprite = Object::cast_to<Sprite3D>(get_parent());
	if (!sprite) {
		return;
	}
	const bool shown = sprite->get_texture().is_valid() && (mode == "always" || (mode == "hover" && hovered) || (mode == "interact" && in_reach));
	if (!shown) {
		if (sprite->get_material_overlay() == material) {
			sprite->set_material_overlay(Ref<Material>());
		}
		return;
	}
	const Ref<Texture2D> texture = sprite->get_texture();
	const Size2 size = texture->get_size();
	const Rect2 base = sprite->is_region_enabled() ? sprite->get_region_rect() : Rect2(Point2(), size);
	const Size2 cell = base.size / Size2(sprite->get_hframes(), sprite->get_vframes());
	const Point2 corner = base.position + Point2(sprite->get_frame() % sprite->get_hframes(), sprite->get_frame() / sprite->get_hframes()) * cell;
	material->set_shader_parameter("sprite_texture", texture);
	material->set_shader_parameter("frame_uv", Vector4(corner.x / size.x, corner.y / size.y, (corner.x + cell.x) / size.x, (corner.y + cell.y) / size.y));
	material->set_shader_parameter("outline_color", color);
	material->set_shader_parameter("threshold", sprite->get_alpha_scissor_threshold());
	material->set_shader_parameter("fade", sprite->get_modulate().a);
	material->set_shader_parameter("billboard", int(sprite->get_billboard_mode()));
	material->set_shader_parameter("two_sided", sprite->get_draw_flag(SpriteBase3D::FLAG_DOUBLE_SIDED));
	if (sprite->get_material_overlay() != material) {
		sprite->set_material_overlay(material);
	}
}

void StudioSpriteOutline::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE || p_what == NOTIFICATION_INTERNAL_PROCESS) {
		_sync();
	}
}

void StudioSpriteOutline::apply(Sprite3D *p_sprite, const String &p_mode, const Color &p_color) {
	ERR_FAIL_NULL(p_sprite);
	StudioSpriteOutline *outline = Object::cast_to<StudioSpriteOutline>(p_sprite->get_node_or_null(NodePath("Outline")));
	if (p_mode != "hover" && p_mode != "interact" && p_mode != "always") {
		if (outline) {
			p_sprite->set_material_overlay(Ref<Material>());
			p_sprite->remove_child(outline);
			memdelete(outline);
		}
		return;
	}
	if (!outline) {
		outline = memnew(StudioSpriteOutline);
		outline->set_name("Outline");
		p_sprite->add_child(outline);
	}
	outline->mode = p_mode;
	outline->color = p_color;
	outline->_sync();
}

void StudioSpriteOutline::set_state(Sprite3D *p_sprite, bool p_hovered, bool p_in_reach) {
	StudioSpriteOutline *outline = p_sprite ? Object::cast_to<StudioSpriteOutline>(p_sprite->get_node_or_null(NodePath("Outline"))) : nullptr;
	if (outline && (outline->hovered != p_hovered || outline->in_reach != p_in_reach)) {
		outline->hovered = p_hovered;
		outline->in_reach = p_in_reach;
		outline->_sync();
	}
}

StudioSpriteOutline::StudioSpriteOutline() {
	material.instantiate();
	material->set_shader(_outline_shader());
	set_process_internal(true);
}
