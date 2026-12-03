#include "studio_weather_3d.h"

#include "core/io/image.h"
#include "core/math/math_funcs.h"
#include "scene/3d/cpu_particles_3d.h"
#include "scene/resources/gradient.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/3d/primitive_meshes.h"

static constexpr const char *WEATHER_PRESETS[] = { "none", "snow", "rain", "dust_motes", "leaves", "embers", "ash", "fireflies", "wind_streaks" };
static constexpr int WEATHER_TEXTURE_SIZE = 32;

enum WeatherShape {
	SHAPE_DOT, // A soft round billboard.
	SHAPE_LEAF, // A pointed oval billboard.
	SHAPE_STREAK, // Two crossed quads stretched along the velocity.
};

// One row per preset; runtime/core/weather_3d.gd has the same table.
struct WeatherPreset {
	const char *name;
	WeatherShape shape;
	int amount; // At intensity 1.
	float lifetime;
	float velocity_y; // Along Y; X and Z come from the wind.
	float spread; // Degrees around the velocity.
	float gravity_y;
	float sway; // Random tangential acceleration, +/-.
	float spin; // Random angular velocity, +/- degrees per second.
	float size_x; // Metres.
	float size_y;
	float color[4];
	bool additive;
	bool pulse; // Fireflies blink over their lifetime.
	float height; // The emission box's centre above the focus point.
	float extents[3];
	float default_wind_x; // Used when the wind is zero.
};

static const WeatherPreset PRESET_TABLE[] = {
	{ "snow", SHAPE_DOT, 450, 7.0f, -1.1f, 12.0f, -0.05f, 0.4f, 0.0f, 0.06f, 0.06f, { 1.0f, 1.0f, 1.0f, 0.9f }, false, false, 6.0f, { 9.0f, 0.5f, 7.0f }, 0.0f },
	{ "rain", SHAPE_STREAK, 700, 0.8f, -10.0f, 2.0f, -3.0f, 0.0f, 0.0f, 0.015f, 0.4f, { 0.7f, 0.8f, 1.0f, 0.55f }, false, false, 7.0f, { 9.0f, 0.5f, 7.0f }, 0.0f },
	{ "dust_motes", SHAPE_DOT, 220, 8.0f, 0.02f, 180.0f, 0.0f, 0.05f, 0.0f, 0.025f, 0.025f, { 1.0f, 0.95f, 0.8f, 0.5f }, false, false, 1.6f, { 7.0f, 1.6f, 5.0f }, 0.0f },
	{ "leaves", SHAPE_LEAF, 90, 8.0f, -0.8f, 25.0f, -0.05f, 1.0f, 180.0f, 0.14f, 0.14f, { 0.85f, 0.55f, 0.2f, 1.0f }, false, false, 5.0f, { 9.0f, 0.5f, 7.0f }, 0.4f },
	{ "embers", SHAPE_DOT, 160, 4.0f, 0.9f, 20.0f, 0.25f, 0.6f, 0.0f, 0.035f, 0.035f, { 1.0f, 0.55f, 0.15f, 1.0f }, true, false, 0.1f, { 7.0f, 0.2f, 5.0f }, 0.0f },
	{ "ash", SHAPE_DOT, 260, 9.0f, -0.45f, 30.0f, 0.0f, 0.3f, 0.0f, 0.045f, 0.045f, { 0.45f, 0.45f, 0.45f, 0.85f }, false, false, 5.0f, { 9.0f, 0.5f, 7.0f }, 0.0f },
	{ "fireflies", SHAPE_DOT, 60, 6.0f, 0.05f, 180.0f, 0.0f, 0.8f, 0.0f, 0.06f, 0.06f, { 0.75f, 1.0f, 0.35f, 1.0f }, true, true, 1.2f, { 6.0f, 1.0f, 4.0f }, 0.0f },
	{ "wind_streaks", SHAPE_STREAK, 90, 1.2f, 0.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.012f, 0.9f, { 1.0f, 1.0f, 1.0f, 0.25f }, false, false, 2.0f, { 9.0f, 2.0f, 6.0f }, 6.0f },
};

static const WeatherPreset *_find_preset(const String &p_name) {
	for (const WeatherPreset &preset : PRESET_TABLE) {
		if (p_name == preset.name) {
			return &preset;
		}
	}
	return nullptr;
}

