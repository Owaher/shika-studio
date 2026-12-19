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

#include "core/math/aabb.h"
#include "core/math/transform_3d.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "editor/plugins/studio_camera_director.h"
#include "editor/plugins/studio_prop_motion.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/plugins/studio_weather_3d.h"
#include "scene/gui/box_container.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box.h"
#include "scene/resources/texture.h"

class AcceptDialog;
class AudioStreamPlayer;
class ConfirmationDialog;
class ItemList;
class LineEdit;
class SpinBox;
class TextEdit;
class Button;
class CheckBox;
class Label;
class Light3D;
class MeshInstance3D;
class Node3D;
class OptionButton;
class Sprite3D;
class StudioPropViewport;
class StudioScreenLayer;
class PanelContainer;
class RichTextLabel;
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
		MODE_SCENE_3D, // Milestone 3: a "world": "3d" scene or map, built by StudioScene3D::build.
	};

	// Playtest log colors (see STUDIO_SPEC.md, "Playtest decisions").
	enum LogKind {
		LOG_INFO,
		LOG_DIALOGUE, // Gold.
		LOG_STATE, // Switches, variables, items and quests: coral.
		LOG_WORLD, // Doors, triggers, areas and events: sky blue.
		LOG_FX, // Camera, mood, shaders, audio and cutscenes: mint.
		LOG_ERROR, // Problems: red.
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
		WAIT_SAVE_SCREEN, // `save_screen`, until the Save / Load popup closes.
		WAIT_CAMERA, // Milestone 3: a `camera_move` Smooth Slide with wait_for_completion.
		WAIT_PROP, // A `transform_prop` with wait (event_wait_who is the object ID).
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
		String condition_switch; // Stage 4C: drawn only while this Switch is condition_on (empty: always).
		bool condition_on = true;
		bool passable = false; // Maps: a solid cast member blocks the player (map "passable", or a collision command).
		// Milestone 3, 3D areas: an `npc` object. feet / target above stay unused there.
		Vector3 feet_3d;
		Vector3 target_3d;
		Node3D *node_3d = nullptr; // The object's node from StudioScene3D::build (owned by world_3d).
		Sprite3D *sprite_3d = nullptr; // Its Sprite3D.
		bool sheet_3d = false; // No texture_path: the character's sheet animates the sprite.
		String side_facing; // The last left / right, for side sheets facing up / down.
		// Phase 2.
		String visual_id; // Swap Character Sprite: the character drawn instead (empty: the actor's own ID).
		String object_id; // 3D: the npc object bound now.
		bool present = true; // 3D: false while no npc object of this actor passes its condition.
		bool ground_snap = false; // 3D, Phase 6A: scripted moves follow the ground.
		StudioScene3D::IdleRest rest; // Side Scroll: unmirrored idle after walking.
	};

	// Phase 2, 3D areas: every npc object; the actor with its handle binds to the first whose condition passes.
	struct Npc3D {
		int index = -1; // Into area["objects"].
		String object_id;
		String handle; // The character ID, or "object:<id>" without one.
	};

	// Phase 2: a passerby in a 3D crowd zone, never solid and never interactive.
	struct Walker3D {
		int zone = -1; // Into area["objects"].
		String pool;
		String character_id; // The preset's, for duplicate suppression.
		Dictionary record; // The preset's sheet in characters.json shape, for StudioScene3D::character_frame.
		Ref<Texture2D> sheet;
		bool rpg = false;
		Sprite3D *sprite = nullptr; // A child of world_3d_root.
		Color tint = Color(1, 1, 1);
		real_t opacity = 1; // The zone's, multiplied into the walker's fade.
		Vector3 feet; // Zone-local.
		Vector<Vector3> path; // Zone-local waypoints still to walk.
		String facing = "right";
		real_t speed = 1;
		real_t pause = 0;
		real_t pause_after = 0; // Stroll & pause: how long it stands at its first waypoint.
		real_t alpha = 1;
		real_t phase = 0;
		bool leaving = false; // Fading out where it is.
		bool ground_snap = false; // Phase 6A: its feet follow the ground.
		Vector3 ground_at; // Where the ground was last followed to (scene space).
		StudioScene3D::IdleRest rest;
		MeshInstance3D *shadow = nullptr; // A child of world_3d_root (Character Shadows).
	};

	// Phase 2: Set Light on a 3D light.
	struct LightBlend3D {
		Light3D *light = nullptr; // Owned by world_3d_root.
		Color from;
		Color to;
		real_t from_energy = 1;
		real_t to_energy = 1;
		real_t time = 0;
		real_t duration = 0;
	};

	// Ambience walker styles (Stage 4D Part 2), rolled per walker from the area's ambience_behavior.
	enum WalkerBehavior {
		WALK_PASS_THROUGH, // From one off-screen side across the view and out the other side.
		WALK_STROLL_PAUSE, // Into the view, a 1-3 s idle pause (looking around), then out.
		WALK_DOOR_TO_DOOR, // Between an off-screen side and a door, fading at the doorway.
	};

	// A Tier 3 ambience walker (Stage 4C.5, see STUDIO_SPEC.md, "Ambience crowds"): drawn from an NPC
	// preset, never solid and never interactive. Stage 4D Part 2: walkers only appear and vanish out of
	// view (or fading at a door), never inside the camera rect.
	struct Walker {
		Dictionary preset;
		Ref<Texture2D> sheet; // The preset's story sheet in scenes, RPG sheet on maps.
		Color tint = Color(1, 1, 1);
		real_t scale = 1;
		Vector2 feet; // World pixels, bottom-center.
		Vector<Vector2> path; // Waypoints still to walk (feet positions).
		String facing = "right";
		real_t speed = 0; // Pixels per second.
		real_t pause = 0; // Seconds left standing before the next walk.
		real_t phase = 0; // Animation offset, so walkers don't step in sync.
		int behavior = WALK_PASS_THROUGH;
		int stage = 1; // 0: walking to its stroll pause spot. 1: its last leg (out of view, or into a door).
		bool fade_at_end = false; // Walking into a door: fades out when the path ends.
		bool leaving = false; // The crowd changed or shrank: it goes as soon as it's out of view.
		real_t alpha = 1;
		real_t fade_rate = 0; // Alpha per second: + fading in at a door, - fading out.
		real_t look_time = 0; // While paused: seconds to the next look-around turn (0: none).
		real_t offscreen_time = 0; // Seconds spent out of view on its last leg.
		Size2 size; // Sprite size in world pixels, for the off-screen tests.
		Vector2 exit_dir; // Where it's heading; an exit spot that ended up in view is extended this way.
		StudioScene3D::IdleRest rest; // Scenes: unmirrored idle after walking.
	};

	// Set Light / Ray color and intensity blends (Stage 4D Part 2).
	struct LightBlend {
		int list = 0; // 0: area["lights"], 1: area["god_rays"].
		int index = -1;
		Color from;
		Color to;
		real_t from_intensity = 1;
		real_t to_intensity = 1;
		real_t time = 0;
		real_t duration = 0;
	};

	// A Quick Bubble over a character's head.
	struct Overhead {
		String text;
		real_t time = 0;
	};

	// An Emote Balloon from the Database's Balloons registry over a character's head.
	struct EmoteBalloon {
		Dictionary record;
		Ref<Texture2D> texture;
		real_t time = 0; // Seconds shown.
		real_t duration = 1;
		Sprite3D *sprite = nullptr; // 3D areas: a child of world_3d_root.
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
	bool target_picked = false; // A Start Target chosen here overrides the starting spawn until Studio closes.

	// Playtest state.
	bool playing = false;
	Mode mode = MODE_NONE;
	String area_id;
	Dictionary area; // The scene or map being played.
	Vector<Ref<Texture2D>> layer_textures; // Scene: parallel to area["layers"].
	Ref<Texture2D> tileset; // Map.
	Vector<Ref<Texture2D>> prop_textures; // Scenes and maps: parallel to area["props"].
	// Prop NPCs (Stage 4C.5 Part 3): the NPC presets and their sheets, loaded per area.
	Array prop_npc_presets;
	mutable HashMap<String, Ref<Texture2D>> npc_sheet_cache;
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
	HashSet<String> auto_armed; // "area:trigger" for autorun triggers that may still fire (Stage 4D Part 2).
	String arrived_door; // The door the player arrived at; it can't fire until the player steps out of it.
	String current_music;
	real_t music_fade_time = 0; // `music` fade_out: seconds left, of music_fade_duration.
	real_t music_fade_duration = 0;
	// Stage 4D Part 2: the Database Music entry of the current track (volume and loop points).
	real_t music_volume = 1;
	bool music_loop = false;
	real_t music_loop_start = 0;
	real_t music_loop_end = 0; // 0: the track's end.

	// Characters while the area is played.
	HashMap<String, Actor> actors; // By character ID, from the area's placed cast.
	bool player_visible = true;
	bool player_passable = false; // A collision command made the player walk through cast members.
	// Ambience crowd: the walkers and the Set Ambience Crowd overrides (both reset when the area changes).
	Vector<Walker> walkers;
	String ambience_pool_override; // Empty keeps the area's pool.
	int ambience_density_override = -1; // -1 keeps the area's density range.
	String ambience_behavior_override; // Empty keeps the area's ambience_behavior.
	bool ambience_visible = true;
	String ambience_signature; // The pool of the crowd now walking, "" for none; a change sends walkers off.
	Vector<Vector2> ambience_doors; // Feet positions of the area's doors (scenes and maps), for door_to_door.
	Vector<Dictionary> ambience_pool_presets; // The pool's presets with a sheet for this mode...
	Vector<Ref<Texture2D>> ambience_pool_sheets; // ...and those sheets.
	int ambience_target_count = 0; // Rolled within ambience_density_min..max.
	real_t ambience_spawn_timer = 0; // Seconds to the next off-screen spawn while below the target.
	bool ambience_fill_now = true; // The area just loaded under its fade: the first crowd starts in place.
	bool player_scripted = false; // A `move` of the player is running.
	Vector2 player_target;
	real_t player_speed = 0;
	String player_animation;
	real_t player_anim_until = 0;
	HashMap<String, Overhead> overheads; // "player" or a character ID.
	HashMap<String, EmoteBalloon> balloons; // The same keys.
	StudioScene3D::IdleRest player_rest;
	StudioScreenLayer *screen_layer = nullptr; // Show Image and Screen Fades, under the dialogue box.

	// Event runtime.
	Vector<EventFrame> event_stack;
	EventWait event_wait = WAIT_NONE;
	real_t event_wait_time = 0;
	String event_wait_who; // WAIT_MOVE: "player" or a character ID.
	int event_choice_head = -1; // WAIT_CHOICE: the `choice` command's index in the top frame.
	int event_choice_cancel = -1;
	Array queued_triggers; // on_enter triggers of an area entered while an event was running.
	Vector<LightBlend> light_blends;
	// Atmosphere (blur, heat, grain): the area's values, then Set Atmosphere fades (Stage 4D Part 2).
	real_t atmo_values[3] = {};
	real_t atmo_targets[3] = {};
	real_t atmo_rates[3] = {};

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
	bool input_locked = false; // Set Move Speed's Lock Movement: stays until one turns it off; saved in slots.
	real_t placeholder_time = 0; // Skip Dialogue: seconds the "Plays Here" box still shows.
	bool skip_to_choice = false; // Skip Dialogue: spoken lines are passed over up to a @choice.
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
	Button *play_button = nullptr;
	Button *stop_button = nullptr;
	CheckBox *debug_check = nullptr;
	VBoxContainer *flag_box = nullptr;
	Vector<CheckBox *> flag_checks; // Parallel to flag_defaults.keys().
	Label *status_label = nullptr;
	RichTextLabel *log_label = nullptr; // Color-coded, scrolls by itself, so a growing log can't resize the page.

	// Main runtime viewport.
	Control *canvas = nullptr;
	PanelContainer *dialogue_panel = nullptr;
	Ref<StyleBox> box_default_style; // The code-drawn box: DEFAULT and every image-less `& <BOX_ID>` box.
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

	// Save / Load (see STUDIO_SPEC.md, "Playtest decisions"): six testing slots in user://saves/<installment>.
	static constexpr int SAVE_SLOTS = 6;
	String installment_id;
	AcceptDialog *save_dialog = nullptr;
	Label *slot_labels[SAVE_SLOTS] = {};
	Button *slot_save_buttons[SAVE_SLOTS] = {};
	Button *slot_load_buttons[SAVE_SLOTS] = {};
	Label *save_reason_label = nullptr;
	ConfirmationDialog *overwrite_dialog = nullptr;
	int pending_save_slot = -1;
	bool save_from_event = false; // The popup was opened by an Open Save Screen command.
	bool suppress_on_enter = false; // Loading a slot enters its area without running on_enter triggers.

	// Test presets (res://data/test_presets.json), saved with Save All.
	Dictionary presets_file;
	Array test_presets;
	bool presets_dirty = false;
	Callable dirty_callback; // Tells the Studio plugin to refresh this tab's " *" marker.
	bool updating_preset = false;
	int current_preset = -1;
	ItemList *preset_list = nullptr;
	Button *delete_preset_button = nullptr;
	Button *launch_preset_button = nullptr;
	Control *preset_fields = nullptr;
	LineEdit *preset_name_edit = nullptr;
	SpinBox *preset_chapter_spin = nullptr;
	OptionButton *preset_area_option = nullptr;
	LineEdit *preset_door_edit = nullptr;
	TextEdit *preset_switches_edit = nullptr;
	TextEdit *preset_variables_edit = nullptr;
	TextEdit *preset_items_edit = nullptr;
	ConfirmationDialog *delete_preset_dialog = nullptr;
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
	void _log(const String &p_text, LogKind p_kind = LOG_INFO);

	// Playtest.
	void _play_pressed();
	bool _launch(const String &p_kind, const String &p_id, const String &p_door, const String &p_player, const Dictionary &p_switches, const Dictionary &p_variables, const Dictionary &p_items, const String &p_note, bool p_player_override = false);

	// Save / Load.
	String _slot_path(int p_slot) const;
	Dictionary _read_slot(int p_slot) const;
	bool _can_save(String &r_reason) const;
	void _open_save_dialog(bool p_from_event);
	void _refresh_slots();
	void _save_slot_pressed(int p_slot);
	void _overwrite_confirmed();
	void _write_slot(int p_slot);
	void _load_slot_pressed(int p_slot);

	// Test presets.
	void _load_presets();
	void _set_presets_dirty(bool p_dirty);
	bool _save_presets(); // False when saving was refused; the reason is already shown.
	Dictionary _get_preset() const;
	void _rebuild_preset_list();
	void _select_preset(int p_index);
	void _preset_selected(int p_index);
	void _fill_preset_area_option(const Dictionary &p_preset);
	void _new_preset();
	void _save_as_preset();
	void _delete_preset_pressed();
	void _delete_preset_confirmed();
	void _launch_preset();
	void _preset_name_changed(const String &p_text);
	void _preset_chapter_changed(double p_value);
	void _preset_area_selected(int p_index);
	void _preset_door_changed(const String &p_text);
	void _preset_lines_changed(TextEdit *p_edit, const String &p_key);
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
	// Maps: the solid, shown cast members the player's feet box at p_feet would overlap.
	Vector<String> _get_blocking_cast(const Vector2 &p_feet) const;
	// Prop NPCs and Quick Talk (Stage 4C.5 Part 3, see STUDIO_SPEC.md, "Prop NPCs and State Pages").
	Dictionary _get_prop_state(const Dictionary &p_prop) const; // The active State Page, by run_flags.
	// The NPC sheet and idle frame a prop shows in p_state, or false for a static image (or none).
	bool _get_prop_npc_frame(const Dictionary &p_state, Ref<Texture2D> &r_sheet, Rect2 &r_source) const;
	Vector<int> _get_blocking_props(const Vector2 &p_feet) const; // Solid, shown prop NPCs the player's feet at p_feet would overlap.
	int _find_talking_prop() const; // The nearest shown prop in reach whose page has Quick Talk lines, or -1.
	void _start_prop_talk(int p_index);
	void _start_quick_talk(const String &p_speaker, const Array &p_lines, const String &p_prop_id);
	bool _is_prop_in_reach(int p_index, const Dictionary &p_state) const;

	// Stage 4D Part 1 (see STUDIO_SPEC.md, "Hover nameplates", "Lights and god rays", "Atmosphere effects").
	// Over the canvas, in this order: lights and god rays (add-blended), the atmosphere shader, then the
	// HUD (fades, nameplates, the focus hint), which stays sharp.
	Control *ray_layer = nullptr; // Shader-drawn god rays (StudioFx::add_light_layer).
	Control *light_layer = nullptr; // Shader-drawn point lights.
	Control *atmosphere_overlay = nullptr;
	Control *hud_layer = nullptr;
	Dictionary door_titles; // Door ID -> the title of the area it's in, for door nameplates.
	void _draw_light_layer();
	void _draw_ray_layer();
	bool _is_light_on(const Dictionary &p_light) const; // Stage 4D Part 2: "enabled" and Only When Switch.
	Array _get_active_lights() const;
	void _set_shake_transform(CanvasItem *p_layer) const; // The camera shake, for a layer over the canvas.

	// Hover and click targets in Play: a shown cast member, a prop with Quick Talk, a door, or an
	// interact trigger (the smallest box under the mouse).
	enum HoverKind {
		HOVER_CAST,
		HOVER_PROP,
		HOVER_EXIT,
		HOVER_TRIGGER,
		HOVER_NPC_3D, // Phase 2: index into area["objects"].
		HOVER_TRIGGER_3D,
	};
	struct HoverTarget {
		int kind = -1;
		int index = -1; // Into props, exits or triggers.
		String actor; // The cast member's character ID.
		String name;
		Rect2 rect; // World pixels.
		bool reach = false;
	};
	HoverTarget _pick_interactable(const Vector2 &p_world) const;
	bool _can_point_and_click() const; // No dialogue, cutscene, fade or running event.
	void _click_interact(const Vector2 &p_canvas_point);
	String reach_hint_text; // "Out of reach" note near the cursor after clicking something too far away.
	Vector2 reach_hint_point;
	real_t reach_hint_time = 0;
	// After a dialogue closes, E / Enter / Space and clicks don't interact for a moment, so the press
	// that ended the text can't also open a door or talk to someone.
	real_t interact_block_time = 0;
	void _draw_hud();
	void _draw_play_nameplates(real_t p_scale);
	Color _light_tint(const Vector2 &p_world) const; // Lights with Tint Characters, at a character's feet.
	void _redraw_layers();
	Rect2 _get_zone_rect(const Dictionary &p_zone) const;
	bool _player_in_zone(const Dictionary &p_zone) const;
	void _check_zones();
	bool _check_autorun(); // Stage 4D Part 2: true when an autorun trigger started something.
	void _interact();
	void _fire_trigger(const Dictionary &p_trigger, bool p_force);
	void _take_exit(const Dictionary &p_exit);

	// Drawing.
	void _canvas_draw();
	void _draw_scene(real_t p_scale);
	void _draw_map(real_t p_scale);
	void _draw_character(const String &p_character_id, const Vector2 &p_feet, const String &p_facing, bool p_moving, real_t p_scale, real_t p_character_scale = 1.0, const String &p_animation = String(), const Color &p_modulate = Color(1, 1, 1), bool p_rested = false);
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
	// Ambience crowd (Stage 4C.5).
	String _get_ambience_signature(String &r_pool) const;
	void _get_ambience_settings(int &r_min, int &r_max, real_t &r_spawn_min, real_t &r_spawn_max, String &r_behavior) const;
	void _reset_ambience();
	void _update_ambience(double p_delta);
	// Stage 4D Part 2: off-screen walker lifecycle.
	bool _load_ambience_pool(const String &p_pool);
	void _collect_ambience_doors();
	Rect2 _get_view_rect() const; // The world rect the camera shows.
	real_t _ambience_margin() const; // Extra world pixels around the view that still count as visible.
	bool _walker_visible(const Walker &p_walker) const;
	Vector2i _feet_cell(const Vector2 &p_feet) const;
	bool _pick_offscreen_point(const Size2 &p_size, int p_side, Vector2 &r_feet) const;
	bool _make_walker(Walker &r_walker, bool p_in_place, const String &p_behavior);
	bool _plan_walker_exit(Walker &r_walker);
	bool _plan_walker_stroll(Walker &r_walker);
	bool _step_walker(Walker &r_walker, double p_delta); // True when the walker is gone.
	bool _is_walkable(int p_x, int p_y) const;
	Vector<Vector2> _find_map_path(const Vector2i &p_from, const Vector2i &p_to) const;
	void _draw_walkers(real_t p_scale);
	void _update_screen_effects(double p_delta);
	bool _evaluate_condition(const Dictionary &p_command) const;
	// Conditional visibility (Stage 4C): true when p_switch is empty or currently p_on.
	bool _switch_matches(const String &p_switch, bool p_on) const;
	// A placed cast member's, prop's or trigger's condition_switch / condition_state.
	bool _condition_met(const Dictionary &p_entity) const;
	String _who_key(const String &p_who);
	String _visual_id(const String &p_who_key) const; // The character drawn for "player" or an actor.
	void _show_event_choice(const Array &p_options, int p_cancel);
	void _event_choice_picked(int p_index);
	void _init_mood();
	void _set_mood_target(int p_effect, real_t p_amount, int p_frames);

	// Dialogue.
	void _start_dialogue(const String &p_dialogue_id, bool p_skip = false);
	void _end_placeholder();
	bool _is_free_walk_dialogue() const;
	void _close_free_walk_dialogue(const String &p_reason);
	bool _check_free_walk_exits();
	void _show_message(const String &p_text);
	void _apply_box(const String &p_id, int p_line_number); // `& <BOX_ID>` (0: a reset to DEFAULT).
	void _end_dialogue();
	void _advance();
	void _run_until_pause();
	void _skip_to_endif();
	void _show_choices();
	static void _strip_focus_rings(Control *p_control, bool p_is_root);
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

	// Milestone 3 Part 2b: 3D scenes and maps (MODE_SCENE_3D, see STUDIO_SPEC.md, "3D Play"). The world is
	// a StudioPropViewport behind the canvas; the canvas then draws only mood, bubbles and screen effects,
	// and the HUD, dialogue, choices and video stay on top.
	StudioPropViewport *world_3d = nullptr;
	Node3D *world_3d_root = nullptr; // The built area, owned by world_3d.
	Node3D *player_node_3d = nullptr; // A child of world_3d_root, with player_sprite_3d under it.
	Sprite3D *player_sprite_3d = nullptr;
	String area_kind = "scene"; // "scene" or "map": the folder area_id came from (saves, doors).
	bool free_movement = false; // The area's "movement": "free" (X and Z), else "side" (X only).
	Vector3 player_position_3d; // Metres, at the feet.
	Vector3 player_target_3d; // A scripted `move` of the player.
	real_t player_pixel_size = 0.01;
	AABB walk_bounds_3d;
	bool walk_slide_3d = false; // Phase 6A area keys, read on entry.
	bool player_ground_snap_3d = false;
	Vector3 _camera_point_3d(const String &p_who_key) const; // Who the camera tracks, inside camera_bounds.
	Vector<StudioScene3D::WalkSolid> walk_solids_3d; // The solid props' parts, in world space.
	int walk_static_count_3d = 0; // The first solids, which don't move; dynamic / pushable props follow, rebuilt each frame.
	bool moving_props_3d = false; // The area has dynamic or pushable props (see STUDIO_SPEC.md, "Physics props").
	real_t floor_height_3d = 0; // The area's floor_height.
	bool player_falling_3d = false; // Walked off a drop higher than a step.
	real_t fall_speed_3d = 0;
	StudioWeather3D weather_fx; // The 3D area's weather; its emitters live under world_3d_root.
	bool has_pending_position_3d = false; // An exit's target_position, for the area being entered.
	Vector3 pending_position_3d;
	StudioCameraDirector director;
	bool camera_follows_player = false; // The area's camera_follow_player.
	Vector3 camera_follow_offset; // The scene camera's position minus the Player Spawn's.
	// Follow to turn back on when a slide ends (Camera Reset, and zooms or reset tags while following).
	bool resume_follow = false;
	String resume_follow_target;
	Vector3 resume_follow_offset;
	real_t resume_follow_smoothing = 0;
	// Phase 2.
	bool player_overridden = false; // Swap Character Sprite (or a save of one): Player Spawns don't replace it.
	Node3D *spawn_node_3d = nullptr; // The Player Spawn's node, which walks when the player has no sheet.
	Vector<Npc3D> npcs_3d;
	Vector<Walker3D> walkers_3d;
	HashMap<int, real_t> crowd_timers; // Crowd zone object index -> seconds to its next walker.
	HashMap<String, Ref<Texture2D>> crowd_sheets;
	Array crowd_presets; // npc_presets.json, loaded per area.
	bool crowd_fill_now = true; // The area just loaded under its fade: the first crowd starts in place.
	Vector<LightBlend3D> light_blends_3d;
	// Transform Prop, by object ID (StudioPropMotion). They move this area's copy of the objects; leaving the
	// area builds it from the file again.
	HashMap<String, StudioPropMotion::Motion> prop_motions_3d;
	int click_walk_index = -1; // Walking to this object of area["objects"] after an out-of-reach click.
	String click_walk_name;
	Vector2 click_walk_point; // Where the click was, for the "out of reach" hint.
	real_t click_walk_best = 0; // The shortest distance so far, and how long it hasn't improved.
	real_t click_walk_stall = 0;

	void _load_door_titles();
	void _build_player_3d();
	void _refresh_npc_bindings_3d(); // After entering an area and after every switch change.
	bool _is_npc_active_3d(const Npc3D &p_npc) const;
	bool _npc_blocks_3d(const Vector3 &p_from, const Vector3 &p_to) const;
	bool _try_step_3d(const Vector3 &p_step); // True when the player moved.
	String _target_name_3d(const Dictionary &p_object) const;
	HoverTarget _pick_3d(const Vector2 &p_canvas_point) const;
	void _click_interact_3d(const Vector2 &p_canvas_point);
	void _use_target_3d(int p_index, const String &p_name, const Vector2 &p_hint_point);
	void _update_click_walk_3d(double p_delta);
	void _update_crowd_3d(double p_delta);
	bool _make_walker_3d(Walker3D &r_walker, int p_zone, const Dictionary &p_object, const String &p_pool, bool p_in_place, const PackedStringArray &p_present);
	void _apply_walker_3d(Walker3D &r_walker, const Transform3D &p_zone, bool p_moving);
	void _set_light_3d(const Dictionary &p_command, real_t p_seconds);
	void _update_lights_3d(double p_delta);
	void _transform_prop_3d(const Dictionary &p_command);
	void _update_prop_motions_3d(double p_delta);
	void _place_prop_3d(const Dictionary &p_object);
	void _refresh_walk_solids_3d(); // Again from the area's objects, after a prop moved or changed collision.
	void _update_moving_solids_3d(); // The moving props' solids where their bodies are now.
	// Milestone 3 QoL.
	bool rpg_sheet_3d = false; // StudioScene3D::uses_rpg_sheet(area): sprite_sheet, or free movement on Auto.
	String side_facing_3d = "right"; // The player's last left / right, for side sheets facing up / down.
	String movement_override_3d; // Set 3D Movement Mode: "side" / "free" until the area changes, else "".
	Vector<MeshInstance3D *> god_rays_3d; // The area's volumetric rays, under world_3d_root.
	real_t walk_speed_3d = 4.2; // The area's walk_speed (m/s).
	HashMap<String, real_t> speed_multipliers; // set_speed: "player" or a character ID -> x normal; kept across areas.
	HashMap<String, Vector3> object_start_3d; // Object ID -> where it stood when the area loaded (attach_to offsets).
	HashMap<String, String> object_character_3d; // NPC object ID -> its character ID (its actor).

	real_t _speed_multiplier(const String &p_who_key) const;
	Vector3 _attached_position_3d(const String &p_object_id) const; // Where an object (or "player") is now.
	Transform3D _trigger_transform_3d(const Dictionary &p_trigger) const; // With attach_to applied.
	bool _check_autorun_3d();
	bool _interact_npc_3d();

	void _clear_world_3d();
	bool _enter_area_3d(const String &p_kind, const String &p_id, const String &p_door);
	void _move_player_3d(const Vector2 &p_input, double p_delta);
	bool _blocked_3d(const Vector3 &p_feet) const;
	void _follow_ground_3d(); // Climbs or drops onto the surface under the player.
	void _update_fall_3d(double p_delta);
	Vector3 _weather_focus_3d() const;
	Vector3 _clamp_to_bounds_3d(const Vector3 &p_feet) const;
	bool _in_trigger_3d(const Dictionary &p_trigger, const Vector3 &p_feet) const;
	void _check_zones_3d();
	bool _interact_3d();
	void _take_exit_3d(const Dictionary &p_exit);
	void _update_actors_3d(double p_delta);
	void _update_camera_3d(double p_delta);
	void _sync_sprites_3d();
	void _update_sprite_highlights_3d();
	Vector3 _who_position_3d(const String &p_who_key) const;
	void _camera_zoom_3d(real_t p_factor, real_t p_seconds);
	void _camera_reset_3d(real_t p_seconds);
	void _camera_focus_3d(const String &p_who_key);
	bool _exec_command_3d(const Dictionary &p_command, const String &p_cmd, real_t p_frames_time); // True when handled.
	void _draw_overheads_3d();
	// The sheet, frame and mirroring for a character now. p_rpg: the top-down sheet (facing rows), else the
	// sidescroller sheet (faces right; left mirrors). False when the character has no such sheet.
	bool _character_frame(const String &p_character_id, const String &p_facing, bool p_moving, const String &p_animation, bool p_rpg, Ref<Texture2D> &r_texture, Rect2 &r_region, bool &r_mirror, const String &p_side_facing = String(), bool p_rested = false) const;
	void _apply_sprite_frame(Sprite3D *p_sprite, const String &p_character_id, const String &p_facing, bool p_moving, const String &p_animation, bool p_rpg, const String &p_side_facing = String(), bool p_rested = false);
	void _show_balloon(const String &p_who_key, const Dictionary &p_record, const Ref<Texture2D> &p_texture);
	void _update_balloons(real_t p_delta);
	void _draw_balloons(real_t p_scale);
	void _sync_balloons_3d();
	void _refresh_god_rays_3d();
	void _update_god_ray_boxes_3d();
	void _set_movement_3d(const String &p_movement); // Set 3D Movement Mode.

protected:
	void _notification(int p_what);

public:
	void set_installment_id(const String &p_installment_id);

	// Studio > Save All (Ctrl+S): saves test_presets.json if it has unsaved edits. Returns false when
	// saving was refused (the reason is already shown); r_summary gets what was saved.
	bool save_if_dirty(String &r_summary);
	bool has_unsaved_changes() const { return presets_dirty; }
	// Called with no arguments whenever the unsaved state changes.
	void set_dirty_callback(const Callable &p_callback);

	StudioPlayPage();
};
