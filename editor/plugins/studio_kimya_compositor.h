/**************************************************************************/
/*  studio_kimya_compositor.h                                             */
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

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "editor/plugins/studio_kimya_graph.h"
#include "editor/plugins/studio_kimya_video.h"
#include "scene/main/node.h"

class Camera3D;
class ColorRect;
class DirectionalLight3D;
class Environment;
class Image;
class Shader;
class ShaderMaterial;
class SubViewport;
class Texture2D;
class WorldEnvironment;

// The timeline's picture: every visible clip drawn bottom up through its Transform and Cropping into one hidden
// viewport. The Timeline preview and Deliver use the same class, so what is seen is what is rendered.
class StudioKimyaCompositor : public Node {
	GDCLASS(StudioKimyaCompositor, Node);

	// One stacking level. Its shot viewport is made when a shot clip first needs it.
	struct Slot {
		ColorRect *rect = nullptr;
		Ref<ShaderMaterial> material;
		SubViewport *view = nullptr;
		Camera3D *camera = nullptr;
		WorldEnvironment *environment = nullptr;
		DirectionalLight3D *sun = nullptr;
		StudioKimyaGraph::Build live;
		Dictionary shot;
		String path; // The shot that is built.
		String problem;
		bool shot_shown = false;
	};
	struct Video {
		StudioKimyaVideoDecoder decoder;
		String path;
	};

	SubViewport *canvas = nullptr;
	LocalVector<Slot *> slots;
	HashMap<String, Video> videos; // By clip ID: two clips of a file may show different frames.
	HashMap<String, Ref<Texture2D>> images;
	HashMap<String, Dictionary> shots;
	Ref<Shader> shader;
	Ref<Environment> default_environment;
	Size2i output_size = Size2i(1920, 1080);
	bool live = false;

	Slot *_slot(int p_index);
	void _make_shot_view(Slot *p_slot);
	void _clear_shot(Slot *p_slot);
	bool _show_shot(Slot *p_slot, const String &p_path, double p_time, double p_fps);
	Ref<Texture2D> _image(const String &p_path);
	// Sets the slot's shader for this picture; false when nothing of it can show.
	bool _place(Slot *p_slot, const Ref<Texture2D> &p_texture, const Size2 &p_source, const Dictionary &p_clip, double p_source_time);
	bool _add_clip(int p_slot, const Dictionary &p_clip, double p_source_time, double p_fps, String &r_problem);
	void _finish_layers(int p_used);

public:
	// The project's output size, and the longest side to draw at (0: full size).
	void set_output(const Size2i &p_size, int p_max_side = 0);
	// Both return false, with the first reason, when a layer can't be shown; the others still are.
	bool show_timeline(const Dictionary &p_data, double p_time, double p_fps, String &r_problem);
	bool show_shot(const String &p_path, double p_time, double p_fps, String &r_problem);
	void set_live(bool p_live); // The preview draws every frame.
	void render_once(); // Deliver: one frame, read with get_image() on the next one.
	Ref<Texture2D> get_texture() const;
	Ref<Image> get_image() const;
	void rebuild(); // Shots are built again (a video converted), keeping what was read.
	void forget(); // Drops everything read from disk.

	StudioKimyaCompositor();
	~StudioKimyaCompositor();
};
