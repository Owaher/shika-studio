/**************************************************************************/
/*  studio_event_previewer.cpp                                            */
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

#include "studio_event_previewer.h"

#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_balloons.h"
#include "editor/plugins/studio_dialogue_boxes.h"
#include "editor/plugins/studio_rm_glossy_screen.h" // rm-studio only.
#include "editor/plugins/studio_dialogue_editor.h"
#include "editor/plugins/studio_ui_fx.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/plugins/studio_rm_events.h" // rm-studio only.
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/plugins/studio_screen_layer.h"
#include "scene/3d/sprite_3d.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/gui/aspect_ratio_container.h"
#include "scene/gui/button.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/separator.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"

static constexpr real_t PREVIEW_FPS = 60.0; // Event `frames` count at this rate, as in Play.
static constexpr real_t WALK_SPEED_M = real_t(4.2); // Play's 420 px per second at 100 px per metre.
static constexpr real_t MOVE_SPEED_FACTORS[] = { 0.25, 0.5, 1.0, 1.5, 2.0, 3.0 }; // `move` speed 1-6.
static constexpr int MAX_COMMANDS_PER_FRAME = 500;
static constexpr real_t PREVIEW_FOLLOW_SMOOTHING = real_t(6.0); // The Play tab's follow catch-up rate.
static constexpr int MAX_LOG_LINES = 3;

static String _ep_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING || value.get_type() == Variant::STRING_NAME ? String(value) : String();
}

static double _ep_number(const Dictionary &p_dict, const String &p_key, double p_default) {
	const Variant value = p_dict.get(p_key, Variant());
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : p_default;
}

static String _ep_cmd(const Variant &p_command) {
	return p_command.get_type() == Variant::DICTIONARY ? _ep_string(p_command, "cmd") : String();
}

static bool _ep_is_head(const String &p_cmd) {
	return StudioRmEvents::is_if_head(p_cmd) || p_cmd == "choice" || p_cmd == "random_branch"; // rm-studio only: is_if_head() adds rm_if_condition.
}

static Dictionary _ep_read_json(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return Dictionary();
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(p_path));
	return parsed.get_type() == Variant::DICTIONARY ? Dictionary(parsed) : Dictionary();
}

// Removes [Tags] from a dialogue line, so the preview shows the words only.
static String _ep_strip_tags(const String &p_text) {
	String out;
	int depth = 0;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == '[') {
			depth++;
		} else if (c == ']' && depth > 0) {
			depth--;
		} else if (depth == 0) {
			out += c;
		}
	}
	return out.strip_edges();
}

// ---------------------------------------------------------------------------------------------
// Scene.

void StudioEventPreviewer::set_scene(const String &p_scene_id) {
	if (p_scene_id == scene_id && !world_dirty) {
		return;
	}
	stop();
	scene_id = p_scene_id;
	world_dirty = true;
	if (is_visible_in_tree()) {
		_build_world();
	}
}

void StudioEventPreviewer::_build_world() {
	world_dirty = false;
	scene = Dictionary();
	world = nullptr;
	movers.clear();
	prop_motions.clear();
	balloons.clear(); // Their sprites go with the world.
	walk_solids.clear();
	weather_fx.detach(); // The emitters go with the world.
	viewport->set_prop(nullptr);
	viewport->clear_environment_override();
	viewport->set_default_sun_enabled(true);

	if (scene_id.is_empty()) {
		scene_label->set_text(TTR("No Preview Scene"));
		message_label->set_text(TTR("Pick a Preview Scene above (or press Auto) to play this event in 3D."));
		message_label->show();
		_update_buttons();
		return;
	}
	String path = String("res://scenes").path_join(scene_id + ".json");
	if (!FileAccess::exists(path)) {
		path = String("res://maps").path_join(scene_id + ".json");
	}
	const Dictionary scene_data = _ep_read_json(path);
	if (scene_data.is_empty()) {
		scene_label->set_text(scene_id);
		message_label->set_text(vformat(TTR("%s can't be read."), scene_id));
		message_label->show();
		_update_buttons();
		return;
	}
	if (!StudioScene3D::is_3d(scene_data)) {
		scene_label->set_text(scene_id);
		message_label->set_text(TTR("This is a 2D area. The Event Previewer plays events in 3D scenes and maps."));
		message_label->show();
		_update_buttons();
		return;
	}
	scene = StudioScene3D::normalize(scene_data);
	world = StudioScene3D::build(scene, StudioScene3D::BuildOptions());
	StudioScene3D::collect_walk_solids(scene, walk_solids);
	floor_height = real_t(_ep_number(scene, "floor_height", 0.0));
	viewport->set_prop(world);
	viewport->set_environment_override(StudioScene3D::make_environment(scene));
	viewport->set_default_sun_enabled(Array(scene["lights"]).is_empty());
	scene_label->set_text(vformat(TTR("Scene: %s"), scene_id));
	message_label->hide();

	// Display names, so "Who" can be a name as well as a character ID.
	character_names.clear();
	const Variant list = _ep_read_json("res://data/characters.json").get("characters", Variant());
	if (list.get_type() == Variant::ARRAY) {
		const Array entries = list;
		for (int i = 0; i < entries.size(); i++) {
			if (entries[i].get_type() == Variant::DICTIONARY) {
				const String display_name = _ep_string(entries[i], "display_name");
				if (!display_name.is_empty()) {
					character_names[display_name.to_lower()] = _ep_string(entries[i], "id");
				}
			}
		}
	}
	director.cut(StudioCameraDirector::scene_camera_shot(scene));
	_apply_camera();
	weather_fx.attach(world);
	weather_fx.update(0, _weather_focus());
	weather_fx.set_weather(StudioWeather3D::scene_default(scene), 0);
	_update_buttons();
}

Vector3 StudioEventPreviewer::_weather_focus() const {
	return StudioWeather3D::view_focus(director.get_shot().get_transform(), _target_position("player"));
}

