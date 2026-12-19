/**************************************************************************/
/*  studio_events_page.cpp                                                */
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


#include "studio_events_page.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_camera_director.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_dock_window.h"
#include "editor/plugins/studio_dialogue_editor.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/plugins/studio_event_previewer.h"
#include "editor/plugins/studio_video_render_dialog.h"
#include "editor/plugins/studio_folder_tree.h"
#include "editor/plugins/studio_npc_generator.h" // StudioNpc::list_pools() for Set Ambience Crowd.
#include "editor/plugins/studio_prop_motion.h"
#include "editor/plugins/studio_rm_flow_graph.h" // rm-studio only.
#include "editor/plugins/studio_rm_events.h" // rm-studio only.
#include "editor/plugins/studio_ui_fx.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/scroll_container.h"
#include "scene/main/window.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"

static constexpr const char *EVENTS_DIR = "res://events";
static constexpr const char *CHARACTERS_PATH = "res://data/characters.json";
static constexpr const char *FLAGS_PATH = "res://data/flags.json";
static constexpr int EVENT_SCHEMA_VERSION = 1;
static constexpr int MAX_CHOICE_OPTIONS = 6;
static constexpr int MAX_RANDOM_BRANCHES = 4; // Random Branch (Stage 4D Part 2): 2 to 4 weighted branches.
static constexpr const char *EVENT_DRAG_TYPE = "studio_event_commands";

using CommandSpec = StudioEventsPage::CommandSpec;
using ParamSpec = StudioEventsPage::ParamSpec;

// Event Commands, in popup order (see STUDIO_SPEC.md, "Event format decisions").
// else / when / end are block rows, written by the editor and never picked from the popup.
static const CommandSpec COMMANDS[] = {
	{ "dialogue", TTRC("Dialogues & Text..."), TTRC("Text"), StudioEventsPage::CATEGORY_DIALOGUE },
	{ "choice", TTRC("Show Choice Branch..."), TTRC("Show Choices"), StudioEventsPage::CATEGORY_DIALOGUE },
	{ "bubble", TTRC("Show Quick Bubble..."), TTRC("Quick Bubble"), StudioEventsPage::CATEGORY_DIALOGUE },
	{ "set_flag", TTRC("Control Switches..."), TTRC("Control Switches"), StudioEventsPage::CATEGORY_PROGRESSION },
	{ "set_counter", TTRC("Control Variables..."), TTRC("Control Variables"), StudioEventsPage::CATEGORY_PROGRESSION },
	{ "quest", TTRC("Update Quest..."), TTRC("Update Quest"), StudioEventsPage::CATEGORY_PROGRESSION },
	{ "item", TTRC("Give / Take Item..."), TTRC("Item"), StudioEventsPage::CATEGORY_PROGRESSION },
	{ "if", TTRC("If Condition..."), TTRC("If"), StudioEventsPage::CATEGORY_FLOW },
	{ "random_branch", TTRC("Random Branch..."), TTRC("Random Branch"), StudioEventsPage::CATEGORY_FLOW }, // Stage 4D Part 2.
	{ "common_event", TTRC("Run Common Event..."), TTRC("Common Event"), StudioEventsPage::CATEGORY_FLOW },
	{ "wait", TTRC("Wait..."), TTRC("Wait"), StudioEventsPage::CATEGORY_FLOW },
	{ "stop", TTRC("Stop Event"), TTRC("Stop Event"), StudioEventsPage::CATEGORY_FLOW },
	{ "comment", TTRC("Comment..."), TTRC("Comment"), StudioEventsPage::CATEGORY_FLOW },
	{ "camera_zoom", TTRC("Camera Zoom..."), TTRC("Camera Zoom"), StudioEventsPage::CATEGORY_CAMERA },
	{ "camera_focus", TTRC("Camera Focus..."), TTRC("Camera Focus"), StudioEventsPage::CATEGORY_CAMERA },
	{ "camera_shake", TTRC("Camera Shake..."), TTRC("Camera Shake"), StudioEventsPage::CATEGORY_CAMERA },
	{ "camera_reset", TTRC("Camera Reset"), TTRC("Camera Reset"), StudioEventsPage::CATEGORY_CAMERA },
	{ "camera_move", TTRC("Camera Move (3D)..."), TTRC("Camera Move"), StudioEventsPage::CATEGORY_CAMERA }, // Milestone 3.
	{ "camera_follow", TTRC("Camera Follow (3D)..."), TTRC("Camera Follow"), StudioEventsPage::CATEGORY_CAMERA }, // Milestone 3.
	{ "camera_zoom_3d", TTRC("Camera Zoom (3D)..."), TTRC("Camera Zoom (3D)"), StudioEventsPage::CATEGORY_CAMERA }, // Milestone 3 QoL.
	{ "mood_preset", TTRC("Set Mood Preset..."), TTRC("Mood Preset"), StudioEventsPage::CATEGORY_CAMERA },
	{ "shader", TTRC("Set Shader Effect..."), TTRC("Shader Effect"), StudioEventsPage::CATEGORY_CAMERA },
	{ "fade", TTRC("Fade Screen Out/In"), TTRC("Fade Screen"), StudioEventsPage::CATEGORY_CAMERA },
	{ "set_light", TTRC("Set Light / Ray..."), TTRC("Set Light / Ray"), StudioEventsPage::CATEGORY_CAMERA }, // Stage 4D Part 2.
	{ "set_atmosphere", TTRC("Set Atmosphere..."), TTRC("Set Atmosphere"), StudioEventsPage::CATEGORY_CAMERA }, // Stage 4D Part 2.
	{ "weather_3d", TTRC("Set Weather / Ambience FX..."), TTRC("Weather / Ambience FX"), StudioEventsPage::CATEGORY_CAMERA },
	{ "tint", TTRC("Tint/Flash Screen..."), TTRC("Tint/Flash Screen"), StudioEventsPage::CATEGORY_CAMERA },
	{ "move", TTRC("Move Character / Player..."), TTRC("Move"), StudioEventsPage::CATEGORY_CHARACTERS },
	{ "set_position", TTRC("Set Character Position..."), TTRC("Set Position"), StudioEventsPage::CATEGORY_CHARACTERS },
	{ "set_speed", TTRC("Set Move Speed..."), TTRC("Set Move Speed"), StudioEventsPage::CATEGORY_CHARACTERS }, // Milestone 3 QoL.
	{ "set_movement_3d", TTRC("Set 3D Movement Mode..."), TTRC("3D Movement Mode"), StudioEventsPage::CATEGORY_CHARACTERS },
	{ "set_character", TTRC("Swap Character Sprite..."), TTRC("Swap Character Sprite"), StudioEventsPage::CATEGORY_CHARACTERS }, // Phase 2.
	{ "transform_prop", TTRC("Transform Prop (Move / Rotate / Scale)..."), TTRC("Transform Prop"), StudioEventsPage::CATEGORY_CHARACTERS }, // 3D areas.
	{ "animation", TTRC("Play Character Animation..."), TTRC("Animation"), StudioEventsPage::CATEGORY_CHARACTERS },
	{ "emote", TTRC("Show Emote Balloon..."), TTRC("Emote Balloon"), StudioEventsPage::CATEGORY_CHARACTERS },
	{ "visibility", TTRC("Show / Hide Character..."), TTRC("Show / Hide"), StudioEventsPage::CATEGORY_CHARACTERS },
	{ "collision", TTRC("Set Character Collision..."), TTRC("Set Collision"), StudioEventsPage::CATEGORY_CHARACTERS },
	{ "ambience", TTRC("Set Ambience Crowd..."), TTRC("Ambience Crowd"), StudioEventsPage::CATEGORY_CHARACTERS },
	{ "change_area", TTRC("Change Area (Door Transfer)..."), TTRC("Change Area"), StudioEventsPage::CATEGORY_AUDIO },
	{ "screen_fade_out", TTRC("Screen Fade Out..."), TTRC("Screen Fade Out"), StudioEventsPage::CATEGORY_AUDIO },
	{ "screen_fade_in", TTRC("Screen Fade In..."), TTRC("Screen Fade In"), StudioEventsPage::CATEGORY_AUDIO },
	{ "show_image", TTRC("Show Image..."), TTRC("Show Image"), StudioEventsPage::CATEGORY_AUDIO },
	{ "hide_image", TTRC("Hide Image..."), TTRC("Hide Image"), StudioEventsPage::CATEGORY_AUDIO },
	{ "music", TTRC("Play/Fade Music..."), TTRC("Music"), StudioEventsPage::CATEGORY_AUDIO },
	{ "sfx", TTRC("Play SFX..."), TTRC("Play SFX"), StudioEventsPage::CATEGORY_AUDIO },
	{ "cutscene", TTRC("Play Cutscene Video..."), TTRC("Cutscene"), StudioEventsPage::CATEGORY_AUDIO },
	{ "minigame", TTRC("Start Minigame..."), TTRC("Minigame"), StudioEventsPage::CATEGORY_AUDIO },
	{ "save_screen", TTRC("Open Save Screen"), TTRC("Open Save Screen"), StudioEventsPage::CATEGORY_AUDIO },
	{ "title_screen", TTRC("Return to Title"), TTRC("Return to Title"), StudioEventsPage::CATEGORY_AUDIO },
	// rm-studio only: Reality's Mirage (studio_rm_events.*; the game runs them against /root/RMSurvival).
	{ "rm_set_zone", TTRC("Set Temperature Zone..."), TTRC("RM Zone"), StudioEventsPage::CATEGORY_RM },
	{ "rm_run_action", TTRC("Run Exploration Action / Rest..."), TTRC("RM Action"), StudioEventsPage::CATEGORY_RM },
	{ "rm_campfire", TTRC("Campfire Control..."), TTRC("RM Campfire"), StudioEventsPage::CATEGORY_RM },
	{ "rm_trio_action", TTRC("Trio & Pushcart Action..."), TTRC("RM Trio"), StudioEventsPage::CATEGORY_RM },
	{ "rm_if_condition", TTRC("If Survival Condition..."), TTRC("If RM"), StudioEventsPage::CATEGORY_RM },
};

static constexpr const char *CATEGORY_TITLES[] = {
	TTRC("1. Dialogue & Text"),
	TTRC("2. Progression & Switches"),
	TTRC("3. Flow Control"),
	TTRC("4. Camera, Mood & Shaders"),
	TTRC("5. Characters & Movement"),
	TTRC("6. Audio, Cutscenes & Transitions"),
	TTRC("7. Reality's Mirage"), // rm-studio only.
};

static const Color CATEGORY_COLORS[] = {
	Color(0.55, 0.8, 1.0), // Dialogue & Text
	Color(1.0, 0.8, 0.4), // Progression & Flags
	Color(0.8, 0.62, 1.0), // Flow Control
	Color(0.45, 0.9, 0.8), // Camera, Mood & Shaders
	Color(1.0, 0.65, 0.45), // Characters & Movement
	Color(1.0, 0.55, 0.75), // Audio, Cutscenes & Transitions
	Color(0.6, 0.85, 1.0), // rm-studio only: Reality's Mirage
};
static const Color COMMENT_COLOR = Color(0.55, 0.75, 0.55);
static const Color UNKNOWN_COLOR = Color(0.55, 0.55, 0.55);
static const Color INSERT_COLOR = Color(0.7, 0.7, 0.7);
static const Color STRIPE_COLORS[] = { Color(0.12, 0.12, 0.15), Color(0.155, 0.155, 0.19) };

