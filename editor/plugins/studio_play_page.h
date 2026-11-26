/**************************************************************************/
/*  studio_play_page.h                                                    */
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
#include "core/templates/hash_set.h"
#include "scene/gui/box_container.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/font.h"
#include "scene/resources/texture.h"

class AudioStreamPlayer;
class Button;
class CheckBox;
class Label;
class OptionButton;
class PanelContainer;
class ScrollContainer;
class TextureRect;
class Timer;
class VideoStreamPlayer;

// Studio > Play: an in-editor playtest. Plays a scene (sidescroller) or a map (top-down RPG) from the
// installment's JSON files, with movement, triggers that run events (res://events), universal doors
// between scenes and maps, and dialogue. It only reads files; it never writes them.
class StudioPlayPage : public HBoxContainer {
	GDCLASS(StudioPlayPage, HBoxContainer);

	enum Mode {
		MODE_NONE,
		MODE_SCENE, // Sidescroller, from res://scenes/<id>.json.
		MODE_MAP, // Top-down RPG, from res://maps/<id>.json.
	};

	enum FadeState {
		FADE_NONE,
		FADE_OUT, // Fading to black before an area change.
		FADE_IN, // Fading back in after it.
	};

	// A tag inside a dialogue line, applied when the typewriter reaches character `at`.
	enum TextEventType {
		EVENT_WAIT,
		EVENT_SPEED,
		EVENT_UNSKIPPABLE,
		EVENT_AUTO,
		EVENT_THOUGHT,
		EVENT_EXPRESSION,
		EVENT_VOICE,
		EVENT_SFX,
		EVENT_MUSIC,
		EVENT_CAMERA,
		EVENT_FADE_OUT,
		EVENT_FADE_IN,
	};

	struct TextEvent {
		int at = 0;
		TextEventType type = EVENT_WAIT;
		String value;
	};

	// What the running event is waiting for before its next command.
	enum EventWait {
		WAIT_NONE,
		WAIT_DIALOGUE, // A `dialogue` command's conversation.
		WAIT_CHOICE, // A `choice` command's options.
		WAIT_TIME, // `wait`, and `tint` / `animation` / `emote` with wait.
		WAIT_MOVE, // A `move` with wait.
		WAIT_FADE, // `fade`.
		WAIT_TRANSFER, // `change_area`, until the new area has faded in.
		WAIT_CUTSCENE, // `cutscene`.
	};

	// One running event (or common event) and its next command. Common events stack on top.
	struct EventFrame {
		String event_id;
		Array commands;
		int pc = 0;
	};

	// A placed cast member while the area is played; events can move, hide and animate it.
	struct Actor {
		Vector2 feet; // World pixels, bottom-center.
		String facing;
		real_t scale = 1; // Scenes: the member's own scale (Player Size doesn't apply).
		bool visible = true;
		bool moving = false;
		Vector2 target;
		real_t speed = 0; // Pixels per second while moving.
		String animation; // A named animation from an `animation` command, until anim_until.
		real_t anim_until = 0;
	};

	// A Quick Bubble or Emote Balloon over a character's head.
	struct Overhead {
		String text;
		real_t time = 0;
		bool balloon = false;
	};

	// A character's record from characters.json plus its loaded textures.
	struct CharacterVisual {
		Dictionary record;
		Ref<Texture2D> sprite; // Sidescroller sheet.
		Ref<Texture2D> rpg; // Top-down sheet.
		Ref<Texture2D> portrait;
	};

	// Project data (reloaded when the tab is shown).
	HashMap<String, CharacterVisual> characters; // By character ID.
	PackedStringArray character_ids;
	Dictionary flag_defaults; // "flags" from res://data/flags.json.
	Dictionary counter_defaults; // "counters" from res://data/flags.json (optional).
	Array start_targets; // {kind: "scene"/"map", id} for each start target item.

	// Playtest state.
	bool playing = false;
	Mode mode = MODE_NONE;
	String area_id;
	Dictionary area; // The scene or map being played.
	Vector<Ref<Texture2D>> layer_textures; // Scene: parallel to area["layers"].
	Ref<Texture2D> tileset; // Map.
	Vector<Ref<Texture2D>> prop_textures; // Map: parallel to area["props"].
	String player_id;
	Vector2 player_position; // Scene: pixels (bottom-center). Map: pixels (feet, bottom-center).
	String facing = "down"; // Map: down / up / left / right. Scene: left / right.
	bool moving = false;
	real_t anim_time = 0;
	Vector2 camera;
	Dictionary run_flags;
	Dictionary run_counters;
	Dictionary run_items; // Item ID -> count.
	Dictionary run_quests; // Quest ID -> "started" / "advanced: <step>" / "complete" / "failed".
	HashSet<String> fired_triggers; // "area:trigger" for `once` triggers that already ran.
	HashSet<String> zones_inside; // "area:trigger" for tripwires the player is standing in.
	String arrived_door; // The door the player arrived at; it can't fire until the player steps out of it.
	String current_music;
	real_t music_fade_time = 0; // `music` fade_out: seconds left, of music_fade_duration.
	real_t music_fade_duration = 0;