bool StudioEventPreviewer::get_view_shot(StudioCameraDirector::Shot &r_shot) const {
	if (scene.is_empty()) {
		return false;
	}
	const Transform3D view = viewport->get_camera_transform();
	r_shot.position = view.origin;
	const Vector3 euler = view.basis.get_euler();
	r_shot.rotation_deg = Vector3(Math::rad_to_deg(euler.x), Math::rad_to_deg(euler.y), Math::rad_to_deg(euler.z));
	r_shot.fov = viewport->get_camera() ? real_t(viewport->get_camera()->get_fov()) : director.get_shot().fov;
	return true;
}

// ---------------------------------------------------------------------------------------------
// Playback controls.

void StudioEventPreviewer::_log(const String &p_text) {
	log_lines.push_back(p_text);
	if (automating) {
		automation_log.push_back(p_text);
	}
	while (log_lines.size() > MAX_LOG_LINES) {
		log_lines.remove_at(0);
	}
	log_label->set_text(String("\n").join(log_lines));
}

// Puts the world back as it was built and readies a run from p_from.
void StudioEventPreviewer::_reset_run(int p_from) {
	preview_movement = String();
	_build_world();
	run_commands = commands_callback.is_valid() ? Array(commands_callback.call()) : Array();
	pc = CLAMP(p_from, 0, run_commands.size());
	last_index = -1;
	wait_kind = WAIT_NONE;
	wait_time = 0;
	wait_who = String();
	elapsed = 0;
	dialogue_index = -1;
	dialogue_panel->hide();
	fade_amount = 0;
	fade_from = 0;
	fade_to = 0;
	fade_duration = 0;
	fade_rect->set_color(Color(0, 0, 0, 0));
	screen_layer->reset();
	log_lines.clear();
	log_label->set_text(String());
}

void StudioEventPreviewer::_start(int p_from, bool p_paused) {
	_reset_run(p_from);
	if (scene.is_empty()) {
		play_state = PLAY_STOPPED;
		_update_buttons();
		return;
	}
	screen_layer->preload_images("res://events"); // So a Show Image never waits on the disk.
	// Play from a row: Transform Props above it are already done, so a door opened earlier stays open.
	for (int i = 0; i < pc; i++) {
		if (run_commands[i].get_type() == Variant::DICTIONARY && _ep_cmd(run_commands[i]) == "transform_prop") {
			_start_prop_motion(run_commands[i], true);
		}
	}
	play_state = p_paused ? PLAY_PAUSED : PLAY_RUNNING;
	set_process(play_state == PLAY_RUNNING);
	if (!p_paused) {
		StudioUiFx::play_sfx(StudioUiFx::SFX_PLAY_START);
		_run_until_wait();
	}
	_update_buttons();
	_update_time_label();
}

void StudioEventPreviewer::_play_start_pressed() {
	_start(0, false);
}

void StudioEventPreviewer::_play_selected_pressed() {
	const int from = selected_callback.is_valid() ? int(selected_callback.call()) : 0;
	_start(MAX(from, 0), false);
}

void StudioEventPreviewer::_pause_pressed() {
	if (play_state == PLAY_RUNNING) {
		play_state = PLAY_PAUSED;
	} else if (play_state == PLAY_PAUSED) {
		play_state = PLAY_RUNNING;
	}
	set_process(play_state == PLAY_RUNNING);
	_update_buttons();
}

void StudioEventPreviewer::_stop_pressed() {
	stop();
	_build_world(); // Back to the scene as placed.
}

void StudioEventPreviewer::stop() {
	play_state = PLAY_STOPPED;
	set_process(false);
	wait_kind = WAIT_NONE;
	if (dialogue_panel) {
		dialogue_panel->hide();
	}
	if (screen_layer) {
		screen_layer->reset();
	}
	_clear_balloons();
	_update_buttons();
}

// Step: finishes what is running (a slide, a walk, a wait, one dialogue line), then starts one command.
void StudioEventPreviewer::_step_pressed() {
	if (play_state == PLAY_STOPPED) {
		const int from = selected_callback.is_valid() ? int(selected_callback.call()) : 0;
		_start(MAX(from, 0), true);
		if (scene.is_empty()) {
			return;
		}
	}
	play_state = PLAY_PAUSED;
	set_process(false);
	_complete_wait();
	if (wait_kind == WAIT_NONE) {
		if (pc < run_commands.size()) {
			_exec(pc++);
		} else {
			_log(TTR("The event has finished."));
		}
	}
	_apply_camera();
	_update_buttons();
	_update_time_label();
}

void StudioEventPreviewer::_set_camera_view(bool p_camera_view) {
	camera_view = p_camera_view;
	camera_view_button->set_pressed_no_signal(camera_view);
	free_roam_button->set_pressed_no_signal(!camera_view);
	_apply_camera();
}

void StudioEventPreviewer::_update_buttons() {
	if (!play_start_button) {
		return;
	}
	const bool has_scene = !scene.is_empty();
	play_start_button->set_disabled(!has_scene);
	play_selected_button->set_disabled(!has_scene);
	step_button->set_disabled(!has_scene);
	pause_button->set_disabled(play_state == PLAY_STOPPED);
	pause_button->set_text(play_state == PLAY_PAUSED ? TTR("Resume") : TTR("Pause"));
	stop_button->set_disabled(play_state == PLAY_STOPPED);
}

void StudioEventPreviewer::_update_time_label() {
	time_label->set_text(vformat(TTR("%ss  ·  command %d / %d"), String::num(elapsed, 1), last_index + 1, run_commands.size()));
}

void StudioEventPreviewer::_apply_camera() {
	if (scene.is_empty() || !camera_view) {
		viewport->clear_camera_override();
		return;
	}
	const StudioCameraDirector::Shot &shot = director.get_shot();
	viewport->set_camera_override(shot.get_transform(), shot.fov);
}

// ---------------------------------------------------------------------------------------------
// Running.

void StudioEventPreviewer::_tick(real_t p_delta) {
	if (play_state != PLAY_RUNNING) {
		return;
	}
	elapsed += p_delta;
	_update_motion(p_delta);
	if (dialogue_index >= 0) {
		dialogue_time -= p_delta;
		if (dialogue_time <= 0) {
			_advance_dialogue();
		}
	}
	if (wait_kind == WAIT_TIME) {
		wait_time -= p_delta;
	}
	if (_wait_done()) {
		wait_kind = WAIT_NONE;
		_run_until_wait();
	}
	_apply_camera();
	_update_time_label();
}