// Parameters per command, in parameter-popup order. Units follow STUDIO_SPEC.md.
static const ParamSpec PARAMS[] = {
	{ "dialogue", "title", TTRC("Title"), StudioEventsPage::PARAM_STRING, "", 0, 0, "" },
	{ "dialogue", "lock_movement", TTRC("Lock Movement"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "dialogue", "skip_dialogue", TTRC("Skip Dialogue (Test Placeholder)"), StudioEventsPage::PARAM_BOOL, "false", 0, 0, "" },
	{ "choice", "options", TTRC("Options (one per line)"), StudioEventsPage::PARAM_OPTIONS, "Yes\nNo", 0, 0, "" },
	{ "choice", "cancel", TTRC("Esc Picks (-1: none)"), StudioEventsPage::PARAM_INT, "-1", -1, MAX_CHOICE_OPTIONS - 1, "" },
	{ "bubble", "who", TTRC("Who"), StudioEventsPage::PARAM_WHO, "player", 0, 0, "" },
	{ "bubble", "text", TTRC("Text"), StudioEventsPage::PARAM_TEXT, "", 0, 0, "" },
	{ "bubble", "frames", TTRC("Frames"), StudioEventsPage::PARAM_INT, "120", 1, 1200, "" },
	{ "set_flag", "flag", TTRC("Switch"), StudioEventsPage::PARAM_FLAG, "", 0, 0, "" },
	{ "set_flag", "value", TTRC("Value (on)"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "set_counter", "counter", TTRC("Variable"), StudioEventsPage::PARAM_COUNTER, "", 0, 0, "" },
	{ "set_counter", "op", TTRC("Operation"), StudioEventsPage::PARAM_ENUM, "set", 0, 0, "set|add|sub" },
	{ "set_counter", "value", TTRC("Value"), StudioEventsPage::PARAM_INT, "0", -9999, 9999, "" },
	{ "quest", "quest_id", TTRC("Quest ID"), StudioEventsPage::PARAM_QUEST, "", 0, 0, "" },
	{ "quest", "action", TTRC("Action"), StudioEventsPage::PARAM_ENUM, "start", 0, 0, "start|advance|complete|fail" },
	{ "quest", "step", TTRC("Step"), StudioEventsPage::PARAM_QUEST_STEP, "", 0, 0, "" },
	{ "item", "item_id", TTRC("Item ID"), StudioEventsPage::PARAM_ITEM, "", 0, 0, "" },
	{ "item", "action", TTRC("Action"), StudioEventsPage::PARAM_ENUM, "give", 0, 0, "give|take" },
	{ "item", "count", TTRC("Count"), StudioEventsPage::PARAM_INT, "1", 1, 999, "" },
	{ "if", "kind", TTRC("Check"), StudioEventsPage::PARAM_ENUM, "flag", 0, 0, "flag|counter|item|quest" },
	{ "if", "key", TTRC("Switch / Variable / Item / Quest"), StudioEventsPage::PARAM_CONDITION, "", 0, 0, "" },
	{ "if", "op", TTRC("Compare"), StudioEventsPage::PARAM_ENUM, "==", 0, 0, "==|!=|>=|<=|>|<" },
	{ "if", "value", TTRC("Value"), StudioEventsPage::PARAM_STRING, "true", 0, 0, "" },
	{ "if", "has_else", TTRC("Else Branch"), StudioEventsPage::PARAM_BOOL, "false", 0, 0, "" },
	{ "random_branch", "branches", TTRC("Branches (2-4)"), StudioEventsPage::PARAM_INT, "2", 2, MAX_RANDOM_BRANCHES, "" },
	{ "random_branch", "weight_1", TTRC("Weight 1"), StudioEventsPage::PARAM_INT, "50", 0, 1000, "" },
	{ "random_branch", "weight_2", TTRC("Weight 2"), StudioEventsPage::PARAM_INT, "50", 0, 1000, "" },
	{ "random_branch", "weight_3", TTRC("Weight 3 (3+ branches)"), StudioEventsPage::PARAM_INT, "50", 0, 1000, "" },
	{ "random_branch", "weight_4", TTRC("Weight 4 (4 branches)"), StudioEventsPage::PARAM_INT, "50", 0, 1000, "" },
	{ "common_event", "event_id", TTRC("Event"), StudioEventsPage::PARAM_EVENT, "", 0, 0, "" },
	{ "wait", "frames", TTRC("Frames (60 = 1 second)"), StudioEventsPage::PARAM_INT, "60", 1, 6000, "" },
	{ "comment", "text", TTRC("Comment"), StudioEventsPage::PARAM_TEXT, "", 0, 0, "" },
	{ "camera_zoom", "factor", TTRC("Zoom Factor"), StudioEventsPage::PARAM_FLOAT, "1.3", 0.25, 4.0, "" },
	{ "camera_zoom", "frames", TTRC("Frames"), StudioEventsPage::PARAM_INT, "30", 0, 600, "" },
	{ "camera_focus", "who", TTRC("Focus On"), StudioEventsPage::PARAM_WHO, "player", 0, 0, "" },
	{ "camera_focus", "frames", TTRC("Frames"), StudioEventsPage::PARAM_INT, "30", 0, 600, "" },
	{ "camera_shake", "power", TTRC("Power"), StudioEventsPage::PARAM_INT, "5", 1, 9, "" },
	{ "camera_shake", "frames", TTRC("Frames"), StudioEventsPage::PARAM_INT, "30", 1, 600, "" },
	{ "camera_reset", "frames", TTRC("Frames"), StudioEventsPage::PARAM_INT, "30", 0, 600, "" },
	// Milestone 3 (see STUDIO_SPEC.md, "3D camera commands"). Seconds, not frames.
	{ "camera_move", "mode", TTRC("Mode"), StudioEventsPage::PARAM_ENUM, "cut", 0, 0, "cut|smooth_slide" },
	{ "camera_move", "marker_id", TTRC("Camera Angle Marker"), StudioEventsPage::PARAM_MARKER, "", 0, 0, "" },
	{ "camera_move", "position", TTRC("Position (no marker)"), StudioEventsPage::PARAM_VEC3, "0,1.6,9", -10000, 10000, "" },
	{ "camera_move", "rotation_deg", TTRC("Rotation (no marker)"), StudioEventsPage::PARAM_VEC3, "-4,0,0", -360, 360, "" },
	{ "camera_move", "fov", TTRC("FOV (no marker)"), StudioEventsPage::PARAM_FLOAT, "30", 1, 179, "" },
	{ "camera_move", "duration", TTRC("Duration (seconds, Smooth Slide)"), StudioEventsPage::PARAM_FLOAT, "1", 0, 60, "" },
	{ "camera_move", "ease", TTRC("Ease"), StudioEventsPage::PARAM_ENUM, "in_out", 0, 0, "linear|in_out|out|in" },
	{ "camera_move", "wait_for_completion", TTRC("Wait Until Done"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "camera_move", "follow_player", TTRC("Follow Player After Move"), StudioEventsPage::PARAM_BOOL, "false", 0, 0, "" }, // Milestone 3 QoL.
	// Milestone 3 QoL: an optical zoom (fov only; position, rotation and any follow are kept).
	{ "camera_zoom_3d", "zoom_factor", TTRC("Zoom Factor (x the scene camera)"), StudioEventsPage::PARAM_FLOAT, "2", 0.1, 20, "" },
	{ "camera_zoom_3d", "fov", TTRC("Exact FOV (0: use the factor)"), StudioEventsPage::PARAM_FLOAT, "0", 0, 179, "" },
	{ "camera_zoom_3d", "duration", TTRC("Duration (seconds)"), StudioEventsPage::PARAM_FLOAT, "0.5", 0, 60, "" },
	{ "camera_zoom_3d", "ease", TTRC("Ease"), StudioEventsPage::PARAM_ENUM, "in_out", 0, 0, "linear|in_out|out|in" },
	{ "camera_zoom_3d", "wait_for_completion", TTRC("Wait Until Done"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "camera_follow", "enabled", TTRC("Enabled"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "camera_follow", "target_id", TTRC("Follow"), StudioEventsPage::PARAM_WHO, "player", 0, 0, "" },
	{ "camera_follow", "offset", TTRC("Offset (m)"), StudioEventsPage::PARAM_VEC3, "0,1.8,7", -1000, 1000, "" },
	{ "camera_follow", "smoothing", TTRC("Smoothing (0: snap)"), StudioEventsPage::PARAM_FLOAT, "4", 0, 60, "" },
	{ "mood_preset", "preset", TTRC("Preset"), StudioEventsPage::PARAM_MOOD, "neutral", 0, 0, "" },
	{ "mood_preset", "frames", TTRC("Blend Frames"), StudioEventsPage::PARAM_INT, "60", 0, 600, "" },
	{ "shader", "effect", TTRC("Effect"), StudioEventsPage::PARAM_ENUM, "vignette", 0, 0, "vignette|fog|dust|rain|color_grade|glow" },
	{ "shader", "enabled", TTRC("Enabled"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "shader", "amount", TTRC("Amount"), StudioEventsPage::PARAM_FLOAT, "0.5", 0.0, 1.0, "" },
	{ "shader", "frames", TTRC("Blend Frames"), StudioEventsPage::PARAM_INT, "30", 0, 600, "" },
	{ "fade", "direction", TTRC("Direction"), StudioEventsPage::PARAM_ENUM, "out", 0, 0, "out|in" },
	{ "fade", "frames", TTRC("Frames"), StudioEventsPage::PARAM_INT, "30", 0, 600, "" },
	{ "fade", "color", TTRC("Color"), StudioEventsPage::PARAM_COLOR, "#000000", 0, 0, "" },
	{ "set_light", "target", TTRC("Light / Ray ID"), StudioEventsPage::PARAM_LIGHT, "", 0, 0, "" },
	{ "set_light", "enabled", TTRC("Enabled"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "set_light", "change_color", TTRC("Change Color"), StudioEventsPage::PARAM_BOOL, "false", 0, 0, "" },
	{ "set_light", "color", TTRC("Color"), StudioEventsPage::PARAM_COLOR, "#ffd9a0", 0, 0, "" },
	{ "set_light", "intensity", TTRC("Intensity (-1: keep)"), StudioEventsPage::PARAM_FLOAT, "-1", -1, 2, "" },
	{ "set_light", "frames", TTRC("Blend Frames"), StudioEventsPage::PARAM_INT, "0", 0, 600, "" },
	{ "set_light", "change_ray", TTRC("Change God Ray (3D spot / omni)"), StudioEventsPage::PARAM_BOOL, "false", 0, 0, "" },
	{ "set_light", "god_ray", TTRC("God Ray On"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "set_light", "ray_opacity", TTRC("Ray Opacity (-1: keep)"), StudioEventsPage::PARAM_FLOAT, "-1", -1, 1, "" },
	// Transform Prop (StudioPropMotion): absolute targets, or offsets from where the prop is (scale multiplies).
	{ "transform_prop", "target", TTRC("Prop / Object ID"), StudioEventsPage::PARAM_PROP, "", 0, 0, "" },
	{ "transform_prop", "mode", TTRC("Mode"), StudioEventsPage::PARAM_ENUM, "relative", 0, 0, "relative|absolute" },
	{ "transform_prop", "change_position", TTRC("Change Position"), StudioEventsPage::PARAM_BOOL, "false", 0, 0, "" },
	{ "transform_prop", "position", TTRC("Position (m; Relative: offset)"), StudioEventsPage::PARAM_VEC3, "0,0,0", -10000, 10000, "" },
	{ "transform_prop", "change_rotation", TTRC("Change Rotation"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "transform_prop", "rotation_deg", TTRC("Rotation (degrees; Relative: offset)"), StudioEventsPage::PARAM_VEC3, "0,90,0", -3600, 3600, "" },
	{ "transform_prop", "change_scale", TTRC("Change Scale"), StudioEventsPage::PARAM_BOOL, "false", 0, 0, "" },
	{ "transform_prop", "scale", TTRC("Scale (Relative: multiplies)"), StudioEventsPage::PARAM_VEC3, "1,1,1", 0, 100, "" },
	{ "transform_prop", "hinge", TTRC("Hinge (m from the prop's pivot)"), StudioEventsPage::PARAM_VEC3, "0,0,0", -1000, 1000, "" },
	{ "transform_prop", "duration", TTRC("Duration (seconds, 0: instant)"), StudioEventsPage::PARAM_FLOAT, "0.5", 0, 600, "" },
	{ "transform_prop", "ease", TTRC("Easing"), StudioEventsPage::PARAM_ENUM, "in_out", 0, 0, "linear|in_out|out|in" },
	{ "transform_prop", "wait", TTRC("Wait for Completion"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "transform_prop", "collision", TTRC("Collision on Finish"), StudioEventsPage::PARAM_ENUM, "keep", 0, 0, "keep|disable|enable" },
	// 3D areas only: switches between Side (X) and Free (X/Z) until the area changes.
	{ "set_movement_3d", "movement", TTRC("Movement"), StudioEventsPage::PARAM_ENUM, "free", 0, 0, "side|free" },
	{ "set_atmosphere", "blur", TTRC("Blur"), StudioEventsPage::PARAM_FLOAT, "0", 0, 1, "" },
	{ "set_atmosphere", "heat", TTRC("Heat Shimmer"), StudioEventsPage::PARAM_FLOAT, "0", 0, 1, "" },
	{ "set_atmosphere", "grain", TTRC("Film Grain"), StudioEventsPage::PARAM_FLOAT, "0", 0, 1, "" },
	{ "set_atmosphere", "seconds", TTRC("Fade Seconds"), StudioEventsPage::PARAM_FLOAT, "1", 0, 30, "" },
	// 3D areas only (see STUDIO_SPEC.md, "3D weather"). It lasts until the area changes.
	{ "weather_3d", "preset", TTRC("Preset"), StudioEventsPage::PARAM_ENUM, "snow", 0, 0, "none|snow|rain|dust_motes|leaves|embers|ash|fireflies|wind_streaks" },
	{ "weather_3d", "intensity", TTRC("Intensity"), StudioEventsPage::PARAM_FLOAT, "1", 0, 3, "" },
	{ "weather_3d", "wind", TTRC("Wind (m/s on X, Z)"), StudioEventsPage::PARAM_VEC2, "0,0", -20, 20, "" },
	{ "weather_3d", "color", TTRC("Color (hex; empty: the preset's own)"), StudioEventsPage::PARAM_STRING, "", 0, 0, "" },
	{ "weather_3d", "transition", TTRC("Transition (seconds)"), StudioEventsPage::PARAM_FLOAT, "1", 0, 30, "" },
	{ "tint", "mode", TTRC("Mode"), StudioEventsPage::PARAM_ENUM, "tint", 0, 0, "tint|flash" },
	{ "tint", "color", TTRC("Color"), StudioEventsPage::PARAM_COLOR, "#ffffff", 0, 0, "" },
	{ "tint", "frames", TTRC("Frames"), StudioEventsPage::PARAM_INT, "30", 0, 600, "" },
	{ "tint", "wait", TTRC("Wait Until Done"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "move", "who", TTRC("Who"), StudioEventsPage::PARAM_WHO, "player", 0, 0, "" },
	{ "move", "x", TTRC("X (scene px / map tile)"), StudioEventsPage::PARAM_INT, "0", -4096, 15360, "" },
	{ "move", "y", TTRC("Y (scene px / map tile)"), StudioEventsPage::PARAM_INT, "0", -2160, 2160, "" },
	{ "move", "speed", TTRC("Speed"), StudioEventsPage::PARAM_INT, "3", 1, 6, "" },
	{ "move", "wait", TTRC("Wait Until Done"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "move", "position", TTRC("Position (3D areas, m)"), StudioEventsPage::PARAM_VEC3, "0,0,0", -10000, 10000, "" }, // Milestone 3.
	{ "set_position", "who", TTRC("Who"), StudioEventsPage::PARAM_WHO, "player", 0, 0, "" },
	{ "set_position", "x", TTRC("X (scene px / map tile)"), StudioEventsPage::PARAM_INT, "0", -4096, 15360, "" },
	{ "set_position", "y", TTRC("Y (scene px / map tile)"), StudioEventsPage::PARAM_INT, "0", -2160, 2160, "" },
	{ "set_position", "facing", TTRC("Facing"), StudioEventsPage::PARAM_ENUM, "down", 0, 0, "down|up|left|right" },
	{ "set_position", "position", TTRC("Position (3D areas, m)"), StudioEventsPage::PARAM_VEC3, "0,0,0", -10000, 10000, "" }, // Milestone 3.
	// Milestone 3 QoL: a multiplier of the area's walking speed (1 = normal), kept across areas until set back.
	{ "set_speed", "who", TTRC("Who"), StudioEventsPage::PARAM_WHO, "player", 0, 0, "" },
	{ "set_speed", "speed", TTRC("Speed (x normal)"), StudioEventsPage::PARAM_FLOAT, "1", 0.1, 10, "" },
	{ "set_speed", "lock_movement", TTRC("Lock Movement"), StudioEventsPage::PARAM_BOOL, "false", 0, 0, "" },
	{ "set_character", "who", TTRC("Who"), StudioEventsPage::PARAM_WHO, "player", 0, 0, "" },
	{ "set_character", "character_id", TTRC("New Character"), StudioEventsPage::PARAM_CHARACTER, "", 0, 0, "" },
	{ "animation", "who", TTRC("Who"), StudioEventsPage::PARAM_WHO, "player", 0, 0, "" },
	{ "animation", "animation", TTRC("Animation"), StudioEventsPage::PARAM_STRING, "idle", 0, 0, "" },
	{ "animation", "wait", TTRC("Wait Until Done"), StudioEventsPage::PARAM_BOOL, "false", 0, 0, "" },
	{ "emote", "who", TTRC("Who"), StudioEventsPage::PARAM_WHO, "player", 0, 0, "" },
	{ "emote", "balloon", TTRC("Balloon"), StudioEventsPage::PARAM_BALLOON, "", 0, 0, "" },
	{ "emote", "wait", TTRC("Wait Until Done"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "visibility", "who", TTRC("Who"), StudioEventsPage::PARAM_WHO, "player", 0, 0, "" },
	{ "visibility", "visible", TTRC("Visible"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "collision", "who", TTRC("Who"), StudioEventsPage::PARAM_WHO, "player", 0, 0, "" },
	{ "collision", "passable", TTRC("Passable"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "ambience", "pool", TTRC("Pool (empty: the area's)"), StudioEventsPage::PARAM_POOL, "", 0, 0, "" },
	{ "ambience", "density", TTRC("Density (-1: the area's)"), StudioEventsPage::PARAM_INT, "-1", -1, 20, "" },
	{ "ambience", "visible", TTRC("Visible"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "ambience", "behavior", TTRC("Behavior"), StudioEventsPage::PARAM_ENUM, "area", 0, 0, "area|mixed|pass_through|stroll_pause|door_to_door" },
	{ "change_area", "door_id", TTRC("Door ID"), StudioEventsPage::PARAM_STRING, "", 0, 0, "" },
	{ "music", "action", TTRC("Action"), StudioEventsPage::PARAM_ENUM, "play", 0, 0, "play|fade_out" },
	{ "music", "path", TTRC("Track"), StudioEventsPage::PARAM_MUSIC, "res://music", 0, 0, "*.ogg, *.mp3, *.wav" },
	{ "music", "frames", TTRC("Fade Frames"), StudioEventsPage::PARAM_INT, "60", 0, 600, "" },
	{ "sfx", "path", TTRC("Sound"), StudioEventsPage::PARAM_SFX, "res://sfx", 0, 0, "*.ogg, *.mp3, *.wav" },
	{ "sfx", "volume", TTRC("Volume"), StudioEventsPage::PARAM_FLOAT, "1.0", 0.0, 1.0, "" },
	{ "cutscene", "path", TTRC("Video"), StudioEventsPage::PARAM_PATH, "res://cutscenes", 0, 0, "*.ogv" },
	{ "cutscene", "skippable", TTRC("Skippable"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "minigame", "minigame_id", TTRC("Minigame ID"), StudioEventsPage::PARAM_STRING, "", 0, 0, "" },
	// Screen fades and images (see STUDIO_SPEC.md, "Screen fades and images"). 60 frames = 1 second.
	{ "screen_fade_out", "style", TTRC("Style"), StudioEventsPage::PARAM_ENUM, "black", 0, 0, "black" },
	{ "screen_fade_out", "frames", TTRC("Frames"), StudioEventsPage::PARAM_INT, "30", 0, 600, "" },
	{ "screen_fade_out", "wait", TTRC("Wait Until Done"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "screen_fade_in", "style", TTRC("Style"), StudioEventsPage::PARAM_ENUM, "black", 0, 0, "black" },
	{ "screen_fade_in", "frames", TTRC("Frames"), StudioEventsPage::PARAM_INT, "30", 0, 600, "" },
	{ "screen_fade_in", "wait", TTRC("Wait Until Done"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	{ "show_image", "slot", TTRC("Slot (higher draws on top)"), StudioEventsPage::PARAM_INT, "1", 1, 99, "" },
	{ "show_image", "path", TTRC("Image"), StudioEventsPage::PARAM_PATH, "res://", 0, 0, "*.png, *.jpg, *.jpeg, *.webp, *.svg" },
	{ "show_image", "layout", TTRC("Layout"), StudioEventsPage::PARAM_ENUM, "centered", 0, 0, "centered|fit|custom" },
	{ "show_image", "offset", TTRC("Offset (custom, 1920x1080 px)"), StudioEventsPage::PARAM_OFFSET, "0,0", -4096, 4096, "" },
	{ "show_image", "scale", TTRC("Scale (custom)"), StudioEventsPage::PARAM_FLOAT, "1", 0.05, 20, "" },
	{ "show_image", "frames", TTRC("Fade In Frames"), StudioEventsPage::PARAM_INT, "15", 0, 600, "" },
	{ "show_image", "wait", TTRC("Wait Until Done"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
	// rm-studio only: Reality's Mirage. PARAM_RM_LIST's choices name a StudioRmEvents::list_ids() list.
	{ "rm_set_zone", "zone_id", TTRC("Zone"), StudioEventsPage::PARAM_RM_LIST, "", 0, 0, "zones" },
	{ "rm_run_action", "action_id", TTRC("Action / Rest"), StudioEventsPage::PARAM_RM_LIST, "", 0, 0, "actions" },
	{ "rm_campfire", "mode", TTRC("Mode"), StudioEventsPage::PARAM_ENUM, "ignite", 0, 0, "ignite|extinguish|tend" },
	{ "rm_trio_action", "action", TTRC("Action"), StudioEventsPage::PARAM_ENUM, "cart_hitch", 0, 0, "cart_hitch|cart_park|cart_unblock|sora_carry|sora_board_cart|sora_place|spot_set|spot_clear" },
	{ "rm_trio_action", "spot_tag", TTRC("Spot Tag (spot_set)"), StudioEventsPage::PARAM_RM_LIST, "", 0, 0, "safe_spots" },
	{ "rm_if_condition", "metric", TTRC("Metric"), StudioEventsPage::PARAM_ENUM, "ap", 0, 0, "ap|warmth|stamina|discovery_pct|sora_in_range|carrying_sora|cart_hitched|last_ok" },
	{ "rm_if_condition", "who", TTRC("Character (warmth / stamina)"), StudioEventsPage::PARAM_ENUM, "nova", 0, 0, "nova|sora" },
	{ "rm_if_condition", "op", TTRC("Compare"), StudioEventsPage::PARAM_ENUM, "==", 0, 0, "==|!=|>=|<=|>|<" },
	{ "rm_if_condition", "value", TTRC("Value (1 = yes, 0 = no)"), StudioEventsPage::PARAM_INT, "0", -1000, 1000, "" },
	{ "rm_if_condition", "has_else", TTRC("Else Branch"), StudioEventsPage::PARAM_BOOL, "false", 0, 0, "" },
	{ "hide_image", "slot", TTRC("Slot"), StudioEventsPage::PARAM_INT, "1", 1, 99, "" },
	{ "hide_image", "all", TTRC("Clear All Images"), StudioEventsPage::PARAM_BOOL, "false", 0, 0, "" },
	{ "hide_image", "frames", TTRC("Fade Out Frames"), StudioEventsPage::PARAM_INT, "15", 0, 600, "" },
	{ "hide_image", "wait", TTRC("Wait Until Done"), StudioEventsPage::PARAM_BOOL, "true", 0, 0, "" },
};

Dictionary StudioEventsPage::get_command_schema() {
	// In ParamType order.
	static const char *TYPE_NAMES[] = { "string", "text", "boolean", "integer", "number", "enum", "switch_id", "variable_id", "quest_id", "quest_step_id", "item_id", "mood_preset_id", "condition_key", "who", "event_id", "res_path", "string_list", "color", "npc_pool", "light_id", "music_path", "sfx_path", "vector3", "camera_marker_id", "character_id", "vector2", "screen_offset", "balloon_id", "object_id" };
	static_assert(std::size(TYPE_NAMES) == PARAM_PROP + 1);
	Dictionary commands;
	for (const CommandSpec &command : COMMANDS) {
		Dictionary entry;
		entry["label"] = command.row_label;
		entry["category"] = int(command.category);
		entry["params"] = Dictionary();
		commands[command.cmd] = entry;
	}
	for (const ParamSpec &param : PARAMS) {
		Dictionary entry = commands.get(param.cmd, Dictionary());
		if (entry.is_empty()) {
			entry["params"] = Dictionary();
			commands[param.cmd] = entry;
		}
		Dictionary field;
		field["type"] = TYPE_NAMES[param.type];
		field["label"] = param.label;
		field["default"] = param.def_text;
		if (param.min != 0 || param.max != 0) {
			field["min"] = param.min;
			field["max"] = param.max;
		}
		if (param.type == PARAM_ENUM) {
			field["enum"] = String(param.choices).split("|");
		}
		Dictionary params = entry["params"];
		params[param.key] = field;
	}
	return commands;
}

static String _get_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static String _cmd_of(const Variant &p_command) {
	return p_command.get_type() == Variant::DICTIONARY ? _get_string(p_command, "cmd") : String();
}

static bool _is_block_head(const String &p_cmd) {
	return StudioRmEvents::is_if_head(p_cmd) || p_cmd == "choice" || p_cmd == "random_branch"; // rm-studio only: is_if_head() adds rm_if_condition.
}

static bool _is_branch(const String &p_cmd) {
	return p_cmd == "else" || p_cmd == "when" || p_cmd == "end";
}

static bool _is_valid_id(const String &p_id) {
	return p_id.is_valid_ascii_identifier() && p_id == p_id.to_lower();
}

// True if p_id looks like <installment>_ch<NN>_evt_<slug>.
static bool _matches_event_pattern(const String &p_id, const String &p_installment_id) {
	const String prefix = p_installment_id + "_ch";
	if (p_installment_id.is_empty() || !p_id.begins_with(prefix) || p_id.length() < prefix.length() + 2) {
		return false;
	}
	const String rest = p_id.substr(prefix.length() + 2);
	return p_id.substr(prefix.length(), 2).is_valid_int() && rest.begins_with("_evt_") && rest.length() > String("_evt_").length();
}

static Dictionary _read_json_object(const String &p_path) {
	Ref<JSON> json;
	json.instantiate();
	if (!FileAccess::exists(p_path) || json->parse(FileAccess::get_file_as_string(p_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return json->get_data();
}

static Dictionary _structural(const String &p_cmd) {
	Dictionary command;
	command["cmd"] = p_cmd;
	return command;
}

static Dictionary _stray_comment(const Variant &p_value, const String &p_reason) {
	Dictionary comment;
	comment["cmd"] = "comment";
	comment["text"] = vformat("(%s) %s", p_reason, JSON::stringify(p_value));
	return comment;
}

// ---------------------------------------------------------------------------
// Command table helpers.

// The label shown for an enum value. Files keep RPG Maker-neutral keys ("flag", "counter"); the Studio
// shows the RPG Maker MZ names (Switch, Variable).
static String _choice_label(const String &p_choice) {
	if (p_choice == "flag") {
		return TTR("switch");
	} else if (p_choice == "counter") {
		return TTR("variable");
	} else if (p_choice == "smooth_slide") {
		return TTR("smooth slide"); // Camera Move (Milestone 3).
	} else if (p_choice == "in_out") {
		return TTR("in-out");
	}
	return p_choice;
}

// A [x, y, z] parameter as a Vector3 (zeros when it isn't one).
static Vector3 _vec3_of(const Variant &p_value) {
	Vector3 out;
	if (p_value.get_type() == Variant::ARRAY) {
		const Array vec = p_value;
		for (int axis = 0; axis < 3 && axis < vec.size(); axis++) {
			out[axis] = double(vec[axis]);
		}
	}
	return out;
}

static String _vec3_text(const Vector3 &p_value) {
	return vformat("(%s, %s, %s)", String::num(p_value.x, 2), String::num(p_value.y, 2), String::num(p_value.z, 2));
}

const CommandSpec *StudioEventsPage::_find_command(const String &p_cmd) {
	for (const CommandSpec &spec : COMMANDS) {
		if (p_cmd == spec.cmd) {
			return &spec;
		}
	}
	return nullptr;
}

bool StudioEventsPage::_has_params(const String &p_cmd) {
	for (const ParamSpec &spec : PARAMS) {
		if (p_cmd == spec.cmd) {
			return true;
		}
	}
	return false;
}

Variant StudioEventsPage::_param_default(const ParamSpec &p_spec) {
	const String text = p_spec.def_text;
	switch (p_spec.type) {
		case PARAM_BOOL:
			return text == "true";
		case PARAM_INT:
			return text.to_int();
		case PARAM_FLOAT:
			return text.to_float();
		case PARAM_OPTIONS: {
			Array options;
			for (const String &option : text.split("\n", false)) {
				options.push_back(option);
			}
			return options;
		}
		case PARAM_PATH:
			return String(); // def_text is the Browse folder.
		case PARAM_ENUM:
			return text.is_empty() ? String(p_spec.choices).get_slice("|", 0) : text;
		case PARAM_VEC2:
		case PARAM_OFFSET:
		case PARAM_VEC3: {
			Array vec;
			for (int axis = 0; axis < (p_spec.type == PARAM_VEC3 ? 3 : 2); axis++) {
				vec.push_back(text.get_slice(",", axis).strip_edges().to_float());
			}
			return vec;
		}
		default:
			return text;
	}
}

Dictionary StudioEventsPage::_make_command(const String &p_cmd) {
	Dictionary command;
	command["cmd"] = p_cmd;
	for (const ParamSpec &spec : PARAMS) {
		if (p_cmd == spec.cmd) {
			command[spec.key] = _param_default(spec);
		}
	}
	return command;
}

// Index of the "end" that closes the block starting at p_head (an "if" or "choice").
int StudioEventsPage::_block_end(const Array &p_commands, int p_head) {
	int depth = 0;
	for (int i = p_head + 1; i < p_commands.size(); i++) {
		const String cmd = _cmd_of(p_commands[i]);
		if (_is_block_head(cmd)) {
			depth++;
		} else if (cmd == "end") {
			if (depth == 0) {
				return i;
			}
			depth--;
		}
	}
	return p_commands.size() - 1; // Normalized lists always close their blocks.
}

// The "if" or "choice" that an else / when / end row belongs to.
int StudioEventsPage::_find_head(int p_branch) const {
	int depth = 0;
	for (int i = p_branch - 1; i >= 0; i--) {
		const String cmd = _cmd_of(commands[i]);
		if (cmd == "end") {
			depth++;
		} else if (_is_block_head(cmd)) {
			if (depth == 0) {
				return i;
			}
			depth--;
		}
	}
	return -1;
}

// Fills missing parameters with defaults, turns rows that can't be placed into comments, closes open
// blocks at the end, and syncs each if's has_else with whether it has an else row.
Array StudioEventsPage::_normalize_commands(const Array &p_commands, PackedStringArray &r_problems) {
	Array result;
	struct Open {
		String cmd;
		bool has_else = false;
	};
	Vector<Open> stack;
	for (int i = 0; i < p_commands.size(); i++) {
		const Variant entry = p_commands[i];
		const String cmd = _cmd_of(entry);
		if (cmd.is_empty()) {
			result.push_back(_stray_comment(entry, TTR("not a command")));
			r_problems.push_back(vformat(TTR("Command %d has no \"cmd\"; it's kept as a comment."), i + 1));
			continue;
		}
		Dictionary command = Dictionary(entry).duplicate();
		if (cmd == "else" || cmd == "when" || cmd == "end") {
			const bool fits = !stack.is_empty() && (cmd == "end" || (cmd == "else" && StudioRmEvents::is_if_head(stack[stack.size() - 1].cmd) && !stack[stack.size() - 1].has_else) || (cmd == "when" && (stack[stack.size() - 1].cmd == "choice" || stack[stack.size() - 1].cmd == "random_branch")));
			if (!fits) {
				result.push_back(_stray_comment(entry, vformat(TTR("stray %s"), cmd)));
				r_problems.push_back(vformat(TTR("Command %d (%s) is outside its block; it's kept as a comment."), i + 1, cmd));
				continue;
			}
			if (cmd == "end") {
				stack.resize(stack.size() - 1);
			} else if (cmd == "else") {
				stack.write[stack.size() - 1].has_else = true;
			} else if (!command.has("index")) {
				command["index"] = 0;
			}
			result.push_back(command);
			continue;
		}
		for (const ParamSpec &spec : PARAMS) {
			if (cmd == spec.cmd && !command.has(spec.key)) {
				command[spec.key] = _param_default(spec);
			}
		}
		result.push_back(command);
		if (_is_block_head(cmd)) {
			Open open;
			open.cmd = cmd;
			stack.push_back(open);
		}
	}
	if (!stack.is_empty()) {
		r_problems.push_back(vformat(TTR("%d block(s) had no \"end\"; it was added at the end of the list."), stack.size()));
		for (int i = 0; i < stack.size(); i++) {
			result.push_back(_structural("end"));
		}
	}
	for (int i = 0; i < result.size(); i++) {
		if (!StudioRmEvents::is_if_head(_cmd_of(result[i]))) { // rm-studio only: and rm_if_condition.
			continue;
		}
		const int end = _block_end(result, i);
		bool has_else = false;
		int depth = 0;
		for (int j = i + 1; j < end; j++) {
			const String cmd = _cmd_of(result[j]);
			if (_is_block_head(cmd)) {
				depth++;
			} else if (cmd == "end") {
				depth--;
			} else if (cmd == "else" && depth == 0) {
				has_else = true;
			}
		}
		Dictionary head = result[i];
		head["has_else"] = has_else;
	}
	return result;
}

// ---------------------------------------------------------------------------
// Helpers.

// Every edit of the open event comes through here: it marks the list entry and (re)starts Auto-Save.
void StudioEventsPage::_set_dirty(bool p_dirty) {
	const bool changed = dirty != p_dirty;
	dirty = p_dirty;
	if (changed) {
		_refresh_current_label();
	}
	if (autosave_timer) {
		if (dirty && autosave_enabled && event_open) {
			autosave_timer->start(); // Restarts the 0.5 s debounce.
		} else if (!dirty) {
			autosave_timer->stop();
		}
	}
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioEventsPage::set_dirty_callback(const Callable &p_callback) {
	dirty_callback = p_callback;
}

// Save All: the open event and every switched-away event with unsaved edits. A refused one stays unsaved
// and is listed in one warning; the others are still written.
bool StudioEventsPage::save_if_dirty(String &r_summary) {
	if (!has_unsaved_changes()) {
		return true;
	}
	PackedStringArray saved;
	PackedStringArray problems;
	if (event_open && dirty) {
		const String problem = _write_event(event, commands, loaded_path);
		if (problem.is_empty()) {
			saved.push_back(loaded_path);
			current_key = loaded_path;
			dirty = false;
		} else {
			problems.push_back(problem);
		}
	}
	const Array keys = buffers.keys();
	for (int i = 0; i < keys.size(); i++) {
		Dictionary buffer = buffers[keys[i]];
		Dictionary buffered_event = buffer["event"];
		String path = buffer["loaded_path"];
		const String problem = _write_event(buffered_event, buffer["commands"], path);
		if (problem.is_empty()) {
			buffers.erase(keys[i]);
			saved.push_back(path);
		} else {
			problems.push_back(problem);
		}
	}
	_load_project_lists();
	_refresh_event_list();
	_set_dirty(dirty); // Tells the Studio plugin, and stops Auto-Save if the open event was saved.
	String status = saved.is_empty() ? String() : vformat(TTR("Saved %d event(s): %s"), saved.size(), String(", ").join(saved));
	if (!problems.is_empty()) {
		EditorNode::get_singleton()->show_warning(String("\n").join(problems), TTR("Some Events Not Saved"));
		status += (status.is_empty() ? String() : String("\n")) + vformat(TTR("%d event(s) weren't saved and keep their edits (marked *)."), problems.size());
	}
	_set_status(status);
	r_summary = status;
	return problems.is_empty();
}

void StudioEventsPage::_set_status(const String &p_text) {
	status_label->set_text(p_text);
}

void StudioEventsPage::_load_project_lists() {
	flag_ids.clear();
	who_names.clear();
	character_ids.clear();
	event_ids.clear();
	who_names.push_back("player");

	// Database registries (res://data), for the parameter popups' Pick... dropdowns.
	flag_ids = StudioDatabasePage::list_ids(StudioDatabasePage::REG_FLAGS);
	counter_ids = StudioDatabasePage::list_ids(StudioDatabasePage::REG_COUNTERS);
	item_ids = StudioDatabasePage::list_ids(StudioDatabasePage::REG_ITEMS);
	quest_ids = StudioDatabasePage::list_ids(StudioDatabasePage::REG_QUESTS);
	mood_ids = StudioDatabasePage::list_ids(StudioDatabasePage::REG_MOODS);
	const Variant list = _read_json_object(CHARACTERS_PATH).get("characters", Variant());
	if (list.get_type() == Variant::ARRAY) {
		const Array entries = list;
		for (int i = 0; i < entries.size(); i++) {
			if (entries[i].get_type() == Variant::DICTIONARY) {
				const String name = _get_string(entries[i], "display_name");
				who_names.push_back(name.is_empty() ? _get_string(entries[i], "id") : name);
				const String character_id = _get_string(entries[i], "id");
				if (!character_id.is_empty()) {
					character_ids.push_back(character_id);
				}
			}
		}
	}
	if (DirAccess::dir_exists_absolute(EVENTS_DIR)) {
		PackedStringArray files = DirAccess::get_files_at(EVENTS_DIR);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() == "json") {
				event_ids.push_back(file.get_basename());
			}
		}
	}
	dialogues = StudioDialogueEditor::list_dialogues();

	// Light and god ray IDs placed in any scene or map, for Set Light / Ray.
	light_ids.clear();
	static const char *AREA_DIRS[] = { "res://scenes", "res://maps" };
	static const char *LIGHT_KEYS[] = { "lights", "god_rays" };
	for (const char *dir : AREA_DIRS) {
		if (!DirAccess::dir_exists_absolute(dir)) {
			continue;
		}
		PackedStringArray area_files = DirAccess::get_files_at(dir);
		area_files.sort();
		for (const String &file : area_files) {
			if (file.get_extension().to_lower() != "json") {
				continue;
			}
			const Dictionary area = _read_json_object(String(dir).path_join(file));
			for (const char *key : LIGHT_KEYS) {
				const Variant list = area.get(key, Variant());
				if (list.get_type() != Variant::ARRAY) {
					continue;
				}
				const Array entries = list;
				for (int i = 0; i < entries.size(); i++) {
					const String id = entries[i].get_type() == Variant::DICTIONARY ? _get_string(entries[i], "id") : String();
					if (!id.is_empty() && !light_ids.has(id)) {
						light_ids.push_back(id);
					}
				}
			}
		}
	}
}

// The text after the "◆ " of a command row.
String StudioEventsPage::_row_text(int p_index) const {
	const Dictionary command = commands[p_index];
	const String cmd = _get_string(command, "cmd");
	const auto num = [&](const String &p_key) { return String(Variant(command.get(p_key, 0))); };
	const auto str = [&](const String &p_key) { return String(Variant(command.get(p_key, String()))); };
	const auto on_off = [&](const String &p_key) { return bool(command.get(p_key, false)) ? String("ON") : String("OFF"); };

	if (cmd == "else") {
		return ": " + TTR("Else");
	}
	if (cmd == "end") {
		return ": " + TTR("End");
	}
	if (cmd == "when") {
		const int head = _find_head(p_index);
		const int option = int(command.get("index", 0));
		if (head >= 0 && _cmd_of(commands[head]) == "random_branch") {
			const Dictionary random = commands[head];
			const int count = CLAMP(int(random.get("branches", 2)), 2, MAX_RANDOM_BRANCHES);
			int total = 0;
			for (int b = 0; b < count; b++) {
				total += MAX(0, int(random.get(vformat("weight_%d", b + 1), 50)));
			}
			const int weight = option >= 0 && option < count ? MAX(0, int(random.get(vformat("weight_%d", option + 1), 50))) : 0;
			return ": " + vformat(TTR("When [Random %d: %d%%]"), option + 1, total > 0 ? int(Math::round(100.0 * weight / total)) : 0);
		}
		const Variant options = head >= 0 ? Dictionary(commands[head]).get("options", Array()) : Variant(Array());
		const Array labels = options.get_type() == Variant::ARRAY ? Array(options) : Array();
		return ": " + vformat(TTR("When [%s]"), option >= 0 && option < labels.size() ? String(labels[option]) : vformat(TTR("option %d"), option + 1));
	}
	const CommandSpec *spec = _find_command(cmd);
	if (!spec) {
		return vformat(TTR("(Unknown command \"%s\", kept as-is and skipped in Play)"), cmd);
	}
	const String label = TTRGET(spec->row_label);
	if (StudioRmEvents::is_rm_command(cmd)) { // rm-studio only.
		return label + StudioRmEvents::describe(command);
	}
	if (cmd == "dialogue") {
		const String title = str("title");
		bool found = false;
		for (int i = 0; i < dialogues.size() && !found; i++) {
			found = String(Dictionary(dialogues[i])["title"]).strip_edges().to_lower() == title.strip_edges().to_lower();
		}
		const bool free_walk = command.has("lock_movement") && !bool(command["lock_movement"]);
		const bool skipped = command.get("skip_dialogue", false).booleanize();
		return vformat("%s: %s", label, title.is_empty() ? TTR("(no title)") : title) + (free_walk ? "   " + TTR("[player can walk]") : String()) + (skipped ? "   " + TTR("[skipped: test placeholder]") : String()) + (found || title.is_empty() ? String() : "   " + TTR("(no dialogue with this title yet)"));
	}
	if (cmd == "choice") {
		const Variant options = command.get("options", Array());
		PackedStringArray labels;
		if (options.get_type() == Variant::ARRAY) {
			const Array list = options;
			for (int i = 0; i < list.size(); i++) {
				labels.push_back(list[i]);
			}
		}
		return vformat("%s: %s", label, String(", ").join(labels));
	}
	if (cmd == "random_branch") {
		const int count = CLAMP(int(command.get("branches", 2)), 2, MAX_RANDOM_BRANCHES);
		PackedStringArray weights;
		for (int b = 0; b < count; b++) {
			weights.push_back(itos(MAX(0, int(command.get(vformat("weight_%d", b + 1), 50)))));
		}
		return vformat(TTR("%s: %d ways (weights %s)"), label, count, String(" / ").join(weights));
	}
	if (cmd == "transform_prop") {
		return vformat("%s: %s", label, StudioPropMotion::describe(command));
	}
	if (cmd == "set_light") {
		PackedStringArray parts;
		parts.push_back(bool(command.get("enabled", true)) ? TTR("on") : TTR("off"));
		if (bool(command.get("change_color", false))) {
			parts.push_back(str("color"));
		}
		if (double(command.get("intensity", -1)) >= 0) {
			parts.push_back(vformat(TTR("intensity %s"), String::num(double(command.get("intensity", 1)), 2)));
		}
		if (int(command.get("frames", 0)) > 0) {
			parts.push_back(vformat(TTR("over %d frames"), int(command.get("frames", 0))));
		}
		if (bool(command.get("change_ray", false))) {
			String ray = bool(command.get("god_ray", true)) ? TTR("god ray on") : TTR("god ray off");
			if (double(command.get("ray_opacity", -1)) >= 0) {
				ray += " " + String::num(double(command.get("ray_opacity", -1)), 2);
			}
			parts.push_back(ray);
		}
		return vformat("%s: %s %s", label, str("target").is_empty() ? TTR("(no ID)") : str("target"), String(", ").join(parts));
	}
	if (cmd == "set_movement_3d") {
		return vformat("%s: %s", label, str("movement") == "free" ? TTR("Free (X/Z)") : TTR("Side (X)"));
	}
	if (cmd == "set_atmosphere") {
		return vformat(TTR("%s: blur %s, heat %s, grain %s over %ss"), label, String::num(double(command.get("blur", 0)), 2), String::num(double(command.get("heat", 0)), 2), String::num(double(command.get("grain", 0)), 2), String::num(double(command.get("seconds", 1)), 1));
	}
	if (cmd == "weather_3d") {
		const String preset = str("preset").is_empty() ? String("none") : str("preset");
		const String over = vformat(TTR("over %ss"), String::num(double(command.get("transition", 1.0)), 2));
		if (preset == "none") {
			return vformat("%s: %s %s", label, TTR("clear"), over);
		}
		return vformat(TTR("%s: %s, intensity %s %s"), label, _choice_label(preset), String::num(double(command.get("intensity", 1.0)), 2), over);
	}
	if (cmd == "set_flag") {
		return vformat("%s: %s = %s", label, str("flag"), on_off("value"));
	}
	if (cmd == "set_counter") {
		const String op = str("op");
		return vformat("%s: %s %s %s", label, str("counter"), op == "add" ? "+=" : (op == "sub" ? "-=" : "="), num("value"));
	}
	if (cmd == "item") {
		return vformat("%s: %s %s x%s", label, str("action") == "take" ? TTR("Take") : TTR("Give"), str("item_id"), num("count"));
	}
	if (cmd == "if") {
		return vformat("%s: %s %s %s %s", label, _choice_label(str("kind")), str("key"), str("op"), str("value"));
	}
	if (cmd == "comment") {
		return vformat("%s: %s", label, str("text").get_slice("\n", 0));
	}
	if (cmd == "wait") {
		return vformat(TTR("%s: %s frames"), label, num("frames"));
	}
	const String dont_wait = bool(command.get("wait", true)) ? String() : "   " + TTR("[don't wait]");
	if (cmd == "emote") {
		const String balloon = str("balloon");
		return vformat("%s: %s, %s", label, str("who").is_empty() ? String("player") : str("who"), balloon.is_empty() ? TTR("(no balloon)") : balloon) + dont_wait;
	}
	if (cmd == "screen_fade_out" || cmd == "screen_fade_in") {
		return vformat(TTR("%s: %s, %d frames"), label, str("style"), int(command.get("frames", 30))) + dont_wait;
	}
	if (cmd == "show_image") {
		const String path = str("path");
		return vformat(TTR("%s: slot %d, %s (%s), %d frames"), label, int(command.get("slot", 1)), path.is_empty() ? TTR("(no image)") : path.get_file(), str("layout"), int(command.get("frames", 15))) + dont_wait;
	}
	if (cmd == "hide_image") {
		const String what = bool(command.get("all", false)) ? TTR("all images") : vformat(TTR("slot %d"), int(command.get("slot", 1)));
		return vformat(TTR("%s: %s, %d frames"), label, what, int(command.get("frames", 15))) + dont_wait;
	}
	if (cmd == "bubble") {
		return vformat("%s: %s \"%s\"", label, str("who"), str("text").get_slice("\n", 0));
	}
	if (cmd == "ambience") {
		if (!bool(command.get("visible", true))) {
			return vformat(TTR("%s: hidden"), label);
		}
		const int density = command.get("density", -1);
		const String behavior = str("behavior");
		return vformat(TTR("%s: %s, %s"), label, str("pool").is_empty() ? TTR("area's pool") : str("pool"), density < 0 ? TTR("area's density") : vformat(TTR("%d walkers"), density)) + (behavior.is_empty() || behavior == "area" ? String() : ", " + behavior);
	}
	if (cmd == "collision") {
		return vformat("%s: %s %s", label, str("who"), bool(command.get("passable", true)) ? TTR("passable (walk through)") : TTR("solid"));
	}
	if (cmd == "camera_move") {
		const bool slide = str("mode") == "smooth_slide";
		const String marker_id = str("marker_id");
		const String where = marker_id.is_empty() ? vformat(TTR("%s, fov %s"), _vec3_text(_vec3_of(command.get("position", Variant()))), String::num(double(command.get("fov", 30.0)), 1)) : (marker_id == StudioCameraDirector::BASE_MARKER ? TTR("Base Camera") : vformat(TTR("marker \"%s\""), marker_id));
		String text = vformat("%s: %s %s", label, slide ? TTR("Smooth Slide to") : TTR("Cut to"), where);
		if (slide) {
			text += vformat(TTR(" over %ss (%s)"), String::num(double(command.get("duration", 1.0)), 2), str("ease"));
			if (!bool(command.get("wait_for_completion", true))) {
				text += "   " + TTR("[don't wait]");
			}
		}
		if (bool(command.get("follow_player", false))) {
			text += "   " + TTR("[then follow the player]");
		}
		return text;
	}
	if (cmd == "camera_zoom_3d") {
		const double fov = double(command.get("fov", 0.0));
		const String target = fov > 0 ? vformat(TTR("fov %s"), String::num(fov, 1)) : vformat(TTR("x%s"), String::num(double(command.get("zoom_factor", 2.0)), 2));
		return vformat(TTR("%s: %s over %ss (%s)"), label, target, String::num(double(command.get("duration", 0.5)), 2), str("ease")) + (bool(command.get("wait_for_completion", true)) ? String() : "   " + TTR("[don't wait]"));
	}
	if (cmd == "set_character") {
		return vformat("%s: %s -> %s", label, str("who").is_empty() ? String("player") : str("who"), str("character_id").is_empty() ? TTR("(no character)") : str("character_id"));
	}
	if (cmd == "set_speed") {
		const String locks = command.get("lock_movement", false).booleanize() ? "   " + TTR("[locks player movement]") : String();
		return vformat(TTR("%s: %s x%s"), label, str("who").is_empty() ? String("player") : str("who"), String::num(double(command.get("speed", 1.0)), 2)) + locks;
	}
	if (cmd == "camera_follow") {
		if (!bool(command.get("enabled", true))) {
			return vformat(TTR("%s: off"), label);
		}
		return vformat(TTR("%s: %s, offset %s, smoothing %s"), label, str("target_id").is_empty() ? String("player") : str("target_id"), _vec3_text(_vec3_of(command.get("offset", Variant()))), String::num(double(command.get("smoothing", 4.0)), 1));
	}
	if (!_has_params(cmd)) {
		return label;
	}
	// Everything else: "Label: key value, key value".
	PackedStringArray parts;
	for (const ParamSpec &param : PARAMS) {
		if (cmd == param.cmd) {
			const Variant value = command.get(param.key, Variant());
			parts.push_back(value.get_type() == Variant::BOOL ? vformat("%s %s", param.key, bool(value) ? "on" : "off") : vformat("%s %s", param.key, String(value)));
		}
	}
	return vformat("%s: %s", label, String(", ").join(parts));
}

Color StudioEventsPage::_row_color(int p_index) const {
	String cmd = _cmd_of(commands[p_index]);
	if (_is_branch(cmd)) {
		const int head = _find_head(p_index);
		cmd = head >= 0 ? _cmd_of(commands[head]) : String();
	}
	if (cmd == "comment") {
		return COMMENT_COLOR;
	}
	const CommandSpec *spec = _find_command(cmd);
	return spec ? CATEGORY_COLORS[spec->category] : UNKNOWN_COLOR;
}

// ---------------------------------------------------------------------------
// Event files.

static constexpr const char *UNSAVED_KEY_PREFIX = "unsaved:";

static String _event_file_label(const String &p_title, const String &p_path) {
	const String base = p_path.get_file().get_basename();
	return p_title.is_empty() ? base : vformat("%s  (%s)", p_title, base);
}

static String _unsaved_event_label(const String &p_id) {
	return vformat(TTR("%s  (unsaved)"), p_id);
}

// Event files, then events that were never saved. Entries with unsaved edits (open or switched away from)
// end in " *" and show their edited title and folder.
void StudioEventsPage::_refresh_event_list() {
	event_files.clear();
	event_labels.clear();
	Array entries;
	const auto add_entry = [&](const String &p_key, const String &p_label, const Dictionary &p_shown, int64_t p_created, const String &p_tooltip) {
		event_files.push_back(p_key);
		event_labels.push_back(p_label);
		Dictionary entry;
		entry["label"] = _list_label(event_files.size() - 1);
		entry["key"] = p_key;
		entry["folder"] = _get_string(p_shown, "folder");
		entry["created"] = p_created;
		entry["tooltip"] = p_tooltip;
		entries.push_back(entry);
	};
	const bool folder_exists = DirAccess::dir_exists_absolute(EVENTS_DIR);
	if (folder_exists) {
		PackedStringArray files = DirAccess::get_files_at(EVENTS_DIR);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() != "json") {
				continue;
			}
			const String path = String(EVENTS_DIR).path_join(file);
			const Dictionary data = _read_json_object(path);
			Dictionary shown = data;
			if (buffers.has(path)) {
				shown = Dictionary(buffers[path])["event"];
			} else if (event_open && path == current_key) {
				shown = event;
			}
			add_entry(path, _event_file_label(_get_string(shown, "title"), path), shown, StudioFolders::get_created(data, int64_t(FileAccess::get_modified_time(path))), path);
		}
	} else {
		_set_status(TTR("There's no res://events folder yet. It's created when you save the first event."));
	}
	PackedStringArray unsaved_keys;
	const Array keys = buffers.keys();
	for (int i = 0; i < keys.size(); i++) {
		if (String(keys[i]).begins_with(UNSAVED_KEY_PREFIX)) {
			unsaved_keys.push_back(keys[i]);
		}
	}
	if (event_open && current_key.begins_with(UNSAVED_KEY_PREFIX) && !unsaved_keys.has(current_key)) {
		unsaved_keys.push_back(current_key);
	}
	for (const String &key : unsaved_keys) {
		const Dictionary shown = buffers.has(key) ? Dictionary(Dictionary(buffers[key])["event"]) : event;
		add_entry(key, _unsaved_event_label(_get_string(shown, "id")), shown, StudioFolders::get_created(shown, StudioFolders::now()), TTR("Not saved yet: Save All (Ctrl+S) writes it to res://events."));
	}
	event_tree->set_entries(entries);
	_select_loaded_in_list();
}

void StudioEventsPage::_select_loaded_in_list() {
	event_tree->select_index(event_open ? event_files.find(current_key) : -1);
}

String StudioEventsPage::_list_label(int p_index) const {
	if (p_index < 0 || p_index >= event_files.size()) {
		return String();
	}
	const String key = event_files[p_index];
	const bool unsaved = buffers.has(key) || (event_open && dirty && key == current_key) || key.begins_with(UNSAVED_KEY_PREFIX);
	return event_labels[p_index] + (unsaved ? String(" *") : String());
}

// The open event's entry: its " *" marker, and (before it's first saved) its ID.
void StudioEventsPage::_refresh_current_label() {
	const int index = event_open ? event_files.find(current_key) : -1;
	if (index < 0) {
		return;
	}
	if (current_key.begins_with(UNSAVED_KEY_PREFIX)) {
		event_labels.write[index] = _unsaved_event_label(_get_string(event, "id"));
	} else {
		event_labels.write[index] = _event_file_label(_get_string(event, "title"), current_key);
	}
	event_tree->set_entry_label(index, _list_label(index));
}

// Moving writes "folder" straight to each file; the open event gets it in memory too, so its other
// unsaved edits stay unsaved and a later save keeps the folder.
static String _write_event_json(const String &p_path, const Dictionary &p_data) {
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(p_data, "\t", false) + "\n")) {
		return vformat(TTR("Couldn't write %s (error %d)."), p_path, file.is_null() ? err : ERR_FILE_CANT_WRITE);
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
	return String();
}

// Copies each event file to <id>_copy (_copy_2, ...) with "(Copy)" after its title. An open event's
// unsaved edits aren't copied: the copy is the saved file.
void StudioEventsPage::_duplicate_events(const PackedInt32Array &p_indices) {
	PackedStringArray made;
	PackedStringArray errors;
	bool unsaved = false;
	for (int index : p_indices) {
		if (index < 0 || index >= event_files.size()) {
			continue;
		}
		const String path = event_files[index];
		if (path.begins_with(UNSAVED_KEY_PREFIX)) {
			errors.push_back(vformat(TTR("%s was never saved, so it wasn't copied. Save it first."), event_labels[index]));
			continue;
		}
		Dictionary data = _read_json_object(path);
		if (data.is_empty()) {
			errors.push_back(vformat(TTR("%s can't be read, so it wasn't copied."), path));
			continue;
		}
		const String old_id = _get_string(data, "id");
		const String base = (old_id.is_empty() ? path.get_file().get_basename() : old_id) + "_copy";
		String id = base;
		for (int n = 2; FileAccess::exists(String(EVENTS_DIR).path_join(id + ".json")); n++) {
			id = base + "_" + itos(n);
		}
		data["id"] = id;
		const String title = _get_string(data, "title");
		if (!title.is_empty()) {
			data["title"] = vformat(TTR("%s (Copy)"), title);
		}
		data["created"] = StudioFolders::now();
		const String new_path = String(EVENTS_DIR).path_join(id + ".json");
		const String error = _write_event_json(new_path, data);
		if (error.is_empty()) {
			made.push_back(new_path);
			unsaved = unsaved || buffers.has(path) || (dirty && path == current_key);
		} else {
			errors.push_back(error);
		}
	}
	_load_project_lists();
	_refresh_event_list();
	String status = vformat(TTR("Duplicated %d event(s): %s"), made.size(), String(", ").join(made));
	if (unsaved) {
		status += "\n" + TTR("Unsaved edits weren't copied; each copy is the saved file.");
	}
	if (!errors.is_empty()) {
		status += "\n" + String("\n").join(errors);
	}
	_set_status(status);
	if (!made.is_empty()) {
		StudioUiFx::show_toast(this, vformat(TTR("Duplicated %d event(s)."), made.size()), errors.is_empty() ? StudioUiFx::TOAST_SUCCESS : StudioUiFx::TOAST_WARNING);
	}
}

// Deletes each event file (to the system trash when it can). The open event closes if it was deleted.
void StudioEventsPage::_delete_events(const PackedInt32Array &p_indices) {
	PackedStringArray paths;
	for (int index : p_indices) {
		if (index >= 0 && index < event_files.size()) {
			paths.push_back(event_files[index]);
		}
	}
	PackedStringArray deleted; // Keys: files removed, and never-saved events dropped.
	PackedStringArray errors;
	for (const String &path : paths) {
		const String error = path.begins_with(UNSAVED_KEY_PREFIX) ? String() : StudioAreas::remove(path);
		if (error.is_empty()) {
			deleted.push_back(path);
			buffers.erase(path); // Its unsaved edits go with it.
		} else {
			errors.push_back(error);
		}
	}
	if (event_open && deleted.has(current_key)) {
		event = Dictionary();
		commands = Array();
		loaded_path = String();
		current_key = String();
		event_open = false;
		_fill_fields();
	}
	_set_dirty(event_open && dirty);
	_load_project_lists();
	_refresh_event_list();
	String status = vformat(TTR("Deleted %d event(s)."), deleted.size());
	if (!errors.is_empty()) {
		status += "\n" + String("\n").join(errors);
	}
	_set_status(status);
}

void StudioEventsPage::_move_events(const PackedInt32Array &p_indices, const String &p_folder) {
	PackedStringArray errors;
	int moved = 0;
	for (int index : p_indices) {
		if (index < 0 || index >= event_files.size()) {
			continue;
		}
		const String path = event_files[index];
		// The open event and switched-away edits get it in memory too, so a later save keeps the folder.
		Dictionary in_memory;
		if (event_open && path == current_key) {
			in_memory = event;
		} else if (buffers.has(path)) {
			in_memory = Dictionary(buffers[path])["event"];
		}
		if (!in_memory.is_empty()) {
			if (p_folder.is_empty()) {
				in_memory.erase("folder");
			} else {
				in_memory["folder"] = p_folder;
			}
		}
		if (path.begins_with(UNSAVED_KEY_PREFIX)) {
			moved++; // Never saved: the folder is written with it.
			continue;
		}
		const String error = StudioFolders::set_file_folder(path, p_folder);
		if (error.is_empty()) {
			moved++;
		} else {
			errors.push_back(error);
		}
	}
	_refresh_event_list();
	String status = p_folder.is_empty() ? vformat(TTR("Moved %d event(s) out of their folder."), moved) : vformat(TTR("Moved %d event(s) to %s."), moved, p_folder);
	if (!errors.is_empty()) {
		status += "\n" + String("\n").join(errors);
	}
	_set_status(status);
}

bool StudioEventsPage::_open_event_file(const String &p_path) {
	Ref<JSON> json;
	json.instantiate();
	const Error err = json->parse(FileAccess::get_file_as_string(p_path));
	String problem;
	if (err != OK) {
		problem = vformat(TTR("line %d: %s"), json->get_error_line(), json->get_error_message());
	} else if (json->get_data().get_type() != Variant::DICTIONARY) {
		problem = TTR("the file isn't a JSON object");
	} else if (Dictionary(json->get_data()).get("commands", Array()).get_type() != Variant::ARRAY) {
		problem = TTR("\"commands\" isn't a list");
	}
	if (!problem.is_empty()) {
		// Never edit (and later overwrite) a file that couldn't be read.
		_set_status(vformat(TTR("%s can't be opened (%s). Fix it, then select it again."), p_path, problem));
		_select_loaded_in_list();
		return false;
	}

	// Rebuilt in spec key order, then any unknown keys.
	const Dictionary loaded = json->get_data();
	PackedStringArray problems;
	commands = _normalize_commands(loaded.get("commands", Array()), problems);
	event = Dictionary();
	event["schema_version"] = loaded.get("schema_version", EVENT_SCHEMA_VERSION);
	event["id"] = _get_string(loaded, "id").is_empty() ? p_path.get_file().get_basename() : _get_string(loaded, "id");
	event["title"] = _get_string(loaded, "title");
	event["notes"] = _get_string(loaded, "notes");
	event["commands"] = commands;
	const Array keys = loaded.keys();
	for (int i = 0; i < keys.size(); i++) {
		if (!event.has(keys[i])) {
			event[keys[i]] = loaded[keys[i]];
		}
	}

	loaded_path = p_path;
	current_key = p_path;
	event_open = true;
	folded.clear();
	_fill_fields();
	dirty = false;
	_set_dirty(!problems.is_empty()); // Repairs count as edits, so saving keeps them.
	if (autosave_timer) {
		autosave_timer->stop(); // Repairs wait for a real edit or Save All, so opening never rewrites a file.
	}
	_select_loaded_in_list();
	String status = vformat(TTR("Opened %s."), p_path);
	if (!problems.is_empty()) {
		status += "\n" + String("\n").join(problems);
	}
	_set_status(status);
	return true;
}

void StudioEventsPage::_create_event(const String &p_id) {
	commands = Array();
	event = Dictionary();
	event["schema_version"] = EVENT_SCHEMA_VERSION;
	event["id"] = p_id;
	event["title"] = TTR("New Event");
	event["notes"] = "";
	event["commands"] = commands;
	event["created"] = StudioFolders::now(); // For the Most Recent sort.

	loaded_path = String();
	current_key = UNSAVED_KEY_PREFIX + p_id;
	event_open = true;
	folded.clear();
	_fill_fields();
	dirty = false;
	_set_dirty(true);
	_refresh_event_list(); // Lists it as "(unsaved)" until it's written.
	_set_status(autosave_enabled ? vformat(TTR("New event %s. Auto-Save writes it to res://events/%s.json."), p_id, p_id) : vformat(TTR("New event %s. It's saved to res://events/%s.json when you press Save All (Ctrl+S)."), p_id, p_id));
}

String StudioEventsPage::_next_free_event_id() const {
	const String prefix = (installment_id.is_empty() ? String("story") : installment_id) + "_ch01_evt_";
	for (int n = 1;; n++) {
		const String id = prefix + String::num_int64(n).pad_zeros(2);
		const String key = UNSAVED_KEY_PREFIX + id;
		if (!FileAccess::exists(String(EVENTS_DIR).path_join(id + ".json")) && !buffers.has(key) && key != current_key) {
			return id;
		}
	}
}

void StudioEventsPage::_open_or_prepare_now(const String &p_event_id, const String &p_legacy_dialogue) {
	const String path = String(EVENTS_DIR).path_join(p_event_id + ".json");
	if (FileAccess::exists(path)) {
		_switch_to(path);
		return;
	}
	_stash_current();
	_create_event(p_event_id);
	if (p_legacy_dialogue.is_empty()) {
		return;
	}
	// An older trigger that only had dialogue_id: start the event with a Dialogues & Text command for it,
	// naming the dialogue by its Title when the file can be found.
	String title = p_legacy_dialogue;
	const String dialogue_path = StudioDialogueEditor::find_dialogue_path(p_legacy_dialogue);
	if (!dialogue_path.is_empty()) {
		const Array all = StudioDialogueEditor::list_dialogues();
		for (int i = 0; i < all.size(); i++) {
			const Dictionary entry = all[i];
			if (String(entry.get("path", "")) == dialogue_path) {
				title = entry.get("title", title);
				break;
			}
		}
	}
	Dictionary command = _make_command("dialogue");
	command["title"] = title;
	_insert_command(command, 0);
	_set_status(vformat(TTR("New event %s, starting with a Text command for the trigger's old dialogue \"%s\". Press Save All (Ctrl+S) to keep it."), p_event_id, title));
}

void StudioEventsPage::_event_list_selected(int p_index) {
	if (p_index < 0 || p_index >= event_files.size()) {
		return;
	}
	_switch_to(event_files[p_index]); // Never blocks: unsaved edits stay with their event.
}

void StudioEventsPage::_new_pressed() {
	_stash_current();
	_create_event(_next_free_event_id());
}

// ---------------------------------------------------------------------------
// Switching events (see STUDIO_SPEC.md, "Switching events and Auto-Save").

bool StudioEventsPage::_stash_current() {
	if (autosave_timer) {
		autosave_timer->stop(); // Only the open event is auto-saved.
	}
	if (!event_open || !dirty) {
		return false;
	}
	Dictionary buffer;
	buffer["event"] = event;
	buffer["commands"] = commands;
	buffer["loaded_path"] = loaded_path;
	Array folds;
	for (int fold : folded) {
		folds.push_back(fold);
	}
	buffer["folded"] = folds;
	buffers[current_key] = buffer;
	return true;
}

bool StudioEventsPage::_open_key(const String &p_key) {
	if (buffers.has(p_key)) {
		const Dictionary buffer = buffers[p_key];
		buffers.erase(p_key);
		event = buffer["event"];
		commands = buffer["commands"];
		loaded_path = buffer["loaded_path"];
		folded.clear();
		const Array folds = buffer.get("folded", Array());
		for (int i = 0; i < folds.size(); i++) {
			folded.insert(int(folds[i]));
		}
		current_key = p_key;
		event_open = true;
		_fill_fields();
		dirty = false;
		_set_dirty(true); // Its edits are still unsaved; Auto-Save picks them up now that it's open.
		_select_loaded_in_list();
		_set_status(vformat(TTR("Opened %s with its unsaved edits."), loaded_path.is_empty() ? _get_string(event, "id") : loaded_path));
		return true;
	}
	if (p_key.begins_with(UNSAVED_KEY_PREFIX)) {
		return false;
	}
	return _open_event_file(p_key);
}

// The open event's unsaved edits are kept in buffers, then p_key opens. If it can't, the open event stays.
void StudioEventsPage::_switch_to(const String &p_key) {
	if (event_open && p_key == current_key) {
		return;
	}
	const String previous = current_key;
	const bool stashed = _stash_current();
	if (_open_key(p_key)) {
		return;
	}
	if (stashed) {
		buffers.erase(previous); // Still open, unchanged.
	}
	_set_dirty(dirty); // Restarts Auto-Save for the event that stayed open.
	_select_loaded_in_list();
}

String StudioEventsPage::_write_event(Dictionary &r_event, const Array &p_commands, String &r_loaded_path) {
	const String id = _get_string(r_event, "id");
	if (!_is_valid_id(id)) {
		return vformat(TTR("Event ID \"%s\" isn't valid. Use lowercase letters, digits and _, and don't start with a digit."), id);
	}
	const String path = String(EVENTS_DIR).path_join(id + ".json");
	if (FileAccess::exists(path) && path != r_loaded_path) {
		return vformat(TTR("%s already exists. Choose another Event ID."), path);
	}
	if (!DirAccess::dir_exists_absolute(EVENTS_DIR)) {
		const Error dir_err = DirAccess::make_dir_recursive_absolute(EVENTS_DIR);
		if (dir_err != OK) {
			return vformat(TTR("Couldn't create the folder %s (error %d)."), EVENTS_DIR, dir_err);
		}
	}
	r_event["commands"] = p_commands;
	const String error = _write_event_json(path, r_event);
	if (!error.is_empty()) {
		return error;
	}
	r_loaded_path = path;
	return String();
}

bool StudioEventsPage::_save_event(bool p_quiet) {
	if (!event_open) {
		return false;
	}
	const String before = loaded_path;
	const String problem = _write_event(event, commands, loaded_path);
	if (!problem.is_empty()) {
		if (p_quiet) {
			_set_status(vformat(TTR("Auto-Save skipped: %s"), problem));
		} else {
			EditorNode::get_singleton()->show_warning(problem, TTR("Event Not Saved"));
		}
		return false;
	}
	const String id = event["id"];
	String status = vformat(p_quiet ? TTR("Auto-saved %s.") : TTR("Saved %s."), loaded_path);
	if (!before.is_empty() && before != loaded_path) {
		status += "\n" + vformat(TTR("The ID changed, so this was saved as a new file. %s is still there."), before);
	}
	if (!_matches_event_pattern(id, installment_id)) {
		// The naming rule is a convention, so it's a reminder and doesn't block saving.
		status += "\n" + vformat(TTR("The ID doesn't follow the %s_ch<NN>_evt_<slug> naming rule."), installment_id.is_empty() ? String("<installment>") : installment_id);
	}
	current_key = loaded_path;
	_set_dirty(false);
	if (before != loaded_path) {
		// A new file: the list and the pickers' event IDs change.
		_load_project_lists();
		_refresh_event_list();
	}
	_set_status(status);
	return true;
}

// ---------------------------------------------------------------------------
// Auto-Save: the open event is written 0.5 s after its last edit. It waits while the Event ID is being
// typed, and never renames a saved event's file (Save All does that, leaving the old file).

void StudioEventsPage::_autosave_timeout() {
	if (!autosave_enabled || !event_open || !dirty) {
		return;
	}
	if (id_edit->has_focus()) {
		return; // _id_focus_exited() starts it again.
	}
	const String path = String(EVENTS_DIR).path_join(_get_string(event, "id") + ".json");
	if (!loaded_path.is_empty() && path != loaded_path) {
		_set_status(TTR("The Event ID changed, so Auto-Save waits: Save All (Ctrl+S) saves it under the new ID and keeps the old file."));
		return;
	}
	_save_event(true);
}

void StudioEventsPage::_id_focus_exited() {
	if (autosave_enabled && event_open && dirty) {
		autosave_timer->start();
	}
}

void StudioEventsPage::_autosave_toggled(bool p_pressed) {
	autosave_enabled = p_pressed;
	if (EditorSettings::get_singleton()) {
		EditorSettings::get_singleton()->set_project_metadata("studio_events", "auto_save", p_pressed);
	}
	if (!p_pressed) {
		autosave_timer->stop();
	} else if (event_open && dirty) {
		autosave_timer->start();
	}
	_set_status(p_pressed ? TTR("Auto-Save on: the open event is saved 0.5 s after each edit.") : TTR("Auto-Save off: Save All (Ctrl+S) saves your edits."));
}

void StudioEventsPage::_delete_event_pressed() {
	if (!event_open) {
		return;
	}
	if (loaded_path.is_empty()) {
		delete_event_dialog->set_text(TTR("This event was never saved. Discard it?"));
	} else {
		delete_event_dialog->set_text(vformat(TTR("Delete %s? This can't be undone. Triggers that run this event will need another one."), loaded_path));
	}
	delete_event_dialog->popup_centered();
}

void StudioEventsPage::_delete_event_confirmed() {
	if (!loaded_path.is_empty()) {
		const Error err = DirAccess::remove_absolute(loaded_path);
		if (err != OK) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't delete %s (error %d)."), loaded_path, err));
			return;
		}
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->update_file(loaded_path);
		}
		_set_status(vformat(TTR("Deleted %s."), loaded_path));
	}
	event = Dictionary();
	commands = Array();
	loaded_path = String();
	current_key = String();
	event_open = false;
	_set_dirty(false);
	_fill_fields();
	_load_project_lists();
	_refresh_event_list();
}

// ---------------------------------------------------------------------------
// Event Contents.

void StudioEventsPage::_fill_fields() {
	editor_column->set_visible(event_open);
	delete_button->set_disabled(!event_open);
	if (!event_open) {
		contents_tree->clear();
		rows.clear();
		previewer->stop();
		return;
	}
	updating_fields = true;
	id_edit->set_text(event["id"]);
	title_edit->set_text(event["title"]);
	notes_edit->set_text(event["notes"]);
	updating_fields = false;
	_fill_preview_scene_option();
	_rebuild_contents();
}

void StudioEventsPage::_info_text_changed(const String &p_text) {
	if (updating_fields || !event_open) {
		return;
	}
	event["id"] = id_edit->get_text().strip_edges();
	event["title"] = title_edit->get_text().strip_edges();
	event["notes"] = notes_edit->get_text().strip_edges();
	_set_dirty(true);
	_refresh_current_label(); // The list shows the new title (or, before the first save, the new ID).
}

// Builds the rows from the flat list, RPG Maker style: a head row, its indented body, ": Else" /
// ": When" rows at the head's depth, and ": End". Each body ends with an empty "◆" insertion row.
void StudioEventsPage::_rebuild_contents(int p_select_index) {
	rows.clear();
	struct Frame {
		bool in_body = false; // A choice has no body until its first "when".
	};
	Vector<Frame> stack;
	const auto add_row = [&](RowKind p_kind, int p_index, int p_depth) {
		Row row;
		row.kind = p_kind;
		row.index = p_index;
		row.depth = p_depth;
		rows.push_back(row);
	};
	for (int i = 0; i < commands.size(); i++) {
		const String cmd = _cmd_of(commands[i]);
		const int depth = stack.size();
		if (_is_branch(cmd) && !stack.is_empty()) {
			if (stack[depth - 1].in_body) {
				add_row(ROW_INSERT, i, depth);
			}
			add_row(ROW_COMMAND, i, depth - 1);
			if (cmd == "end") {
				stack.resize(depth - 1);
			} else {
				stack.write[depth - 1].in_body = true;
			}
			continue;
		}
		add_row(ROW_COMMAND, i, depth);
		if (_is_block_head(cmd)) {
			Frame frame;
			frame.in_body = StudioRmEvents::is_if_head(cmd); // rm-studio only: and rm_if_condition.
			stack.push_back(frame);
		}
	}
	add_row(ROW_INSERT, commands.size(), 0);

	contents_tree->clear();
	TreeItem *root = contents_tree->create_item();
	TreeItem *to_select = nullptr;
	for (int r = 0; r < rows.size(); r++) {
		const Row &row = rows[r];
		TreeItem *item = contents_tree->create_item(root);
		item->set_metadata(0, r);
		const String indent = String("    ").repeat(row.depth);
		if (row.kind == ROW_INSERT) {
			item->set_text(1, indent + String::utf8("◆"));
			item->set_custom_color(1, INSERT_COLOR);
			item->set_tooltip_text(1, TTR("Double-click to add a command here."));
		} else {
			const String cmd = _cmd_of(commands[row.index]);
			item->set_text(1, indent + (_is_branch(cmd) ? String() : String::utf8("◆ ")) + _row_text(row.index));
			item->set_custom_color(1, _row_color(row.index));
			if (_is_block_head(cmd)) {
				item->set_tooltip_text(0, TTR("Click to fold or unfold this block."));
			}
			if (row.index == p_select_index) {
				to_select = item;
			}
		}
	}
	if (to_select) {
		to_select->select(1);
	}
	_apply_folds();
	if (to_select) {
		contents_tree->scroll_to_item(to_select);
	}
	_refresh_flow_graph(); // rm-studio only.
}

// ---------------------------------------------------------------------------
// rm-studio only: the List | Graph toggle. The graph is a view of `commands`; every edit goes back through the
// list's own functions, which change the array and rebuild both views.

void StudioEventsPage::_set_graph_view(bool p_graph) {
	contents_frame->set_visible(!p_graph);
	flow_graph->set_visible(p_graph);
	_refresh_flow_graph();
}

void StudioEventsPage::_refresh_flow_graph() {
	if (!flow_graph || !flow_graph->is_visible()) {
		return;
	}
	PackedStringArray labels;
	PackedColorArray colors;
	for (int i = 0; i < commands.size(); i++) {
		labels.push_back(_row_text(i));
		colors.push_back(_row_color(i));
	}
	flow_graph->set_commands(event_open ? _get_string(event, "id") : String(), commands, labels, colors);
	const Row row = _selected_row();
	if (row.index >= 0 && row.kind == ROW_COMMAND) {
		flow_graph->select_command(row.index);
	}
}

int StudioEventsPage::_row_of_command(int p_index) const {
	for (int r = 0; r < rows.size(); r++) {
		if (rows[r].kind == ROW_COMMAND && rows[r].index == p_index) {
			return r;
		}
	}
	return -1;
}

void StudioEventsPage::_flow_select(int p_index) {
	const int r = _row_of_command(p_index);
	TreeItem *root = contents_tree->get_root();
	if (r >= 0 && root && r < root->get_child_count()) {
		root->get_child(r)->select(1);
	}
}

void StudioEventsPage::_flow_activate(int p_index) {
	_flow_select(p_index);
	_contents_activated();
}

void StudioEventsPage::_flow_menu(int p_index, const Vector2 &p_screen_position) {
	const int r = _row_of_command(p_index);
	if (r >= 0) {
		_flow_select(p_index);
		_open_context_menu(r, p_screen_position);
	}
}

void StudioEventsPage::_flow_insert(int p_at) {
	if (!event_open || !_is_valid_insert_point(p_at)) {
		_set_status(TTR("A command can't be added there."));
		return;
	}
	_open_commands_popup(p_at);
}

// Shows or hides rows inside folded blocks, updates the fold markers, and re-stripes the visible rows.
// The selected row gets no stripe, so the tree's "selected" style (a bright outline over a tinted fill,
// set in the constructor) shows: custom cell backgrounds are drawn over the selection.
void StudioEventsPage::_apply_folds() {
	TreeItem *root = contents_tree->get_root();
	if (!root) {
		return;
	}
	int hide_end = -1; // Command index of the folded block's "end"; rows up to it are hidden.
	int stripe = 0;
	for (TreeItem *item = root->get_first_child(); item; item = item->get_next()) {
		const Row &row = rows[int(item->get_metadata(0))];
		const bool hidden = hide_end >= 0 && row.index <= hide_end;
		item->set_visible(!hidden);
		if (hidden) {
			continue;
		}
		hide_end = -1;
		if (row.kind == ROW_COMMAND && _is_block_head(_cmd_of(commands[row.index]))) {
			const bool is_folded = folded.has(row.index);
			item->set_text(0, String::utf8(is_folded ? "▸" : "▾"));
			if (is_folded) {
				hide_end = _block_end(commands, row.index);
			}
		}
		const Color stripe_color = STRIPE_COLORS[stripe++ % 2];
		if (item->is_selected(1)) {
			item->clear_custom_bg_color(0);
			item->clear_custom_bg_color(1);
		} else {
			item->set_custom_bg_color(0, stripe_color);
			item->set_custom_bg_color(1, stripe_color);
		}
	}
}

void StudioEventsPage::_contents_selection_changed() {
	_apply_folds(); // Moves the selection outline to the newly selected row.
	_update_command_inspector();
	if (flow_graph && flow_graph->is_visible()) { // rm-studio only.
		const Row row = _selected_row();
		if (row.index >= 0 && row.kind == ROW_COMMAND) {
			flow_graph->select_command(row.index);
		}
	}
}

// The Command Inspector window: the selected command as indented JSON.
void StudioEventsPage::_update_command_inspector() {
	const Row row = _selected_row();
	const bool is_command = event_open && row.index >= 0 && row.kind != ROW_INSERT && row.index < commands.size();
	inspector_edit_button->set_disabled(!is_command);
	inspector_text->set_text(is_command ? JSON::stringify(commands[row.index], "\t", false) : String());
}

StudioEventsPage::Row StudioEventsPage::_selected_row() const {
	TreeItem *item = contents_tree->get_selected();
	if (!item || item->get_metadata(0).get_type() != Variant::INT) {
		return Row();
	}
	const int index = item->get_metadata(0);
	return (index >= 0 && index < rows.size()) ? rows[index] : Row();
}

// Double-click or Enter: an empty "◆" row opens Event Commands; a command row opens its editor.
void StudioEventsPage::_contents_activated() {
	const Row row = _selected_row();
	if (row.index < 0) {
		return;
	}
	if (row.kind == ROW_INSERT) {
		_open_commands_popup(row.index);
		return;
	}
	int index = row.index;
	String cmd = _cmd_of(commands[index]);
	if (cmd == "else" || cmd == "when") {
		index = _find_head(index); // Branches are edited through their If / Show Choices row.
		cmd = index >= 0 ? _cmd_of(commands[index]) : String();
	} else if (cmd == "end") {
		_set_status(TTR("Double-click the block's first row to edit it."));
		return;
	}
	if (cmd == "dialogue") {
		_open_dialogue_picker(index);
	} else if (_find_command(cmd) && _has_params(cmd)) {
		_open_param_dialog(cmd, index);
	} else if (!_find_command(cmd)) {
		_set_status(vformat(TTR("\"%s\" isn't a known command. It's kept in the file as-is."), cmd));
	}
}

// A click on the fold column of a block head folds or unfolds it. A right-click opens the row menu.
void StudioEventsPage::_contents_mouse_selected(const Vector2 &p_position, MouseButton p_button) {
	if (p_button == MouseButton::RIGHT) {
		TreeItem *item = contents_tree->get_selected();
		if (item && item->get_metadata(0).get_type() == Variant::INT) {
			_open_context_menu(int(item->get_metadata(0)), contents_tree->get_screen_position() + p_position);
		}
		return;
	}
	if (p_button != MouseButton::LEFT || contents_tree->get_column_at_position(p_position) != 0) {
		return;
	}
	const Row row = _selected_row();
	if (row.kind != ROW_COMMAND || row.index < 0 || !_is_block_head(_cmd_of(commands[row.index]))) {
		return;
	}
	if (folded.has(row.index)) {
		folded.erase(row.index);
	} else {
		folded.insert(row.index);
	}
	_apply_folds();
}

void StudioEventsPage::_contents_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo()) {
		return;
	}
	if (key->get_keycode() == Key::KEY_DELETE) {
		_delete_selected();
		contents_tree->accept_event();
	} else if (key->get_keycode() == Key::INSERT) {
		const Row row = _selected_row();
		if (row.index >= 0) {
			_open_commands_popup(row.index); // Inserts above the selected row.
		}
		contents_tree->accept_event();
	} else if (key->is_command_or_control_pressed() && (key->get_keycode() == Key::UP || key->get_keycode() == Key::DOWN)) {
		_move_selected(key->get_keycode() == Key::UP ? -1 : 1);
		contents_tree->accept_event();
	} else if (key->is_command_or_control_pressed() && !key->is_shift_pressed() && !key->is_alt_pressed()) {
		// Ctrl+C / Ctrl+X / Ctrl+V / Ctrl+D: the right-click menu's Copy, Cut, Paste and Duplicate, on the
		// selected row (whole If / Show Choices blocks included).
		int action = -1;
		switch (key->get_keycode()) {
			case Key::C:
				action = CONTEXT_COPY;
				break;
			case Key::X:
				action = CONTEXT_CUT;
				break;
			case Key::V:
				action = CONTEXT_PASTE;
				break;
			case Key::D:
				action = CONTEXT_DUPLICATE;
				break;
			default:
				break;
		}
		TreeItem *item = contents_tree->get_selected();
		if (action >= 0 && item && event_open) {
			context_row = int(item->get_metadata(0));
			_context_menu_id_pressed(action);
			contents_tree->accept_event();
		}
	}
}

// Keeps fold marks on the same commands after p_delta commands are inserted (> 0) or removed (< 0) at p_from.
void StudioEventsPage::_shift_folds(int p_from, int p_delta) {
	HashSet<int> shifted;
	for (const int index : folded) {
		if (p_delta < 0 && index >= p_from && index < p_from - p_delta) {
			continue; // Removed.
		}
		shifted.insert(index >= p_from ? index + p_delta : index);
	}
	folded = shifted;
}

// Ctrl+Up / Ctrl+Down: swaps the selected command (or whole block) with its neighbor in the same body.
void StudioEventsPage::_move_selected(int p_direction) {
	const Row row = _selected_row();
	if (row.kind != ROW_COMMAND || row.index < 0) {
		return;
	}
	const String cmd = _cmd_of(commands[row.index]);
	if (_is_branch(cmd)) {
		_set_status(TTR("Move a block by its first row."));
		return;
	}
	const int start = row.index;
	const int end = _is_block_head(cmd) ? _block_end(commands, start) + 1 : start + 1; // Exclusive.
	int other_start = -1;
	int other_end = -1;
	if (p_direction < 0) {
		const int prev = start - 1;
		if (prev < 0) {
			return;
		}
		const String prev_cmd = _cmd_of(commands[prev]);
		if (_is_block_head(prev_cmd) || prev_cmd == "else" || prev_cmd == "when") {
			return; // Already first in its body.
		}
		other_end = start;
		other_start = prev_cmd == "end" ? _find_head(prev) : prev;
	} else {
		if (end >= commands.size()) {
			return;
		}
		const String next_cmd = _cmd_of(commands[end]);
		if (_is_branch(next_cmd)) {
			return; // Already last in its body.
		}
		other_start = end;
		other_end = _is_block_head(next_cmd) ? _block_end(commands, end) + 1 : end + 1;
	}
	if (other_start < 0) {
		return;
	}
	// Rebuild the list with the two neighboring ranges swapped.
	const int first_start = MIN(start, other_start);
	const int first_end = p_direction < 0 ? other_end : end;
	const int second_end = p_direction < 0 ? end : other_end;
	Array moved;
	for (int i = 0; i < first_start; i++) {
		moved.push_back(commands[i]);
	}
	for (int i = first_end; i < second_end; i++) {
		moved.push_back(commands[i]);
	}
	for (int i = first_start; i < first_end; i++) {
		moved.push_back(commands[i]);
	}
	for (int i = second_end; i < commands.size(); i++) {
		moved.push_back(commands[i]);
	}
	commands = moved;
	event["commands"] = commands;
	folded.clear(); // Indexes moved; folds are a view setting, so they're simply reset.
	_set_dirty(true);
	_rebuild_contents(p_direction < 0 ? other_start : start + (other_end - other_start));
}

void StudioEventsPage::_delete_selected() {
	const Row row = _selected_row();
	if (row.kind != ROW_COMMAND || row.index < 0) {
		return;
	}
	const String cmd = _cmd_of(commands[row.index]);
	if (cmd == "when") {
		_set_status(TTR("To remove a branch, edit the Show Choices row and remove its option."));
		return;
	}
	if (cmd == "end") {
		_set_status(TTR("To remove a block, delete its first row."));
		return;
	}
	int count = 1;
	if (_is_block_head(cmd)) {
		count = _block_end(commands, row.index) - row.index + 1;
	} else if (cmd == "else") {
		const int head = _find_head(row.index);
		count = _block_end(commands, head) - row.index; // The else row and its body, not the "end".
	}
	delete_index = row.index;
	delete_command_dialog->set_text(count == 1 ? TTR("Delete this command?") : vformat(TTR("Delete this block and the %d command rows inside it?"), count - 1));
	delete_command_dialog->popup_centered();
}

void StudioEventsPage::_delete_command_confirmed() {
	if (delete_index < 0 || delete_index >= commands.size()) {
		return;
	}
	const String cmd = _cmd_of(commands[delete_index]);
	int count = 1;
	if (_is_block_head(cmd)) {
		count = _block_end(commands, delete_index) - delete_index + 1;
	} else if (cmd == "else") {
		const int head = _find_head(delete_index);
		count = _block_end(commands, head) - delete_index;
		Dictionary head_command = commands[head];
		head_command["has_else"] = false;
	}
	for (int i = 0; i < count; i++) {
		commands.remove_at(delete_index);
	}
	_shift_folds(delete_index, -count);
	event["commands"] = commands;
	_set_dirty(true);
	_rebuild_contents(delete_index < commands.size() ? delete_index : -1);
	delete_index = -1;
}

// ---------------------------------------------------------------------------
// Mouse-first editing: drag-and-drop reordering and the right-click menu.

// The commands that move with the command at p_index: [r_start, r_end). A block head takes its whole
// block. Else / When / End rows only move with their block, so they return false.
bool StudioEventsPage::_get_movable_range(int p_index, int &r_start, int &r_end) const {
	if (p_index < 0 || p_index >= commands.size()) {
		return false;
	}
	const String cmd = _cmd_of(commands[p_index]);
	if (_is_branch(cmd)) {
		return false;
	}
	r_start = p_index;
	r_end = _is_block_head(cmd) ? _block_end(commands, p_index) + 1 : p_index + 1;
	return true;
}

// A command can go at p_at unless that would put it between a Show Choices row and its first When.
bool StudioEventsPage::_is_valid_insert_point(int p_at) const {
	if (p_at < 0 || p_at > commands.size()) {
		return false;
	}
	const String before = p_at == 0 ? String() : _cmd_of(commands[p_at - 1]);
	return before != "choice" && before != "random_branch";
}

// Where a drop lands for a drop section of p_row (-1: above the row, 1: below it).
int StudioEventsPage::_drop_point(const Row &p_row, int p_section) const {
	if (p_row.kind == ROW_INSERT) {
		return p_row.index; // The empty "◆" row is the end of its body, whichever half is hovered.
	}
	const String cmd = _cmd_of(commands[p_row.index]);
	if (p_section < 0) {
		if (cmd == "else" || cmd == "when") {
			return -1; // Above a branch row is the previous branch's empty "◆" row; drop there instead.
		}
		return p_row.index;
	}
	if (_is_block_head(cmd)) {
		if (folded.has(p_row.index)) {
			return _block_end(commands, p_row.index) + 1; // Below a folded block: after the whole block.
		}
		return (cmd == "choice" || cmd == "random_branch") ? p_row.index + 2 : p_row.index + 1; // First in the body (a choice's first When).
	}
	return p_row.index + 1; // Below a command, an Else / When (first in its branch) or an End (after the block).
}

// Where Paste puts commands for a right-clicked row: above a command, at an empty "◆" row, or first
// in the branch of an Else / When row.
int StudioEventsPage::_paste_point(const Row &p_row) const {
	if (p_row.kind == ROW_INSERT) {
		return p_row.index;
	}
	const String cmd = _cmd_of(commands[p_row.index]);
	return (cmd == "else" || cmd == "when") ? p_row.index + 1 : p_row.index;
}

Variant StudioEventsPage::get_drag_data_fw(const Point2 &p_point, Control *p_from) {
	TreeItem *item = contents_tree->get_item_at_position(p_point);
	if (!item || item->get_metadata(0).get_type() != Variant::INT || int(item->get_metadata(0)) < 0 || int(item->get_metadata(0)) >= rows.size()) {
		return Variant();
	}
	const Row row = rows[int(item->get_metadata(0))];
	int start = -1;
	int end = -1;
	if (row.kind != ROW_COMMAND || !_get_movable_range(row.index, start, end)) {
		return Variant(); // Empty rows and Else / When / End rows can't be dragged.
	}
	Dictionary data;
	data["type"] = EVENT_DRAG_TYPE;
	data["start"] = start;
	data["end"] = end;
	Label *preview = memnew(Label);
	const int nested = end - start - 1;
	preview->set_text(String::utf8("◆ ") + _row_text(start) + (nested > 0 ? vformat(TTR("  (+%d rows)"), nested) : String()));
	preview->add_theme_color_override(SceneStringName(font_color), _row_color(start));
	contents_tree->set_drag_preview(preview);
	// Tree resets its drop mode to 0 at the end of every drag (NOTIFICATION_DRAG_END), so it's turned on
	// again for each drag. Setting it once in the constructor made only the first drag work.
	contents_tree->set_drop_mode_flags(Tree::DROP_MODE_INBETWEEN);
	return data;
}

bool StudioEventsPage::_drop_target(const Point2 &p_point, const Variant &p_data, int &r_start, int &r_end, int &r_at) const {
	if (p_data.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary data = p_data;
	if (String(data.get("type", "")) != EVENT_DRAG_TYPE) {
		return false;
	}
	r_start = data.get("start", -1);
	r_end = data.get("end", -1);
	if (r_start < 0 || r_end > commands.size() || r_start >= r_end) {
		return false;
	}
	TreeItem *item = contents_tree->get_item_at_position(p_point);
	if (!item) {
		r_at = commands.size(); // Below the last row: the end of the list.
	} else {
		const int section = contents_tree->get_drop_section_at_position(p_point);
		if (section == -100) {
			return false;
		}
		r_at = _drop_point(rows[int(item->get_metadata(0))], section);
	}
	if (r_at < 0 || !_is_valid_insert_point(r_at)) {
		return false;
	}
	return r_at <= r_start || r_at >= r_end; // A block can't be dropped inside itself.
}

bool StudioEventsPage::can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const {
	int start = -1;
	int end = -1;
	int at = -1;
	return _drop_target(p_point, p_data, start, end, at);
}

void StudioEventsPage::drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) {
	int start = -1;
	int end = -1;
	int at = -1;
	if (_drop_target(p_point, p_data, start, end, at)) {
		_move_range(start, end, at);
	}
}

// Moves commands [p_start, p_end) so they start at p_at (an index in the list before the move).
void StudioEventsPage::_move_range(int p_start, int p_end, int p_at) {
	if (p_at >= p_start && p_at <= p_end) {
		return; // Dropped onto itself: nothing moves.
	}
	const Array block = _copy_range(p_start, p_end);
	const int count = p_end - p_start;
	for (int i = 0; i < count; i++) {
		commands.remove_at(p_start);
	}
	const int at = p_at > p_start ? p_at - count : p_at;
	for (int i = 0; i < block.size(); i++) {
		commands.insert(at + i, block[i]);
	}
	event["commands"] = commands;
	folded.clear(); // Indexes moved; folds are a view setting, so they're simply reset.
	_set_dirty(true);
	_rebuild_contents(at);
	_set_status(count == 1 ? TTR("Moved the command.") : vformat(TTR("Moved the block (%d rows)."), count));
}

// Deep copies, so a pasted or duplicated block never shares Dictionaries with the original.
Array StudioEventsPage::_copy_range(int p_start, int p_end) const {
	Array block;
	for (int i = p_start; i < p_end; i++) {
		block.push_back(commands[i].duplicate(true));
	}
	return block;
}

void StudioEventsPage::_remove_range(int p_start, int p_end) {
	for (int i = p_start; i < p_end; i++) {
		commands.remove_at(p_start);
	}
	_shift_folds(p_start, p_start - p_end);
	event["commands"] = commands;
	_set_dirty(true);
	_rebuild_contents(p_start < commands.size() ? p_start : -1);
}

// Inserts a whole command or block (already closed, as copied by _copy_range) at p_at.
void StudioEventsPage::_insert_block(const Array &p_block, int p_at) {
	const int at = CLAMP(p_at, 0, commands.size());
	for (int i = 0; i < p_block.size(); i++) {
		commands.insert(at + i, Variant(p_block[i]).duplicate(true));
	}
	_shift_folds(at, p_block.size());
	event["commands"] = commands;
	_set_dirty(true);
	_rebuild_contents(at);
}

void StudioEventsPage::_open_context_menu(int p_row, const Vector2 &p_screen_position) {
	if (p_row < 0 || p_row >= rows.size()) {
		return;
	}
	context_row = p_row;
	const Row &row = rows[p_row];
	int start = -1;
	int end = -1;
	const bool movable = row.kind == ROW_COMMAND && _get_movable_range(row.index, start, end);
	const bool deletable = row.kind == ROW_COMMAND && _cmd_of(commands[row.index]) != "when" && _cmd_of(commands[row.index]) != "end";
	const bool can_paste = !clipboard.is_empty() && _is_valid_insert_point(_paste_point(row));

	context_menu->clear();
	context_menu->add_icon_item(get_editor_theme_icon(SNAME("Duplicate")), TTR("Duplicate"), CONTEXT_DUPLICATE, KeyModifierMask::CMD_OR_CTRL | Key::D);
	context_menu->set_item_disabled(-1, !movable);
	context_menu->add_icon_item(get_editor_theme_icon(SNAME("ActionCopy")), TTR("Copy"), CONTEXT_COPY, KeyModifierMask::CMD_OR_CTRL | Key::C);
	context_menu->set_item_disabled(-1, !movable);
	context_menu->add_icon_item(get_editor_theme_icon(SNAME("ActionCut")), TTR("Cut"), CONTEXT_CUT, KeyModifierMask::CMD_OR_CTRL | Key::X);
	context_menu->set_item_disabled(-1, !movable);
	context_menu->add_icon_item(get_editor_theme_icon(SNAME("ActionPaste")), clipboard.size() > 1 ? vformat(TTR("Paste (%d rows)"), clipboard.size()) : TTR("Paste"), CONTEXT_PASTE, KeyModifierMask::CMD_OR_CTRL | Key::V);
	context_menu->set_item_disabled(-1, !can_paste);
	context_menu->add_separator();
	context_menu->add_icon_item(get_editor_theme_icon(SNAME("Remove")), TTR("Delete..."), CONTEXT_DELETE, Key::KEY_DELETE);
	context_menu->set_item_icon_modulate(-1, Color(1.0, 0.42, 0.42)); // Red, like every Studio Delete.
	context_menu->set_item_disabled(-1, !deletable);
	context_menu->set_position(p_screen_position);
	context_menu->reset_size();
	context_menu->popup();
}

void StudioEventsPage::_context_menu_id_pressed(int p_id) {
	if (context_row < 0 || context_row >= rows.size()) {
		return;
	}
	const Row row = rows[context_row];
	int start = -1;
	int end = -1;
	switch (p_id) {
		case CONTEXT_DUPLICATE: {
			if (row.kind == ROW_COMMAND && _get_movable_range(row.index, start, end)) {
				_insert_block(_copy_range(start, end), end); // Just below the original.
				_set_status(TTR("Duplicated."));
			}
		} break;
		case CONTEXT_COPY: {
			if (row.kind == ROW_COMMAND && _get_movable_range(row.index, start, end)) {
				clipboard = _copy_range(start, end);
				_set_status(end - start > 1 ? vformat(TTR("Copied the block (%d rows)."), end - start) : TTR("Copied."));
			}
		} break;
		case CONTEXT_CUT: {
			if (row.kind == ROW_COMMAND && _get_movable_range(row.index, start, end)) {
				clipboard = _copy_range(start, end);
				_remove_range(start, end);
				_set_status(TTR("Cut. Right-click a row and choose Paste to put it back somewhere."));
			}
		} break;
		case CONTEXT_PASTE: {
			const int at = _paste_point(row);
			if (!clipboard.is_empty() && _is_valid_insert_point(at)) {
				_insert_block(clipboard, at);
				_set_status(TTR("Pasted."));
			}
		} break;
		case CONTEXT_DELETE: {
			_delete_selected(); // The right-clicked row is the selected one; asks first.
		} break;
	}
}

// A right-click below the last row: the same menu as the list's final empty "◆" row (Paste at the end).
void StudioEventsPage::_contents_empty_clicked(const Vector2 &p_position, MouseButton p_button) {
	if (p_button != MouseButton::RIGHT || !event_open || rows.is_empty()) {
		return;
	}
	TreeItem *last = contents_tree->get_root() ? contents_tree->get_root()->get_child(-1) : nullptr;
	if (last) {
		last->select(1);
	}
	_open_context_menu(rows.size() - 1, contents_tree->get_screen_position() + p_position);
}

// ---------------------------------------------------------------------------
// Event Commands popup and parameter popups.

void StudioEventsPage::_open_commands_popup(int p_insert_at) {
	insert_at = p_insert_at;
	command_search->set_text(String());
	command_filter = -1;
	command_rail_buttons[0]->set_pressed_no_signal(true);
	_command_filter_changed();
	// At most 75% of the editor window tall (and 90% wide), centered, so its borders stay on screen.
	const Window *host = get_window();
	const Size2 host_size = host ? Size2(host->get_size()) : Size2(1280, 720) * EDSCALE;
	const Size2 size = Size2(MIN(900 * EDSCALE, host_size.x * 0.9), MIN(560 * EDSCALE, host_size.y * 0.75));
	commands_dialog->set_max_size(Size2i(host_size.x * 0.9, host_size.y * 0.75));
	commands_dialog->popup_centered(size);
	command_search->grab_focus();
}

void StudioEventsPage::_command_rail_pressed(int p_category) {
	command_filter = p_category;
	_command_filter_changed();
}

void StudioEventsPage::_command_search_changed_text(const String &p_text) {
	_command_filter_changed();
}

// Shows the commands in the selected category whose label or ID contains every word of the search.
void StudioEventsPage::_command_filter_changed() {
	const PackedStringArray words = command_search->get_text().to_lower().split(" ", false);
	bool category_has[CATEGORY_MAX] = {};
	for (int i = 0; i < command_buttons.size(); i++) {
		bool visible = command_filter < 0 || command_button_category[i] == command_filter;
		for (const String &word : words) {
			visible = visible && command_button_search[i].contains(word);
		}
		command_buttons[i]->set_visible(visible);
		if (visible) {
			category_has[command_button_category[i]] = true;
		}
	}
	for (int c = 0; c < CATEGORY_MAX; c++) {
		command_category_titles[c]->set_visible(category_has[c]);
	}
}

// Enter picks the first command still shown.
void StudioEventsPage::_command_search_submitted(const String &p_text) {
	for (int i = 0; i < command_buttons.size(); i++) {
		if (command_buttons[i]->is_visible()) {
			_command_picked(command_button_cmd[i]);
			return;
		}
	}
}

void StudioEventsPage::_command_picked(const String &p_cmd) {
	commands_dialog->hide();
	if (p_cmd == "dialogue") {
		_open_dialogue_picker(-1);
	} else if (_has_params(p_cmd)) {
		_open_param_dialog(p_cmd, -1);
	} else {
		_insert_command(_make_command(p_cmd), insert_at);
	}
}

void StudioEventsPage::_open_param_dialog(const String &p_cmd, int p_edit_index) {
	param_cmd = p_cmd;
	param_edit_index = p_edit_index;
	_load_project_lists();
	const Dictionary current = p_edit_index >= 0 ? Dictionary(commands[p_edit_index]) : _make_command(p_cmd);
	const CommandSpec *spec = _find_command(p_cmd);
	param_dialog->set_title(spec ? String(TTRGET(spec->menu_label)).trim_suffix("...") : p_cmd);

	for (int i = param_grid->get_child_count() - 1; i >= 0; i--) {
		Node *child = param_grid->get_child(i);
		param_grid->remove_child(child);
		child->queue_free();
	}
	param_fields.clear();
	param_kind_option = nullptr;
	param_condition_picker = nullptr;
	param_quest_edit = nullptr;
	param_step_picker = nullptr;

	for (const ParamSpec &param : PARAMS) {
		if (p_cmd != param.cmd) {
			continue;
		}
		Label *label = memnew(Label);
		label->set_text(TTRGET(param.label));
		param_grid->add_child(label);
		const Variant value = current.get(param.key, _param_default(param));
		Control *field = nullptr;
		Control *cell = nullptr; // What goes in the grid, when it isn't the field itself.
		switch (param.type) {
			case PARAM_BOOL: {
				CheckBox *check = memnew(CheckBox);
				check->set_pressed(bool(value));
				field = check;
			} break;
			case PARAM_INT:
			case PARAM_FLOAT: {
				SpinBox *spin = memnew(SpinBox);
				spin->set_min(param.min);
				spin->set_max(param.max);
				const bool move_speed = p_cmd == "set_speed" && String(param.key) == "speed";
				spin->set_step(param.type == PARAM_INT ? 1.0 : (move_speed ? 0.05 : 0.01));
				spin->set_value(double(value));
				field = spin;
				if (p_cmd == "wait") {
					break; // A plain number box: 1 to 6000 frames, no slider.
				}
				// HSlider and SpinBox share one range, so dragging and typing stay in step.
				HBoxContainer *pair = memnew(HBoxContainer);
				HSlider *slider = memnew(HSlider);
				slider->set_h_size_flags(SIZE_EXPAND_FILL);
				slider->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
				slider->set_v_size_flags(SIZE_SHRINK_CENTER);
				spin->share(slider); // The slider takes the SpinBox's range and value (never the other way round).
				pair->add_child(slider);
				pair->add_child(spin);
				cell = pair;
			} break;
			case PARAM_RM_LIST: { // rm-studio only: IDs from res://data/rm_*.json.
				OptionButton *option = memnew(OptionButton);
				option->add_item(TTR("(none)"));
				option->set_item_metadata(0, String());
				option->select(0);
				const String current_id = value.get_type() == Variant::STRING ? String(value) : String();
				const PackedStringArray ids = StudioRmEvents::list_ids(param.choices);
				for (const String &id : ids) {
					option->add_item(id);
					option->set_item_metadata(option->get_item_count() - 1, id);
					if (id == current_id) {
						option->select(option->get_item_count() - 1);
					}
				}
				if (!current_id.is_empty() && !ids.has(current_id)) {
					option->add_item(vformat(TTR("%s (missing)"), current_id)); // Kept, never silently replaced.
					option->set_item_metadata(option->get_item_count() - 1, current_id);
					option->select(option->get_item_count() - 1);
				}
				field = option;
			} break;
			case PARAM_BALLOON: {
				OptionButton *option = memnew(OptionButton);
				option->add_item(TTR("(pick a balloon)"));
				option->set_item_metadata(0, String());
				option->select(0);
				const Array rows = StudioDatabasePage::list_entries(StudioDatabasePage::REG_BALLOONS);
				const String current_id = value.get_type() == Variant::STRING ? String(value) : String();
				bool found = current_id.is_empty();
				for (int e = 0; e < rows.size(); e++) {
					const Dictionary entry = rows[e];
					const String id = _get_string(entry, "id");
					const String name = _get_string(entry, "name");
					option->add_item(name.is_empty() ? id : vformat("%s (%s)", id, name));
					option->set_item_metadata(option->get_item_count() - 1, id);
					if (id == current_id) {
						option->select(option->get_item_count() - 1);
						found = true;
					}
				}
				if (rows.is_empty()) {
					option->add_item(TTR("(add balloons in Database > Balloons)"));
					option->set_item_disabled(option->get_item_count() - 1, true);
				}
				if (!found) {
					// Kept as it is, so an unknown ID is never silently replaced.
					option->add_item(vformat(TTR("%s (missing)"), current_id));
					option->set_item_metadata(option->get_item_count() - 1, current_id);
					option->select(option->get_item_count() - 1);
				}
				field = option;
			} break;
			case PARAM_ENUM: {
				OptionButton *option = memnew(OptionButton);
				const PackedStringArray choices = String(param.choices).split("|");
				for (int c = 0; c < choices.size(); c++) {
					option->add_item(_choice_label(choices[c]));
					option->set_item_metadata(c, choices[c]); // The file value; the label may differ.
					if (choices[c] == String(value)) {
						option->select(c);
					}
				}
				if (p_cmd == "if" && String(param.key) == "kind") {
					// The key's Pick... list follows the kind.
					param_kind_option = option;
					option->connect(SceneStringName(item_selected), callable_mp(this, &StudioEventsPage::_param_kind_selected));
				}
				field = option;
			} break;
			case PARAM_TEXT:
			case PARAM_OPTIONS: {
				TextEdit *text = memnew(TextEdit);
				text->set_custom_minimum_size(Size2(320, 80) * EDSCALE);
				if (param.type == PARAM_OPTIONS && value.get_type() == Variant::ARRAY) {
					PackedStringArray lines;
					const Array options = value;
					for (int o = 0; o < options.size(); o++) {
						lines.push_back(options[o]);
					}
					text->set_text(String("\n").join(lines));
				} else {
					text->set_text(value);
				}
				field = text;
			} break;
			case PARAM_COLOR: {
				ColorPickerButton *color = memnew(ColorPickerButton);
				color->set_custom_minimum_size(Size2(80, 0) * EDSCALE);
				color->set_pick_color(Color::html(String(value).is_empty() ? String(param.def_text) : String(value)));
				field = color;
			} break;
			case PARAM_FLAG:
			case PARAM_COUNTER:
			case PARAM_QUEST:
			case PARAM_QUEST_STEP:
			case PARAM_ITEM:
			case PARAM_MOOD:
			case PARAM_POOL:
			case PARAM_LIGHT:
			case PARAM_MUSIC:
			case PARAM_SFX:
			case PARAM_CONDITION:
			case PARAM_WHO:
			case PARAM_CHARACTER:
			case PARAM_EVENT:
			case PARAM_PATH: {
				HBoxContainer *row = memnew(HBoxContainer);
				LineEdit *edit = memnew(LineEdit);
				edit->set_h_size_flags(SIZE_EXPAND_FILL);
				edit->set_custom_minimum_size(Size2(240, 0) * EDSCALE);
				edit->set_text(value);
				row->add_child(edit);
				if (param.type == PARAM_PATH || param.type == PARAM_MUSIC || param.type == PARAM_SFX) {
					Button *browse = memnew(Button);
					browse->set_text(TTR("Browse..."));
					browse->connect(SceneStringName(pressed), callable_mp(this, &StudioEventsPage::_param_browse).bind(edit, String(param.choices), String(param.def_text)));
					row->add_child(browse);
				}
				if (param.type == PARAM_MUSIC || param.type == PARAM_SFX) {
					// Database Music / SFX entries; picking one fills in its path. The list jumps as you type.
					const Array rows = StudioDatabasePage::list_entries(param.type == PARAM_MUSIC ? StudioDatabasePage::REG_MUSIC : StudioDatabasePage::REG_SFX);
					OptionButton *picker = memnew(OptionButton);
					picker->add_item(TTR("Pick..."));
					for (int e = 0; e < rows.size(); e++) {
						const Dictionary entry = rows[e];
						const String name = _get_string(entry, "name");
						picker->add_item(vformat("%s%s", _get_string(entry, "id"), name.is_empty() ? String() : " (" + name + ")"));
						picker->set_item_metadata(picker->get_item_count() - 1, _get_string(entry, "path"));
					}
					if (rows.is_empty()) {
						picker->add_item(TTR("(none in the Database yet)"));
						picker->set_item_disabled(1, true);
					}
					picker->select(0);
					picker->connect(SceneStringName(item_selected), callable_mp(this, &StudioEventsPage::_param_pick).bind(edit, picker));
					row->add_child(picker);
				} else if (param.type != PARAM_PATH) {
					// A picker that fills the box; typing a value that isn't in the Database yet is fine too.
					PackedStringArray known;
					switch (param.type) {
						case PARAM_FLAG:
							known = flag_ids;
							break;
						case PARAM_COUNTER:
							known = counter_ids;
							break;
						case PARAM_QUEST:
							known = quest_ids;
							param_quest_edit = edit;
							edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioEventsPage::_param_quest_changed));
							break;
						case PARAM_QUEST_STEP:
							known = StudioDatabasePage::list_quest_steps(_get_string(current, "quest_id"));
							break;
						case PARAM_ITEM:
							known = item_ids;
							break;
						case PARAM_MOOD:
							known = mood_ids;
							break;
						case PARAM_POOL:
							known = StudioNpc::list_pools();
							break;
						case PARAM_LIGHT:
							known = light_ids;
							break;
						case PARAM_CONDITION:
							known = _condition_ids(_get_string(current, "kind"));
							break;
						case PARAM_WHO:
							known = who_names;
							break;
						case PARAM_CHARACTER:
							known = character_ids;
							break;
						default:
							known = event_ids;
							break;
					}
					OptionButton *picker = memnew(OptionButton);
					_fill_picker(picker, known);
					picker->connect(SceneStringName(item_selected), callable_mp(this, &StudioEventsPage::_param_pick).bind(edit, picker));
					row->add_child(picker);
					if (param.type == PARAM_QUEST_STEP) {
						param_step_picker = picker;
					} else if (param.type == PARAM_CONDITION) {
						param_condition_picker = picker;
					}
				}
				field = edit;
				cell = row;
			} break;
			case PARAM_VEC2:
			case PARAM_OFFSET:
			case PARAM_VEC3: {
				// Two or three spin boxes in one row; the row is the field.
				HBoxContainer *vec_row = memnew(HBoxContainer);
				const bool pair = param.type != PARAM_VEC3;
				const Array values = value.get_type() == Variant::ARRAY ? Array(value) : Array();
				const Vector3 vec = pair ? Vector3(values.size() > 0 ? double(values[0]) : 0.0, values.size() > 1 ? double(values[1]) : 0.0, 0.0) : _vec3_of(value);
				const char *axis_names[3] = { "X", param.type == PARAM_VEC2 ? "Z" : "Y", "Z" };
				for (int axis = 0; axis < (pair ? 2 : 3); axis++) {
					SpinBox *spin = memnew(SpinBox);
					spin->set_min(param.min);
					spin->set_max(param.max);
					spin->set_step(param.type == PARAM_OFFSET ? 1.0 : 0.01);
					spin->set_allow_greater(true);
					spin->set_allow_lesser(true);
					spin->set_prefix(axis_names[axis]);
					spin->set_h_size_flags(SIZE_EXPAND_FILL);
					spin->set_value(vec[axis]);
					vec_row->add_child(spin);
				}
				field = vec_row;
			} break;
			case PARAM_MARKER: {
				// The Preview Scene's Camera Angle Markers; typing an ID that isn't there is fine too.
				HBoxContainer *marker_row = memnew(HBoxContainer);
				LineEdit *edit = memnew(LineEdit);
				edit->set_h_size_flags(SIZE_EXPAND_FILL);
				edit->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
				edit->set_placeholder(TTR("(none: use the position below)"));
				edit->set_text(value);
				marker_row->add_child(edit);
				OptionButton *picker = memnew(OptionButton);
				picker->add_item(TTR("Pick..."));
				picker->add_item(TTR("Base Camera")); // Phase 2: always first, above the scene's markers.
				picker->set_item_metadata(picker->get_item_count() - 1, StudioCameraDirector::BASE_MARKER);
				const Array markers = _preview_markers();
				for (int m = 0; m < markers.size(); m++) {
					const Dictionary marker = markers[m];
					const String marker_id = _get_string(marker, "id");
					const String marker_name = _get_string(marker, "name");
					picker->add_item(marker_name.is_empty() || marker_name == marker_id ? marker_id : vformat("%s (%s)", marker_name, marker_id));
					picker->set_item_metadata(picker->get_item_count() - 1, marker_id);
				}
				if (markers.is_empty()) {
					picker->add_item(_get_string(event, "preview_scene").is_empty() ? TTR("(set a Preview Scene first)") : TTR("(the Preview Scene has no markers)"));
					picker->set_item_disabled(picker->get_item_count() - 1, true);
				}
				picker->select(0);
				picker->connect(SceneStringName(item_selected), callable_mp(this, &StudioEventsPage::_param_pick).bind(edit, picker));
				marker_row->add_child(picker);
				field = edit;
				cell = marker_row;
			} break;
			case PARAM_PROP: {
				// Transform Prop: the Preview Scene's props, tiles and sprites by name and ID; typing any ID works too.
				HBoxContainer *prop_row = memnew(HBoxContainer);
				LineEdit *edit = memnew(LineEdit);
				edit->set_h_size_flags(SIZE_EXPAND_FILL);
				edit->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
				edit->set_placeholder(TTR("Object ID, such as obj_12"));
				edit->set_text(value);
				prop_row->add_child(edit);
				OptionButton *picker = memnew(OptionButton);
				picker->add_item(TTR("Pick..."));
				const Array objects = _preview_objects();
				for (int o = 0; o < objects.size(); o++) {
					const Dictionary object = objects[o];
					const String object_id = _get_string(object, "id");
					const String object_name = _get_string(object, "name");
					picker->add_item(object_name.is_empty() || object_name == object_id ? object_id : vformat("%s (%s)", object_name, object_id));
					picker->set_item_metadata(picker->get_item_count() - 1, object_id);
				}
				if (objects.is_empty()) {
					picker->add_item(_get_string(event, "preview_scene").is_empty() ? TTR("(set a Preview Scene first)") : TTR("(the Preview Scene has no props, tiles or sprites)"));
					picker->set_item_disabled(picker->get_item_count() - 1, true);
				}
				picker->select(0);
				picker->connect(SceneStringName(item_selected), callable_mp(this, &StudioEventsPage::_param_pick).bind(edit, picker));
				prop_row->add_child(picker);
				field = edit;
				cell = prop_row;
			} break;
			default: {
				LineEdit *edit = memnew(LineEdit);
				edit->set_custom_minimum_size(Size2(240, 0) * EDSCALE);
				edit->set_text(value);
				field = edit;
			} break;
		}
		if (!cell) {
			cell = field;
		}
		cell->set_h_size_flags(SIZE_EXPAND_FILL);
		param_grid->add_child(cell);
		param_fields.push_back(field);
	}
	if (p_cmd == "camera_move") {
		// Frame the shot in the previewer's Free Roam view, then copy it here.
		param_grid->add_child(memnew(Control));
		Button *use_view = memnew(Button);
		use_view->set_text(TTR("Use Previewer Camera"));
		use_view->set_tooltip_text(TTR("Copy the Event Previewer's current camera into Position, Rotation and FOV, and clear the marker."));
		use_view->set_disabled(!previewer || !previewer->is_visible_in_tree());
		use_view->connect(SceneStringName(pressed), callable_mp(this, &StudioEventsPage::_param_use_preview_camera));
		param_grid->add_child(use_view);
	}
	param_dialog->popup_centered_clamped(Size2(560, 0) * EDSCALE, 0.8);
}

void StudioEventsPage::_param_pick(int p_index, LineEdit *p_target, OptionButton *p_picker) {
	if (p_index > 0) {
		// Music / SFX pickers keep the entry's path as metadata; the others fill in the item text.
		const Variant meta = p_picker->get_item_metadata(p_index);
		p_target->set_text(meta.get_type() == Variant::STRING && !String(meta).is_empty() ? String(meta) : p_picker->get_item_text(p_index));
	}
	p_picker->select(0);
}

void StudioEventsPage::_fill_picker(OptionButton *p_picker, const PackedStringArray &p_ids) {
	p_picker->clear();
	p_picker->add_item(TTR("Pick..."));
	for (const String &id : p_ids) {
		p_picker->add_item(id);
	}
	if (p_ids.is_empty()) {
		p_picker->add_item(TTR("(none in the Database yet)"));
		p_picker->set_item_disabled(1, true);
	}
	p_picker->select(0);
}

// The Database IDs an If Condition of p_kind compares.
PackedStringArray StudioEventsPage::_condition_ids(const String &p_kind) const {
	if (p_kind == "counter") {
		return counter_ids;
	} else if (p_kind == "item") {
		return item_ids;
	} else if (p_kind == "quest") {
		return quest_ids;
	}
	return flag_ids;
}

void StudioEventsPage::_param_kind_selected(int p_index) {
	if (param_kind_option && param_condition_picker) {
		_fill_picker(param_condition_picker, _condition_ids(param_kind_option->get_item_metadata(p_index)));
	}
}

void StudioEventsPage::_param_quest_changed(const String &p_text) {
	if (param_step_picker) {
		_fill_picker(param_step_picker, StudioDatabasePage::list_quest_steps(p_text.strip_edges()));
	}
}

void StudioEventsPage::_param_browse(LineEdit *p_target, const String &p_filter, const String &p_folder) {
	param_browse_target = p_target;
	param_file_dialog->clear_filters();
	param_file_dialog->add_filter(p_filter);
	const String current = p_target->get_text().strip_edges();
	param_file_dialog->set_current_dir(current.is_empty() ? p_folder : current.get_base_dir());
	param_file_dialog->popup_file_dialog();
}

void StudioEventsPage::_param_file_selected(const String &p_path) {
	if (param_browse_target) {
		param_browse_target->set_text(p_path);
	}
}

void StudioEventsPage::_param_confirmed() {
	Dictionary command = param_edit_index >= 0 ? Dictionary(commands[param_edit_index]).duplicate() : _make_command(param_cmd);
	int field = 0;
	for (const ParamSpec &param : PARAMS) {
		if (param_cmd != param.cmd || field >= param_fields.size()) {
			continue;
		}
		Control *control = param_fields[field++];
		switch (param.type) {
			case PARAM_BOOL:
				command[param.key] = Object::cast_to<CheckBox>(control)->is_pressed();
				break;
			case PARAM_INT:
				command[param.key] = int(Object::cast_to<SpinBox>(control)->get_value());
				break;
			case PARAM_FLOAT:
				command[param.key] = Object::cast_to<SpinBox>(control)->get_value();
				break;
			case PARAM_ENUM:
			case PARAM_RM_LIST: // rm-studio only.
			case PARAM_BALLOON: {
				OptionButton *option = Object::cast_to<OptionButton>(control);
				command[param.key] = option->get_selected() >= 0 ? String(option->get_item_metadata(option->get_selected())) : String(_param_default(param));
			} break;
			case PARAM_TEXT:
				command[param.key] = Object::cast_to<TextEdit>(control)->get_text();
				break;
			case PARAM_OPTIONS: {
				Array options;
				for (const String &line : Object::cast_to<TextEdit>(control)->get_text().split("\n", false)) {
					if (!line.strip_edges().is_empty() && options.size() < MAX_CHOICE_OPTIONS) {
						options.push_back(line.strip_edges());
					}
				}
				command[param.key] = options;
			} break;
			case PARAM_COLOR:
				command[param.key] = "#" + Object::cast_to<ColorPickerButton>(control)->get_pick_color().to_html(false);
				break;
			case PARAM_VEC2:
			case PARAM_OFFSET:
			case PARAM_VEC3: {
				Array vec;
				for (int axis = 0; axis < 3 && axis < control->get_child_count(); axis++) {
					const SpinBox *spin = Object::cast_to<SpinBox>(control->get_child(axis));
					vec.push_back(spin ? Math::snapped(spin->get_value(), 0.0001) : 0.0);
				}
				command[param.key] = vec;
			} break;
			default:
				command[param.key] = Object::cast_to<LineEdit>(control)->get_text().strip_edges();
				break;
		}
	}

	if (param_cmd == "random_branch") {
		int total = 0;
		for (int b = 0; b < CLAMP(int(command.get("branches", 2)), 2, MAX_RANDOM_BRANCHES); b++) {
			total += int(command.get(vformat("weight_%d", b + 1), 0));
		}
		if (total <= 0) {
			EditorNode::get_singleton()->show_warning(TTR("Random Branch needs at least one branch with a weight above 0. Nothing was changed."));
			return;
		}
	}
	if (param_cmd == "emote" && _get_string(command, "balloon").is_empty()) {
		_set_status(TTR("Show Emote Balloon has no balloon yet; Play will skip it until one is picked."));
	}
	if (param_cmd == "show_image" && _get_string(command, "path").is_empty()) {
		_set_status(TTR("Show Image has no image yet; Play will skip it until one is picked."));
	}
	if (param_cmd == "transform_prop" && _get_string(command, "target").is_empty()) {
		_set_status(TTR("Transform Prop has no object yet; Play will skip it until one is picked."));
	}
	if (param_cmd == "set_light" && _get_string(command, "target").is_empty()) {
		_set_status(TTR("Set Light / Ray has no ID yet; Play will skip it until one is picked."));
	}
	if (param_cmd == "choice" && Array(command["options"]).size() < 2) {
		EditorNode::get_singleton()->show_warning(TTR("Show Choices needs at least two options (one per line). Nothing was changed."));
		return;
	}
	if (param_cmd == "common_event" && _get_string(command, "event_id") == String(event["id"])) {
		_set_status(TTR("An event can't run itself. The Play tab will skip this command."));
	}
	if (param_edit_index >= 0) {
		if (_replace_command(param_edit_index, command)) {
			_rebuild_contents(param_edit_index);
		}
	} else {
		_insert_command(command, insert_at);
	}
}

// Inserts p_command at p_at, with its block rows: an if gets (else) and end; a choice gets one when per option and end.
void StudioEventsPage::_insert_command(const Dictionary &p_command, int p_at) {
	const int at = CLAMP(p_at, 0, commands.size());
	Array block;
	block.push_back(p_command);
	const String cmd = _get_string(p_command, "cmd");
	if (StudioRmEvents::is_if_head(cmd)) { // rm-studio only: and rm_if_condition.
		if (bool(p_command.get("has_else", false))) {
			block.push_back(_structural("else"));
		}
		block.push_back(_structural("end"));
	} else if (cmd == "choice" || cmd == "random_branch") {
		const int count = cmd == "choice" ? Array(p_command.get("options", Array())).size() : CLAMP(int(p_command.get("branches", 2)), 2, MAX_RANDOM_BRANCHES);
		for (int i = 0; i < count; i++) {
			Dictionary when = _structural("when");
			when["index"] = i;
			block.push_back(when);
		}
		block.push_back(_structural("end"));
	}
	for (int i = 0; i < block.size(); i++) {
		commands.insert(at + i, block[i]);
	}
	_shift_folds(at, block.size());
	event["commands"] = commands;
	_set_dirty(true);
	_rebuild_contents(at);
}

// Replaces the command at p_index. For if / choice, adds or removes else / when rows to match, and
// refuses (returning false) to drop a branch that still has commands in it.
bool StudioEventsPage::_replace_command(int p_index, const Dictionary &p_command) {
	const String cmd = _get_string(p_command, "cmd");
	const bool if_head = StudioRmEvents::is_if_head(cmd); // rm-studio only: if or rm_if_condition.
	if (if_head || cmd == "choice" || cmd == "random_branch") {
		// Top-level branch rows of this block, and the block's end.
		const int end = _block_end(commands, p_index);
		Vector<int> branches;
		int depth = 0;
		for (int i = p_index + 1; i < end; i++) {
			const String row_cmd = _cmd_of(commands[i]);
			if (_is_block_head(row_cmd)) {
				depth++;
			} else if (row_cmd == "end") {
				depth--;
			} else if ((row_cmd == "else" || row_cmd == "when") && depth == 0) {
				branches.push_back(i);
			}
		}
		const int wanted = if_head ? (bool(p_command.get("has_else", false)) ? 1 : 0) : (cmd == "random_branch" ? CLAMP(int(p_command.get("branches", 2)), 2, MAX_RANDOM_BRANCHES) : Array(p_command.get("options", Array())).size());
		// Removing branches from the end: each must be empty (its row is followed straight by the next branch or the end).
		for (int b = branches.size() - 1; b >= wanted; b--) {
			const int body_end = b + 1 < branches.size() ? branches[b + 1] : end;
			if (body_end - branches[b] > 1) {
				EditorNode::get_singleton()->show_warning(if_head ? TTR("The Else branch still has commands. Delete them first, then turn Else off.") : (cmd == "random_branch" ? TTR("A random branch you removed still has commands. Delete them first, then lower Branches.") : TTR("A choice branch you removed still has commands. Delete them first, then remove the option.")), TTR("Not Changed"));
				return false;
			}
		}
		commands[p_index] = p_command;
		int removed = 0;
		for (int b = branches.size() - 1; b >= wanted; b--) {
			commands.remove_at(branches[b]);
			removed++;
		}
		const int new_end = end - removed;
		int added = 0;
		for (int b = branches.size(); b < wanted; b++) {
			Dictionary row = _structural(if_head ? "else" : "when");
			if (!if_head) {
				row["index"] = b;
			}
			commands.insert(new_end + added, row);
			added++;
		}
		folded.clear(); // Row indexes inside the block changed.
	} else {
		commands[p_index] = p_command;
	}
	event["commands"] = commands;
	_set_dirty(true);
	return true;
}

// ---------------------------------------------------------------------------
// Dialogues & Text picker.

void StudioEventsPage::_open_dialogue_picker(int p_edit_index) {
	picker_edit_index = p_edit_index;
	_load_project_lists();
	const String title = p_edit_index >= 0 ? _get_string(commands[p_edit_index], "title") : String();
	picker_title_edit->set_text(title);
	// A command saved before lock_movement moved here takes its dialogue file's old setting (default on).
	bool lock = true;
	if (p_edit_index >= 0 && Dictionary(commands[p_edit_index]).has("lock_movement")) {
		lock = Dictionary(commands[p_edit_index])["lock_movement"];
	} else if (p_edit_index >= 0) {
		for (int i = 0; i < dialogues.size(); i++) {
			const Dictionary entry = dialogues[i];
			if (String(entry["title"]).strip_edges().to_lower() == title.strip_edges().to_lower()) {
				lock = entry.get("lock_movement", true);
				break;
			}
		}
	}
	picker_lock_check->set_pressed(lock);
	picker_skip_check->set_pressed(p_edit_index >= 0 && Dictionary(commands[p_edit_index]).get("skip_dialogue", false).booleanize());
	_fill_picker_list();
	_show_picker_preview(title);
	dialogue_picker->popup_centered_clamped(Size2(900, 560) * EDSCALE, 0.9);
	picker_title_edit->grab_focus();
}

// Lists every dialogue Title containing the typed text (ignoring case).
void StudioEventsPage::_fill_picker_list() {
	picker_list->clear();
	const String filter = picker_title_edit->get_text().strip_edges().to_lower();
	for (int i = 0; i < dialogues.size(); i++) {
		const String title = Dictionary(dialogues[i])["title"];
		if (filter.is_empty() || title.to_lower().contains(filter)) {
			picker_list->add_item(title);
			picker_list->set_item_metadata(picker_list->get_item_count() - 1, i);
		}
	}
	if (dialogues.is_empty()) {
		picker_list->add_item(TTR("(No dialogues yet. Type a title and press Open in Dialogue Editor.)"));
		picker_list->set_item_disabled(0, true);
	}
}

void StudioEventsPage::_picker_title_changed(const String &p_text) {
	_fill_picker_list();
	_show_picker_preview(p_text);
}

void StudioEventsPage::_picker_item_selected(int p_index) {
	const Variant index = picker_list->get_item_metadata(p_index);
	if (index.get_type() != Variant::INT) {
		return;
	}
	const String title = Dictionary(dialogues[int(index)])["title"];
	picker_title_edit->set_text(title); // set_text doesn't emit text_changed, so the list stays as filtered.
	_show_picker_preview(title);
}

// Shows the Notes / Outline and the Script of the dialogue whose Title matches p_title.
void StudioEventsPage::_show_picker_preview(const String &p_title) {
	const String key = p_title.strip_edges().to_lower();
	for (int i = 0; i < dialogues.size(); i++) {
		const Dictionary entry = dialogues[i];
		if (!key.is_empty() && String(entry["title"]).strip_edges().to_lower() == key) {
			const String notes = entry["notes"];
			picker_notes_view->set_text(notes.is_empty() ? TTR("(This dialogue has no notes.)") : notes);
			PackedStringArray lines;
			const Array script = entry["script"];
			for (int l = 0; l < script.size(); l++) {
				lines.push_back(script[l]);
			}
			picker_script_view->set_text(String("\n").join(lines));
			return;
		}
	}
	picker_notes_view->set_text(key.is_empty() ? String() : TTR("(No dialogue has this title yet. Open in Dialogue Editor creates it.)"));
	picker_script_view->set_text(String());
}

// Puts the typed Title into the command (inserting it, or editing the placed one). False if the Title is empty.
bool StudioEventsPage::_apply_picker_title() {
	const String title = picker_title_edit->get_text().strip_edges();
	if (title.is_empty()) {
		_set_status(TTR("No title was picked, so nothing changed."));
		return false;
	}
	if (picker_edit_index >= 0) {
		Dictionary command = Dictionary(commands[picker_edit_index]).duplicate();
		command["title"] = title;
		command["lock_movement"] = picker_lock_check->is_pressed();
		command["skip_dialogue"] = picker_skip_check->is_pressed();
		_replace_command(picker_edit_index, command);
		_rebuild_contents(picker_edit_index);
	} else {
		Dictionary command = _make_command("dialogue");
		command["title"] = title;
		command["lock_movement"] = picker_lock_check->is_pressed();
		command["skip_dialogue"] = picker_skip_check->is_pressed();
		_insert_command(command, insert_at);
		picker_edit_index = CLAMP(insert_at, 0, commands.size() - 1); // A second apply edits instead of inserting again.
	}
	return true;
}

void StudioEventsPage::_picker_confirmed() {
	_apply_picker_title();
}

void StudioEventsPage::_picker_custom_action(const StringName &p_action) {
	if (p_action != StringName("open_dialogue_editor")) {
		return;
	}
	if (!_apply_picker_title()) {
		return;
	}
	const String title = picker_title_edit->get_text().strip_edges();
	dialogue_picker->hide();
	if (open_dialogue_callback.is_valid()) {
		open_dialogue_callback.call(title);
	}
}

// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Milestone 3: Preview Scene and the embedded Event Previewer.

// res://scenes/<id>.json, else res://maps/<id>.json (3D maps arrive in Milestone 3 Part 2).
static String _preview_scene_path(const String &p_id) {
	const String scene_path = String("res://scenes").path_join(p_id + ".json");
	if (FileAccess::exists(scene_path)) {
		return scene_path;
	}
	const String map_path = String("res://maps").path_join(p_id + ".json");
	return FileAccess::exists(map_path) ? map_path : scene_path;
}

void StudioEventsPage::_fill_preview_scene_option() {
	preview_scene_ids.clear();
	static const char *PREVIEW_DIRS[] = { "res://scenes", "res://maps" };
	for (const char *dir : PREVIEW_DIRS) {
		if (!DirAccess::dir_exists_absolute(dir)) {
			continue;
		}
		PackedStringArray files = DirAccess::get_files_at(dir);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() == "json" && !preview_scene_ids.has(file.get_basename()) && StudioScene3D::is_3d(_read_json_object(String(dir).path_join(file)))) {
				preview_scene_ids.push_back(file.get_basename());
			}
		}
	}
	const String current_id = event_open ? _get_string(event, "preview_scene") : String();
	updating_fields = true;
	preview_scene_option->clear();
	preview_scene_option->add_item(TTR("(none)"));
	for (const String &scene_id : preview_scene_ids) {
		preview_scene_option->add_item(scene_id);
	}
	int at = preview_scene_ids.find(current_id);
	if (at < 0 && !current_id.is_empty()) {
		preview_scene_option->add_item(vformat(TTR("%s (missing)"), current_id));
		preview_scene_ids.push_back(current_id);
		at = preview_scene_ids.size() - 1;
	}
	preview_scene_option->select(at + 1);
	updating_fields = false;
	previewer->set_scene(current_id);
}

void StudioEventsPage::_preview_scene_selected(int p_index) {
	if (updating_fields || !event_open) {
		return;
	}
	const String scene_id = p_index > 0 && p_index - 1 < preview_scene_ids.size() ? preview_scene_ids[p_index - 1] : String();
	if (scene_id.is_empty()) {
		event.erase("preview_scene");
	} else {
		event["preview_scene"] = scene_id;
	}
	_set_dirty(true);
	previewer->set_scene(scene_id);
}

// Picks the first 3D scene or map with a trigger_3d that runs this event.
void StudioEventsPage::_preview_auto_pressed() {
	if (!event_open) {
		return;
	}
	const String event_id = _get_string(event, "id");
	for (int i = 0; i < preview_scene_ids.size(); i++) {
		const Dictionary area = _read_json_object(_preview_scene_path(preview_scene_ids[i]));
		const Variant list = area.get("objects", Variant());
		if (list.get_type() != Variant::ARRAY) {
			continue;
		}
		const Array objects = list;
		for (int o = 0; o < objects.size(); o++) {
			if (objects[o].get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary object = objects[o];
			if (_get_string(object, "kind") == "trigger_3d" && _get_string(object, "event_id") == event_id) {
				preview_scene_option->select(i + 1);
				_preview_scene_selected(i + 1);
				_set_status(vformat(TTR("Preview Scene: %s (its trigger %s runs this event)."), preview_scene_ids[i], _get_string(object, "name")));
				return;
			}
		}
	}
	_set_status(TTR("No 3D scene or map has a trigger that runs this event. Pick a Preview Scene by hand."));
}

void StudioEventsPage::_render_video_pressed() {
	if (!event_open) {
		_set_status(TTR("Open an event first."));
		return;
	}
	video_dialog->open_for(_get_string(event, "id"));
}

void StudioEventsPage::_previewer_toggled(bool p_pressed) {
	previewer_window->set_visible(p_pressed);
	if (p_pressed) {
		dock_canvas->raise_window(previewer_window);
	} else {
		previewer->stop();
	}
}

Array StudioEventsPage::_preview_markers() const {
	const String scene_id = event_open ? _get_string(event, "preview_scene") : String();
	if (scene_id.is_empty()) {
		return Array();
	}
	const Dictionary scene = StudioScene3D::normalize(_read_json_object(_preview_scene_path(scene_id)));
	const Dictionary camera = scene["camera"];
	const Variant markers = camera.get("markers", Variant());
	return markers.get_type() == Variant::ARRAY ? Array(markers) : Array();
}

Array StudioEventsPage::_preview_objects() const {
	const String scene_id = event_open ? _get_string(event, "preview_scene") : String();
	if (scene_id.is_empty()) {
		return Array();
	}
	const Dictionary scene = StudioScene3D::normalize(_read_json_object(_preview_scene_path(scene_id)));
	const Array objects = scene.get("objects", Array());
	Array movable;
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() == Variant::DICTIONARY && StudioPropMotion::is_movable_kind(_get_string(objects[i], "kind"))) {
			movable.push_back(objects[i]);
		}
	}
	return movable;
}

void StudioEventsPage::_param_use_preview_camera() {
	StudioCameraDirector::Shot shot;
	if (!previewer->get_view_shot(shot)) {
		return;
	}
	int field = 0;
	for (const ParamSpec &param : PARAMS) {
		if (param_cmd != param.cmd || field >= param_fields.size()) {
			continue;
		}
		Control *control = param_fields[field++];
		const String key = param.key;
		if (key == "marker_id") {
			Object::cast_to<LineEdit>(control)->set_text(String());
		} else if (key == "fov") {
			Object::cast_to<SpinBox>(control)->set_value(shot.fov);
		} else if (key == "position" || key == "rotation_deg") {
			const Vector3 vec = key == "position" ? shot.position : shot.rotation_deg;
			for (int axis = 0; axis < 3 && axis < control->get_child_count(); axis++) {
				SpinBox *spin = Object::cast_to<SpinBox>(control->get_child(axis));
				if (spin) {
					spin->set_value(Math::snapped(vec[axis], 0.01));
				}
			}
		}
	}
}

Array StudioEventsPage::_previewer_commands() const {
	return event_open ? commands.duplicate(true) : Array();
}

int StudioEventsPage::_previewer_selected_command() const {
	const Row row = _selected_row();
	return row.index;
}

// Follows the previewer: selects the row of the command it just started (unless it's folded away).
void StudioEventsPage::_previewer_command_started(int p_index) {
	TreeItem *root = contents_tree->get_root();
	if (!root) {
		return;
	}
	for (TreeItem *item = root->get_first_child(); item; item = item->get_next()) {
		const int row_index = item->get_metadata(0);
		if (row_index < 0 || row_index >= rows.size()) {
			continue;
		}
		const Row &row = rows[row_index];
		if (row.kind == ROW_COMMAND && row.index == p_index) {
			if (item->is_visible()) {
				item->select(1);
				contents_tree->scroll_to_item(item);
			}
			return;
		}
	}
}

void StudioEventsPage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && !is_visible_in_tree()) {
		previewer->stop();
	}
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		_load_project_lists();
		_refresh_event_list();
		if (event_open && !dirty && !loaded_path.is_empty() && FileAccess::exists(loaded_path)) {
			_open_event_file(loaded_path); // Pick up edits made outside Studio. Unsaved edits are kept.
		} else if (event_open) {
			_rebuild_contents(); // Dialogue titles may have changed on the Dialogue tab.
		}
	}
}

String StudioEventsPage::command_label(const String &p_cmd) {
	const CommandSpec *spec = _find_command(p_cmd);
	return spec ? String(TTRGET(spec->row_label)) : p_cmd;
}

void StudioEventsPage::set_installment_id(const String &p_installment_id) {
	installment_id = p_installment_id; // Prefix for new event IDs, for example rm_ch01_evt_01.
}

void StudioEventsPage::set_open_dialogue_callback(const Callable &p_callback) {
	open_dialogue_callback = p_callback;
}

void StudioEventsPage::reveal(const String &p_event_id, int p_command) {
	open_or_prepare(p_event_id); // Another event's unsaved edits are kept for it.
	if (event_open && loaded_path == String(EVENTS_DIR).path_join(p_event_id + ".json") && p_command >= 0 && p_command < commands.size()) {
		folded.clear(); // So the row can't be hidden in a folded block.
		_rebuild_contents(p_command);
		contents_tree->grab_focus();
	}
}

void StudioEventsPage::open_or_prepare(const String &p_event_id, const String &p_legacy_dialogue) {
	const String path = String(EVENTS_DIR).path_join(p_event_id + ".json");
	if (event_open && (path == loaded_path || (loaded_path.is_empty() && String(event["id"]) == p_event_id))) {
		return; // Already open.
	}
	// A never-saved event with that ID, switched away from: open it with its edits.
	const Array keys = buffers.keys();
	for (int i = 0; i < keys.size(); i++) {
		const Dictionary buffer = buffers[keys[i]];
		if (String(buffer["loaded_path"]).is_empty() && _get_string(buffer["event"], "id") == p_event_id) {
			_switch_to(keys[i]);
			return;
		}
	}
	_open_or_prepare_now(p_event_id, p_legacy_dialogue); // Keeps the open event's unsaved edits.
}

StudioEventsPage::StudioEventsPage() {
	// FL Studio-style sub-windows: the Events Browser, the Command Sequence, the Command Inspector and the
	// Event Previewer float on a canvas, snapping to each other's edges (studio_dock_window.h).
	dock_canvas = memnew(StudioDockCanvas);
	dock_canvas->set_page_id("events");
	add_child(dock_canvas);

	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	dock_canvas->add_window("browser", TTR("Events Browser"), StudioUI::frame(left), Rect2(0, 0, 0.2, 1), Size2(180, 140));

	Label *list_heading = memnew(Label);
	list_heading->set_text(TTRC("Events"));
	left->add_child(list_heading);

	event_tree = memnew(StudioFolderTree);
	event_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	event_tree->set_tooltip_text(TTRC("Ctrl+Click or Shift+Click selects several events; drag them onto a folder."));
	event_tree->connect("entry_selected", callable_mp(this, &StudioEventsPage::_event_list_selected));
	event_tree->connect("move_requested", callable_mp(this, &StudioEventsPage::_move_events));
	event_tree->connect("duplicate_requested", callable_mp(this, &StudioEventsPage::_duplicate_events));
	event_tree->connect("delete_requested", callable_mp(this, &StudioEventsPage::_delete_events));
	event_tree->set_delete_confirmation(true, TTRC("The files go to the system trash. Triggers that run these events will need another one, and a deleted open event's unsaved edits are lost."));
	event_tree->set_list_key("events");
	left->add_child(event_tree);

	new_button = memnew(Button);
	new_button->set_text(TTRC("+ New Event"));
	new_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventsPage::_new_pressed));
	left->add_child(new_button);


	delete_button = memnew(Button);
	delete_button->set_text(TTRC("Delete Event"));
	StudioUI::style_delete_button(delete_button);
	delete_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventsPage::_delete_event_pressed));
	left->add_child(delete_button);

	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	VBoxContainer *center = memnew(VBoxContainer);
	center->set_h_size_flags(SIZE_EXPAND_FILL);
	editor_column = center;
	dock_canvas->add_window("sequence", TTR("Command Sequence"), StudioUI::frame(center), Rect2(0.2, 0, 0.45, 1), Size2(320, 220));

	GridContainer *info = memnew(GridContainer);
	info->set_columns(4);
	center->add_child(StudioUI::frame(info)); // The event info section gets its own outline.
	VBoxContainer *contents_box = memnew(VBoxContainer);
	contents_box->set_v_size_flags(SIZE_EXPAND_FILL);
	center->add_child(contents_box);

	// The Event Previewer (toggled with the Previewer button) is its own window.
	previewer = memnew(StudioEventPreviewer);
	previewer->set_v_size_flags(SIZE_EXPAND_FILL);
	previewer->set_custom_minimum_size(Size2(0, 240) * EDSCALE);
	previewer->set_commands_callback(callable_mp(this, &StudioEventsPage::_previewer_commands));
	previewer->set_selected_callback(callable_mp(this, &StudioEventsPage::_previewer_selected_command));
	previewer->set_command_started_callback(callable_mp(this, &StudioEventsPage::_previewer_command_started));
	previewer_frame = StudioUI::frame(previewer);
	previewer_window = dock_canvas->add_window("previewer", TTR("Event Previewer"), previewer_frame, Rect2(0.65, 0.4, 0.35, 0.6), Size2(300, 240));
	previewer_window->set_visible(false);

	// The Command Inspector: the selected command's fields, with an Edit button.
	VBoxContainer *inspector_box = memnew(VBoxContainer);
	inspector_text = memnew(TextEdit);
	inspector_text->set_editable(false);
	inspector_text->set_v_size_flags(SIZE_EXPAND_FILL);
	inspector_text->set_placeholder(TTRC("Select a command in the Command Sequence."));
	inspector_box->add_child(inspector_text);
	inspector_edit_button = memnew(Button);
	inspector_edit_button->set_text(TTRC("Edit Command..."));
	inspector_edit_button->set_disabled(true);
	inspector_edit_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventsPage::_contents_activated));
	inspector_box->add_child(inspector_edit_button);
	dock_canvas->add_window("inspector", TTR("Command Inspector"), StudioUI::frame(inspector_box), Rect2(0.65, 0, 0.35, 0.4), Size2(220, 140));
	const auto add_info = [&](const String &p_label, LineEdit *p_field, const String &p_placeholder) {
		Label *label = memnew(Label);
		label->set_text(p_label);
		info->add_child(label);
		p_field->set_h_size_flags(SIZE_EXPAND_FILL);
		p_field->set_placeholder(p_placeholder);
		p_field->connect(SceneStringName(text_changed), callable_mp(this, &StudioEventsPage::_info_text_changed));
		info->add_child(p_field);
	};
	id_edit = memnew(LineEdit);
	add_info(TTRC("Event ID"), id_edit, "rm_ch01_evt_dorm_wake");
	title_edit = memnew(LineEdit);
	add_info(TTRC("Title"), title_edit, TTRC("Dorm Wake-Up"));
	notes_edit = memnew(LineEdit);
	add_info(TTRC("Notes"), notes_edit, TTRC("Author notes (never exported to the game)"));
	Label *preview_label = memnew(Label);
	preview_label->set_text(TTRC("Preview Scene"));
	info->add_child(preview_label);
	HBoxContainer *preview_row = memnew(HBoxContainer);
	preview_row->set_h_size_flags(SIZE_EXPAND_FILL);
	info->add_child(preview_row);
	preview_scene_option = memnew(OptionButton);
	preview_scene_option->set_h_size_flags(SIZE_EXPAND_FILL);
	preview_scene_option->set_clip_text(true);
	preview_scene_option->set_tooltip_text(TTRC("The 3D scene the Event Previewer plays this event in, and whose Camera Angle Markers Camera Move lists. Editor only; the game uses whichever scene runs the event."));
	preview_scene_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioEventsPage::_preview_scene_selected));
	preview_row->add_child(preview_scene_option);
	Button *auto_button = memnew(Button);
	auto_button->set_text(TTRC("Auto"));
	auto_button->set_tooltip_text(TTRC("Pick the 3D scene or map whose trigger runs this event."));
	auto_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventsPage::_preview_auto_pressed));
	preview_row->add_child(auto_button);
	previewer_toggle = memnew(Button);
	previewer_toggle->set_text(TTRC("Previewer"));
	previewer_toggle->set_toggle_mode(true);
	previewer_toggle->set_tooltip_text(TTRC("Show the Event Previewer: play this event in its Preview Scene with the 3D camera, movement and dialogue."));
	previewer_toggle->connect(SceneStringName(toggled), callable_mp(this, &StudioEventsPage::_previewer_toggled));
	preview_row->add_child(previewer_toggle);
	Button *video_button = memnew(Button);
	video_button->set_text(TTRC("Render Video..."));
	video_button->set_tooltip_text(TTRC("Render this event in the game to PNG frames and an .ogv video."));
	video_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventsPage::_render_video_pressed));
	preview_row->add_child(video_button);
	video_dialog = memnew(StudioVideoRenderDialog);
	add_child(video_dialog);
	// Auto-Save: on by default, remembered per project.
	if (EditorSettings::get_singleton()) {
		autosave_enabled = bool(EditorSettings::get_singleton()->get_project_metadata("studio_events", "auto_save", true));
	}
	autosave_toggle = memnew(Button);
	autosave_toggle->set_text(TTRC("Auto-Save"));
	autosave_toggle->set_toggle_mode(true);
	autosave_toggle->set_pressed_no_signal(autosave_enabled);
	autosave_toggle->set_tooltip_text(TTRC("Save the open event 0.5 s after each edit. It waits while you type the Event ID, and a changed ID of a saved event waits for Save All (Ctrl+S), which keeps the old file.\nSwitching events never loses edits either way: unsaved ones are marked * and Save All writes them all."));
	autosave_toggle->connect(SceneStringName(toggled), callable_mp(this, &StudioEventsPage::_autosave_toggled));
	preview_row->add_child(autosave_toggle);
	id_edit->connect(SceneStringName(focus_exited), callable_mp(this, &StudioEventsPage::_id_focus_exited));

	Label *contents_heading = memnew(Label);
	contents_heading->set_text(TTRC("Event Contents"));
	contents_box->add_child(contents_heading);
	Label *contents_hint = memnew(Label);
	contents_hint->set_text(vformat(TTR("Double-click %s to add a command, or a command to edit it. Drag rows to reorder them (blocks move whole). Right-click, or Ctrl+C / Ctrl+X / Ctrl+V / Ctrl+D, to copy, cut, paste and duplicate; Delete removes."), String::utf8("◆")));
	contents_hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	contents_hint->add_theme_color_override(SceneStringName(font_color), Color(0.7, 0.7, 0.7));
	contents_box->add_child(contents_hint);
	// rm-studio only: List | Graph.
	HBoxContainer *view_row = memnew(HBoxContainer);
	contents_box->add_child(view_row);
	Ref<ButtonGroup> view_group;
	view_group.instantiate();
	list_view_button = memnew(Button);
	list_view_button->set_text(TTRC("List"));
	list_view_button->set_toggle_mode(true);
	list_view_button->set_button_group(view_group);
	list_view_button->set_pressed_no_signal(true);
	list_view_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventsPage::_set_graph_view).bind(false));
	view_row->add_child(list_view_button);
	graph_view_button = memnew(Button);
	graph_view_button->set_text(TTRC("Graph"));
	graph_view_button->set_toggle_mode(true);
	graph_view_button->set_button_group(view_group);
	graph_view_button->set_tooltip_text(TTRC("Show the commands as connected cards: If, Show Choices and Random Branch blocks get True / Else / choice ports. Double-click a card to edit it, right-click for the menu, + adds a command at that port."));
	graph_view_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventsPage::_set_graph_view).bind(true));
	view_row->add_child(graph_view_button);

	contents_tree = memnew(Tree);
	contents_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	contents_tree->set_columns(2);
	contents_tree->set_hide_root(true);
	contents_tree->set_select_mode(Tree::SELECT_ROW);
	contents_tree->set_column_expand(0, false);
	contents_tree->set_column_custom_minimum_width(0, 24 * EDSCALE);
	contents_tree->set_column_expand(1, true);
	contents_tree->set_allow_reselect(true);
	contents_tree->set_allow_rmb_select(true); // Right-click selects the row, then opens its menu.
	contents_tree->connect("item_activated", callable_mp(this, &StudioEventsPage::_contents_activated));
	contents_tree->connect("item_mouse_selected", callable_mp(this, &StudioEventsPage::_contents_mouse_selected));
	contents_tree->connect("item_selected", callable_mp(this, &StudioEventsPage::_contents_selection_changed));
	contents_tree->connect("empty_clicked", callable_mp(this, &StudioEventsPage::_contents_empty_clicked));
	contents_tree->connect(SceneStringName(gui_input), callable_mp(this, &StudioEventsPage::_contents_gui_input));
	SET_DRAG_FORWARDING_GCD(contents_tree, StudioEventsPage); // get_drag_data_fw() turns the drop line on per drag.
	{
		// The selected row: a bright 2 px outline over a tinted fill, drawn over the category text color.
		Ref<StyleBoxFlat> selected_style;
		selected_style.instantiate();
		selected_style->set_bg_color(Color(0.30, 0.50, 0.95, 0.32));
		selected_style->set_border_color(Color(0.55, 0.78, 1.0));
		selected_style->set_border_width_all(2 * EDSCALE);
		selected_style->set_corner_radius_all(2 * EDSCALE);
		for (const char *name : { "selected", "selected_focus", "hovered_selected", "hovered_selected_focus" }) {
			contents_tree->add_theme_style_override(name, selected_style);
		}
	}
	contents_frame = StudioUI::frame(contents_tree);
	contents_box->add_child(contents_frame);
	// rm-studio only: the same commands as connected cards (studio_rm_flow_graph.h).
	flow_graph = memnew(StudioRmEventGraph);
	flow_graph->set_visible(false);
	flow_graph->connect("command_selected", callable_mp(this, &StudioEventsPage::_flow_select));
	flow_graph->connect("command_activated", callable_mp(this, &StudioEventsPage::_flow_activate));
	flow_graph->connect("command_menu", callable_mp(this, &StudioEventsPage::_flow_menu));
	flow_graph->connect("insert_requested", callable_mp(this, &StudioEventsPage::_flow_insert));
	contents_box->add_child(flow_graph);

	context_menu = memnew(PopupMenu);
	context_menu->connect(SceneStringName(id_pressed), callable_mp(this, &StudioEventsPage::_context_menu_id_pressed));
	add_child(context_menu);
	StudioUiFx::watch_popup(context_menu);

	// Event Commands popup: a search box on top, a category rail on the left (All + each category) and the
	// scrolling command list. It is clamped to 75% of the editor window and stays resizable.
	commands_dialog = memnew(AcceptDialog);
	StudioUiFx::watch_popup(commands_dialog);
	commands_dialog->set_title(TTRC("Event Commands"));
	commands_dialog->set_ok_button_text(TTRC("Close"));
	commands_dialog->set_flag(Window::FLAG_RESIZE_DISABLED, false);
	commands_dialog->set_min_size(Size2(520, 280) * EDSCALE);
	add_child(commands_dialog);
	VBoxContainer *picker_box = memnew(VBoxContainer);
	commands_dialog->add_child(picker_box);
	command_search = memnew(LineEdit);
	command_search->set_placeholder(TTRC("Search commands..."));
	command_search->set_clear_button_enabled(true);
	command_search->connect(SceneStringName(text_changed), callable_mp(this, &StudioEventsPage::_command_search_changed_text));
	command_search->connect("text_submitted", callable_mp(this, &StudioEventsPage::_command_search_submitted));
	picker_box->add_child(command_search);
	HBoxContainer *picker_row = memnew(HBoxContainer);
	picker_row->set_v_size_flags(SIZE_EXPAND_FILL);
	picker_box->add_child(picker_row);
	VBoxContainer *rail = memnew(VBoxContainer);
	picker_row->add_child(rail);
	Ref<ButtonGroup> rail_group;
	rail_group.instantiate();
	for (int c = -1; c < CATEGORY_MAX; c++) {
		Button *rail_button = memnew(Button);
		rail_button->set_text(c < 0 ? TTR("All") : TTRGET(CATEGORY_TITLES[c]));
		rail_button->set_toggle_mode(true);
		rail_button->set_button_group(rail_group);
		rail_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
		rail_button->set_pressed_no_signal(c < 0);
		if (c >= 0) {
			rail_button->add_theme_color_override(SceneStringName(font_color), CATEGORY_COLORS[c]);
		}
		rail_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventsPage::_command_rail_pressed).bind(c));
		rail->add_child(rail_button);
		command_rail_buttons.push_back(rail_button);
	}
	ScrollContainer *command_scroll = memnew(ScrollContainer);
	command_scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	command_scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	command_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	picker_row->add_child(command_scroll);
	VBoxContainer *command_list = memnew(VBoxContainer);
	command_list->set_h_size_flags(SIZE_EXPAND_FILL);
	command_scroll->add_child(command_list);
	for (int c = 0; c < CATEGORY_MAX; c++) {
		Label *title = memnew(Label);
		title->set_text(TTRGET(CATEGORY_TITLES[c]));
		title->add_theme_color_override(SceneStringName(font_color), CATEGORY_COLORS[c]);
		command_list->add_child(title);
		command_category_titles.push_back(title);
		for (const CommandSpec &spec : COMMANDS) {
			if (spec.category != c) {
				continue;
			}
			Button *button = memnew(Button);
			button->set_text(TTRGET(spec.menu_label));
			button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
			button->connect(SceneStringName(pressed), callable_mp(this, &StudioEventsPage::_command_picked).bind(String(spec.cmd)));
			command_list->add_child(button);
			command_buttons.push_back(button);
			command_button_category.push_back(c);
			command_button_cmd.push_back(String(spec.cmd));
			command_button_search.push_back((String(TTRGET(spec.menu_label)) + " " + String(spec.cmd)).to_lower());
		}
	}

	// Parameter popup.
	param_dialog = memnew(ConfirmationDialog);
	param_dialog->set_ok_button_text(TTRC("OK"));
	param_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioEventsPage::_param_confirmed));
	add_child(param_dialog);
	param_grid = memnew(GridContainer);
	param_grid->set_columns(2);
	param_dialog->add_child(param_grid);
	param_file_dialog = memnew(EditorFileDialog);
	param_file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	param_file_dialog->connect("file_selected", callable_mp(this, &StudioEventsPage::_param_file_selected));
	param_dialog->add_child(param_file_dialog); // Exclusive windows can't stack from the main window, so it's a child of the popup.

	// Dialogues & Text picker: Title box and filtered list on the left, Notes / Outline and Script on the right.
	dialogue_picker = memnew(ConfirmationDialog);
	dialogue_picker->set_title(TTRC("Dialogues & Text"));
	dialogue_picker->set_ok_button_text(TTRC("OK"));
	dialogue_picker->add_button(TTRC("Open in Dialogue Editor"), true, "open_dialogue_editor");
	dialogue_picker->connect(SceneStringName(confirmed), callable_mp(this, &StudioEventsPage::_picker_confirmed));
	dialogue_picker->connect("custom_action", callable_mp(this, &StudioEventsPage::_picker_custom_action));
	add_child(dialogue_picker);
	HSplitContainer *picker_split = memnew(HSplitContainer);
	dialogue_picker->add_child(picker_split);

	VBoxContainer *picker_left = memnew(VBoxContainer);
	picker_left->set_custom_minimum_size(Size2(280, 0) * EDSCALE);
	picker_split->add_child(picker_left);
	Label *picker_title_label = memnew(Label);
	picker_title_label->set_text(TTRC("Title"));
	picker_left->add_child(picker_title_label);
	picker_title_edit = memnew(LineEdit);
	picker_title_edit->set_placeholder(TTRC("Type to filter, or a new title"));
	picker_title_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioEventsPage::_picker_title_changed));
	picker_left->add_child(picker_title_edit);
	picker_list = memnew(ItemList);
	picker_list->set_v_size_flags(SIZE_EXPAND_FILL);
	picker_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioEventsPage::_picker_item_selected));
	picker_list->connect("item_activated", callable_mp(this, &StudioEventsPage::_picker_item_selected)); // Double-click shows it too; OK applies.
	picker_left->add_child(picker_list);
	picker_lock_check = memnew(CheckBox);
	picker_lock_check->set_text(TTRC("Lock Movement"));
	picker_lock_check->set_pressed(true);
	picker_lock_check->set_tooltip_text(TTRC("On: the player can't move while this dialogue is open.\nOff: the player can walk around with the dialogue box open. E / Enter / Space and clicks still advance the text (they never open doors or talk to anyone), and walking out of the area closes the dialogue and ends the rest of this event."));
	picker_left->add_child(picker_lock_check);
	picker_skip_check = memnew(CheckBox);
	picker_skip_check->set_text(TTRC("Skip Dialogue (Test Placeholder)"));
	picker_skip_check->set_tooltip_text(TTRC("For testing: shows \"(Title) Plays Here\" briefly instead of the lines. A dialogue with choices then goes straight to them; otherwise the event carries on. @set lines still apply."));
	picker_left->add_child(picker_skip_check);

	VBoxContainer *picker_right = memnew(VBoxContainer);
	picker_right->set_h_size_flags(SIZE_EXPAND_FILL);
	picker_split->add_child(picker_right);
	Label *notes_heading = memnew(Label);
	notes_heading->set_text(TTRC("Notes / Outline"));
	picker_right->add_child(notes_heading);
	picker_notes_view = memnew(TextEdit);
	picker_notes_view->set_editable(false);
	picker_notes_view->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_BOUNDARY);
	picker_notes_view->set_custom_minimum_size(Size2(0, 96) * EDSCALE);
	picker_right->add_child(picker_notes_view);
	Label *script_heading = memnew(Label);
	script_heading->set_text(TTRC("Script"));
	picker_right->add_child(script_heading);
	picker_script_view = memnew(TextEdit);
	picker_script_view->set_editable(false);
	picker_script_view->set_v_size_flags(SIZE_EXPAND_FILL);
	picker_script_view->set_custom_minimum_size(Size2(420, 280) * EDSCALE);
	picker_right->add_child(picker_script_view);

	// Auto-Save's debounce: restarted by every edit, so it fires 0.5 s after the last one.
	autosave_timer = memnew(Timer);
	autosave_timer->set_one_shot(true);
	autosave_timer->set_wait_time(0.5);
	autosave_timer->connect("timeout", callable_mp(this, &StudioEventsPage::_autosave_timeout));
	add_child(autosave_timer);

	delete_command_dialog = memnew(ConfirmationDialog);
	delete_command_dialog->set_title(TTRC("Delete Command"));
	delete_command_dialog->set_ok_button_text(TTRC("Delete"));
	StudioUI::style_delete_button(delete_command_dialog->get_ok_button());
	delete_command_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioEventsPage::_delete_command_confirmed));
	add_child(delete_command_dialog);

	delete_event_dialog = memnew(ConfirmationDialog);
	delete_event_dialog->set_title(TTRC("Delete Event"));
	delete_event_dialog->set_ok_button_text(TTRC("Delete"));
	StudioUI::style_delete_button(delete_event_dialog->get_ok_button());
	delete_event_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioEventsPage::_delete_event_confirmed));
	add_child(delete_event_dialog);

	_set_dirty(false);
	_fill_fields();
}
