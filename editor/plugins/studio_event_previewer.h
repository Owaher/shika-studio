/**************************************************************************/
/*  studio_event_previewer.h                                              */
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
#include "editor/plugins/studio_camera_director.h"
#include "editor/plugins/studio_prop_motion.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/plugins/studio_weather_3d.h"
#include "scene/gui/box_container.h"
#include "scene/resources/style_box.h"

class Button;
class ColorRect;
class InputEvent;
class Label;
class Node3D;
class PanelContainer;
class Sprite3D;
class StudioScreenLayer;
class StudioPropViewport;

// The Event Previewer embedded in Studio > Events (Milestone 3, see STUDIO_SPEC.md, "Event Previewer"):
// plays the open event in its Preview Scene (a 3D scene built by StudioScene3D::build) through the
// shared StudioCameraDirector. It runs Camera Move / Follow / Reset / Zoom, Move / Set Position /
// Show-Hide on placed objects, Transform Prop, Weather, Wait, Fade, Screen Fade Out / In, Show / Hide Image, Emote Balloons
// and a simple dialogue box. If and choices take their first
// branch; every other command is listed as skipped. Nothing is written: switches, items and files are
// never touched.
class StudioEventPreviewer : public VBoxContainer {
	GDCLASS(StudioEventPreviewer, VBoxContainer);

	enum PlayState {
		PLAY_STOPPED,
		PLAY_RUNNING,
		PLAY_PAUSED,
	};

	enum WaitKind {
		WAIT_NONE,
		WAIT_TIME,
		WAIT_CAMERA,
		WAIT_DIALOGUE,
		WAIT_MOVE,
		WAIT_FADE,
		WAIT_PROP, // A Transform Prop with wait (wait_who is the object ID).
	};

	struct Mover {
		Node3D *node = nullptr;
		Vector3 from;
		Vector3 to;
		real_t time = 0.0;
		real_t duration = 0.0;
	};

	struct Balloon {
		Dictionary record;
		Node3D *target = nullptr;
		Sprite3D *sprite = nullptr; // A child of world.
		real_t time = 0.0;
		real_t duration = 1.0;
	};

	// The scene.
	String scene_id;
	bool world_dirty = true; // scene_id changed since the world was built.
	Dictionary scene; // Normalized; empty when there is no 3D scene to show.
	Node3D *world = nullptr; // Owned by the viewport.
	StudioWeather3D weather_fx; // Its emitters live under world.
	Vector<StudioScene3D::WalkSolid> walk_solids; // Where moved characters' shadows lie.
	real_t floor_height = 0.0;
	HashMap<String, Balloon> balloons; // By who key.
	String preview_movement; // Set 3D Movement Mode during this run: "side" / "free", else "".
	HashMap<String, String> character_names; // Lowercase display name -> character ID.

	// The run.
	Array run_commands;
	int pc = 0; // The next command.
	int last_index = -1; // The command most recently started.
	PlayState play_state = PLAY_STOPPED;
	WaitKind wait_kind = WAIT_NONE;
	real_t wait_time = 0.0;
	String wait_who;
	real_t elapsed = 0.0;
	StudioCameraDirector director;
	bool camera_view = true;
	HashMap<String, Mover> movers; // By who key ("player" or an object ID).
	// Transform Prop, by object ID. They move the scene's in-memory objects; the world is rebuilt from the
	// file on every Play, Restart and Stop, so props go back to where they were placed.
	HashMap<String, StudioPropMotion::Motion> prop_motions;
	PackedStringArray log_lines;
	bool automating = false;
	PackedStringArray automation_log; // Every log line of an automated run.

	// Dialogue box: one speaker and text per line, shown for a time or until clicked.
	PackedStringArray dialogue_speakers;
	PackedStringArray dialogue_texts;
	PackedStringArray dialogue_box_ids; // Each spoken line's `& <BOX_ID>` box (DEFAULT until one switches it).
	Ref<StyleBox> box_default_style; // This preview's compact code-drawn box.
	int dialogue_index = -1;
	real_t dialogue_time = 0.0;