// Camera, walkers and the fade, all by p_delta.
void StudioEventPreviewer::_update_motion(real_t p_delta) {
	const String target = director.get_tracked_target();
	director.update(p_delta, director.is_tracking() ? _target_position(_who_key(target)) : Vector3());
	for (KeyValue<String, Mover> &entry : movers) {
		Mover &mover = entry.value;
		if (!mover.node || mover.time >= mover.duration) {
			continue;
		}
		mover.time = MIN(mover.time + p_delta, mover.duration);
		mover.node->set_position(mover.from.lerp(mover.to, mover.duration > 0 ? mover.time / mover.duration : real_t(1)));
		StudioScene3D::place_character_shadow(mover.node, walk_solids, floor_height);
	}
	_update_prop_motions(p_delta);
	screen_layer->update(p_delta);
	_update_balloons(p_delta);
	if (fade_duration > 0 && fade_time < fade_duration) {
		fade_time = MIN(fade_time + p_delta, fade_duration);
		fade_amount = Math::lerp(fade_from, fade_to, fade_time / fade_duration);
	} else {
		fade_amount = fade_to;
	}
	fade_rect->set_color(Color(fade_color.r, fade_color.g, fade_color.b, fade_amount));
}

void StudioEventPreviewer::_update_balloons(real_t p_delta) {
	Vector<String> expired;
	for (KeyValue<String, Balloon> &entry : balloons) {
		Balloon &balloon = entry.value;
		balloon.time += p_delta;
		if (balloon.time >= balloon.duration) {
			expired.push_back(entry.key);
			continue;
		}
		balloon.sprite->set_visible(balloon.target->is_visible());
		const Vector3 head = balloon.target->get_position() + Vector3(0, StudioBalloons::character_height(balloon.target), 0);
		StudioBalloons::update_sprite(balloon.sprite, balloon.record, balloon.time, head);
	}
	for (const String &key : expired) {
		world->remove_child(balloons[key].sprite);
		balloons[key].sprite->queue_free();
		balloons.erase(key);
	}
}

void StudioEventPreviewer::_clear_balloons() {
	for (const KeyValue<String, Balloon> &entry : balloons) {
		world->remove_child(entry.value.sprite);
		entry.value.sprite->queue_free();
	}
	balloons.clear();
}

