#include "studio_prop_viewport.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/math/aabb.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/environment.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/resources/font.h"
#include "scene/resources/material.h"
#include "scene/scene_string_names.h"

static constexpr int GRID_EXTENT = 10;
static constexpr real_t MIN_DISTANCE = 0.3;
static constexpr real_t MAX_DISTANCE = 120.0;
static constexpr real_t DEFAULT_FLY_SPEED = 4.0; // Metres per second (Ctrl+0).
static constexpr real_t FLY_SPEED_NOTICE_TIME = 1.5;

void StudioPropViewport::_update_camera() {
	if (camera_overridden) {
		return;
	}
	const Basis basis = Basis::from_euler(Vector3(-pitch, yaw, 0));
	camera->set_transform(Transform3D(basis, target + basis.xform(Vector3(0, 0, distance))));
}

// Turns the camera in place: the orbit target moves so the camera position stays put.
void StudioPropViewport::_look(real_t p_yaw_delta, real_t p_pitch_delta) {
	const Basis before = Basis::from_euler(Vector3(-pitch, yaw, 0));
	const Vector3 position = target + before.xform(Vector3(0, 0, distance));
	yaw += p_yaw_delta;
	pitch = CLAMP(pitch + p_pitch_delta, -1.5, 1.5);
	const Basis after = Basis::from_euler(Vector3(-pitch, yaw, 0));
	target = position - after.xform(Vector3(0, 0, distance));
	_update_camera();
}

void StudioPropViewport::_start_fly() {
	fly_active = true;
	fly_restore_position = get_viewport()->get_mouse_position();
	Input::get_singleton()->set_mouse_mode(InputClassEnums::MOUSE_MODE_CAPTURED);
	set_process(true);
}

// Capturing leaves the cursor in the window's centre, so it goes back to where the right button went down
// (right_press_position, in this control, which covers docked and floating panels alike).
void StudioPropViewport::_stop_fly(bool p_restore_cursor) {
	right_pending = false;
	if (!fly_active) {
		return;
	}
	fly_active = false;
	Input::get_singleton()->set_mouse_mode(InputClassEnums::MOUSE_MODE_VISIBLE);
<<<<<<< HEAD
	get_viewport()->warp_mouse(fly_restore_position); // Releasing the capture leaves it elsewhere.
=======
	if (p_restore_cursor && is_inside_tree() && is_visible_in_tree()) {
		warp_mouse(right_press_position);
	}
>>>>>>> origin/main
	set_process(false);
}

// Physical keys, so the fly keys sit in the same place on every keyboard layout.
bool StudioPropViewport::_any_fly_key_pressed() {
	const Input *input = Input::get_singleton();
	return input->is_physical_key_pressed(Key::W) || input->is_physical_key_pressed(Key::A) || input->is_physical_key_pressed(Key::S) || input->is_physical_key_pressed(Key::D) || input->is_physical_key_pressed(Key::Q) || input->is_physical_key_pressed(Key::E);
}

