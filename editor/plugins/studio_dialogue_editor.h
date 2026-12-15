/**************************************************************************/
/*  studio_dialogue_editor.h                                              */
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

#include "scene/gui/box_container.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box.h"

class AcceptDialog;
class AudioStreamPlayer;
class Button;
class CheckBox;
class ConfirmationDialog;
class EditorFileDialog;
class ItemList;
class Label;
class LineEdit;
class MenuButton;
class PanelContainer;
class TextEdit;
class TextureRect;
class Timer;
class StudioDockCanvas;
class StudioFolderTree;
class Tree;

// Studio > Dialogue: edits res://dialogue/<slug>.json, one conversation per file. The Title is the
// dialogue's ID (see STUDIO_SPEC.md, "Dialogue format decisions"). Left: dialogue list and the Quick
// Access outline (@ headers with their # notes). Center: Title, notes and the script, where
// double-clicking blank space opens the Dialogue Commands popup. Right: live dialogue-box preview.
class StudioDialogueEditor : public HBoxContainer {
	GDCLASS(StudioDialogueEditor, HBoxContainer);

	enum FileAction {
		FILE_EXPORT_TXT,
		FILE_IMPORT_TXT,
	};

	enum PendingAction {
		PENDING_NONE,
		PENDING_OPEN, // Open dialogue_files[pending_index].
		PENDING_NEW,
		PENDING_PREPARE, // Open or prepare pending_prepare_key (from the Event Manager or a trigger).
	};

	// A tag inside a dialogue line, applied when the typewriter reaches character `at`.
	enum TextEventType {
		EVENT_WAIT,
		EVENT_SPEED,
		EVENT_UNSKIPPABLE,
		EVENT_EXPRESSION,
		EVENT_SFX,
		EVENT_CAMERA,
		EVENT_AUTO,
		EVENT_THOUGHT,
		EVENT_MUSIC,
		EVENT_FADE_OUT,
		EVENT_FADE_IN,
		EVENT_VOICE, // :VoiceTag:
	};

	struct TextEvent {
		int at = 0;
		TextEventType type = EVENT_WAIT;
		String value;
	};

	// Data. `dialogue` is the whole file, so unknown keys survive a save.
	Dictionary dialogue;
	String loaded_path; // Empty for a dialogue that hasn't been saved yet.
	String loaded_title; // Title as last loaded or saved, to report events that still name it after a rename.
	String clean_script_text; // Script text as last loaded or saved; any other text is an unsaved change.
	bool dialogue_open = false;
	bool dirty = false;
	Callable dirty_callback; // Tells the Studio plugin to refresh this tab's " *" marker.
	bool updating_fields = false;
	String installment_id;
	PackedStringArray dialogue_files; // res://dialogue/*.json, in list order.
	Array characters; // Records from res://data/characters.json.
	Dictionary flag_defaults; // "flags" from res://data/flags.json.

	PendingAction pending_action = PENDING_NONE;
	int pending_index = -1;
	String pending_prepare_key;
	FileAction file_action = FILE_EXPORT_TXT;

	// Left column: dialogue browser and Quick Access outline.
	StudioFolderTree *dialogue_tree = nullptr; // With folders (see STUDIO_SPEC.md, "Folders and sorting").
	Button *new_button = nullptr;
	Button *export_button = nullptr;
	Button *import_button = nullptr;
	Label *status_label = nullptr;
	Tree *outline_tree = nullptr; // @ headers, with their # notes nested. Item metadata: script line index.

	// Center column: dialogue info and script.
	Control *editor_column = nullptr;
	StudioDockCanvas *dock_canvas = nullptr;
	LineEdit *title_edit = nullptr;
	TextEdit *notes_edit = nullptr; // The outline shown in the Event Manager's dialogue picker.
	TextEdit *script_edit = nullptr;

	// Dialogue Commands popup, opened by double-clicking blank space in the script.
	AcceptDialog *commands_dialog = nullptr;
	Tree *commands_tree = nullptr; // Categories, each with its entries. Entry metadata: {text, line_start}.
	int command_line = 0; // Where the picked entry is inserted.
	int command_column = 0;

	// Right column: live dialogue-box preview.
	Button *play_button = nullptr;
	Button *play_section_button = nullptr;
	Button *next_button = nullptr;
	TextureRect *portrait_rect = nullptr;
	Ref<AtlasTexture> portrait_atlas;
	Label *speaker_label = nullptr;
	Label *text_label = nullptr;
	VBoxContainer *choice_box = nullptr;
	Label *preview_log_label = nullptr;
	Timer *type_timer = nullptr;
	AudioStreamPlayer *voice_player = nullptr; // Plays :VoiceTag: snippets.
	Ref<FontVariation> thought_font; // Slanted editor font for [THOUGHT] lines.
	// `& <BOX_ID>` dialogue boxes (see STUDIO_SPEC.md, "Dialogue boxes").
	PanelContainer *dialogue_box_panel = nullptr;
	Ref<StyleBox> box_default_style; // The code-drawn box: DEFAULT and every image-less box.
	MenuButton *box_menu = nullptr; // Inserts `& <BOX_ID>` lines.
	PackedStringArray box_menu_ids; // The menu's IDs, by item ID.