static bool _is_number(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

PackedStringArray StudioWeather3D::get_presets() {
	PackedStringArray out;
	for (const char *name : WEATHER_PRESETS) {
		out.push_back(name);
	}
	return out;
}

bool StudioWeather3D::is_preset(const String &p_preset) {
	for (const char *name : WEATHER_PRESETS) {
		if (p_preset == name) {
			return true;
		}
	}
	return false;
}

StudioWeather3D::State StudioWeather3D::state_from_dict(const Dictionary &p_data) {
	State out;
	const String preset = String(p_data.get("preset", "none"));
	out.preset = is_preset(preset) ? preset : String("none");
	const Variant intensity = p_data.get("intensity", Variant());
	out.intensity = _is_number(intensity) ? CLAMP(real_t(double(intensity)), real_t(0), real_t(3)) : real_t(1);
	const Variant wind = p_data.get("wind", Variant());
	if (wind.get_type() == Variant::ARRAY) {
		const Array values = wind;
		if (values.size() >= 2 && _is_number(values[0]) && _is_number(values[1])) {
			out.wind = Vector2(CLAMP(real_t(double(values[0])), real_t(-20), real_t(20)), CLAMP(real_t(double(values[1])), real_t(-20), real_t(20)));
		}
	}
	const String color = String(p_data.get("color", ""));
	out.color = Color::html_is_valid(color) ? color : String();
	return out;
}

Dictionary StudioWeather3D::state_to_dict(const State &p_state) {
	Array wind;
	wind.push_back(p_state.wind.x);
	wind.push_back(p_state.wind.y);
	Dictionary out;
	out["preset"] = p_state.preset;
	out["intensity"] = p_state.intensity;
	out["wind"] = wind;
	out["color"] = p_state.color;
	return out;
}

StudioWeather3D::State StudioWeather3D::scene_default(const Dictionary &p_scene) {
	Dictionary data;
	data["preset"] = p_scene.get("weather_preset", "none");
	data["intensity"] = p_scene.get("weather_intensity", 1.0);
	return state_from_dict(data);
}

Vector3 StudioWeather3D::view_focus(const Transform3D &p_camera, const Vector3 &p_target) {
	const Vector3 forward = -p_camera.basis.get_column(2).normalized();
	const real_t distance = CLAMP((p_target - p_camera.origin).dot(forward), real_t(3), real_t(25));
	Vector3 focus = p_camera.origin + forward * distance;
	focus.y = p_target.y;
	return focus;
}

// White shapes with a soft alpha; the particle color tints them.
static Ref<Texture2D> _make_texture(WeatherShape p_shape) {
	Ref<Image> image = Image::create_empty(WEATHER_TEXTURE_SIZE, WEATHER_TEXTURE_SIZE, false, Image::FORMAT_RGBA8);
	for (int y = 0; y < WEATHER_TEXTURE_SIZE; y++) {
		for (int x = 0; x < WEATHER_TEXTURE_SIZE; x++) {
			const float u = (x + 0.5f) / WEATHER_TEXTURE_SIZE * 2.0f - 1.0f;
			const float v = (y + 0.5f) / WEATHER_TEXTURE_SIZE * 2.0f - 1.0f;
			float alpha = 0.0f;
			if (p_shape == SHAPE_DOT) {
				const float falloff = CLAMP(1.0f - Math::sqrt(u * u + v * v), 0.0f, 1.0f);
				alpha = CLAMP(falloff * 1.8f, 0.0f, 1.0f);
			} else if (p_shape == SHAPE_LEAF) {
				const float width = 0.55f * (1.0f - v * v);
				alpha = CLAMP((width - Math::abs(u)) * 8.0f, 0.0f, 1.0f);
			} else {
				alpha = CLAMP(1.0f - Math::abs(u), 0.0f, 1.0f) * CLAMP(1.0f - v * v, 0.0f, 1.0f);
			}
			image->set_pixel(x, y, Color(1, 1, 1, alpha));
		}
	}
	return ImageTexture::create_from_image(image);
}

// Two quads crossed along Y, so a streak shows from any side.
static Ref<ArrayMesh> _make_streak_mesh(float p_width, float p_length, const Ref<Material> &p_material) {
	PackedVector3Array vertices;
	PackedVector2Array uvs;
	for (int plane = 0; plane < 2; plane++) {
		const Vector3 side = plane == 0 ? Vector3(p_width * 0.5f, 0, 0) : Vector3(0, 0, p_width * 0.5f);
		const Vector3 up(0, p_length * 0.5f, 0);
		const Vector3 corners[4] = { -side + up, side + up, side - up, -side - up };
		const Vector2 corner_uvs[4] = { Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 1) };
		for (const int index : { 0, 1, 2, 0, 2, 3 }) {
			vertices.push_back(corners[index]);
			uvs.push_back(corner_uvs[index]);
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	mesh->surface_set_material(0, p_material);
	return mesh;
}

StudioWeather3D::Layer StudioWeather3D::_make_layer(const State &p_state) const {
	Layer layer;
	const WeatherPreset *preset = _find_preset(p_state.preset);
	if (!preset) {
		return layer;
	}
	Color color(preset->color[0], preset->color[1], preset->color[2], preset->color[3]);
	if (!p_state.color.is_empty()) {
		const Color custom = Color::html(p_state.color);
		color = Color(custom.r, custom.g, custom.b, color.a * custom.a);
	}

	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, _make_texture(preset->shape));
	material->set_albedo(Color(1, 1, 1, 0));
	if (preset->additive) {
		material->set_blend_mode(BaseMaterial3D::BLEND_MODE_ADD);
	}

	CPUParticles3D *particles = memnew(CPUParticles3D);
	particles->set_name("Weather");
	if (preset->shape == SHAPE_STREAK) {
		particles->set_mesh(_make_streak_mesh(preset->size_x, preset->size_y, material));
		particles->set_particle_flag(CPUParticles3D::PARTICLE_FLAG_ALIGN_Y_TO_VELOCITY, true);
	} else {
		material->set_billboard_mode(BaseMaterial3D::BILLBOARD_PARTICLES);
		material->set_flag(BaseMaterial3D::FLAG_BILLBOARD_KEEP_SCALE, true);
		Ref<QuadMesh> quad;
		quad.instantiate();
		quad->set_size(Size2(preset->size_x, preset->size_y));
		quad->set_material(material);
		particles->set_mesh(quad);
	}

	const Vector2 wind = p_state.wind == Vector2() ? Vector2(preset->default_wind_x, 0) : p_state.wind;
	const Vector3 velocity(wind.x, preset->velocity_y, wind.y);
	const real_t speed = MAX(velocity.length(), real_t(0.05));
	particles->set_amount(MAX(1, int(Math::round(preset->amount * p_state.intensity))));
	particles->set_lifetime(preset->lifetime);
	particles->set_pre_process_time(preset->lifetime); // The volume starts full; the opacity does the fading in.
	particles->set_use_local_coordinates(false); // Particles stay put while the emitter follows the view.
	particles->set_emission_shape(CPUParticles3D::EMISSION_SHAPE_BOX);
	particles->set_emission_box_extents(Vector3(preset->extents[0], preset->extents[1], preset->extents[2]));
	particles->set_direction(velocity.length() > 0.001 ? velocity.normalized() : Vector3(0, 1, 0));
	particles->set_spread(preset->spread);
	particles->set_gravity(Vector3(0, preset->gravity_y, 0));
	particles->set_param_min(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, speed * 0.8);
	particles->set_param_max(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, speed * 1.2);
	particles->set_param_min(CPUParticles3D::PARAM_TANGENTIAL_ACCEL, -preset->sway);
	particles->set_param_max(CPUParticles3D::PARAM_TANGENTIAL_ACCEL, preset->sway);
	particles->set_param_min(CPUParticles3D::PARAM_ANGULAR_VELOCITY, -preset->spin);
	particles->set_param_max(CPUParticles3D::PARAM_ANGULAR_VELOCITY, preset->spin);
	particles->set_param_min(CPUParticles3D::PARAM_SCALE, 0.7);
	particles->set_param_max(CPUParticles3D::PARAM_SCALE, 1.3);
	particles->set_color(color);

	// Particles fade in and out at the ends of their lifetime, so none pops.
	Vector<float> offsets;
	Vector<Color> colors;
	if (preset->pulse) {
		const float times[] = { 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f };
		const float alphas[] = { 0.0f, 1.0f, 0.15f, 1.0f, 0.15f, 0.0f };
		for (int i = 0; i < 6; i++) {
			offsets.push_back(times[i]);
			colors.push_back(Color(1, 1, 1, alphas[i]));
		}
	} else {
		const float times[] = { 0.0f, 0.1f, 0.85f, 1.0f };
		const float alphas[] = { 0.0f, 1.0f, 1.0f, 0.0f };
		for (int i = 0; i < 4; i++) {
			offsets.push_back(times[i]);
			colors.push_back(Color(1, 1, 1, alphas[i]));
		}
	}
	Ref<Gradient> ramp;
	ramp.instantiate();
	ramp->set_offsets(offsets);
	ramp->set_colors(colors);
	particles->set_color_ramp(ramp);

	layer.node = particles;
	layer.material = material;
	// Upwind by half a lifetime's drift, so the wind carries particles across the view.
	layer.offset = Vector3(-wind.x * preset->lifetime * 0.5f, preset->height, -wind.y * preset->lifetime * 0.5f).limit_length(14.0);
	return layer;
}

void StudioWeather3D::_apply_alpha(const Layer &p_layer) const {
	if (p_layer.material.is_valid()) {
		p_layer.material->set_albedo(Color(1, 1, 1, p_layer.alpha * p_layer.base_alpha));
	}
}

void StudioWeather3D::_free_layer(const Layer &p_layer) const {
	if (!p_layer.node) {
		return;
	}
	if (p_layer.node->get_parent()) {
		p_layer.node->get_parent()->remove_child(p_layer.node);
	}
	p_layer.node->queue_free();
}

void StudioWeather3D::attach(Node3D *p_parent) {
	if (parent != p_parent) {
		clear();
		parent = p_parent;
	}
}

void StudioWeather3D::clear() {
	for (const Layer &layer : layers) {
		_free_layer(layer);
	}
	layers.clear();
	state = State();
	focus = Vector3();
}

void StudioWeather3D::detach() {
	layers.clear();
	state = State();
	parent = nullptr;
}

void StudioWeather3D::set_weather(const State &p_state, real_t p_transition) {
	if (p_state == state) {
		return;
	}
	state = p_state;
	const real_t rate = p_transition > 0 ? real_t(1) / p_transition : real_t(0);
	for (int i = layers.size() - 1; i >= 0; i--) {
		if (rate <= 0) {
			_free_layer(layers[i]);
			layers.remove_at(i);
		} else {
			layers.write[i].target = 0;
			layers.write[i].rate = rate;
		}
	}
	if (!parent || !state.is_active()) {
		return;
	}
	Layer layer = _make_layer(state);
	if (!layer.node) {
		return;
	}
	layer.alpha = rate > 0 ? real_t(0) : real_t(1);
	layer.target = 1;
	layer.rate = rate;
	_apply_alpha(layer);
	layer.node->set_position(focus + layer.offset); // Before entering the tree: preprocessing emits from here.
	parent->add_child(layer.node);
	layer.node->set_emitting(true);
	layers.push_back(layer);
}

void StudioWeather3D::update(real_t p_delta, const Vector3 &p_focus) {
	focus = p_focus;
	for (int i = layers.size() - 1; i >= 0; i--) {
		Layer &layer = layers.write[i];
		layer.node->set_position(focus + layer.offset);
		if (layer.alpha != layer.target) {
			layer.alpha = layer.rate > 0 ? Math::move_toward(layer.alpha, layer.target, layer.rate * p_delta) : layer.target;
			_apply_alpha(layer);
		}
		if (layer.target <= 0 && layer.alpha <= 0) {
			_free_layer(layer);
			layers.remove_at(i);
		}
	}
}

void StudioWeather3D::finish() {
	for (int i = layers.size() - 1; i >= 0; i--) {
		Layer &layer = layers.write[i];
		layer.alpha = layer.target;
		_apply_alpha(layer);
		if (layer.target <= 0) {
			_free_layer(layer);
			layers.remove_at(i);
		}
	}
}

bool StudioWeather3D::is_fading() const {
	for (const Layer &layer : layers) {
		if (layer.alpha != layer.target || layer.target <= 0) {
			return true;
		}
	}
	return false;
}

CPUParticles3D *StudioWeather3D::get_active_emitter() const {
	for (int i = layers.size() - 1; i >= 0; i--) {
		if (layers[i].target > 0) {
			return layers[i].node;
		}
	}
	return nullptr;
}

real_t StudioWeather3D::get_active_opacity() const {
	for (int i = layers.size() - 1; i >= 0; i--) {
		if (layers[i].target > 0) {
			return layers[i].alpha;
		}
	}
	return 0;
}