bool StudioEventPreviewer::_wait_done() const {
	switch (wait_kind) {
		case WAIT_NONE:
			return true;
		case WAIT_TIME:
			return wait_time <= 0;
		case WAIT_CAMERA:
			return !director.is_moving(); // A slide or a zoom.
		case WAIT_DIALOGUE:
			return dialogue_index < 0;
		case WAIT_MOVE: {
			const Mover *mover = movers.getptr(wait_who);
			return !mover || mover->time >= mover->duration;
		}
		case WAIT_FADE:
			return fade_duration <= 0 || fade_time >= fade_duration;
		case WAIT_PROP: {
			const StudioPropMotion::Motion *motion = prop_motions.getptr(wait_who);
			return !motion || motion->finished();
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Transform Prop (StudioPropMotion).

void StudioEventPreviewer::_place_prop(const String &p_object_id) {
	const Dictionary object = StudioPropMotion::find_object(scene.get("objects", Array()), p_object_id);
	Node3D *node = object.is_empty() ? nullptr : StudioScene3D::editable_object_node(world, object); // Out of its tile batch, if in one.
	StudioScene3D::place_object_node(node, object);
}

bool StudioEventPreviewer::_start_prop_motion(const Dictionary &p_command, bool p_snap) {
	const String target = _ep_string(p_command, "target");
	Dictionary object = StudioPropMotion::find_object(scene.get("objects", Array()), target);
	if (object.is_empty() || !StudioPropMotion::is_movable_kind(_ep_string(object, "kind"))) {
		_log(vformat(TTR("Transform Prop: no prop, tile or sprite \"%s\" in this scene."), target));
		return false;
	}
	StudioPropMotion::Motion motion = StudioPropMotion::start(object, p_command);
	if (p_snap || motion.duration <= 0) {
		StudioPropMotion::finish(motion, object);
		_place_prop(target);
		prop_motions.erase(target);
		walk_solids.clear();
		StudioScene3D::collect_walk_solids(scene, walk_solids);
		return true;
	}
	prop_motions[target] = motion; // A newer motion replaces one still running, from where it got to.
	return true;
}

void StudioEventPreviewer::_update_prop_motions(real_t p_delta) {
	if (prop_motions.is_empty()) {
		return;
	}
	const Array objects = scene.get("objects", Array());
	Vector<String> ended;
	for (KeyValue<String, StudioPropMotion::Motion> &entry : prop_motions) {
		Dictionary object = StudioPropMotion::find_object(objects, entry.key);
		if (object.is_empty()) {
			ended.push_back(entry.key);
			continue;
		}
		if (StudioPropMotion::step(entry.value, p_delta, object)) {
			ended.push_back(entry.key);
		}
		_place_prop(entry.key);
	}
	if (!ended.is_empty()) {
		for (const String &id : ended) {
			prop_motions.erase(id);
		}
		walk_solids.clear();
		StudioScene3D::collect_walk_solids(scene, walk_solids); // Collision follows the prop once it's done.
	}
}

bool StudioEventPreviewer::_prop_motions_active() const {
	return !prop_motions.is_empty();
}

// Step: jumps whatever is in progress to its end (a dialogue moves on by one line).
void StudioEventPreviewer::_complete_wait() {
	if (dialogue_index >= 0) {
		_advance_dialogue();
		if (dialogue_index >= 0) {
			return; // More lines: Step shows them one at a time.
		}
	}
	director.finish();
	for (KeyValue<String, Mover> &entry : movers) {
		Mover &mover = entry.value;
		if (mover.node && mover.time < mover.duration) {
			mover.time = mover.duration;
			mover.node->set_position(mover.to);
			StudioScene3D::place_character_shadow(mover.node, walk_solids, floor_height);
		}
	}
	if (!prop_motions.is_empty()) {
		const Array objects = scene.get("objects", Array());
		for (KeyValue<String, StudioPropMotion::Motion> &entry : prop_motions) {
			Dictionary object = StudioPropMotion::find_object(objects, entry.key);
			if (!object.is_empty()) {
				StudioPropMotion::finish(entry.value, object);
				_place_prop(entry.key);
			}
		}
		prop_motions.clear();
		walk_solids.clear();
		StudioScene3D::collect_walk_solids(scene, walk_solids);
	}
	screen_layer->finish();
	_clear_balloons();
	fade_time = fade_duration;
	fade_amount = fade_to;
	fade_rect->set_color(Color(fade_color.r, fade_color.g, fade_color.b, fade_amount));
	wait_time = 0;
	wait_kind = WAIT_NONE;
}

void StudioEventPreviewer::_run_until_wait() {
	int budget = MAX_COMMANDS_PER_FRAME;
	while (play_state == PLAY_RUNNING && wait_kind == WAIT_NONE && pc < run_commands.size() && budget-- > 0) {
		_exec(pc++);
	}
	if (play_state == PLAY_RUNNING && wait_kind == WAIT_NONE && pc >= run_commands.size()) {
		play_state = PLAY_PAUSED; // Keep the last frame on screen; Stop resets the scene.
		set_process(weather_fx.is_fading() || screen_layer->is_animating() || !balloons.is_empty() || _prop_motions_active());
		_log(TTR("The event has finished."));
		_update_buttons();
	}
}

int StudioEventPreviewer::_block_end(int p_from) const {
	int depth = 0;
	for (int i = p_from + 1; i < run_commands.size(); i++) {
		const String cmd = _ep_cmd(run_commands[i]);
		if (_ep_is_head(cmd)) {
			depth++;
		} else if (cmd == "end") {
			if (depth == 0) {
				return i;
			}
			depth--;
		}
	}
	return run_commands.size();
}

int StudioEventPreviewer::_first_when(int p_head) const {
	int depth = 0;
	for (int i = p_head + 1; i < run_commands.size(); i++) {
		const String cmd = _ep_cmd(run_commands[i]);
		if (_ep_is_head(cmd)) {
			depth++;
		} else if (cmd == "end") {
			if (depth == 0) {
				return i;
			}
			depth--;
		} else if (cmd == "when" && depth == 0) {
			return i;
		}
	}
	return run_commands.size();
}

String StudioEventPreviewer::_who_key(const String &p_who) const {
	const String who = p_who.strip_edges();
	if (who.is_empty() || who.to_lower() == "player") {
		return "player";
	}
	const HashMap<String, String>::ConstIterator found = character_names.find(who.to_lower());
	return found ? found->value : who;
}

// "player": the player spawn. Otherwise an NPC whose character_id matches, else an object with that ID
// or name.
Node3D *StudioEventPreviewer::_node_for(const String &p_who_key) const {
	if (scene.is_empty() || !world) {
		return nullptr;
	}
	const Array objects = scene["objects"];
	String object_id;
	for (int pass = 0; pass < 2 && object_id.is_empty(); pass++) {
		for (int i = 0; i < objects.size() && object_id.is_empty(); i++) {
			const Dictionary object = objects[i];
			const String kind = _ep_string(object, "kind");
			if (pass == 0) {
				if ((p_who_key == "player" && kind == "player_spawn") || (kind == "npc" && _ep_string(object, "character_id").to_lower() == p_who_key.to_lower())) {
					object_id = _ep_string(object, "id");
				}
			} else if (_ep_string(object, "id") == p_who_key || _ep_string(object, "name").to_lower() == p_who_key.to_lower()) {
				object_id = _ep_string(object, "id");
			}
		}
	}
	return StudioScene3D::find_object_node(world, object_id);
}

Vector3 StudioEventPreviewer::_spawn_position() const {
	const Array objects = scene.get("objects", Array());
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		if (_ep_string(object, "kind") == "player_spawn") {
			return StudioScene3D::get_vec3(object, "position");
		}
	}
	const Variant start = scene.get("start", Variant());
	return start.get_type() == Variant::DICTIONARY ? Vector3(_ep_number(start, "x", 0), 0, _ep_number(start, "z", 0)) : Vector3();
}

Vector3 StudioEventPreviewer::_target_position(const String &p_who_key) const {
	const Node3D *node = _node_for(p_who_key);
	return node ? node->get_position() : Vector3();
}

void StudioEventPreviewer::_exec(int p_index) {
	if (p_index < 0 || p_index >= run_commands.size() || run_commands[p_index].get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary command = run_commands[p_index];
	const String cmd = _ep_cmd(command);
	last_index = p_index;
	if (command_started_callback.is_valid()) {
		command_started_callback.call(p_index);
	}

	if (cmd == "if") {
		return; // The preview takes the first branch: run on into its body.
	}
	if (StudioRmEvents::is_rm_command(cmd)) {
		// rm-studio only: no /root/RMSurvival here. rm_if_condition takes its first branch, like if.
		_log(vformat(TTR("Reality's Mirage %s%s: runs in the game only; %s."), cmd, StudioRmEvents::describe(command), cmd == "rm_if_condition" ? TTR("previewing its first branch") : TTR("skipped")));
		return;
	}
	if (cmd == "choice" || cmd == "random_branch") {
		pc = _first_when(p_index) + 1; // The first option's body.
		return;
	}
	if (cmd == "else" || cmd == "when") {
		pc = _block_end(p_index) + 1; // The first branch is done: skip the rest of the block.
		return;
	}
	if (cmd == "end" || cmd == "comment") {
		return;
	}
	if (cmd == "stop") {
		pc = run_commands.size();
		return;
	}
	if (cmd == "camera_move") {
		String error;
		const StudioCameraDirector::Shot shot = StudioCameraDirector::resolve_move(scene, command, director.get_shot(), error);
		if (!error.is_empty()) {
			_log(error);
		}
		const real_t duration = real_t(_ep_number(command, "duration", 1.0));
		if (_ep_string(command, "mode") == "smooth_slide" && duration > 0) {
			director.slide(shot, duration, StudioCameraDirector::ease_from_string(_ep_string(command, "ease")));
			if (bool(command.get("wait_for_completion", true))) {
				wait_kind = WAIT_CAMERA;
			}
		} else {
			director.cut(shot);
		}
		if (bool(command.get("follow_player", false))) {
			director.follow_after_move("player", PREVIEW_FOLLOW_SMOOTHING); // Keeps this framing as the player walks.
		}
		return;
	}
	if (cmd == "camera_zoom_3d") {
		// An optical zoom: only the fov blends; a follow keeps going.
		const real_t fov_value = real_t(_ep_number(command, "fov", 0.0));
		const real_t factor = MAX(real_t(_ep_number(command, "zoom_factor", 2.0)), real_t(0.01));
		const real_t target_fov = fov_value > 0 ? fov_value : StudioCameraDirector::scene_camera_shot(scene).fov / factor;
		const real_t duration = MAX(real_t(_ep_number(command, "duration", 0.5)), real_t(0));
		director.zoom_to(target_fov, duration, StudioCameraDirector::ease_from_string(_ep_string(command, "ease")));
		if (duration > 0 && bool(command.get("wait_for_completion", true))) {
			wait_kind = WAIT_CAMERA;
		}
		return;
	}
	if (cmd == "camera_follow") {
		const String target = _who_key(_ep_string(command, "target_id"));
		if (bool(command.get("enabled", true)) && !_node_for(target)) {
			_log(vformat(TTR("Camera Follow: %s isn't in this scene."), _ep_string(command, "target_id")));
		}
		director.set_follow(bool(command.get("enabled", true)), target, StudioScene3D::get_vec3(command, "offset", Vector3(0, 1.8, 7)), real_t(_ep_number(command, "smoothing", 4.0)));
		return;
	}
	if (cmd == "camera_zoom") {
		const real_t factor = CLAMP(real_t(_ep_number(command, "factor", 1.0)), real_t(0.25), real_t(4.0));
		director.zoom_to(StudioCameraDirector::scene_camera_shot(scene).fov / factor, real_t(_ep_number(command, "frames", 30)) / PREVIEW_FPS, StudioCameraDirector::EASE_IN_OUT);
		return;
	}
	if (cmd == "camera_reset") {
		// Back to the scene camera's rotation and fov, at its spawn offset from where the player is now; it
		// follows the player again when the scene's Camera Follows Player is on.
		StudioCameraDirector::Shot shot = StudioCameraDirector::scene_camera_shot(scene);
		shot.position = _target_position("player") + (shot.position - _spawn_position());
		director.slide(shot, real_t(_ep_number(command, "frames", 30)) / PREVIEW_FPS, StudioCameraDirector::EASE_IN_OUT);
		if (bool(scene.get("camera_follow_player", true))) {
			director.follow_after_move("player", PREVIEW_FOLLOW_SMOOTHING);
		}
		return;
	}
	if (cmd == "weather_3d") {
		// Step shows the result at once; a running preview fades.
		const real_t transition = play_state == PLAY_RUNNING ? MAX(real_t(_ep_number(command, "transition", 1.0)), real_t(0)) : real_t(0);
		weather_fx.update(0, _weather_focus());
		weather_fx.set_weather(StudioWeather3D::state_from_dict(command), transition);
		return;
	}
	if (cmd == "set_speed") {
		const Variant lock = command.get("lock_movement", Variant());
		if (lock.get_type() == Variant::BOOL) {
			// The preview has no player input to lock; Play does it.
			_log(bool(lock) ? TTR("Set Move Speed: player movement locked.") : TTR("Set Move Speed: player movement unlocked."));
		} else {
			_log(TTR("Set Move Speed (no effect in the preview)."));
		}
		return;
	}
	if (cmd == "set_movement_3d") {
		preview_movement = _ep_string(command, "movement") == "free" ? "free" : "side";
		_log(vformat(TTR("3D movement: %s (until the area changes)."), preview_movement == "free" ? TTR("Free (X/Z)") : TTR("Side (X)")));
		return;
	}
	if (cmd == "wait") {
		wait_kind = WAIT_TIME;
		wait_time = real_t(MAX(_ep_number(command, "frames", 60), 1.0)) / PREVIEW_FPS;
		return;
	}
	if (cmd == "fade") {
		fade_color = Color::html(_ep_string(command, "color").is_empty() ? String("#000000") : _ep_string(command, "color"));
		fade_from = fade_amount;
		fade_to = _ep_string(command, "direction") == "in" ? real_t(0) : real_t(1);
		fade_time = 0;
		fade_duration = real_t(_ep_number(command, "frames", 30)) / PREVIEW_FPS;
		wait_kind = WAIT_FADE;
		return;
	}
	if (StudioScreenLayer::is_screen_command(cmd)) {
		String error;
		const real_t seconds = screen_layer->run(command, error);
		if (!error.is_empty()) {
			_log(error);
		}
		if (bool(command.get("wait", true)) && seconds > 0) {
			wait_kind = WAIT_TIME;
			wait_time = seconds;
		}
		return;
	}
	if (cmd == "emote") {
		const String who = _who_key(_ep_string(command, "who"));
		Node3D *node = _node_for(who);
		if (!node) {
			_log(vformat(TTR("Emote: %s isn't in this scene."), _ep_string(command, "who")));
			return;
		}
		const String balloon_id = _ep_string(command, "balloon");
		Balloon balloon;
		balloon.record = StudioBalloons::find(balloon_id);
		balloon.sprite = balloon.record.is_empty() ? nullptr : StudioBalloons::make_sprite(balloon.record);
		if (!balloon.sprite) {
			_log(vformat(balloon.record.is_empty() ? TTR("Emote: no balloon \"%s\" in the Database.") : TTR("Emote: balloon \"%s\" has no readable texture."), balloon_id));
			return;
		}
		balloon.target = node;
		balloon.duration = StudioBalloons::duration(balloon.record);
		if (balloons.has(who)) {
			world->remove_child(balloons[who].sprite);
			balloons[who].sprite->queue_free();
		}
		world->add_child(balloon.sprite);
		balloons[who] = balloon;
		_update_balloons(0);
		if (bool(command.get("wait", true))) {
			wait_kind = WAIT_TIME;
			wait_time = balloon.duration;
		}
		return;
	}
	if (cmd == "dialogue") {
		if (_start_dialogue(_ep_string(command, "title"), command.get("skip_dialogue", false).booleanize())) {
			wait_kind = WAIT_DIALOGUE;
		}
		return;
	}
	if (cmd == "bubble") {
		dialogue_speakers.clear();
		dialogue_texts.clear();
		dialogue_speakers.push_back(_ep_string(command, "who"));
		dialogue_texts.push_back(_ep_strip_tags(_ep_string(command, "text")));
		dialogue_index = 0;
		_show_dialogue_line();
		return; // Bubbles don't hold the event.
	}
	if (cmd == "set_character") {
		// The node keeps its own place in the scene; only its sprite changes. Play from Start puts it back.
		const String who = _who_key(_ep_string(command, "who"));
		const String character_id = _ep_string(command, "character_id");
		Node3D *node = _node_for(who);
		Sprite3D *sprite = node ? Object::cast_to<Sprite3D>(node->get_node_or_null(NodePath("Sprite"))) : nullptr;
		if (!sprite) {
			_log(vformat(TTR("Swap Character Sprite: %s isn't in this scene."), _ep_string(command, "who")));
			return;
		}
		const Dictionary characters = StudioScene3D::load_characters();
		if (!characters.has(character_id)) {
			_log(vformat(TTR("Swap Character Sprite: no character %s."), character_id));
			return;
		}
		const Dictionary record = characters[character_id];
		bool rpg = false;
		Dictionary settings = scene.duplicate();
		if (!preview_movement.is_empty()) {
			settings["movement"] = preview_movement;
		}
		const Ref<Texture2D> sheet = StudioScene3D::character_sheet(record, StudioScene3D::uses_rpg_sheet(settings), rpg);
		Rect2 region;
		bool mirror = false;
		if (!StudioScene3D::character_frame(record, sheet, rpg, rpg ? "down" : "right", false, String(), 0, region, mirror)) {
			_log(vformat(TTR("Swap Character Sprite: %s has no sprite sheet."), character_id));
			return;
		}
		sprite->set_texture(sheet);
		sprite->set_region_enabled(true);
		sprite->set_region_rect(region);
		sprite->set_flip_h(mirror);
		sprite->set_position(Vector3(0, region.size.y * sprite->get_pixel_size() * 0.5, 0));
		return;
	}
	if (cmd == "move" || cmd == "set_position" || cmd == "visibility") {
		const String who = _who_key(_ep_string(command, "who"));
		Node3D *node = _node_for(who);
		if (!node) {
			_log(vformat(TTR("%s: %s isn't in this scene."), cmd, _ep_string(command, "who")));
			return;
		}
		if (cmd == "visibility") {
			node->set_visible(bool(command.get("visible", true)));
			return;
		}
		if (!command.has("position")) {
			_log(vformat(TTR("%s has no 3D Position; the preview skips it."), cmd));
			return;
		}
		const Vector3 to = StudioScene3D::get_vec3(command, "position");
		if (cmd == "set_position") {
			movers.erase(who);
			node->set_position(to);
			StudioScene3D::place_character_shadow(node, walk_solids, floor_height);
			return;
		}
		const int speed_index = CLAMP(int(_ep_number(command, "speed", 3)), 1, 6) - 1;
		Mover mover;
		mover.node = node;
		mover.from = node->get_position();
		mover.to = to;
		mover.duration = mover.from.distance_to(to) / (WALK_SPEED_M * MOVE_SPEED_FACTORS[speed_index]);
		movers[who] = mover;
		if (bool(command.get("wait", true))) {
			wait_kind = WAIT_MOVE;
			wait_who = who;
		}
		return;
	}
	if (cmd == "transform_prop") {
		const String target = _ep_string(command, "target");
		if (_start_prop_motion(command, false) && prop_motions.has(target) && bool(command.get("wait", true))) {
			wait_kind = WAIT_PROP;
			wait_who = target;
		}
		return;
	}
	_log(vformat(TTR("Skipped %s (no effect in the preview)."), cmd));
}

// ---------------------------------------------------------------------------------------------
// Dialogue box.

bool StudioEventPreviewer::_start_dialogue(const String &p_title, bool p_skip) {
	const String key = p_title.strip_edges().to_lower();
	const Array dialogues = StudioDialogueEditor::list_dialogues();
	for (int i = 0; i < dialogues.size(); i++) {
		const Dictionary entry = dialogues[i];
		if (key.is_empty() || String(entry.get("title", "")).strip_edges().to_lower() != key) {
			continue;
		}
		dialogue_speakers.clear();
		dialogue_texts.clear();
		dialogue_box_ids.clear();
		const Variant script_value = entry.get("script", Variant());
		const Array script_lines = script_value.get_type() == Variant::ARRAY ? Array(script_value) : Array();
		int first = 0;
		if (p_skip) {
			// The test placeholder, then (like the first branch of a choice) whatever follows the first @choice.
			dialogue_speakers.push_back(String());
			dialogue_texts.push_back(vformat(TTR("(%s) Plays Here"), String(entry.get("title", p_title))));
			dialogue_box_ids.push_back(StudioDialogueBoxes::DEFAULT_ID);
			first = script_lines.size();
			for (int l = 0; l < script_lines.size(); l++) {
				if (String(script_lines[l]).strip_edges().begins_with("@choice")) {
					first = l;
					_log(vformat(TTR("Skipped dialogue %s up to its choices; the preview takes the first."), p_title));
					break;
				}
			}
		}
		// `& <BOX_ID>` lines switch the box for the spoken lines after them; every dialogue starts on DEFAULT.
		// Lines before `first` (skipped) still set the box.
		String box_id = StudioDialogueBoxes::DEFAULT_ID;
		for (int l = 0; l < script_lines.size(); l++) {
			const String line = String(script_lines[l]).strip_edges();
			String directive;
			if (StudioDialogueBoxes::parse_directive(line, directive)) {
				box_id = directive;
				if (!StudioDialogueBoxes::is_known(directive)) {
					_log(vformat(TTR("Dialogue %s line %d: no dialogue box \"%s\"; the default box is used."), p_title, l + 1, directive));
				}
				continue;
			}
			if (l < first || line.is_empty() || line.begins_with("@") || line.begins_with("#")) {
				continue; // Headers, @set / @choice and notes aren't shown.
			}
			const int colon = line.find(":");
			String speaker;
			String text = line;
			if (colon > 0 && colon < 48) {
				speaker = _ep_strip_tags(line.substr(0, colon));
				text = line.substr(colon + 1);
			}
			text = _ep_strip_tags(text);
			if (!text.is_empty()) {
				dialogue_speakers.push_back(speaker);
				dialogue_texts.push_back(text);
				dialogue_box_ids.push_back(box_id);
			}
		}
		if (dialogue_texts.is_empty()) {
			_log(vformat(TTR("Dialogue \"%s\" has no spoken lines."), p_title));
			return false;
		}
		dialogue_index = 0;
		_show_dialogue_line();
		return true;
	}
	_log(vformat(TTR("No dialogue has the Title \"%s\"."), p_title));
	return false;
}

void StudioEventPreviewer::_show_dialogue_line() {
	if (dialogue_index < 0 || dialogue_index >= dialogue_texts.size()) {
		dialogue_index = -1;
		dialogue_panel->hide();
		return;
	}
	const String speaker = dialogue_speakers[dialogue_index];
	speaker_label->set_text(speaker);
	speaker_label->set_visible(!speaker.is_empty());
	line_label->set_text(dialogue_texts[dialogue_index]);
	const String box_id = dialogue_index < dialogue_box_ids.size() ? dialogue_box_ids[dialogue_index] : String(StudioDialogueBoxes::DEFAULT_ID);
	dialogue_panel->add_theme_style_override(SceneStringName(panel), StudioDialogueBoxes::style_for(box_id, box_default_style, EDSCALE));
	StudioRmGlossyScreen::apply(dialogue_panel, box_id, EDSCALE); // rm-studio only: the RM glossy screen (RM_SCREEN and glossy boxes).
	dialogue_panel->show();
	// About the time it takes to read: a second plus 40 ms per character.
	dialogue_time = 1.0 + 0.04 * dialogue_texts[dialogue_index].length();
}

void StudioEventPreviewer::_advance_dialogue() {
	if (dialogue_index < 0) {
		return;
	}
	dialogue_index++;
	_show_dialogue_line();
}

void StudioEventPreviewer::_viewport_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->is_pressed() && button->get_button_index() == MouseButton::LEFT && dialogue_index >= 0) {
		_advance_dialogue(); // Clicking the view moves the dialogue on, as in Play.
		viewport->accept_event();
	}
}

void StudioEventPreviewer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_PROCESS: {
			const real_t delta = real_t(get_process_delta_time());
			_tick(delta);
			if (!scene.is_empty()) {
				weather_fx.update(delta, _weather_focus());
			}
			if (play_state != PLAY_RUNNING) {
				// A finished event: its last fades and balloons still play out.
				screen_layer->update(delta);
				_update_balloons(delta);
				if (play_state == PLAY_PAUSED && pc >= run_commands.size()) {
					_update_prop_motions(delta); // Props still moving without wait finish their motion.
				}
				if (!weather_fx.is_fading() && !screen_layer->is_animating() && balloons.is_empty() && !_prop_motions_active()) {
					set_process(false);
				}
			}
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (!is_visible_in_tree()) {
				stop();
			} else if (world_dirty) {
				_build_world();
			}
		} break;
	}
}

