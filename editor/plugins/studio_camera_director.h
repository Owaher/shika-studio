/**************************************************************************/
/*  studio_camera_director.h                                              */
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

#include "core/math/transform_3d.h"
#include "core/math/vector3.h"
#include "core/string/ustring.h"
#include "core/variant/dictionary.h"

// The 3D camera director (Milestone 3, see STUDIO_SPEC.md, "3D camera commands"): Camera Move (Cut and
// Smooth Slide) and Camera Follow, shared by the Events previewer and the Play tab. The game's
// runtime/core/camera_director_3d.gd is a line-for-line port, so both move the camera the same way.
// Plain data, no nodes: the owner applies get_shot() to its camera each frame.
class StudioCameraDirector {
public:
	enum Ease {
		EASE_LINEAR,
		EASE_IN,
		EASE_OUT,
		EASE_IN_OUT,
	};

	struct Shot {
		Vector3 position;
		Vector3 rotation_deg;
		real_t fov = 30.0;

		Transform3D get_transform() const;
	};

private:
	Shot current;
	Shot slide_from;
	Shot slide_to;
	real_t slide_time = 0.0;
	real_t slide_duration = 0.0;
	Ease slide_ease = EASE_LINEAR;
	bool sliding = false;

	bool following = false;
	String follow_target;
	Vector3 follow_offset;
	real_t follow_smoothing = 0.0;

	// Optical zoom (camera_zoom_3d, Camera Zoom in 3D): blends the fov only, alongside a follow.
	bool zooming = false;
	real_t zoom_from = 30.0;
	real_t zoom_target = 30.0;
	real_t zoom_time = 0.0;
	real_t zoom_duration = 0.0;
	Ease zoom_ease = EASE_LINEAR;

	// Camera Move with Follow Player After Move: follow starts when the slide ends, at the offset then.
	bool follow_after_slide = false;
	String follow_after_target;
	real_t follow_after_smoothing = 0.0;

public:
	// "linear", "in", "out", "in_out" (anything else is linear).
	static Ease ease_from_string(const String &p_ease);
	// p_t in 0..1: linear t; in t^2; out 1-(1-t)^2; in_out 2t^2 below 0.5, else 1-(-2t+2)^2/2.
	static real_t apply_ease(Ease p_ease, real_t p_t);
	// Position and fov blend linearly; the rotation slerps, so it never flips through gimbal lock.
	static Shot interpolate(const Shot &p_from, const Shot &p_to, real_t p_weight);
	// A shot from a dictionary with position, rotation_deg and fov; missing keys come from p_fallback.
	static Shot shot_from_dict(const Dictionary &p_item, const Shot &p_fallback);
	static Dictionary shot_to_dict(const Shot &p_shot);
	static Shot scene_camera_shot(const Dictionary &p_scene);
	// Phase 2: the marker_id that means the active scene's own camera shot ("Base Camera").
	static constexpr const char *BASE_MARKER = "__base__";
	// The shot camera_move aims at: the scene's Camera Angle Marker when marker_id is set and found, else
	// the command's own position, rotation_deg and fov. r_error says why a set marker wasn't used.
	static Shot resolve_move(const Dictionary &p_scene, const Dictionary &p_command, const Shot &p_current, String &r_error);

	// Jumps to p_shot and stops any slide, zoom and follow.
	void cut(const Shot &p_shot);
	// Slides from the current shot (even mid-slide) to p_to; stops following and zooming. A duration of 0 cuts.
	void slide(const Shot &p_to, real_t p_duration, Ease p_ease);
	// Following keeps the rotation and fov and moves the camera to the target's position + p_offset.
	// p_smoothing is a catch-up rate per second (0 snaps). Turning it on stops a slide (a zoom keeps going).
	void set_follow(bool p_enabled, const String &p_target, const Vector3 &p_offset, real_t p_smoothing);
	// After the running slide (or straight away when there is none), follow p_target at the offset the
	// camera has from it then. Call after slide() / cut().
	void follow_after_move(const String &p_target, real_t p_smoothing);
	// Optical zoom: blends only the fov to p_fov (position, rotation and any follow are untouched).
	void zoom_to(real_t p_fov, real_t p_duration, Ease p_ease);
	// Advances a slide (or the follow toward p_target_position, ignored when not following) and a zoom.
	void update(real_t p_delta, const Vector3 &p_target_position);
	// Jumps a running slide and zoom to their end (Step in the previewer, saving mid-move).
	void finish();

	bool is_sliding() const { return sliding; }
	bool is_zooming() const { return zooming; }
	// A slide or a zoom is running (what a camera command's Wait Until Done waits for).
	bool is_moving() const { return sliding || zooming; }
	bool is_following() const { return following; }
	const String &get_follow_target() const { return follow_target; }
	const Vector3 &get_follow_offset() const { return follow_offset; }
	// Following, or about to follow after a move: pass this target's position to update().
	bool is_tracking() const { return following || follow_after_slide; }
	const String &get_tracked_target() const { return follow_after_slide ? follow_after_target : follow_target; }
	real_t get_follow_smoothing() const { return follow_smoothing; }
	const Shot &get_shot() const { return current; }
	// Where the camera will be when the slide and zoom end (the current shot otherwise).
	Shot get_target_shot() const;

	// For saves: the target shot and the follow settings.
	Dictionary snapshot() const;
	void restore(const Dictionary &p_snapshot);
};