void StudioPropViewport::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_INTERNAL_PROCESS: {
			fly_speed_notice -= real_t(get_process_delta_time());
			if (fly_speed_notice <= 0) {
				fly_speed_notice = 0;
				set_process_internal(false);
			}
			queue_redraw();
		} break;
		case NOTIFICATION_DRAW: {
			// After SubViewportContainer has drawn the 3D view, so the text sits on top.
			if (fly_speed_notice > 0) {
				const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
				const int font_size = get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
				if (font.is_valid()) {
					const real_t alpha = MIN(real_t(1), fly_speed_notice / real_t(0.4));
					const String text = vformat(TTR("Fly speed: %s m/s  (Ctrl+0 resets)"), String::num(fly_speed, 1));
					const Vector2 at = Vector2(10, 10 + font->get_ascent(font_size));
					draw_string_outline(font, at, text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, 4, Color(0, 0, 0, alpha * 0.8));
					draw_string(font, at, text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 0.75, alpha));
				}
			}
		} break;
		case NOTIFICATION_ENTER_TREE: {
			// Not in the constructor: this class isn't in ClassDB until memnew() returns, so connecting to
			// an inherited signal there fails with "nonexistent signal".
			const Callable input_callback = callable_mp(this, &StudioPropViewport::_viewport_gui_input);
			if (!is_connected(SceneStringName(gui_input), input_callback)) {
				connect(SceneStringName(gui_input), input_callback);
			}
		} break;
		case NOTIFICATION_APPLICATION_FOCUS_OUT:
		case NOTIFICATION_WM_WINDOW_FOCUS_OUT: {
			// Never stay captured in the background; the cursor isn't ours to move there.
			_stop_fly(false);
		} break;
		case NOTIFICATION_PROCESS: {
			Input *input = Input::get_singleton();
			// Flying ends when the right button is really up, on Escape, or when the window loses focus.
			if ((fly_active || right_pending) && !input->is_mouse_button_pressed(MouseButton::RIGHT)) {
				_stop_fly();
				return;
			}
			if (right_pending && !fly_active && right_can_fly && _any_fly_key_pressed()) {
				_start_fly();
			}
			if (!fly_active) {
				return;
			}
			Vector3 move;
			const Basis basis = camera->get_transform().basis;
			if (input->is_physical_key_pressed(Key::W)) {
				move -= basis.get_column(2);
			}
			if (input->is_physical_key_pressed(Key::S)) {
				move += basis.get_column(2);
			}
			if (input->is_physical_key_pressed(Key::D)) {
				move += basis.get_column(0);
			}
			if (input->is_physical_key_pressed(Key::A)) {
				move -= basis.get_column(0);
			}
			if (input->is_physical_key_pressed(Key::E)) {
				move += Vector3(0, 1, 0);
			}
			if (input->is_physical_key_pressed(Key::Q)) {
				move -= Vector3(0, 1, 0);
			}
			if (move != Vector3()) {
				const real_t speed = fly_speed * (input->is_key_pressed(Key::SHIFT) ? 3.0 : 1.0);
				target += move.normalized() * speed * get_process_delta_time();
				_update_camera();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_stop_fly();
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (!is_visible_in_tree()) {
				_stop_fly();
			}
		} break;
	}
}

void StudioPropViewport::_viewport_gui_input(const Ref<InputEvent> &p_event) {
	const bool can_navigate = nav_enabled && !camera_overridden;
	Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		const MouseButton index = button->get_button_index();
		if (button->is_pressed()) {
			grab_focus();
		}
		// The right button: fly after a drag or a fly key, or a quick click for the context menu. Camera
		// Mode can't fly, but still gets the menu.
		if (index == MouseButton::RIGHT) {
			if (button->is_pressed()) {
				right_pending = true;
				right_can_fly = can_navigate;
				right_press_position = button->get_position();
				right_drag_distance = 0.0;
				set_process(true);
			} else {
				const bool was_click = right_pending && !fly_active;
				_stop_fly();
				if (!camera_overridden) {
					set_process(false);
				}
				if (was_click && context_menu_callback.is_valid()) {
					context_menu_callback.call(Vector2(right_press_position));
				}
			}
			accept_event();
			return;
		}
		if (!can_navigate) {
			return;
		}
		if (button->is_pressed() && (index == MouseButton::WHEEL_UP || index == MouseButton::WHEEL_DOWN)) {
			if (fly_active) {
				fly_speed = CLAMP(fly_speed * (index == MouseButton::WHEEL_UP ? 1.25 : 0.8), 0.25, 100.0);
				_show_fly_speed();
			} else {
				distance = CLAMP(distance * (index == MouseButton::WHEEL_UP ? 0.9 : 1.1), MIN_DISTANCE, MAX_DISTANCE);
				_update_camera();
			}
			accept_event();
			return;
		}
		const bool orbit_button = index == MouseButton::MIDDLE || (left_orbit && index == MouseButton::LEFT);
		if (orbit_button) {
			if (button->is_pressed()) {
				drag_mode = (index == MouseButton::MIDDLE && button->is_shift_pressed()) ? DRAG_PAN : DRAG_ORBIT;
			} else {
				drag_mode = DRAG_NONE;
			}
			if (index == MouseButton::MIDDLE || left_orbit) {
				accept_event();
			}
		}
		return;
	}
	if (!can_navigate) {
		return;
	}

	Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && right_pending && !fly_active) {
		right_drag_distance += motion->get_relative().length();
		if (right_drag_distance > 4.0 && right_can_fly) {
			_start_fly();
		}
		accept_event();
		return;
	}
	if (motion.is_valid()) {
		const Vector2 relative = motion->get_relative();
		if (fly_active) {
			_look(-relative.x * 0.003, relative.y * 0.003);
			accept_event();
		} else if (drag_mode == DRAG_ORBIT) {
			yaw -= relative.x * 0.01;
			pitch = CLAMP(pitch + relative.y * 0.01, -1.5, 1.5);
			_update_camera();
			accept_event();
		} else if (drag_mode == DRAG_PAN) {
			const Basis basis = camera->get_transform().basis;
			const real_t speed = distance * 0.0015;
			target += basis.get_column(0) * (-relative.x * speed) + basis.get_column(1) * (relative.y * speed);
			_update_camera();
			accept_event();
		}
		return;
	}

	Ref<InputEventKey> key = p_event;
	if (key.is_valid() && fly_active && key->is_pressed() && key->get_keycode() == Key::ESCAPE) {
		_stop_fly();
		accept_event();
		return;
	}
	if (key.is_valid() && fly_active) {
		// While flying the fly keys belong to the camera; nothing else should see them.
		const Key physical = key->get_physical_keycode();
		if (physical == Key::W || physical == Key::A || physical == Key::S || physical == Key::D || physical == Key::Q || physical == Key::E || physical == Key::SHIFT) {
			accept_event();
			return;
		}
	}
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->is_command_or_control_pressed() && (key->get_keycode() == Key::KEY_0 || key->get_keycode() == Key::KP_0)) {
		// Milestone 3 QoL: Ctrl+0 puts the fly speed back to its default.
		fly_speed = DEFAULT_FLY_SPEED;
		_show_fly_speed();
		accept_event();
		return;
	}
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && left_orbit && key->get_keycode() == Key::F && !key->is_command_or_control_pressed()) {
		frame_prop();
		accept_event();
	}
}

