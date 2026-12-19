/**************************************************************************/
/*  studio_kimya_compositor.cpp                                           */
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

#include "studio_kimya_compositor.h"

#include "core/config/project_settings.h"
#include "core/io/image.h"
#include "core/math/basis.h"
#include "core/math/math_funcs.h"
#include "editor/plugins/studio_kimya_timeline.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/3d/world_environment.h"
#include "scene/gui/color_rect.h"
#include "scene/main/viewport.h"
#include "scene/resources/environment.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"

// Each output pixel is traced back to a source pixel through the inverse of the clip's homography.
static const char *LAYER_SHADER = R"(
shader_type canvas_item;

uniform sampler2D source : filter_linear, repeat_disable;
uniform vec2 output_size;
uniform vec2 fitted;
uniform vec2 source_size;
uniform vec3 inv_x;
uniform vec3 inv_y;
uniform vec3 inv_w;
uniform vec2 anchor;
uniform vec2 offset;
uniform vec4 crop; // Left, right, top, bottom, in source pixels.
uniform float softness;
uniform bool retain;
uniform bool flip_h;
uniform bool flip_v;

void fragment() {
	vec2 pixel = UV * output_size - output_size * 0.5;
	vec3 screen = vec3(pixel - offset, 1.0);
	vec3 traced = vec3(dot(inv_x, screen), dot(inv_y, screen), dot(inv_w, screen));
	if (traced.z <= 0.0) {
		discard;
	}
	vec2 uv = (traced.xy / traced.z + anchor) / fitted + 0.5;
	if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) {
		discard;
	}
	vec2 window = (retain ? pixel / fitted + 0.5 : uv) * source_size;
	float inside = min(min(window.x - crop.x, source_size.x - crop.y - window.x), min(window.y - crop.z, source_size.y - crop.w - window.y));
	float keep = softness > 0.0 ? clamp(inside / softness, 0.0, 1.0) : step(0.0, inside);
	vec4 color = texture(source, vec2(flip_h ? 1.0 - uv.x : uv.x, flip_v ? 1.0 - uv.y : uv.y));
	COLOR = vec4(color.rgb, color.a * keep);
}
)";

StudioKimyaCompositor::StudioKimyaCompositor() {
	shader.instantiate();
	shader->set_code(LAYER_SHADER);
	default_environment.instantiate();
	default_environment->set_background(Environment::BG_COLOR);
	default_environment->set_bg_color(Color(0.18, 0.2, 0.24));
	default_environment->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	default_environment->set_ambient_light_color(Color(0.65, 0.67, 0.72));
	default_environment->set_ambient_light_energy(0.6);

	canvas = memnew(SubViewport);
	canvas->set_disable_3d(true);
	canvas->set_update_mode(SubViewport::UPDATE_DISABLED);
	canvas->set_size(output_size);
	add_child(canvas);
	ColorRect *black = memnew(ColorRect);
	black->set_color(Color(0, 0, 0));
	black->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	canvas->add_child(black);
}

StudioKimyaCompositor::~StudioKimyaCompositor() {
	for (Slot *slot : slots) {
		memdelete(slot); // Its nodes are children of the canvas and go with it.
	}
}

void StudioKimyaCompositor::set_output(const Size2i &p_size, int p_max_side) {
	output_size = p_size.max(Size2i(2, 2));
	Size2i drawn = output_size;
	const int longest = MAX(drawn.x, drawn.y);
	if (p_max_side > 0 && longest > p_max_side) {
		drawn = (Size2(drawn) * (double(p_max_side) / longest)).round();
	}
	canvas->set_size(drawn);
	for (Slot *slot : slots) {
		if (slot->view) {
			slot->view->set_size(drawn);
		}
	}
}

StudioKimyaCompositor::Slot *StudioKimyaCompositor::_slot(int p_index) {
	while (int(slots.size()) <= p_index) {
		Slot *slot = memnew(Slot);
		slot->material.instantiate();
		slot->material->set_shader(shader);
		slot->rect = memnew(ColorRect);
		slot->rect->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		slot->rect->set_material(slot->material);
		slot->rect->hide();
		canvas->add_child(slot->rect); // Later slots draw over earlier ones.
		slots.push_back(slot);
	}
	return slots[p_index];
}