// ---------------------------------------------------------------------------------------------
// Construction.

StudioEventPreviewer::StudioEventPreviewer() {
	HBoxContainer *toolbar = memnew(HBoxContainer);
	add_child(toolbar);
	Label *heading = memnew(Label);
	heading->set_text(TTRC("Event Previewer"));
	toolbar->add_child(heading);
	scene_label = memnew(Label);
	scene_label->set_text(TTRC("No Preview Scene"));
	scene_label->add_theme_color_override(SceneStringName(font_color), Color(0.7, 0.7, 0.7));
	toolbar->add_child(scene_label);
	toolbar->add_child(memnew(VSeparator));

	const auto add_button = [&](const String &p_text, const String &p_tip) {
		Button *button = memnew(Button);
		button->set_text(p_text);
		button->set_tooltip_text(p_tip);
		toolbar->add_child(button);
		return button;
	};
	play_start_button = add_button(TTRC("Play from Start"), TTRC("Reset the scene and play the event from its first command."));
	play_start_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventPreviewer::_play_start_pressed));
	play_selected_button = add_button(TTRC("Play from Selected"), TTRC("Reset the scene and play from the selected command."));
	play_selected_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventPreviewer::_play_selected_pressed));
	pause_button = add_button(TTRC("Pause"), TTRC("Pause or resume."));
	pause_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventPreviewer::_pause_pressed));
	stop_button = add_button(TTRC("Stop"), TTRC("Stop and put the scene back as it was placed."));
	stop_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventPreviewer::_stop_pressed));
	step_button = add_button(TTRC("Step Next"), TTRC("Finish what is running (a slide, a walk, a wait or one dialogue line), then start the next command."));
	step_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventPreviewer::_step_pressed));
	toolbar->add_child(memnew(VSeparator));

	Ref<ButtonGroup> view_group;
	view_group.instantiate();
	camera_view_button = add_button(TTRC("Camera View"), TTRC("See the event through its camera (Camera Move, Follow and the scene camera)."));
	camera_view_button->set_toggle_mode(true);
	camera_view_button->set_button_group(view_group);
	camera_view_button->set_pressed_no_signal(true);
	camera_view_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventPreviewer::_set_camera_view).bind(true));
	free_roam_button = add_button(TTRC("Free Roam"), TTRC("Fly around (hold the right button, W A S D, Q / E). Frame a shot, then use Camera Move's \"Use Previewer Camera\"."));
	free_roam_button->set_toggle_mode(true);
	free_roam_button->set_button_group(view_group);
	free_roam_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventPreviewer::_set_camera_view).bind(false));

	time_label = memnew(Label);
	time_label->set_h_size_flags(SIZE_EXPAND_FILL);
	time_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	toolbar->add_child(time_label);

	// The 16:9 view, with the fade and the dialogue box over it.
	AspectRatioContainer *aspect = memnew(AspectRatioContainer);
	aspect->set_ratio(16.0 / 9.0);
	aspect->set_stretch_mode(AspectRatioContainer::STRETCH_FIT);
	aspect->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(aspect);
	viewport = memnew(StudioPropViewport);
	viewport->set_grid_visible(false);
	viewport->connect(SceneStringName(gui_input), callable_mp(this, &StudioEventPreviewer::_viewport_input));
	aspect->add_child(viewport);
	fade_rect = memnew(ColorRect);
	fade_rect->set_color(Color(0, 0, 0, 0));
	fade_rect->set_mouse_filter(MOUSE_FILTER_IGNORE);
	aspect->add_child(fade_rect);
	screen_layer = memnew(StudioScreenLayer);
	aspect->add_child(screen_layer);
	Control *overlay = memnew(Control);
	overlay->set_mouse_filter(MOUSE_FILTER_IGNORE);
	aspect->add_child(overlay);

	dialogue_panel = memnew(PanelContainer);
	dialogue_panel->set_mouse_filter(MOUSE_FILTER_IGNORE);
	Ref<StyleBoxFlat> box_style;
	box_style.instantiate();
	box_style->set_bg_color(Color(0.05, 0.05, 0.12, 0.88));
	box_style->set_border_color(Color(0.85, 0.85, 0.95));
	box_style->set_border_width_all(1 * EDSCALE);
	box_style->set_corner_radius_all(4 * EDSCALE);
	box_style->set_content_margin_all(8 * EDSCALE);
	box_default_style = box_style; // This preview's own compact code-drawn box: DEFAULT and image-less boxes.
	dialogue_panel->add_theme_style_override(SceneStringName(panel), box_style);
	overlay->add_child(dialogue_panel);
	dialogue_panel->set_anchors_and_offsets_preset(PRESET_BOTTOM_WIDE);
	dialogue_panel->set_offset(SIDE_LEFT, 12 * EDSCALE);
	dialogue_panel->set_offset(SIDE_RIGHT, -12 * EDSCALE);
	dialogue_panel->set_offset(SIDE_TOP, -84 * EDSCALE);
	dialogue_panel->set_offset(SIDE_BOTTOM, -10 * EDSCALE);
	VBoxContainer *dialogue_box = memnew(VBoxContainer);
	dialogue_box->set_mouse_filter(MOUSE_FILTER_IGNORE);
	dialogue_panel->add_child(dialogue_box);
	speaker_label = memnew(Label);
	speaker_label->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.85, 0.4));
	dialogue_box->add_child(speaker_label);
	line_label = memnew(Label);
	line_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	dialogue_box->add_child(line_label);
	dialogue_panel->hide();

	message_label = memnew(Label);
	message_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	message_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	message_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	message_label->set_mouse_filter(MOUSE_FILTER_IGNORE);
	overlay->add_child(message_label);
	message_label->set_anchors_and_offsets_preset(PRESET_FULL_RECT);

	log_label = memnew(Label);
	log_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	log_label->add_theme_color_override(SceneStringName(font_color), Color(0.75, 0.75, 0.75));
	add_child(log_label);

	set_process(false);
	_update_buttons();
	_update_time_label();
}

