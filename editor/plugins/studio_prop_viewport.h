
#pragma once

#include "core/math/aabb.h"
#include "core/math/transform_3d.h"
#include "scene/gui/subviewport_container.h"
#include "scene/resources/environment.h"

class Camera3D;
class DirectionalLight3D;
class MeshInstance3D;
class Node3D;
class SubViewport;

// A 3D preview for props (Milestone 1, see STUDIO_SPEC.md, "3D props"), shared by the Prop Maker and the
// Prop Library: its own World3D with a camera, sun, environment and ground grid, and an orbit camera.
// Both modes: hold the right button to look around (the cursor is captured) and fly with W A S D,
// Q (down), E (up) and Shift (3x faster); the wheel then changes the fly speed. The keys are only
// read while the right button is held, so typing in other fields is never captured. Otherwise the
// wheel zooms and middle-drag orbits (Shift + middle-drag pans). Maker mode leaves left clicks to the
// owner, who connects to this control's gui_input signal. Library mode: left-drag orbits 360 degrees
// and F frames the prop. A camera override (the Side Scroll Camera Mode) locks the camera to a scene camera.
class StudioPropViewport : public SubViewportContainer {
	GDCLASS(StudioPropViewport, SubViewportContainer);

public:
	enum Lighting {
		LIGHT_DAY,
		LIGHT_NIGHT,
	};

private:
	enum DragMode {
		DRAG_NONE,
		DRAG_ORBIT,
		DRAG_PAN,
	};

	SubViewport *viewport = nullptr;
	Node3D *world_root = nullptr;
	Camera3D *camera = nullptr;
	DirectionalLight3D *sun = nullptr;
	Ref<Environment> environment;
	Node3D *prop_holder = nullptr;
	Node3D *overlay_root = nullptr;
	MeshInstance3D *grid = nullptr;
	Node3D *prop = nullptr;

	bool left_orbit = false;
	DragMode drag_mode = DRAG_NONE;
	Vector3 target = Vector3(0, 0.5, 0);
	real_t yaw = 0.7;
	real_t pitch = 0.5;
	real_t distance = 5.0;

	bool fly_active = false;
	// Right button held but not dragged yet: flying starts after 4 px of movement or a fly key; a release
	// before that is a quick right-click, which opens the owner's context menu.
	bool right_pending = false;
	bool right_can_fly = false;
	Point2 right_press_position;
	real_t right_drag_distance = 0.0;
	Callable context_menu_callback; // (Vector2 position in this control).
	bool nav_enabled = true;
	real_t fly_speed = 4.0;
	real_t fly_speed_notice = 0.0; // Seconds left showing the fly speed (Milestone 3 QoL).
	void _show_fly_speed();
	bool camera_overridden = false;
	real_t saved_fov = 50.0;
	Lighting lighting = LIGHT_DAY;
	bool sun_enabled = true;

	void _update_camera();
	void _start_fly();
	void _stop_fly(bool p_restore_cursor = true);
	static bool _any_fly_key_pressed();
	void _look(real_t p_yaw_delta, real_t p_pitch_delta);
	void _viewport_gui_input(const Ref<InputEvent> &p_event);

protected:
	void _notification(int p_what);

public:
	// Library mode (true): left-drag orbits. Maker mode (false): middle-drag orbits.
	void set_left_orbit(bool p_enabled) { left_orbit = p_enabled; }
	void set_lighting(Lighting p_lighting);
	void set_grid_visible(bool p_visible);
	// False locks the camera (clicks and rays still work).
	void set_navigation_enabled(bool p_enabled);
	// Camera Mode: renders through p_transform with p_fov until cleared.
	void set_camera_override(const Transform3D &p_transform, real_t p_fov);
	void clear_camera_override();
	bool is_camera_overridden() const { return camera_overridden; }
	bool is_flying() const { return fly_active || right_pending; } // Right button held: W A S D Q E are fly keys.
	// Called with the click position when the right button is clicked without dragging.
	void set_context_menu_callback(const Callable &p_callback) { context_menu_callback = p_callback; }
	Transform3D get_camera_transform() const;
	// A scene's own environment (ambient, background, fog) replaces the viewport's until cleared.
	void set_environment_override(const Ref<Environment> &p_environment);
	void clear_environment_override();
	// False hides the built-in sun, for scenes that bring their own lights.
	void set_default_sun_enabled(bool p_enabled);

	// Replaces the shown prop; the viewport owns p_prop (nullptr clears it).
	void set_prop(Node3D *p_prop);
	Node3D *get_prop() const { return prop; }
	// Gizmos and overlays go here; it is never touched by set_prop().
	Node3D *get_overlay_root() const { return overlay_root; }
	Camera3D *get_camera() const { return camera; }

	void frame_aabb(const AABB &p_box);
	void frame_prop();
	Vector3 get_ray_origin(const Point2 &p_pos) const;
	Vector3 get_ray_direction(const Point2 &p_pos) const;
	// A world point as a pixel of this control (the viewport stretches to fit, so pixels match); r_behind is true when
	// the point is behind the camera and the pixel means nothing.
	Point2 project_point(const Vector3 &p_world, bool &r_behind) const;
	// Distance from the camera, so gizmos can keep a constant size on screen.
	real_t get_camera_distance_to(const Vector3 &p_point) const;

	StudioPropViewport();
};