void StudioKimyaCompositor::_make_shot_view(Slot *p_slot) {
	// A child of the canvas, so it is drawn before the canvas reads it.
	p_slot->view = memnew(SubViewport);
	p_slot->view->set_use_own_world_3d(true);
	p_slot->view->set_update_mode(SubViewport::UPDATE_DISABLED);
	p_slot->view->set_size(canvas->get_size());
	canvas->add_child(p_slot->view);
	p_slot->camera = memnew(Camera3D);
	p_slot->view->add_child(p_slot->camera);
	p_slot->environment = memnew(WorldEnvironment);
	p_slot->environment->set_environment(default_environment);
	p_slot->view->add_child(p_slot->environment);
	p_slot->sun = memnew(DirectionalLight3D);
	p_slot->sun->set_rotation_degrees(Vector3(-50, -30, 0));
	p_slot->sun->set_shadow(true);
	p_slot->view->add_child(p_slot->sun);
}

void StudioKimyaCompositor::_clear_shot(Slot *p_slot) {
	Node3D *root = p_slot->live.root;
	p_slot->live = StudioKimyaGraph::Build(); // Drop the pointers before the tree is freed.
	if (root) {
		if (root->get_parent()) {
			root->get_parent()->remove_child(root);
		}
		memdelete(root);
	}
	p_slot->path = String();
	p_slot->shot = Dictionary();
	p_slot->problem = String();
}

bool StudioKimyaCompositor::_show_shot(Slot *p_slot, const String &p_path, double p_time, double p_fps) {
	if (!p_slot->view) {
		_make_shot_view(p_slot);
	}
	if (p_slot->path != p_path) {
		_clear_shot(p_slot);
		p_slot->path = p_path;
		String error;
		if (!shots.has(p_path)) {
			shots[p_path] = StudioKimyaGraph::read_shot(p_path, error);
		}
		p_slot->shot = shots[p_path];
		if (p_slot->shot.is_empty()) {
			p_slot->problem = error.is_empty() ? vformat(TTR("%s can't be read."), p_path) : error;
			return false;
		}
		p_slot->live = StudioKimyaGraph::build(p_slot->shot);
		if (p_slot->live.root) {
			p_slot->view->add_child(p_slot->live.root);
			bool has_light = false;
			for (const KeyValue<String, Vector<Node3D *>> &E : p_slot->live.nodes) {
				has_light = has_light || String(StudioKimyaGraph::find_node(p_slot->shot, E.key).get("type", String())) == "light";
			}
			p_slot->sun->set_visible(!has_light);
			p_slot->environment->set_environment(p_slot->live.environment.is_valid() ? p_slot->live.environment : default_environment);
		}
	}
	if (!p_slot->live.root) {
		if (p_slot->problem.is_empty()) {
			p_slot->problem = vformat(TTR("%s has no Render node."), p_path);
		}
		return false;
	}
	if (!p_slot->live.camera || !p_slot->live.camera->is_inside_tree()) {
		p_slot->problem = vformat(TTR("%s has no Camera wired to Render."), p_path);
		return false;
	}
	StudioKimyaGraph::apply(p_slot->shot, p_slot->live, p_time, p_fps);
	// The camera holder's pose, without any scale.
	Transform3D view = p_slot->live.camera->get_parent_node_3d()->get_global_transform();
	view.basis.orthonormalize();
	p_slot->camera->set_transform(view);
	p_slot->camera->set_fov(p_slot->live.camera->get_fov());
	p_slot->camera->make_current();
	return true;
}

Ref<Texture2D> StudioKimyaCompositor::_image(const String &p_path) {
	if (!images.has(p_path)) {
		Ref<Texture2D> texture;
		const Ref<Image> image = Image::load_from_file(ProjectSettings::get_singleton()->globalize_path(p_path));
		if (image.is_valid() && !image->is_empty()) {
			texture = ImageTexture::create_from_image(image);
		}
		images[p_path] = texture;
	}
	return images[p_path];
}

