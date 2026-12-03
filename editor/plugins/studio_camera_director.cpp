/**************************************************************************/
/*  studio_camera_director.cpp                                            */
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

#include "studio_camera_director.h"

#include "core/math/basis.h"
#include "core/math/math_funcs.h"
#include "core/math/quaternion.h"
#include "core/variant/array.h"
#include "editor/plugins/studio_scene3d_builder.h"

static Basis _director_basis(const Vector3 &p_degrees) {
	return Basis::from_euler(Vector3(Math::deg_to_rad(p_degrees.x), Math::deg_to_rad(p_degrees.y), Math::deg_to_rad(p_degrees.z)));
}

static Array _director_vec(const Vector3 &p_value) {
	Array out;
	out.push_back(p_value.x);
	out.push_back(p_value.y);
	out.push_back(p_value.z);
	return out;
}

Transform3D StudioCameraDirector::Shot::get_transform() const {
	return Transform3D(_director_basis(rotation_deg), position);
}

StudioCameraDirector::Ease StudioCameraDirector::ease_from_string(const String &p_ease) {
	if (p_ease == "in") {
		return EASE_IN;
	}
	if (p_ease == "out") {
		return EASE_OUT;
	}
	if (p_ease == "in_out") {
		return EASE_IN_OUT;
	}
	return EASE_LINEAR;
}

real_t StudioCameraDirector::apply_ease(Ease p_ease, real_t p_t) {
	const real_t t = CLAMP(p_t, real_t(0), real_t(1));
	switch (p_ease) {
		case EASE_IN:
			return t * t;
		case EASE_OUT:
			return 1 - (1 - t) * (1 - t);
		case EASE_IN_OUT: {
			if (t < 0.5) {
				return 2 * t * t;
			}
			const real_t u = -2 * t + 2;
			return 1 - u * u / 2;
		}
		default:
			return t;
	}
}

StudioCameraDirector::Shot StudioCameraDirector::interpolate(const Shot &p_from, const Shot &p_to, real_t p_weight) {
	const real_t w = CLAMP(p_weight, real_t(0), real_t(1));
	Shot out;
	out.position = p_from.position.lerp(p_to.position, w);
	out.fov = Math::lerp(p_from.fov, p_to.fov, w);
	const Quaternion from_rotation = _director_basis(p_from.rotation_deg).get_rotation_quaternion();
	const Quaternion to_rotation = _director_basis(p_to.rotation_deg).get_rotation_quaternion();
	const Vector3 euler = Basis(from_rotation.slerp(to_rotation, w)).get_euler();
	out.rotation_deg = Vector3(Math::rad_to_deg(euler.x), Math::rad_to_deg(euler.y), Math::rad_to_deg(euler.z));
	return out;
}

StudioCameraDirector::Shot StudioCameraDirector::shot_from_dict(const Dictionary &p_item, const Shot &p_fallback) {
	Shot out;
	out.position = StudioScene3D::get_vec3(p_item, "position", p_fallback.position);
	out.rotation_deg = StudioScene3D::get_vec3(p_item, "rotation_deg", p_fallback.rotation_deg);
	const Variant fov = p_item.get("fov", Variant());
	out.fov = (fov.get_type() == Variant::INT || fov.get_type() == Variant::FLOAT) ? CLAMP(real_t(double(fov)), real_t(1), real_t(179)) : p_fallback.fov;
	return out;
}

Dictionary StudioCameraDirector::shot_to_dict(const Shot &p_shot) {
	Dictionary out;
	out["position"] = _director_vec(p_shot.position);
	out["rotation_deg"] = _director_vec(p_shot.rotation_deg);
	out["fov"] = p_shot.fov;
	return out;
}

StudioCameraDirector::Shot StudioCameraDirector::scene_camera_shot(const Dictionary &p_scene) {
	const Variant camera = p_scene.get("camera", Variant());
	return shot_from_dict(camera.get_type() == Variant::DICTIONARY ? Dictionary(camera) : Dictionary(), Shot());
}

StudioCameraDirector::Shot StudioCameraDirector::resolve_move(const Dictionary &p_scene, const Dictionary &p_command, const Shot &p_current, String &r_error) {
	r_error = String();
	const String marker_id = String(p_command.get("marker_id", "")).strip_edges();
	if (marker_id == BASE_MARKER) {
		return scene_camera_shot(p_scene);
	}
	if (!marker_id.is_empty()) {
		const Dictionary marker = StudioScene3D::find_marker(p_scene, marker_id);
		if (!marker.is_empty()) {
			return shot_from_dict(marker, p_current);
		}
		r_error = String("Camera Angle Marker \"") + marker_id + "\" isn't in this scene; using the command's own position.";
	}
	return shot_from_dict(p_command, p_current);
}