// Milestone 3 QoL: "Fly speed: 5.0 m/s" over the view for a moment after the wheel (or Ctrl+0) changes it.
void StudioPropViewport::_show_fly_speed() {
	fly_speed_notice = FLY_SPEED_NOTICE_TIME;
	set_process_internal(true);
	queue_redraw();
}

void StudioPropViewport::set_lighting(Lighting p_lighting) {
	lighting = p_lighting;
	const bool night = p_lighting == LIGHT_NIGHT;
	sun->set_visible(!night && sun_enabled);
	environment->set_bg_color(night ? Color(0.008, 0.01, 0.02) : Color(0.17, 0.18, 0.21));
	environment->set_ambient_light_color(night ? Color(0.35, 0.4, 0.6) : Color(0.85, 0.87, 0.95));
	environment->set_ambient_light_energy(night ? 0.04 : 0.55);
	environment->set_glow_enabled(night); // Emission only reads as a glow in the dark.
}

void StudioPropViewport::set_grid_visible(bool p_visible) {
	grid->set_visible(p_visible);
}

void StudioPropViewport::set_navigation_enabled(bool p_enabled) {
	nav_enabled = p_enabled;
	if (!p_enabled) {
		_stop_fly();
		drag_mode = DRAG_NONE;
	}
}

void StudioPropViewport::set_camera_override(const Transform3D &p_transform, real_t p_fov) {
	if (!camera_overridden) {
		saved_fov = camera->get_fov();
	}
	_stop_fly();
	drag_mode = DRAG_NONE;
	camera_overridden = true;
	camera->set_transform(p_transform);
	camera->set_fov(p_fov);
}

void StudioPropViewport::clear_camera_override() {
	if (!camera_overridden) {
		return;
	}
	camera_overridden = false;
	camera->set_fov(saved_fov);
	_update_camera();
}

Transform3D StudioPropViewport::get_camera_transform() const {
	return camera->get_transform();
}

void StudioPropViewport::set_environment_override(const Ref<Environment> &p_environment) {
	camera->set_environment(p_environment);
}

void StudioPropViewport::clear_environment_override() {
	camera->set_environment(environment);
}

void StudioPropViewport::set_default_sun_enabled(bool p_enabled) {
	sun_enabled = p_enabled;
	sun->set_visible(sun_enabled && lighting == LIGHT_DAY);
}

void StudioPropViewport::set_prop(Node3D *p_prop) {
	if (prop) {
		prop_holder->remove_child(prop);
		prop->queue_free();
		prop = nullptr;
	}
	prop = p_prop;
	if (prop) {
		prop_holder->add_child(prop);
	}
}

void StudioPropViewport::frame_aabb(const AABB &p_box) {
	target = p_box.get_center();
	const real_t radius = MAX(p_box.size.length() * 0.5, 0.25);
	distance = CLAMP(radius / Math::sin(Math::deg_to_rad(camera->get_fov() * 0.5)) * 1.1, MIN_DISTANCE, MAX_DISTANCE);
	_update_camera();
}