bool StudioKimyaCompositor::_place(Slot *p_slot, const Ref<Texture2D> &p_texture, const Size2 &p_source, const Dictionary &p_clip, double p_source_time) {
	if (p_texture.is_null() || p_source.x < 1 || p_source.y < 1) {
		return false;
	}
	const Size2 out = output_size;
	const Size2 fitted = p_source * MIN(out.x / p_source.x, out.y / p_source.y);
	const bool transform_on = StudioKimyaSequence::section_on(p_clip, "transform");
	const bool crop_on = StudioKimyaSequence::section_on(p_clip, "crop");
	const auto value = [&](const char *p_name) {
		const StudioKimyaSequence::ClipParam *param = StudioKimyaSequence::clip_param(p_name);
		const bool on = String(param->section) == "crop" ? crop_on : transform_on;
		return on ? StudioKimyaSequence::param_value(p_clip, p_name, p_source_time) : param->def;
	};
	const Dictionary transform = p_clip.get("transform", Dictionary());
	const Dictionary crop = p_clip.get("crop", Dictionary());

	// Screen space has y down and z away; Position, Anchor and Rotation read with y up, as in Resolve.
	const Vector2 position(value("pos_x"), -value("pos_y"));
	const Vector2 anchor(value("anchor_x"), -value("anchor_y"));
	const Basis turn = Basis(Vector3(0, 0, 1), real_t(-Math::deg_to_rad(value("rotation")))) *
			Basis(Vector3(0, 1, 0), real_t(value("yaw"))) * Basis(Vector3(1, 0, 0), real_t(value("pitch")));
	const Vector3 right = turn.xform(Vector3(1, 0, 0)) * real_t(value("zoom_x"));
	const Vector3 down = turn.xform(Vector3(0, 1, 0)) * real_t(value("zoom_y"));
	const real_t distance = MAX(out.x, out.y); // The camera's, for Pitch and Yaw.
	const Basis forward(right.x, down.x, 0, right.y, down.y, 0, right.z / distance, down.z / distance, 1);
	if (Math::abs(forward.determinant()) < 1e-8) {
		return false; // Zoomed to nothing.
	}
	const Basis inverse = forward.inverse();

	const Vector4 sides(value("crop_left"), value("crop_right"), value("crop_top"), value("crop_bottom"));
	const double softness = value("softness");
	const bool cropped = sides != Vector4() || softness > 0.0;

	const Ref<ShaderMaterial> &material = p_slot->material;
	material->set_shader_parameter("source", p_texture);
	material->set_shader_parameter("output_size", out);
	material->set_shader_parameter("fitted", fitted);
	material->set_shader_parameter("source_size", p_source);
	material->set_shader_parameter("inv_x", inverse[0]);
	material->set_shader_parameter("inv_y", inverse[1]);
	material->set_shader_parameter("inv_w", inverse[2]);
	material->set_shader_parameter("anchor", anchor);
	material->set_shader_parameter("offset", anchor + position);
	material->set_shader_parameter("crop", sides);
	material->set_shader_parameter("softness", softness);
	material->set_shader_parameter("retain", cropped && crop_on && bool(crop.get("retain", false)));
	material->set_shader_parameter("flip_h", transform_on && bool(transform.get("flip_h", false)));
	material->set_shader_parameter("flip_v", transform_on && bool(transform.get("flip_v", false)));
	return true;
}