	// Characters while the area is played.
	HashMap<String, Actor> actors; // By character ID, from the area's placed cast.
	bool player_visible = true;
	bool player_scripted = false; // A `move` of the player is running.
	Vector2 player_target;
	real_t player_speed = 0;
	String player_animation;
	real_t player_anim_until = 0;
	HashMap<String, Overhead> overheads; // "player" or a character ID.

	// Event runtime.
	Vector<EventFrame> event_stack;
	EventWait event_wait = WAIT_NONE;
	real_t event_wait_time = 0;
	String event_wait_who; // WAIT_MOVE: "player" or a character ID.
	int event_choice_head = -1; // WAIT_CHOICE: the `choice` command's index in the top frame.
	int event_choice_cancel = -1;
	Array queued_triggers; // on_enter triggers of an area entered while an event was running.

	// Mood, shaders and screen effects (events blend them; they last until the area changes).
	real_t mood_amounts[6] = {};
	real_t mood_targets[6] = {};
	real_t mood_rates[6] = {};
	Color mood_tint = Color(1, 1, 1);
	Color mood_tint_target = Color(1, 1, 1);
	real_t mood_tint_rate = 0;
	Color screen_tint = Color(0, 0, 0, 0); // `tint`.
	Color screen_tint_target = Color(0, 0, 0, 0);
	real_t screen_tint_rate = 0;
	Color flash_color; // `tint` in flash mode.
	real_t flash_time = 0;
	real_t flash_duration = 0;

	// Fades and camera shake.
	FadeState fade_state = FADE_NONE;
	real_t fade_alpha = 0;
	String pending_kind; // Area change waiting for the fade-out to finish.
	String pending_id;
	String pending_door; // The door to arrive at, or empty for the area's Player start.
	real_t shake_time = 0;
	real_t shake_duration = 0.4;
	real_t shake_power = 4;
	// Camera framing: the area's base zoom and offsets, plus dialogue [CAMERA: ...] commands.
	real_t base_zoom = 1;
	real_t script_zoom = 1; // Eases toward script_zoom_target. Effective zoom = base_zoom * script_zoom.
	real_t script_zoom_target = 1;
	real_t zoom_speed = 1.5; // Zoom-factor change per second; Camera Zoom commands set it from their frames.
	Vector2 camera_offset; // Scene: (0, camera_offset_y). Map: (camera_offset_x, camera_offset_y).
	String camera_focus = "player"; // "player" or a placed cast member's character_id.
	bool snap_camera = true; // Jump straight to the target on area load instead of easing.
	real_t story_fade = 0; // [FADE_OUT] / [FADE_IN] from dialogue, and `fade` from events.
	real_t story_fade_target = 0;
	real_t story_fade_speed = 1; // Per second.
	Color story_fade_color = Color(0, 0, 0);

	// Dialogue state.
	bool dialogue_active = false;
	bool lock_movement = true;
	PackedStringArray run_lines;
	int run_pc = 0;
	int run_line_number = 0;
	String run_dialogue_id;
	Array pending_choices; // {label, flag, value}
	bool awaiting_choice = false;
	bool event_choice_active = false; // The choices on screen belong to an event's `choice` command.
	String run_speaker_id; // Character ID of the current line's speaker, or empty.
	String line_text;
	Vector<TextEvent> line_events;
	int next_event = 0;
	int revealed = 0;
	int ticks_per_char = 2;
	int chars_per_tick = 1;
	int tick_counter = 0;
	int wait_ticks = 0;
	bool typing = false;
	bool unskippable = false;
	bool auto_advance = false;
	int auto_wait_ticks = 0;
	PackedStringArray log_lines;

	// Left column: launch and test bar.
	OptionButton *target_option = nullptr;
	OptionButton *spawn_option = nullptr;
	OptionButton *player_option = nullptr;
	Button *play_button = nullptr;
	Button *stop_button = nullptr;
	CheckBox *debug_check = nullptr;
	VBoxContainer *flag_box = nullptr;
	Vector<CheckBox *> flag_checks; // Parallel to flag_defaults.keys().
	Label *status_label = nullptr;
	Label *log_label = nullptr;
	ScrollContainer *log_scroll = nullptr; // Fixed height, so a growing log can't resize the page.

