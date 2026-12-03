#pragma once

#include "core/math/color.h"
#include "core/math/transform_3d.h"
#include "core/math/vector2.h"
#include "core/math/vector3.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"
#include "scene/resources/material.h"

class CPUParticles3D;
class Node3D;

// 3D weather and ambience particles (see STUDIO_SPEC.md, "3D weather"). One controller drives the
// CPUParticles3D emitters of a 3D view: the Side Scroll / 3D Maps editor, the Event Previewer and the
// Play tab. runtime/core/weather_3d.gd is its GDScript twin; keep the preset numbers identical.
class StudioWeather3D {
public:
	struct State {
		String preset = "none";
		real_t intensity = 1.0; // 0-3; 0 shows nothing.
		Vector2 wind; // Metres per second on X and Z.
		String color; // Hex, or empty for the preset's own.

		bool is_active() const { return preset != "none" && intensity > 0; }
		bool operator==(const State &p_other) const { return preset == p_other.preset && intensity == p_other.intensity && wind == p_other.wind && color == p_other.color; }
	};

	static PackedStringArray get_presets(); // "none" first.
	static bool is_preset(const String &p_preset);
	// From a weather_3d command or a saved {preset, intensity, wind: [x, z], color}.
	static State state_from_dict(const Dictionary &p_data);
	static Dictionary state_to_dict(const State &p_state);
	// A 3D scene's weather_preset / weather_intensity.
	static State scene_default(const Dictionary &p_scene);

	// Where to keep the weather for a camera looking at p_target: the point on the view axis at the
	// target's distance (3-25 m), at the target's height.
	static Vector3 view_focus(const Transform3D &p_camera, const Vector3 &p_target);

	// The node the emitters go under. It must outlive them, or call detach() before it's freed.
	void attach(Node3D *p_parent);
	// Frees every emitter and forgets the weather.
	void clear();
	// Forgets the emitters without touching them (their parent is being freed).
	void detach();

	// Cross-fades to p_state over p_transition seconds (0: at once). The same state again does nothing.
	void set_weather(const State &p_state, real_t p_transition);
	// Advances fades and keeps the emitters around p_focus (the player, or what the camera looks at).
	void update(real_t p_delta, const Vector3 &p_focus);
	// Jumps running fades to their ends.
	void finish();

	bool is_fading() const;
	const State &get_state() const { return state; }
	// The emitter of the current weather (null with none), and its opacity (0-1).
	CPUParticles3D *get_active_emitter() const;
	real_t get_active_opacity() const;
	int get_emitter_count() const { return layers.size(); } // Fading-out ones included.

private:
	struct Layer {
		CPUParticles3D *node = nullptr;
		Ref<StandardMaterial3D> material;
		real_t base_alpha = 1.0;
		real_t alpha = 0.0;
		real_t target = 1.0;
		real_t rate = 0.0; // Alpha per second.
		Vector3 offset; // From the focus point.
	};

	Node3D *parent = nullptr;
	Vector<Layer> layers;
	State state;
	Vector3 focus;

	Layer _make_layer(const State &p_state) const;
	void _apply_alpha(const Layer &p_layer) const;
	void _free_layer(const Layer &p_layer) const;
};