// ---------------------------------------------------------------------------------------------
// Automation.

bool StudioEventPreviewer::is_previewed_command(const String &p_cmd) {
	// Keep beside _exec(): the commands it handles. Branch heads are reported separately.
	static const char *HANDLED[] = { "if", "choice", "random_branch", "else", "when", "end", "comment", "stop",
		"camera_move", "camera_zoom_3d", "camera_follow", "camera_zoom", "camera_reset", "weather_3d", "set_speed",
		"set_movement_3d", "wait", "fade", "emote", "dialogue", "bubble", "set_character", "move", "set_position",
		"visibility", "transform_prop" };
	for (const char *handled : HANDLED) {
		if (p_cmd == handled) {
			return true;
		}
	}
	return StudioScreenLayer::is_screen_command(p_cmd);
}

bool StudioEventPreviewer::automation_start(const String &p_scene_id, const Array &p_commands) {
	automating = true;
	automation_log.clear();
	scene_id = p_scene_id;
	world_dirty = true;
	_reset_run(0);
	if (scene.is_empty()) {
		return false;
	}
	screen_layer->preload_images("res://events");
	run_commands = p_commands.duplicate(true);
	play_state = PLAY_RUNNING;
	_run_until_wait();
	set_process(false);
	return true;
}

void StudioEventPreviewer::automation_step(real_t p_delta, real_t p_dialogue_seconds) {
	if (dialogue_index >= 0) {
		dialogue_time = MIN(dialogue_time, p_dialogue_seconds);
	}
	if (play_state == PLAY_RUNNING) {
		_tick(p_delta);
	} else {
		_update_motion(p_delta);
	}
	if (!scene.is_empty()) {
		weather_fx.update(p_delta, _weather_focus());
	}
	set_process(false);
}