bool StudioKimyaCompositor::_add_clip(int p_slot, const Dictionary &p_clip, double p_source_time, double p_fps, String &r_problem) {
	Slot *slot = _slot(p_slot);
	const String kind = p_clip.get("kind", "shot");
	const String path = p_clip.get("path", String());
	Ref<Texture2D> texture;
	Size2 size;
	String problem;
	if (kind == "shot") {
		if (_show_shot(slot, path, p_source_time, p_fps)) {
			slot->shot_shown = true;
			texture = slot->view->get_texture();
			size = output_size;
		} else {
			problem = slot->problem;
		}
	} else if (kind == "image") {
		texture = _image(path);
		if (texture.is_valid()) {
			size = texture->get_size();
		} else {
			problem = vformat(TTR("%s can't be read."), path);
		}
	} else if (kind == "video") {
		const String ogv = StudioKimyaVideo::resolve(path, problem);
		if (!ogv.is_empty()) {
			Video &video = videos[p_clip.get("id", String())];
			if (video.path != ogv) {
				video.path = ogv;
				video.decoder.close();
				video.decoder.open(ogv);
			}
			if (video.decoder.is_open()) {
				video.decoder.show_time(p_source_time);
				texture = video.decoder.get_texture();
				size = video.decoder.get_size();
				if (texture.is_valid() && (size.x < 1 || size.y < 1)) {
					size = texture->get_size();
				}
			} else {
				problem = vformat(TTR("%s can't be played."), path);
			}
		}
	}
	if (!problem.is_empty() && r_problem.is_empty()) {
		r_problem = problem;
	}
	slot->rect->set_visible(_place(slot, texture, size, p_clip, p_source_time));
	return problem.is_empty();
}

void StudioKimyaCompositor::_finish_layers(int p_used) {
	for (int i = 0; i < int(slots.size()); i++) {
		Slot *slot = slots[i];
		if (i >= p_used) {
			slot->rect->hide();
		}
		if (slot->view) {
			slot->view->set_update_mode(live && slot->shot_shown ? SubViewport::UPDATE_ALWAYS : SubViewport::UPDATE_DISABLED);
		}
	}
}

bool StudioKimyaCompositor::show_timeline(const Dictionary &p_data, double p_time, double p_fps, String &r_problem) {
	r_problem = String();
	const Vector<StudioKimyaSequence::Layer> layers = StudioKimyaSequence::layers_at(p_data, p_time);
	const Array clips = p_data.get("clips", Array());
	for (Slot *slot : slots) {
		slot->shot_shown = false;
	}
	bool ok = true;
	for (int i = 0; i < layers.size(); i++) {
		ok = _add_clip(i, clips[layers[i].clip], layers[i].source_time, p_fps, r_problem) && ok;
	}
	_finish_layers(layers.size());
	return ok;
}

bool StudioKimyaCompositor::show_shot(const String &p_path, double p_time, double p_fps, String &r_problem) {
	r_problem = String();
	for (Slot *slot : slots) {
		slot->shot_shown = false;
	}
	Dictionary clip;
	clip["kind"] = "shot";
	clip["path"] = p_path;
	const bool ok = _add_clip(0, clip, p_time, p_fps, r_problem);
	_finish_layers(1);
	return ok;
}

void StudioKimyaCompositor::set_live(bool p_live) {
	live = p_live;
	canvas->set_update_mode(live ? SubViewport::UPDATE_ALWAYS : SubViewport::UPDATE_DISABLED);
	for (Slot *slot : slots) {
		if (slot->view) {
			slot->view->set_update_mode(live && slot->shot_shown ? SubViewport::UPDATE_ALWAYS : SubViewport::UPDATE_DISABLED);
		}
	}
}

void StudioKimyaCompositor::render_once() {
	for (Slot *slot : slots) {
		if (slot->view && slot->shot_shown) {
			slot->view->set_update_mode(SubViewport::UPDATE_ONCE);
		}
	}
	canvas->set_update_mode(SubViewport::UPDATE_ONCE);
}

Ref<Texture2D> StudioKimyaCompositor::get_texture() const {
	return canvas->get_texture();
}

Ref<Image> StudioKimyaCompositor::get_image() const {
	return canvas->get_texture()->get_image();
}

void StudioKimyaCompositor::rebuild() {
	for (Slot *slot : slots) {
		_clear_shot(slot);
		slot->shot_shown = false;
	}
	videos.clear();
}

void StudioKimyaCompositor::forget() {
	rebuild();
	shots.clear();
	images.clear();
}
