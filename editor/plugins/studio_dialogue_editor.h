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

class AudioStreamPlayer;
class Button;
class CheckBox;
class ConfirmationDialog;
class EditorFileDialog;
class ItemList;
class Label;
class LineEdit;
class OptionButton;
class TextEdit;
class TextureRect;
class Timer;

// Studio > Story > Dialogue Script: edits res://dialogue/<dialogue_id>.json (an MZ-style script
// of dialogue lines, @commands and # notes) with a tag bar and a live dialogue-box preview.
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
		PENDING_PREPARE, // Open or prepare pending_prepare_id (from a scene trigger).
	};

	// Tag bar dropdowns, in display order.
	enum Picker {
		PICKER_CHARACTER,
		PICKER_EXPRESSION,
		PICKER_VOICE,
		PICKER_TIMING,
		PICKER_STAGE,
		PICKER_LOGIC,
		PICKER_FLAG,
		PICKER_MAX,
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
	String clean_script_text; // Script text as last loaded or saved; any other text is an unsaved change.
	bool dialogue_open = false;
	bool dirty = false;
	bool updating_fields = false;
	String installment_id;
	PackedStringArray dialogue_files; // res://dialogue/*.json, in list order.
	Array characters; // Records from res://data/characters.json.
	Dictionary flag_defaults; // "flags" from res://data/flags.json.
	Vector<int> note_lines; // Script line index for each entry of notes_list.
	Vector<int> section_lines; // Script line index for each entry of sections_list.

	PendingAction pending_action = PENDING_NONE;
	int pending_index = -1;
	String pending_prepare_id;
	String pending_prepare_scene_id;
	FileAction file_action = FILE_EXPORT_TXT;

	// Left column: dialogue browser and notes.
	ItemList *dialogue_list = nullptr;
	Button *new_button = nullptr;
	Button *save_button = nullptr;
	Button *export_button = nullptr;
	Button *import_button = nullptr;
	Label *status_label = nullptr;
	ItemList *notes_list = nullptr;

	// Center column: dialogue info, tag bar and script.
	Control *editor_column = nullptr;
	LineEdit *id_edit = nullptr;
	LineEdit *title_edit = nullptr;
	LineEdit *scene_id_edit = nullptr;
	CheckBox *lock_movement_check = nullptr;
	LineEdit *notes_edit = nullptr;
	OptionButton *pickers[PICKER_MAX] = {};
	TextEdit *script_edit = nullptr;

	// Right column: live dialogue-box preview.
	Button *play_button = nullptr;
	Button *next_button = nullptr;
	TextureRect *portrait_rect = nullptr;
	Ref<AtlasTexture> portrait_atlas;
	Label *speaker_label = nullptr;
	Label *text_label = nullptr;
	VBoxContainer *choice_box = nullptr;
	ItemList *sections_list = nullptr;
	Label *preview_log_label = nullptr;
	Timer *type_timer = nullptr;
	AudioStreamPlayer *voice_player = nullptr; // Plays :VoiceTag: snippets.
	Ref<FontVariation> thought_font; // Slanted editor font for [THOUGHT] lines.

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
	void _open_dialogue_file(const String &p_path);
	void _create_dialogue(const String &p_id, const String &p_scene_id);
	String _next_free_dialogue_id() const;
	void _open_or_prepare_now(const String &p_dialogue_id, const String &p_scene_id);
	void _dialogue_list_selected(int p_index);
	void _new_pressed();
	void _discard_confirmed();
	void _save_dialogue();
	void _export_pressed();
	void _import_pressed();
	void _file_selected(const String &p_path);

	// Editing.
	void _fill_fields();
	void _rebuild_pickers();
	void _rebuild_notes();
	void _info_text_changed(const String &p_text);
	void _lock_movement_toggled(bool p_pressed);
	void _script_changed();
	void _note_selected(int p_index);
	void _section_selected(int p_index);
	void _insert_snippet(const String &p_text, bool p_line_start);
	void _add_picker_item(int p_picker, const String &p_label, const String &p_text, bool p_line_start);
	void _add_picker_placeholder(int p_picker, const String &p_label);
	void _picker_selected(int p_index, int p_picker);

	// Preview.
	void _log(const String &p_text);
	void _play_pressed();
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
	void _finish_line();
	void _type_tick();
	void _show_portrait(const Dictionary &p_character, const String &p_expression);
	void _play_voice(const String &p_tag);
	void _clear_preview();

protected:
	void _notification(int p_what);

public:
	void set_installment_id(const String &p_installment_id);
	// Opens res://dialogue/<p_dialogue_id>.json, or prepares a new unsaved dialogue with that ID.
	void open_or_prepare(const String &p_dialogue_id, const String &p_scene_id);

	StudioDialogueEditor();
};