	// Preview state.
	PackedStringArray run_lines;
	int run_pc = 0;
	Dictionary run_flags;
	Array pending_choices; // {label, flag, value} for the choice buttons on screen.
	bool awaiting_choice = false;
	Dictionary run_character; // Speaker of the current line, or empty.
	int run_line_number = 0;
	String line_text; // Current line without tags.
	Vector<TextEvent> line_events;
	int next_event = 0;
	int revealed = 0;
	int ticks_per_char = 2; // [TEXT_SPEED3], the default.
	int chars_per_tick = 1;
	int tick_counter = 0;
	int wait_ticks = 0;
	bool typing = false;
	bool unskippable = false;
	bool auto_advance = false; // [AUTO]: move on after the line finishes.
	int auto_wait_ticks = 0; // Countdown before an [AUTO] line moves on.
	bool section_mode = false; // Playing one section: stop at the next "@ " header.
	String section_title;
	bool legacy_hint_logged = false; // The "use an event command" hint is logged once per run.
	PackedStringArray preview_log;

	EditorFileDialog *file_dialog = nullptr;
	ConfirmationDialog *discard_dialog = nullptr;

	// Helpers.
	void _set_dirty(bool p_dirty);
	void _set_status(const String &p_text);
	void _load_project_data();
	Dictionary _find_character(const String &p_name) const;

	// Dialogue files.
	void _refresh_dialogue_list();
	void _select_loaded_in_list();
	void _move_dialogues(const PackedInt32Array &p_indices, const String &p_folder);
	void _duplicate_dialogues(const PackedInt32Array &p_indices); // The tree's Duplicate (Ctrl+D).
	void _delete_dialogues(const PackedInt32Array &p_indices); // The tree's Delete, already confirmed.
	void _open_dialogue_file(const String &p_path);
	void _create_dialogue(const String &p_title);
	String _next_free_title() const;
	void _open_or_prepare_now(const String &p_key);
	void _dialogue_list_selected(int p_index);
	void _new_pressed();
	void _discard_confirmed();
	bool _save_dialogue(); // False when saving was refused; the reason is already shown.
	void _export_pressed();
	void _import_pressed();
	void _file_selected(const String &p_path);

	// Editing.
	void _fill_fields();
	void _rebuild_commands();
	void _rebuild_outline();
	void _title_changed(const String &p_text);
	void _notes_changed();
	void _script_changed();
	void _script_gui_input(const Ref<InputEvent> &p_event);
	void _outline_selected();
	void _jump_to_line(int p_line);
	void _command_activated();
	void _insert_snippet(const String &p_text, bool p_line_start);
	void _box_menu_about_to_popup();
	void _box_menu_id_pressed(int p_id);

	// Preview.
	void _log(const String &p_text);
	void _legacy_hint(const String &p_what, const String &p_event_command);
	void _play_pressed();
	void _play_section_pressed();
	void _play_from(int p_line, bool p_section);
	void _end_preview(const String &p_message);
	void _next_pressed();
	void _run_until_pause();
	void _skip_to_endif();
	void _show_choices();
	void _choice_pressed(int p_index);
	void _start_line(const String &p_line);
	void _apply_event(const TextEvent &p_event);
	bool _apply_due_events();
	void _set_thought_style(bool p_thought);
	void _apply_box(const String &p_id, int p_line_number);
	void _finish_line();
	void _type_tick();
	void _show_portrait(const Dictionary &p_character, const String &p_expression);
	void _play_voice(const String &p_tag);
	void _clear_preview();

protected:
	void _notification(int p_what);

public:
	// Shared dialogue lookups (Event Manager, Play tab, Story and Maps triggers).
	// "Dorm Wake-Up" -> "dorm_wake_up"; an empty slug becomes "untitled".
	static String slugify_title(const String &p_title);
	// Every res://dialogue/*.json in file-name order: {title, path, notes, script (Array of String)}.
	// A file without a title (or that can't be read) is listed by its file name.
	static Array list_dialogues();
	// The file whose title matches p_key (ignoring case and outer spaces), else res://dialogue/<p_key>.json
	// for older ID references. Empty if neither exists.
	static String find_dialogue_path(const String &p_key);
	// Paths of res://events/*.json with a "dialogue" command naming p_title (ignoring case).
	static PackedStringArray find_events_using(const String &p_title);

	void set_installment_id(const String &p_installment_id);
	// Opens the dialogue p_key names (a Title, or an older dialogue ID), or prepares a new unsaved
	// dialogue with p_key as its Title.
	void open_or_prepare(const String &p_key);
	// Problem Checker: opens the dialogue p_key names and puts the caret on script line p_line (0-based).
	void reveal(const String &p_key, int p_line);

	// Studio > Save All (Ctrl+S): saves this tab's open file(s) if they have unsaved edits. Returns false
	// when saving was refused (the reason is already shown); r_summary gets the status line of what was saved.
	bool save_if_dirty(String &r_summary);
	bool has_unsaved_changes() const { return dirty; }
	// Called with no arguments whenever the unsaved state changes.
	void set_dirty_callback(const Callable &p_callback);

	StudioDialogueEditor();
};