	// Fade.
	real_t fade_from = 0.0;
	real_t fade_to = 0.0;
	real_t fade_time = 0.0;
	real_t fade_duration = 0.0;
	real_t fade_amount = 0.0;
	Color fade_color = Color(0, 0, 0);

	Callable commands_callback; // () -> Array: the open event's commands.
	Callable selected_callback; // () -> int: the selected command index (-1: none).
	Callable command_started_callback; // (int): the command the preview just started.

	// UI.
	Label *scene_label = nullptr;
	Button *play_start_button = nullptr;
	Button *play_selected_button = nullptr;
	Button *pause_button = nullptr;
	Button *stop_button = nullptr;
	Button *step_button = nullptr;
	Button *camera_view_button = nullptr;
	Button *free_roam_button = nullptr;
	Label *time_label = nullptr;
	StudioPropViewport *viewport = nullptr;
	ColorRect *fade_rect = nullptr;
	StudioScreenLayer *screen_layer = nullptr; // Show Image and Screen Fades, under the dialogue box.
	PanelContainer *dialogue_panel = nullptr;
	Label *speaker_label = nullptr;
	Label *line_label = nullptr;
	Label *message_label = nullptr; // Over the viewport when there is nothing to show.
	Label *log_label = nullptr;

	void _log(const String &p_text);
	void _build_world();
	void _reset_run(int p_from);
	void _start(int p_from, bool p_paused);
	void _play_start_pressed();
	void _play_selected_pressed();
	void _pause_pressed();
	void _stop_pressed();
	void _step_pressed();
	void _set_camera_view(bool p_camera_view);
	void _update_buttons();
	void _update_time_label();
	void _apply_camera();
	Vector3 _weather_focus() const;
	void _tick(real_t p_delta);
	void _update_motion(real_t p_delta);
	// Transform Prop: starts (or, p_snap, jumps to the end of) a motion; true if the object was found.
	bool _start_prop_motion(const Dictionary &p_command, bool p_snap);
	void _update_prop_motions(real_t p_delta);
	bool _prop_motions_active() const;
	void _place_prop(const String &p_object_id); // Puts the object's node where its in-memory copy says.
	void _update_balloons(real_t p_delta);
	void _clear_balloons();
	bool _wait_done() const;
	void _complete_wait();
	void _run_until_wait();
	void _exec(int p_index);
	int _block_end(int p_from) const; // The "end" closing the block whose body or branch starts after p_from.
	int _first_when(int p_head) const;
	String _who_key(const String &p_who) const;
	Node3D *_node_for(const String &p_who_key) const;
	Vector3 _target_position(const String &p_who_key) const;
	Vector3 _spawn_position() const; // The scene's Player Spawn (where the scene camera's offset is measured from).
	bool _start_dialogue(const String &p_title, bool p_skip = false); // p_skip: the test placeholder.
	void _show_dialogue_line();
	void _advance_dialogue();
	void _viewport_input(const Ref<InputEvent> &p_event);

protected:
	void _notification(int p_what);

public:
	// The scene ID (res://scenes/<id>.json, else res://maps/<id>.json); "" shows a hint. Stops a run.
	void set_scene(const String &p_scene_id);
	void stop();
	// The camera the viewport shows now (Camera View or Free Roam). False when there is no 3D scene.
	bool get_view_shot(StudioCameraDirector::Shot &r_shot) const;

	void set_commands_callback(const Callable &p_callback) { commands_callback = p_callback; }
	void set_selected_callback(const Callable &p_callback) { selected_callback = p_callback; }
	void set_command_started_callback(const Callable &p_callback) { command_started_callback = p_callback; }

	// Automation (StudioAI preview_event, backend "studio"): nothing processes by itself; the caller advances
	// the time. automation_start() is false when the area isn't a 3D one.
	bool automation_start(const String &p_scene_id, const Array &p_commands);
	void automation_step(real_t p_delta, real_t p_dialogue_seconds);
	bool automation_finished() const { return play_state != PLAY_RUNNING; }
	Dictionary automation_state(const PackedStringArray &p_object_ids) const;
	PackedStringArray get_automation_log() const { return automation_log; }
	static bool is_previewed_command(const String &p_cmd); // Whether _exec() does something with it.

	StudioEventPreviewer();
};