	// Main runtime viewport.
	Control *canvas = nullptr;
	PanelContainer *dialogue_panel = nullptr;
	TextureRect *portrait_rect = nullptr;
	Ref<AtlasTexture> portrait_atlas;
	Label *speaker_label = nullptr;
	Label *text_label = nullptr;
	VBoxContainer *choice_box = nullptr; // One full-width, word-wrapped button per choice.
	Ref<FontVariation> thought_font;
	Timer *type_timer = nullptr;
	AudioStreamPlayer *music_player = nullptr;
	AudioStreamPlayer *sfx_player = nullptr;
	AudioStreamPlayer *voice_player = nullptr;
	VideoStreamPlayer *cutscene_player = nullptr;
	bool cutscene_skippable = true;
	// A door's `video` transition: the video plays, then the area changes to this target.
	bool video_transition = false;
	String video_kind;
	String video_id;
	String video_door;

	// Project data and launch bar.
	void _load_project_data(bool p_rebuild_ui);
	void _rebuild_targets();
	void _rebuild_spawns();
	void _rebuild_flags();
	void _target_selected(int p_index);
	void _reset_flags();
	void _log(const String &p_text);

	// Playtest.
	void _play_pressed();
	void _stop_pressed();
	void _stop();
	bool _enter_area(const String &p_kind, const String &p_id, const String &p_door);
	void _request_area_change(const String &p_kind, const String &p_id, const String &p_door);
	bool _transfer_to_door(const String &p_door_id);
	bool _play_video(const String &p_path, bool p_command_skippable);
	bool _play_transition_video(const String &p_path, const String &p_kind, const String &p_id, const String &p_door);
	Dictionary _get_area_start() const;
	Vector2 _area_point(int p_x, int p_y) const;
	void _play_music(const String &p_path);
	void _play_sfx(const String &p_path);
	Vector2 _get_view_size() const;
	void _update(double p_delta);
	void _move_scene_player(const Vector2 &p_input, double p_delta);
	void _move_map_player(const Vector2 &p_input, double p_delta);
	bool _is_map_blocked(const Vector2 &p_feet) const;
	Rect2 _get_zone_rect(const Dictionary &p_zone) const;
	bool _player_in_zone(const Dictionary &p_zone) const;
	void _check_zones();
	void _interact();
	void _fire_trigger(const Dictionary &p_trigger, bool p_force);
	void _take_exit(const Dictionary &p_exit);

	// Drawing.
	void _canvas_draw();
	void _draw_scene(real_t p_scale);
	void _draw_map(real_t p_scale);
	void _draw_character(const String &p_character_id, const Vector2 &p_feet, const String &p_facing, bool p_moving, real_t p_scale, real_t p_character_scale = 1.0, const String &p_animation = String());
	void _draw_overheads(real_t p_scale);
	void _draw_screen_effects();
	Vector2 _get_focus_point() const;
	String _resolve_character(const String &p_name) const;
	void _apply_camera_command(const String &p_command);
	void _draw_mood(real_t p_scale);
	void _canvas_gui_input(const Ref<InputEvent> &p_event);

	// Events (see STUDIO_SPEC.md, "Event format decisions").
	bool _start_event(const String &p_event_id, bool p_common);
	void _run_event();
	void _exec_command(const Dictionary &p_command, int p_index);
	void _event_finished();
	void _update_event_waits(double p_delta);
	void _update_actors(double p_delta);
	void _update_screen_effects(double p_delta);
	bool _evaluate_condition(const Dictionary &p_command) const;
	String _who_key(const String &p_who) const;
	void _show_event_choice(const Array &p_options, int p_cancel);
	void _event_choice_picked(int p_index);
	void _init_mood();
	void _set_mood_target(int p_effect, real_t p_amount, int p_frames);

	// Dialogue.
	void _start_dialogue(const String &p_dialogue_id);
	void _show_message(const String &p_text);
	void _end_dialogue();
	void _advance();
	void _run_until_pause();
	void _skip_to_endif();
	void _show_choices();
	void _choice_pressed(int p_index);
	void _start_line(const String &p_line);
	void _begin_typing();
	void _apply_event(const TextEvent &p_event);
	bool _apply_due_events();
	void _finish_line();
	void _type_tick();
	void _show_portrait(const String &p_expression);
	void _play_voice(const String &p_tag);
	void _set_thought_style(bool p_thought);
	void _clear_choices();

protected:
	void _notification(int p_what);

public:
	StudioPlayPage();
};