void StudioCameraDirector::cut(const Shot &p_shot) {
	current = p_shot;
	sliding = false;
	following = false;
	zooming = false;
	follow_after_slide = false;
}

void StudioCameraDirector::slide(const Shot &p_to, real_t p_duration, Ease p_ease) {
	following = false;
	zooming = false; // The slide brings its own fov.
	follow_after_slide = false;
	if (p_duration <= 0) {
		current = p_to;
		sliding = false;
		return;
	}
	slide_from = current;
	slide_to = p_to;
	slide_time = 0;
	slide_duration = p_duration;
	slide_ease = p_ease;
	sliding = true;
}

void StudioCameraDirector::set_follow(bool p_enabled, const String &p_target, const Vector3 &p_offset, real_t p_smoothing) {
	following = p_enabled;
	if (!p_enabled) {
		return;
	}
	sliding = false;
	follow_after_slide = false;
	follow_target = p_target;
	follow_offset = p_offset;
	follow_smoothing = MAX(p_smoothing, real_t(0));
}

void StudioCameraDirector::follow_after_move(const String &p_target, real_t p_smoothing) {
	follow_after_slide = true;
	follow_after_target = p_target;
	follow_after_smoothing = MAX(p_smoothing, real_t(0));
}

void StudioCameraDirector::zoom_to(real_t p_fov, real_t p_duration, Ease p_ease) {
	const real_t fov = CLAMP(p_fov, real_t(1), real_t(179));
	if (p_duration <= 0) {
		current.fov = fov;
		zooming = false;
		return;
	}
	zoom_from = current.fov;
	zoom_target = fov;
	zoom_time = 0;
	zoom_duration = p_duration;
	zoom_ease = p_ease;
	zooming = true;
}

void StudioCameraDirector::update(real_t p_delta, const Vector3 &p_target_position) {
	if (zooming) {
		zoom_time += p_delta;
		const real_t w = zoom_duration > 0 ? zoom_time / zoom_duration : real_t(1);
		if (w >= 1) {
			current.fov = zoom_target;
			zooming = false;
		} else {
			current.fov = Math::lerp(zoom_from, zoom_target, apply_ease(zoom_ease, w));
		}
	}
	if (sliding) {
		slide_time += p_delta;
		const real_t w = slide_duration > 0 ? slide_time / slide_duration : real_t(1);
		if (w >= 1) {
			current = slide_to;
			sliding = false;
		} else {
			current = interpolate(slide_from, slide_to, apply_ease(slide_ease, w));
			return;
		}
	}
	if (follow_after_slide) {
		// The move is done: follow from where the camera now is, keeping its rotation and fov.
		follow_after_slide = false;
		following = true;
		follow_target = follow_after_target;
		follow_offset = current.position - p_target_position;
		follow_smoothing = follow_after_smoothing;
		return;
	}
	if (following) {
		const Vector3 desired = p_target_position + follow_offset;
		if (follow_smoothing <= 0) {
			current.position = desired;
		} else {
			current.position = current.position.lerp(desired, real_t(1) - Math::exp(-follow_smoothing * p_delta));
		}
	}
}

void StudioCameraDirector::finish() {
	if (sliding) {
		current = slide_to;
		sliding = false;
	}
	if (zooming) {
		current.fov = zoom_target;
		zooming = false;
	}
}

StudioCameraDirector::Shot StudioCameraDirector::get_target_shot() const {
	Shot out = sliding ? slide_to : current;
	if (zooming) {
		out.fov = zoom_target;
	}
	return out;
}

Dictionary StudioCameraDirector::snapshot() const {
	Dictionary out = shot_to_dict(get_target_shot());
	out["following"] = following;
	out["follow_target"] = follow_target;
	out["follow_offset"] = _director_vec(follow_offset);
	out["follow_smoothing"] = follow_smoothing;
	// A Camera Move with Follow Player After Move that was still sliding: it follows once restored.
	out["follow_after_move"] = follow_after_slide;
	out["follow_after_target"] = follow_after_target;
	out["follow_after_smoothing"] = follow_after_smoothing;
	return out;
}

void StudioCameraDirector::restore(const Dictionary &p_snapshot) {
	cut(shot_from_dict(p_snapshot, current));
	following = bool(p_snapshot.get("following", false));
	follow_target = String(p_snapshot.get("follow_target", ""));
	follow_offset = StudioScene3D::get_vec3(p_snapshot, "follow_offset", Vector3());
	follow_smoothing = MAX(real_t(double(p_snapshot.get("follow_smoothing", 0.0))), real_t(0));
	follow_after_slide = bool(p_snapshot.get("follow_after_move", false));
	follow_after_target = String(p_snapshot.get("follow_after_target", ""));
	follow_after_smoothing = MAX(real_t(double(p_snapshot.get("follow_after_smoothing", 0.0))), real_t(0));
}