Dictionary StudioEventPreviewer::automation_state(const PackedStringArray &p_object_ids) const {
	const auto xyz = [](const Vector3 &p_value) {
		Array result;
		result.push_back(Math::snapped(p_value.x, real_t(0.001)));
		result.push_back(Math::snapped(p_value.y, real_t(0.001)));
		result.push_back(Math::snapped(p_value.z, real_t(0.001)));
		return result;
	};
	const StudioCameraDirector::Shot &shot = director.get_shot();
	Dictionary camera;
	camera["position"] = xyz(shot.position);
	camera["rotation_deg"] = xyz(shot.rotation_deg);
	camera["fov"] = Math::snapped(shot.fov, real_t(0.001));
	Dictionary objects;
	for (const String &id : p_object_ids) {
		if (id == "player") { // The player, wherever the event has walked them (the spawn's node).
			Dictionary entry;
			entry["position"] = xyz(_target_position("player"));
			entry["visible"] = true;
			objects[id] = entry;
			continue;
		}
		const Node3D *node = world ? StudioScene3D::find_object_node(world, id) : nullptr;
		if (node) {
			Dictionary entry;
			entry["position"] = xyz(node->get_position());
			entry["visible"] = node->is_visible();
			objects[id] = entry;
		}
	}
	Dictionary state;
	state["command_index"] = last_index;
	state["camera"] = camera;
	state["objects"] = objects;
	state["fade"] = Math::snapped(fade_amount, real_t(0.001));
	state["dialogue"] = dialogue_index >= 0;
	return state;
}