void StudioPropViewport::frame_prop() {
	AABB box(Vector3(-0.5, 0, -0.5), Vector3(1, 1, 1));
	if (prop) {
		// The meshes' bounds, wherever the prop's pivot is.
		bool any = false;
		Vector<Node *> stack;
		stack.push_back(prop);
		while (!stack.is_empty()) {
			Node *node = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			if (MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(node)) {
				if (instance->get_mesh().is_valid() && String(instance->get_parent()->get_name()) != "CollisionDebug" && String(instance->get_name()) != "GodRay") {
					const AABB part = instance->get_global_transform().xform(instance->get_aabb());
					if (any) {
						box.merge_with(part);
					} else {
						box = part;
						any = true;
					}
				}
			}
			for (int i = 0; i < node->get_child_count(); i++) {
				stack.push_back(node->get_child(i));
			}
		}
	}
	frame_aabb(box);
}

Vector3 StudioPropViewport::get_ray_origin(const Point2 &p_pos) const {
	return camera->project_ray_origin(p_pos);
}

Vector3 StudioPropViewport::get_ray_direction(const Point2 &p_pos) const {
	return camera->project_ray_normal(p_pos);
}

real_t StudioPropViewport::get_camera_distance_to(const Vector3 &p_point) const {
	return camera->get_global_transform().origin.distance_to(p_point);
}

StudioPropViewport::StudioPropViewport() {
	set_stretch(true);
	set_focus_mode(FOCUS_CLICK);
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_v_size_flags(SIZE_EXPAND_FILL);
	set_custom_minimum_size(Size2(240, 240));

	viewport = memnew(SubViewport);
	viewport->set_use_own_world_3d(true);
	viewport->set_msaa_3d(Viewport::MSAA_4X);
	add_child(viewport);

	world_root = memnew(Node3D);
	viewport->add_child(world_root);

	camera = memnew(Camera3D);
	camera->set_fov(50);
	camera->set_near(0.05);
	camera->set_far(400);
	world_root->add_child(camera);

	sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-50, -35, 0));
	sun->set_shadow(true);
	world_root->add_child(sun);

	environment.instantiate();
	environment->set_background(Environment::BG_COLOR);
	environment->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	camera->set_environment(environment);

	prop_holder = memnew(Node3D);
	world_root->add_child(prop_holder);
	overlay_root = memnew(Node3D);
	world_root->add_child(overlay_root);

	// Ground grid: 1 m lines, with the X (red) and Z (blue) axes.
	Ref<ImmediateMesh> lines;
	lines.instantiate();
	lines->surface_begin(Mesh::PRIMITIVE_LINES);
	const Color grid_color(0.4, 0.42, 0.48, 0.55);
	for (int i = -GRID_EXTENT; i <= GRID_EXTENT; i++) {
		if (i != 0) {
			lines->surface_set_color(grid_color);
			lines->surface_add_vertex(Vector3(i, 0, -GRID_EXTENT));
			lines->surface_set_color(grid_color);
			lines->surface_add_vertex(Vector3(i, 0, GRID_EXTENT));
			lines->surface_set_color(grid_color);
			lines->surface_add_vertex(Vector3(-GRID_EXTENT, 0, i));
			lines->surface_set_color(grid_color);
			lines->surface_add_vertex(Vector3(GRID_EXTENT, 0, i));
		}
	}
	const Color x_color(0.95, 0.3, 0.3);
	const Color z_color(0.3, 0.5, 0.95);
	lines->surface_set_color(x_color);
	lines->surface_add_vertex(Vector3(-GRID_EXTENT, 0, 0));
	lines->surface_set_color(x_color);
	lines->surface_add_vertex(Vector3(GRID_EXTENT, 0, 0));
	lines->surface_set_color(z_color);
	lines->surface_add_vertex(Vector3(0, 0, -GRID_EXTENT));
	lines->surface_set_color(z_color);
	lines->surface_add_vertex(Vector3(0, 0, GRID_EXTENT));
	lines->surface_end();
	Ref<StandardMaterial3D> grid_material;
	grid_material.instantiate();
	grid_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	grid_material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	grid_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	grid = memnew(MeshInstance3D);
	grid->set_mesh(lines);
	grid->set_material_override(grid_material);
	grid->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	world_root->add_child(grid);

	set_lighting(LIGHT_DAY);
	_update_camera();
}
