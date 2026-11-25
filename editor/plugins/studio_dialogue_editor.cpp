/**************************************************************************/
/*  studio_dialogue_editor.cpp                                            */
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

#include "studio_dialogue_editor.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/themes/editor_scale.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/timer.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_stream.h"

static constexpr const char *DIALOGUE_DIR = "res://dialogue";
static constexpr const char *CHARACTERS_PATH = "res://data/characters.json";
static constexpr const char *FLAGS_PATH = "res://data/flags.json";
static constexpr int DIALOGUE_SCHEMA_VERSION = 1;
static constexpr int PREVIEW_FPS = 60; // [WAITn] counts frames at this rate.
static constexpr int PORTRAIT_COLUMNS = 4; // MZ face sheet: 4 x 2 cells.
static constexpr int PORTRAIT_ROWS = 2;
static constexpr int PORTRAIT_CELL = 144;
static constexpr int MAX_LOG_LINES = 10;
static constexpr int AUTO_DELAY_FRAMES = 30; // [AUTO] waits this long after a line finishes.

// [TEXT_SPEED1] to [TEXT_SPEED5]: frames per step and characters per step at 60 fps.
static constexpr int SPEED_FRAMES[] = { 8, 4, 2, 1, 1 };
static constexpr int SPEED_CHARS[] = { 1, 1, 1, 1, 2 };
static constexpr int DEFAULT_SPEED = 3;

// "@ Title" (at-sign and space) is a section header; @set / @if / @endif / @choice have no space.
static bool _is_section_header(const String &p_line) {
	return p_line.begins_with("@ ");
}

// Tag bar items: menu text, inserted text, and whether it goes on its own line.
struct DialogueSnippet {
	const char *label;
	const char *text;
	bool line_start;
};

static constexpr const char *PICKER_TITLES[] = { TTRC("Character..."), TTRC("Expression..."), TTRC("Voice..."), TTRC("Timing & Style..."), TTRC("Stage & Audio..."), TTRC("Logic & Notes..."), TTRC("Flag...") };
static constexpr const char *PICKER_TOOLTIPS[] = {
	TTRC("Start a line for a character from characters.json."),
	TTRC("Insert a face change, such as [Happy]."),
	TTRC("Insert a voice snippet from characters.json, such as :Surprise:."),
	TTRC("Insert a pause, a typing speed or a line style."),
	TTRC("Insert a music, sound, camera or fade cue."),
	TTRC("Insert a section header, note, flag command or choice on its own line."),
	TTRC("Insert a flag ID from flags.json."),
};

// Always offered in Expression..., before the names found in characters.json.
static constexpr const char *COMMON_EXPRESSIONS[] = { "Neutral", "Happy", "Sad", "Confused", "Angry", "Surprised" };

static const DialogueSnippet TIMING_SNIPPETS[] = {
	{ "[WAIT60]", "[WAIT60]", false },
	{ "[WAIT30]", "[WAIT30]", false },
	{ "[TEXT_SPEED1]", "[TEXT_SPEED1]", false },
	{ "[TEXT_SPEED2]", "[TEXT_SPEED2]", false },
	{ "[TEXT_SPEED3]", "[TEXT_SPEED3]", false },
	{ "[TEXT_SPEED4]", "[TEXT_SPEED4]", false },
	{ "[TEXT_SPEED5]", "[TEXT_SPEED5]", false },
	{ "[AUTO]", "[AUTO]", false },
	{ "[UNSKIPPABLE]", "[UNSKIPPABLE]", false },
	{ "[THOUGHT]", "[THOUGHT]", false },
};

static const DialogueSnippet STAGE_SNIPPETS[] = {
	{ "[MUSIC: track.ogg]", "[MUSIC: track.ogg]", false },
	{ "[SFX: sound.ogg]", "[SFX: sound.ogg]", false },
	{ "[CAMERA: shake]", "[CAMERA: shake]", false },
	{ "[FADE_OUT]", "[FADE_OUT]", false },
	{ "[FADE_IN]", "[FADE_IN]", false },
};

static const DialogueSnippet LOGIC_SNIPPETS[] = {
	{ "@ Section Title", "@ Section Title", true },
	{ "# Note", "# ", true },
	{ "@set flag_id = true", "@set flag_id = true", true },
	{ "@if flag_id == true", "@if flag_id == true", true },
	{ "@endif", "@endif", true },
	{ "@choice \"Option\" -> set flag_id = true", "@choice \"Option\" -> set flag_id = true", true },
};

static String _capitalize_first(const String &p_text) {
	return p_text.is_empty() ? p_text : p_text.substr(0, 1).to_upper() + p_text.substr(1);
}

static String _get_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static bool _is_valid_id(const String &p_id) {
	return p_id.is_valid_ascii_identifier() && p_id == p_id.to_lower();
}

// True if p_id looks like <installment>_ch<NN>_dlg_<slug>.
static bool _matches_dialogue_pattern(const String &p_id, const String &p_installment_id) {
	const String prefix = p_installment_id + "_ch";
	if (p_installment_id.is_empty() || !p_id.begins_with(prefix) || p_id.length() < prefix.length() + 2) {
		return false;
	}
	const String rest = p_id.substr(prefix.length() + 2);
	return p_id.substr(prefix.length(), 2).is_valid_int() && rest.begins_with("_dlg_") && rest.length() > String("_dlg_").length();
}

// Parses "true" or "false" (any case). Returns false in r_ok if it's neither.
static bool _parse_bool(const String &p_text, bool &r_ok) {
	const String value = p_text.strip_edges().to_lower();
	r_ok = value == "true" || value == "false";
	return value == "true";
}

// Parses "<flag> = true|false" (p_operator "=") or "<flag> == true|false" (p_operator "==").
static bool _parse_flag_assignment(const String &p_text, const String &p_operator, String &r_flag, bool &r_value) {
	const int at = p_text.find(p_operator);
	if (at <= 0) {
		return false;
	}
	r_flag = p_text.substr(0, at).strip_edges();
	bool ok = false;
	r_value = _parse_bool(p_text.substr(at + p_operator.length()), ok);
	return ok && !r_flag.is_empty() && !r_flag.contains(" ");
}

// Parses `@choice "Label" -> set <flag> = true|false`. The "-> set ..." part is optional.
static bool _parse_choice(const String &p_line, Dictionary &r_choice) {
	const int open = p_line.find("\"");
	const int close = open >= 0 ? p_line.find("\"", open + 1) : -1;
	if (close < 0) {
		return false;
	}
	r_choice["label"] = p_line.substr(open + 1, close - open - 1);
	r_choice["flag"] = String();
	r_choice["value"] = false;
	const String rest = p_line.substr(close + 1).strip_edges();
	if (rest.is_empty()) {
		return true;
	}
	if (!rest.begins_with("->")) {
		return false;
	}
	const String action = rest.substr(2).strip_edges();
	if (!action.begins_with("set ")) {
		return false;
	}
	String flag;
	bool value = false;
	if (!_parse_flag_assignment(action.substr(4), "=", flag, value)) {
		return false;
	}
	r_choice["flag"] = flag;
	r_choice["value"] = value;
	return true;
}

// Splits `Speaker [Expression]: text`. The colon must be outside [ ], so tags like [SFX: x] don't count.
// Lines without a speaker (narration) return an empty r_speaker and the whole line as r_text.
static void _split_dialogue_line(const String &p_line, String &r_speaker, String &r_expression, String &r_text) {
	r_speaker = String();
	r_expression = String();
	r_text = p_line;
	int depth = 0;
	for (int i = 0; i < p_line.length(); i++) {
		const char32_t c = p_line[i];
		if (c == '[') {
			depth++;
		} else if (c == ']') {
			depth = MAX(0, depth - 1);
		} else if (c == ':' && depth == 0) {
			const String prefix = p_line.substr(0, i).strip_edges();
			if (prefix.is_empty()) {
				return;
			}
			r_text = p_line.substr(i + 1).strip_edges();
			const int open = prefix.find("[");
			const int close = prefix.find("]", open + 1);
			if (open >= 0 && close > open) {
				r_speaker = prefix.substr(0, open).strip_edges();
				r_expression = prefix.substr(open + 1, close - open - 1).strip_edges();
			} else {
				r_speaker = prefix;
			}
			return;
		}
	}
}

// ---------------------------------------------------------------------------
// Helpers.

void StudioDialogueEditor::_set_dirty(bool p_dirty) {
	dirty = p_dirty;
	save_button->set_text(dirty ? TTR("Save Dialogue (unsaved)") : TTR("Save Dialogue"));
}

void StudioDialogueEditor::_set_status(const String &p_text) {
	status_label->set_text(p_text);
}

void StudioDialogueEditor::_load_project_data() {
	characters = Array();
	flag_defaults = Dictionary();

	Ref<JSON> json;
	json.instantiate();
	if (FileAccess::exists(CHARACTERS_PATH) && json->parse(FileAccess::get_file_as_string(CHARACTERS_PATH)) == OK && json->get_data().get_type() == Variant::DICTIONARY) {
		const Variant list = Dictionary(json->get_data()).get("characters", Variant());
		if (list.get_type() == Variant::ARRAY) {
			const Array entries = list;
			for (int i = 0; i < entries.size(); i++) {
				if (entries[i].get_type() == Variant::DICTIONARY) {
					characters.push_back(entries[i]);
				}
			}
		}
	}
	if (FileAccess::exists(FLAGS_PATH) && json->parse(FileAccess::get_file_as_string(FLAGS_PATH)) == OK && json->get_data().get_type() == Variant::DICTIONARY) {
		const Variant flags = Dictionary(json->get_data()).get("flags", Variant());
		if (flags.get_type() == Variant::DICTIONARY) {
			flag_defaults = flags;
		}
	}
	_rebuild_pickers();
}

// Matches a speaker name to a character: its ID, its display name, or the <name> in <installment>_char_<name>.
Dictionary StudioDialogueEditor::_find_character(const String &p_name) const {
	const String name = p_name.strip_edges().to_lower();
	if (name.is_empty()) {
		return Dictionary();
	}
	for (int i = 0; i < characters.size(); i++) {
		const Dictionary character = characters[i];
		const String id = _get_string(character, "id").to_lower();
		if (id == name || _get_string(character, "display_name").to_lower() == name || id.ends_with("_char_" + name)) {
			return character;
		}
	}
	return Dictionary();
}

// ---------------------------------------------------------------------------
// Dialogue files.

void StudioDialogueEditor::_refresh_dialogue_list() {
	dialogue_files.clear();
	dialogue_list->clear();
	const bool folder_exists = DirAccess::dir_exists_absolute(DIALOGUE_DIR);
	if (folder_exists) {
		PackedStringArray files = DirAccess::get_files_at(DIALOGUE_DIR);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() == "json") {
				dialogue_files.push_back(String(DIALOGUE_DIR).path_join(file));
				dialogue_list->add_item(file.get_basename());
			}
		}
	}
	new_button->set_disabled(!folder_exists);
	if (!folder_exists) {
		_set_status(TTR("There's no res://dialogue folder yet. Use \"Initialize Installment\" in the bar above."));
	}
	_select_loaded_in_list();
}

void StudioDialogueEditor::_select_loaded_in_list() {
	dialogue_list->deselect_all();
	const int index = dialogue_files.find(loaded_path);
	if (!loaded_path.is_empty() && index >= 0) {
		dialogue_list->select(index);
		dialogue_list->ensure_current_is_visible();
	}
}

void StudioDialogueEditor::_open_dialogue_file(const String &p_path) {
	Ref<JSON> json;
	json.instantiate();
	const Error err = json->parse(FileAccess::get_file_as_string(p_path));
	String problem;
	if (err != OK) {
		problem = vformat(TTR("line %d: %s"), json->get_error_line(), json->get_error_message());
	} else if (json->get_data().get_type() != Variant::DICTIONARY) {
		problem = TTR("the file isn't a JSON object");
	} else {
		const Variant script = Dictionary(json->get_data()).get("script", Array());
		if (script.get_type() != Variant::ARRAY) {
			problem = TTR("\"script\" isn't a list");
		} else {
			const Array lines = script;
			for (int i = 0; i < lines.size() && problem.is_empty(); i++) {
				if (lines[i].get_type() != Variant::STRING) {
					problem = vformat(TTR("script line %d isn't text"), i + 1);
				}
			}
		}
	}
	if (!problem.is_empty()) {
		// Never edit (and later overwrite) a file that couldn't be read.
		_set_status(vformat(TTR("%s can't be opened (%s). Fix it, then select it again."), p_path, problem));
		_select_loaded_in_list();
		return;
	}

	dialogue = json->get_data();
	const Variant lock = dialogue.get("lock_movement", true);
	dialogue["schema_version"] = dialogue.get("schema_version", DIALOGUE_SCHEMA_VERSION);
	dialogue["id"] = _get_string(dialogue, "id");
	dialogue["title"] = _get_string(dialogue, "title");
	dialogue["scene_id"] = _get_string(dialogue, "scene_id");
	dialogue["lock_movement"] = lock.get_type() == Variant::BOOL ? bool(lock) : true;
	dialogue["notes"] = _get_string(dialogue, "notes");
	dialogue["script"] = dialogue.get("script", Array());

	loaded_path = p_path;
	dialogue_open = true;
	_fill_fields();
	_set_dirty(false);
	_select_loaded_in_list();
	_set_status(vformat(TTR("Opened %s."), p_path));
}

void StudioDialogueEditor::_create_dialogue(const String &p_id, const String &p_scene_id) {
	Array script;
	script.push_back("# " + TTR("Lines starting with # are notes. They never reach the game."));
	script.push_back("");

	// Key order here is the order written to the file (see STUDIO_SPEC.md, "Dialogue format decisions").
	dialogue = Dictionary();
	dialogue["schema_version"] = DIALOGUE_SCHEMA_VERSION;
	dialogue["id"] = p_id;
	dialogue["title"] = TTR("New Dialogue");
	dialogue["scene_id"] = p_scene_id;
	dialogue["lock_movement"] = true;
	dialogue["notes"] = "";
	dialogue["script"] = script;

	loaded_path = String();
	dialogue_open = true;
	_fill_fields();
	_set_dirty(true);
	_select_loaded_in_list();
	_set_status(vformat(TTR("New dialogue %s. It's saved to res://dialogue/%s.json when you press Save Dialogue."), p_id, p_id));
}

String StudioDialogueEditor::_next_free_dialogue_id() const {
	const String prefix = (installment_id.is_empty() ? String("story") : installment_id) + "_ch01_dlg_";
	for (int n = 1;; n++) {
		const String id = prefix + String::num_int64(n).pad_zeros(2);
		if (!FileAccess::exists(String(DIALOGUE_DIR).path_join(id + ".json"))) {
			return id;
		}
	}
}

void StudioDialogueEditor::_open_or_prepare_now(const String &p_dialogue_id, const String &p_scene_id) {
	const String path = String(DIALOGUE_DIR).path_join(p_dialogue_id + ".json");
	if (FileAccess::exists(path)) {
		_open_dialogue_file(path);
	} else {
		_create_dialogue(p_dialogue_id, p_scene_id);
	}
}

void StudioDialogueEditor::_dialogue_list_selected(int p_index) {
	if (p_index < 0 || p_index >= dialogue_files.size() || dialogue_files[p_index] == loaded_path) {
		return;
	}
	if (dirty) {
		pending_action = PENDING_OPEN;
		pending_index = p_index;
		_select_loaded_in_list(); // Keep showing the open dialogue until the user decides.
		discard_dialog->popup_centered();
		return;
	}
	_open_dialogue_file(dialogue_files[p_index]);
}

void StudioDialogueEditor::_new_pressed() {
	if (dirty) {
		pending_action = PENDING_NEW;
		discard_dialog->popup_centered();
		return;
	}
	_create_dialogue(_next_free_dialogue_id(), String());
}

void StudioDialogueEditor::_discard_confirmed() {
	const PendingAction action = pending_action;
	pending_action = PENDING_NONE;
	_set_dirty(false);
	if (action == PENDING_OPEN && pending_index >= 0 && pending_index < dialogue_files.size()) {
		_open_dialogue_file(dialogue_files[pending_index]);
	} else if (action == PENDING_NEW) {
		_create_dialogue(_next_free_dialogue_id(), String());
	} else if (action == PENDING_PREPARE) {
		_open_or_prepare_now(pending_prepare_id, pending_prepare_scene_id);
	}
}

void StudioDialogueEditor::_save_dialogue() {
	if (!dialogue_open) {
		return;
	}
	const String id = dialogue["id"];
	if (!_is_valid_id(id)) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Dialogue ID \"%s\" isn't valid. Use lowercase letters, digits and _, and don't start with a digit."), id), TTR("Dialogue Not Saved"));
		return;
	}
	const String path = String(DIALOGUE_DIR).path_join(id + ".json");
	if (FileAccess::exists(path) && path != loaded_path) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s already exists. Choose another Dialogue ID."), path), TTR("Dialogue Not Saved"));
		return;
	}

	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(dialogue, "\t", false) + "\n")) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), path, file.is_null() ? err : ERR_FILE_CANT_WRITE));
		return;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}

	String status = vformat(TTR("Saved %s."), path);
	if (!loaded_path.is_empty() && loaded_path != path) {
		status += "\n" + vformat(TTR("The ID changed, so this was saved as a new file. %s is still there."), loaded_path);
	}
	if (!_matches_dialogue_pattern(id, installment_id)) {
		// The naming rule is a convention, so it's a reminder and doesn't block saving.
		status += "\n" + vformat(TTR("The ID doesn't follow the %s_ch<NN>_dlg_<slug> naming rule."), installment_id.is_empty() ? String("<installment>") : installment_id);
	}
	loaded_path = path;
	clean_script_text = script_edit->get_text();
	_set_dirty(false);
	_refresh_dialogue_list();
	_set_status(status);
}

void StudioDialogueEditor::_export_pressed() {
	if (!dialogue_open) {
		return;
	}
	file_action = FILE_EXPORT_TXT;
	file_dialog->set_title(TTRC("Export Script as Text"));
	file_dialog->set_file_mode(FileDialog::FILE_MODE_SAVE_FILE);
	file_dialog->set_current_dir(ProjectSettings::get_singleton()->globalize_path(DIALOGUE_DIR));
	file_dialog->set_current_file(String(dialogue["id"]) + ".txt");
	file_dialog->popup_file_dialog();
}

void StudioDialogueEditor::_import_pressed() {
	if (!dialogue_open) {
		return;
	}
	file_action = FILE_IMPORT_TXT;
	file_dialog->set_title(TTRC("Import Script from Text"));
	file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_current_dir(ProjectSettings::get_singleton()->globalize_path(DIALOGUE_DIR));
	file_dialog->popup_file_dialog();
}

void StudioDialogueEditor::_file_selected(const String &p_path) {
	if (file_action == FILE_EXPORT_TXT) {
		// The text file holds exactly the script lines, so exporting and importing again changes nothing.
		Error err = OK;
		Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
		if (file.is_null() || !file->store_string(script_edit->get_text())) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), p_path, file.is_null() ? err : ERR_FILE_CANT_WRITE));
			return;
		}
		_set_status(vformat(TTR("Exported the script to %s."), p_path));
	} else {
		Error err = OK;
		const String text = FileAccess::get_file_as_string(p_path, &err);
		if (err != OK) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't read %s (error %d)."), p_path, err));
			return;
		}
		script_edit->set_text(text.replace("\r\n", "\n"));
		_script_changed();
		_set_status(vformat(TTR("Imported %s. Press Save Dialogue to keep it."), p_path));
	}
}

// ---------------------------------------------------------------------------
// Editing.

void StudioDialogueEditor::_fill_fields() {
	editor_column->set_visible(dialogue_open);
	save_button->set_disabled(!dialogue_open);
	export_button->set_disabled(!dialogue_open);
	import_button->set_disabled(!dialogue_open);
	_clear_preview();
	if (!dialogue_open) {
		notes_list->clear();
		return;
	}
	updating_fields = true;
	id_edit->set_text(dialogue["id"]);
	title_edit->set_text(dialogue["title"]);
	scene_id_edit->set_text(dialogue["scene_id"]);
	lock_movement_check->set_pressed_no_signal(dialogue["lock_movement"]);
	notes_edit->set_text(dialogue["notes"]);
	const PackedStringArray lines = Variant(dialogue["script"]);
	clean_script_text = String("\n").join(lines);
	script_edit->set_text(clean_script_text);
	updating_fields = false;
	_rebuild_notes();
}

void StudioDialogueEditor::_add_picker_item(int p_picker, const String &p_label, const String &p_text, bool p_line_start) {
	OptionButton *picker = pickers[p_picker];
	picker->add_item(p_label);
	Dictionary item;
	item["text"] = p_text;
	item["line_start"] = p_line_start;
	picker->set_item_metadata(picker->get_item_count() - 1, item);
}

void StudioDialogueEditor::_add_picker_placeholder(int p_picker, const String &p_label) {
	pickers[p_picker]->add_item(p_label);
	pickers[p_picker]->set_item_disabled(pickers[p_picker]->get_item_count() - 1, true);
}

void StudioDialogueEditor::_rebuild_pickers() {
	for (int p = 0; p < PICKER_MAX; p++) {
		pickers[p]->clear();
		pickers[p]->add_item(PICKER_TITLES[p]); // Item 0: the title; picking anything else inserts it.
	}

	// Characters, and the expression and voice names they use (no duplicates, ignoring case).
	PackedStringArray expressions_seen;
	for (const char *expression : COMMON_EXPRESSIONS) {
		_add_picker_item(PICKER_EXPRESSION, vformat("[%s]", expression), vformat("[%s]", expression), false);
		expressions_seen.push_back(String(expression).to_lower());
	}
	PackedStringArray voices_seen;
	for (int i = 0; i < characters.size(); i++) {
		const Dictionary character = characters[i];
		const String name = _get_string(character, "display_name").is_empty() ? _get_string(character, "id") : _get_string(character, "display_name");
		_add_picker_item(PICKER_CHARACTER, name, name + ": ", true);

		const Variant expressions_value = character.get("expressions", Dictionary());
		const Array expression_names = expressions_value.get_type() == Variant::DICTIONARY ? Dictionary(expressions_value).keys() : Array();
		for (int j = 0; j < expression_names.size(); j++) {
			const String expression = _capitalize_first(expression_names[j]);
			if (!expression.is_empty() && !expressions_seen.has(expression.to_lower())) {
				_add_picker_item(PICKER_EXPRESSION, vformat("[%s]", expression), vformat("[%s]", expression), false);
				expressions_seen.push_back(expression.to_lower());
			}
		}

		const Variant voices_value = character.get("voices", Dictionary());
		const Array voice_tags = voices_value.get_type() == Variant::DICTIONARY ? Dictionary(voices_value).keys() : Array();
		for (int j = 0; j < voice_tags.size(); j++) {
			const String tag = _capitalize_first(voice_tags[j]);
			if (tag.is_valid_ascii_identifier() && !voices_seen.has(tag.to_lower())) {
				_add_picker_item(PICKER_VOICE, vformat(":%s:", tag), vformat(":%s:", tag), false);
				voices_seen.push_back(tag.to_lower());
			}
		}
	}
	if (characters.is_empty()) {
		_add_picker_placeholder(PICKER_CHARACTER, TTR("(none in characters.json)"));
	}
	if (voices_seen.is_empty()) {
		_add_picker_placeholder(PICKER_VOICE, TTR("(no voices in characters.json)"));
	}

	for (const DialogueSnippet &snippet : TIMING_SNIPPETS) {
		_add_picker_item(PICKER_TIMING, snippet.label, snippet.text, snippet.line_start);
	}
	for (const DialogueSnippet &snippet : STAGE_SNIPPETS) {
		_add_picker_item(PICKER_STAGE, snippet.label, snippet.text, snippet.line_start);
	}
	for (const DialogueSnippet &snippet : LOGIC_SNIPPETS) {
		_add_picker_item(PICKER_LOGIC, snippet.label, snippet.text, snippet.line_start);
	}

	const Array flags = flag_defaults.keys();
	for (int i = 0; i < flags.size(); i++) {
		_add_picker_item(PICKER_FLAG, flags[i], flags[i], false);
	}
	if (flags.is_empty()) {
		_add_picker_placeholder(PICKER_FLAG, TTR("(none in flags.json)"));
	}

	for (int p = 0; p < PICKER_MAX; p++) {
		pickers[p]->select(0);
	}
}

void StudioDialogueEditor::_rebuild_notes() {
	notes_list->clear();
	note_lines.clear();
	sections_list->clear();
	section_lines.clear();
	for (int i = 0; i < script_edit->get_line_count(); i++) {
		const String line = script_edit->get_line(i).strip_edges();
		if (line.begins_with("#")) {
			notes_list->add_item(vformat("%d: %s", i + 1, line.substr(1).strip_edges()));
			note_lines.push_back(i);
		} else if (_is_section_header(line)) {
			sections_list->add_item(vformat("%d: %s", i + 1, line.substr(2).strip_edges()));
			section_lines.push_back(i);
		}
	}
}

void StudioDialogueEditor::_info_text_changed(const String &p_text) {
	if (updating_fields || !dialogue_open) {
		return;
	}
	dialogue["id"] = id_edit->get_text().strip_edges();
	dialogue["title"] = title_edit->get_text().strip_edges();
	dialogue["scene_id"] = scene_id_edit->get_text().strip_edges();
	dialogue["notes"] = notes_edit->get_text().strip_edges();
	_set_dirty(true);
}

void StudioDialogueEditor::_lock_movement_toggled(bool p_pressed) {
	if (updating_fields || !dialogue_open) {
		return;
	}
	dialogue["lock_movement"] = p_pressed;
	_set_dirty(true);
}

void StudioDialogueEditor::_script_changed() {
	if (!dialogue_open) {
		return;
	}
	// TextEdit can report changes a frame after set_text(), so compare text instead of using updating_fields.
	const String text = script_edit->get_text();
	Array script;
	for (const String &line : text.split("\n")) {
		script.push_back(line);
	}
	dialogue["script"] = script;
	if (text != clean_script_text) {
		_set_dirty(true);
	}
	_rebuild_notes();
}

void StudioDialogueEditor::_note_selected(int p_index) {
	if (p_index < 0 || p_index >= note_lines.size()) {
		return;
	}
	script_edit->set_caret_line(note_lines[p_index]);
	script_edit->set_caret_column(0);
	script_edit->center_viewport_to_caret();
	script_edit->grab_focus();
}

// Jumps to the header and plays only that section.
void StudioDialogueEditor::_section_selected(int p_index) {
	if (p_index < 0 || p_index >= section_lines.size()) {
		return;
	}
	script_edit->set_caret_line(section_lines[p_index]);
	script_edit->set_caret_column(0);
	script_edit->center_viewport_to_caret();
	_play_from(section_lines[p_index], true);
}

void StudioDialogueEditor::_insert_snippet(const String &p_text, bool p_line_start) {
	if (!dialogue_open) {
		return;
	}
	// Commands and notes go on their own line.
	const bool needs_newline = p_line_start && script_edit->get_caret_column() > 0;
	script_edit->insert_text_at_caret((needs_newline ? "\n" : "") + p_text);
	script_edit->grab_focus();
	_script_changed();
}

// Inserts the picked item, then goes back to the title so the same item can be picked again.
void StudioDialogueEditor::_picker_selected(int p_index, int p_picker) {
	OptionButton *picker = pickers[p_picker];
	const Variant item = p_index > 0 ? picker->get_item_metadata(p_index) : Variant();
	if (item.get_type() == Variant::DICTIONARY) {
		const Dictionary snippet = item;
		_insert_snippet(snippet["text"], snippet["line_start"]);
	}
	picker->select(0);
}

// ---------------------------------------------------------------------------
// Preview. It runs the script in the editor: @if / @set use flags.json defaults, and
// [WAITn] counts frames at 60 fps. Sounds and camera effects are only listed, not played.

void StudioDialogueEditor::_log(const String &p_text) {
	preview_log.push_back(p_text);
	if (preview_log.size() > MAX_LOG_LINES) {
		preview_log.remove_at(0);
	}
	preview_log_label->set_text(String("\n").join(preview_log));
}

void StudioDialogueEditor::_clear_preview() {
	type_timer->stop();
	voice_player->stop();
	typing = false;
	awaiting_choice = false;
	auto_advance = false;
	auto_wait_ticks = 0;
	section_mode = false;
	section_title = String();
	run_lines.clear();
	run_pc = 0;
	run_character = Dictionary();
	pending_choices = Array();
	for (int i = choice_box->get_child_count() - 1; i >= 0; i--) {
		Node *child = choice_box->get_child(i);
		choice_box->remove_child(child);
		child->queue_free();
	}
	portrait_rect->set_texture(Ref<Texture2D>());
	speaker_label->set_text(String());
	_set_thought_style(false);
	text_label->set_text(TTR("Press Play / Restart to preview the script."));
	text_label->set_visible_characters(-1);
	next_button->set_disabled(true);
	preview_log.clear();
	preview_log_label->set_text(String());
}

void StudioDialogueEditor::_play_pressed() {
	_play_from(0, false);
}

// Plays from line 0, or from the line after a section header when p_section is true.
void StudioDialogueEditor::_play_from(int p_line, bool p_section) {
	if (!dialogue_open) {
		return;
	}
	_load_project_data(); // Pick up character and flag edits.
	_clear_preview();
	run_lines = script_edit->get_text().split("\n");
	run_flags = flag_defaults.duplicate();
	next_button->set_disabled(false);
	if (p_section && p_line >= 0 && p_line < run_lines.size()) {
		section_mode = true;
		section_title = run_lines[p_line].strip_edges().substr(2).strip_edges();
		run_pc = p_line + 1;
		_log(vformat(TTR("Playing section: %s (flags start at their flags.json values)."), section_title));
	} else {
		run_pc = 0;
		_log(TTR("Playing from the top."));
	}
	_run_until_pause();
}

void StudioDialogueEditor::_end_preview(const String &p_message) {
	type_timer->stop();
	voice_player->stop();
	typing = false;
	auto_wait_ticks = 0;
	speaker_label->set_text(String());
	_set_thought_style(false);
	text_label->set_text("(" + p_message + ")");
	text_label->set_visible_characters(-1);
	next_button->set_disabled(true);
	_log(p_message);
}

void StudioDialogueEditor::_next_pressed() {
	if (awaiting_choice) {
		_log(TTR("Pick one of the choices to continue."));
	} else if (typing) {
		if (unskippable) {
			_log(TTR("This line is [UNSKIPPABLE], so it can't be skipped."));
		} else {
			_finish_line();
		}
	} else {
		auto_wait_ticks = 0; // Next skips the rest of an [AUTO] countdown.
		_run_until_pause();
	}
}

void StudioDialogueEditor::_run_until_pause() {
	while (run_pc < run_lines.size()) {
		const int line_number = run_pc + 1;
		const String line = run_lines[run_pc].strip_edges();
		run_pc++;

		if (line.is_empty() || line.begins_with("#")) {
			continue; // Notes never reach the game.
		}
		if (_is_section_header(line)) {
			// Author-only, like notes. When playing one section, the next header ends it.
			if (section_mode) {
				_end_preview(vformat(TTR("End of section: %s"), section_title));
				return;
			}
			_log(vformat(TTR("Section: %s"), line.substr(2).strip_edges()));
			continue;
		}
		if (line.begins_with("@set ")) {
			String flag;
			bool value = false;
			if (_parse_flag_assignment(line.substr(5), "=", flag, value)) {
				if (!flag_defaults.has(flag)) {
					_log(vformat(TTR("Line %d: flag \"%s\" isn't in flags.json."), line_number, flag));
				}
				run_flags[flag] = value;
				_log(vformat(TTR("Line %d: @set %s = %s"), line_number, flag, value ? "true" : "false"));
			} else {
				_log(vformat(TTR("Line %d: can't read \"%s\". Use @set <flag> = true|false."), line_number, line));
			}
			continue;
		}
		if (line.begins_with("@if ")) {
			String flag;
			bool value = false;
			if (!_parse_flag_assignment(line.substr(4), "==", flag, value)) {
				_log(vformat(TTR("Line %d: can't read \"%s\". Use @if <flag> == true|false."), line_number, line));
				continue;
			}
			if (!run_flags.has(flag)) {
				_log(vformat(TTR("Line %d: flag \"%s\" isn't in flags.json, so it counts as false."), line_number, flag));
			}
			if (bool(run_flags.get(flag, false)) != value) {
				_skip_to_endif();
			}
			continue;
		}
		if (line == "@endif") {
			continue;
		}
		if (line.begins_with("@choice")) {
			run_pc--;
			_show_choices();
			return;
		}
		if (line.begins_with("@")) {
			_log(vformat(TTR("Line %d: unknown command \"%s\"."), line_number, line));
			continue;
		}
		run_line_number = line_number;
		_start_line(line);
		return;
	}

	_end_preview(section_mode ? vformat(TTR("End of section: %s"), section_title) : TTR("End of script."));
}

void StudioDialogueEditor::_skip_to_endif() {
	int depth = 1;
	while (run_pc < run_lines.size()) {
		const String line = run_lines[run_pc].strip_edges();
		if (section_mode && _is_section_header(line)) {
			return; // Leave the header for _run_until_pause(), which ends the section.
		}
		run_pc++;
		if (line.begins_with("@if ")) {
			depth++;
		} else if (line == "@endif" && --depth == 0) {
			return;
		}
	}
	_log(TTR("An @if has no matching @endif."));
}

void StudioDialogueEditor::_show_choices() {
	pending_choices = Array();
	while (run_pc < run_lines.size()) {
		const String line = run_lines[run_pc].strip_edges();
		if (!line.begins_with("@choice")) {
			break;
		}
		Dictionary choice;
		if (_parse_choice(line, choice)) {
			pending_choices.push_back(choice);
		} else {
			_log(vformat(TTR("Line %d: can't read \"%s\". Use @choice \"Label\" -> set <flag> = true|false."), run_pc + 1, line));
		}
		run_pc++;
	}
	if (pending_choices.is_empty()) {
		_run_until_pause();
		return;
	}
	for (int i = 0; i < pending_choices.size(); i++) {
		Button *button = memnew(Button);
		button->set_text(Dictionary(pending_choices[i])["label"]);
		button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_choice_pressed).bind(i));
		choice_box->add_child(button);
	}
	awaiting_choice = true;
}

void StudioDialogueEditor::_choice_pressed(int p_index) {
	if (!awaiting_choice || p_index < 0 || p_index >= pending_choices.size()) {
		return;
	}
	const Dictionary choice = pending_choices[p_index];
	const String flag = choice["flag"];
	if (!flag.is_empty()) {
		run_flags[flag] = choice["value"];
		_log(vformat(TTR("Choice \"%s\": %s = %s"), String(choice["label"]), flag, bool(choice["value"]) ? "true" : "false"));
	} else {
		_log(vformat(TTR("Choice \"%s\""), String(choice["label"])));
	}
	for (int i = choice_box->get_child_count() - 1; i >= 0; i--) {
		Node *child = choice_box->get_child(i);
		choice_box->remove_child(child);
		child->queue_free();
	}
	awaiting_choice = false;
	_run_until_pause();
}

void StudioDialogueEditor::_start_line(const String &p_line) {
	String speaker;
	String expression;
	String text;
	_split_dialogue_line(p_line, speaker, expression, text);

	run_character = _find_character(speaker);
	if (!speaker.is_empty() && run_character.is_empty()) {
		_log(vformat(TTR("Line %d: \"%s\" isn't in characters.json."), run_line_number, speaker));
	}
	const String display_name = _get_string(run_character, "display_name");
	speaker_label->set_text(display_name.is_empty() ? speaker : display_name);

	// Split the text into what's shown and the tags applied along the way.
	line_text = String();
	line_events.clear();
	for (int i = 0; i < text.length(); i++) {
		// :VoiceTag: (an identifier between colons). Text like 10:30 stays as text.
		if (text[i] == ':') {
			const int end = text.find(":", i + 1);
			const String tag = end > i + 1 ? text.substr(i + 1, end - i - 1) : String();
			if (tag.is_valid_ascii_identifier()) {
				TextEvent voice;
				voice.at = line_text.length();
				voice.type = EVENT_VOICE;
				voice.value = tag;
				line_events.push_back(voice);
				i = end;
				continue;
			}
		}
		const int close = text[i] == '[' ? text.find("]", i + 1) : -1;
		if (close < 0) {
			line_text += String::chr(text[i]);
			continue;
		}
		const String tag = text.substr(i + 1, close - i - 1).strip_edges();
		const String upper = tag.to_upper();
		TextEvent event;
		event.at = line_text.length();
		if (upper.begins_with("WAIT") && upper.substr(4).is_valid_int()) {
			event.type = EVENT_WAIT;
			event.value = upper.substr(4);
		} else if (upper.begins_with("TEXT_SPEED") && upper.substr(10).is_valid_int()) {
			event.type = EVENT_SPEED;
			event.value = upper.substr(10);
		} else if (upper == "UNSKIPPABLE") {
			event.type = EVENT_UNSKIPPABLE;
		} else if (upper == "AUTO") {
			event.type = EVENT_AUTO;
		} else if (upper == "THOUGHT") {
			event.type = EVENT_THOUGHT;
		} else if (upper.begins_with("MUSIC:")) {
			event.type = EVENT_MUSIC;
			event.value = tag.substr(6).strip_edges();
		} else if (upper == "FADE_OUT") {
			event.type = EVENT_FADE_OUT;
		} else if (upper == "FADE_IN") {
			event.type = EVENT_FADE_IN;
		} else if (upper.begins_with("SFX:")) {
			event.type = EVENT_SFX;
			event.value = tag.substr(4).strip_edges();
		} else if (upper.begins_with("CAMERA:")) {
			event.type = EVENT_CAMERA;
			event.value = tag.substr(7).strip_edges();
		} else {
			event.type = EVENT_EXPRESSION;
			event.value = tag;
		}
		line_events.push_back(event);
		i = close;
	}

	// First face. A face tag at character 0 ("Sora: [Confused]Wait...") replaces the default face,
	// so neutral never flashes. That tag and everything else at character 0 is applied below.
	bool leading_expression = false;
	for (const TextEvent &event : line_events) {
		if (event.at > 0) {
			break;
		}
		leading_expression = leading_expression || event.type == EVENT_EXPRESSION;
	}
	if (run_character.is_empty()) {
		portrait_rect->set_texture(Ref<Texture2D>());
	} else if (!leading_expression || !expression.is_empty()) {
		_show_portrait(run_character, expression);
	}

	// [THOUGHT] anywhere in the line styles the whole line as inner monologue.
	bool thought = false;
	for (const TextEvent &event : line_events) {
		thought = thought || event.type == EVENT_THOUGHT;
	}
	_set_thought_style(thought);

	next_event = 0;
	revealed = 0;
	ticks_per_char = SPEED_FRAMES[DEFAULT_SPEED - 1];
	chars_per_tick = SPEED_CHARS[DEFAULT_SPEED - 1];
	tick_counter = 0;
	wait_ticks = 0;
	unskippable = false;
	auto_advance = false;
	auto_wait_ticks = 0;
	typing = true;
	text_label->set_text(line_text);
	text_label->set_visible_characters(0);
	_apply_due_events(); // Tags at character 0 (face, voice, speed, wait) apply before the first frame.
	type_timer->start();
}

void StudioDialogueEditor::_apply_event(const TextEvent &p_event) {
	switch (p_event.type) {
		case EVENT_WAIT:
			wait_ticks = MAX(0, p_event.value.to_int());
			break;
		case EVENT_SPEED: {
			// 1 crawls (8 frames per character), 3 is normal (2), 5 bursts (2 characters per frame).
			const int level = CLAMP(p_event.value.to_int(), 1, 5);
			ticks_per_char = SPEED_FRAMES[level - 1];
			chars_per_tick = SPEED_CHARS[level - 1];
			tick_counter = 0; // Start the new pace on the next character.
		} break;
		case EVENT_UNSKIPPABLE:
			unskippable = true;
			break;
		case EVENT_EXPRESSION:
			if (run_character.is_empty()) {
				_log(vformat(TTR("Line %d: [%s] has no known speaker to apply to."), run_line_number, p_event.value));
			} else {
				_show_portrait(run_character, p_event.value);
			}
			break;
		case EVENT_SFX:
			_log(vformat(TTR("Line %d: SFX %s (not played in the preview)"), run_line_number, p_event.value));
			break;
		case EVENT_CAMERA:
			_log(vformat(TTR("Line %d: camera %s (not shown in the preview)"), run_line_number, p_event.value));
			break;
		case EVENT_AUTO:
			auto_advance = true;
			break;
		case EVENT_THOUGHT:
			break; // Styled for the whole line in _start_line().
		case EVENT_MUSIC:
			_log(vformat(TTR("Line %d: music %s (not played in the preview)"), run_line_number, p_event.value));
			break;
		case EVENT_FADE_OUT:
			_log(vformat(TTR("Line %d: fade out (not shown in the preview)"), run_line_number));
			break;
		case EVENT_FADE_IN:
			_log(vformat(TTR("Line %d: fade in (not shown in the preview)"), run_line_number));
			break;
		case EVENT_VOICE:
			_play_voice(p_event.value);
			break;
	}
}

// Applies every tag at or before the current character. Returns true if a [WAITn] started.
bool StudioDialogueEditor::_apply_due_events() {
	while (next_event < line_events.size() && line_events[next_event].at <= revealed) {
		const TextEvent event = line_events[next_event];
		next_event++;
		_apply_event(event);
		if (event.type == EVENT_WAIT && wait_ticks > 0) {
			return true;
		}
	}
	return false;
}

void StudioDialogueEditor::_set_thought_style(bool p_thought) {
	text_label->remove_theme_font_override(SceneStringName(font));
	if (!p_thought) {
		text_label->add_theme_color_override(SceneStringName(font_color), Color(1, 1, 1));
		return;
	}
	if (thought_font.is_null()) {
		thought_font.instantiate();
		thought_font->set_variation_transform(Transform2D(1.0, 0.2, 0.0, 1.0, 0.0, 0.0)); // Slant, like italics.
	}
	thought_font->set_base_font(text_label->get_theme_font(SceneStringName(font)));
	text_label->add_theme_font_override(SceneStringName(font), thought_font);
	text_label->add_theme_color_override(SceneStringName(font_color), Color(0.75, 0.8, 0.95, 0.75));
}

void StudioDialogueEditor::_finish_line() {
	// Skipping applies the remaining tags at once, except pauses and voice snippets (so clips don't pile up).
	for (; next_event < line_events.size(); next_event++) {
		const TextEventType type = line_events[next_event].type;
		if (type != EVENT_WAIT && type != EVENT_VOICE) {
			_apply_event(line_events[next_event]);
		}
	}
	revealed = line_text.length();
	text_label->set_visible_characters(-1);
	typing = false;
	if (auto_advance) {
		auto_wait_ticks = AUTO_DELAY_FRAMES; // _type_tick() counts down, then moves on.
		type_timer->start();
	} else {
		type_timer->stop();
	}
}

void StudioDialogueEditor::_type_tick() {
	if (!typing) {
		if (auto_wait_ticks > 0) {
			auto_wait_ticks--;
			if (auto_wait_ticks == 0) {
				_run_until_pause(); // [AUTO]
			}
		} else {
			type_timer->stop();
		}
		return;
	}
	if (wait_ticks > 0) {
		wait_ticks--;
		return;
	}
	if (_apply_due_events()) {
		return; // A [WAITn] just started.
	}
	if (revealed >= line_text.length()) {
		_finish_line();
		return;
	}
	tick_counter++;
	if (tick_counter < ticks_per_char) {
		return;
	}
	tick_counter = 0;
	// Check tags after every character, so a speed change or wait inside a 2-character burst lands exactly.
	for (int i = 0; i < chars_per_tick && revealed < line_text.length(); i++) {
		revealed++;
		if (_apply_due_events()) {
			break;
		}
	}
	text_label->set_visible_characters(revealed);
}

// Plays :VoiceTag: from the speaker's "voices" map (case-insensitive), replacing any clip still playing.
void StudioDialogueEditor::_play_voice(const String &p_tag) {
	if (run_character.is_empty()) {
		_log(vformat(TTR("Line %d: :%s: has no known speaker to play for."), run_line_number, p_tag));
		return;
	}
	const String name = _get_string(run_character, "display_name").is_empty() ? _get_string(run_character, "id") : _get_string(run_character, "display_name");
	const Variant voices_value = run_character.get("voices", Dictionary());
	const Dictionary voices = voices_value.get_type() == Variant::DICTIONARY ? Dictionary(voices_value) : Dictionary();
	String path;
	const Array tags = voices.keys();
	for (int i = 0; i < tags.size(); i++) {
		if (String(tags[i]).to_lower() == p_tag.to_lower()) {
			path = _get_string(voices, tags[i]);
		}
	}
	if (path.is_empty()) {
		_log(vformat(TTR("Line %d: %s has no \"%s\" voice in characters.json."), run_line_number, name, p_tag));
		return;
	}
	Ref<AudioStream> stream;
	if (ResourceLoader::exists(path, "AudioStream")) {
		stream = ResourceLoader::load(path, "AudioStream");
	}
	if (stream.is_null()) {
		_log(vformat(TTR("Line %d: can't load the voice clip %s."), run_line_number, path));
		return;
	}
	voice_player->stop();
	voice_player->set_stream(stream);
	voice_player->play();
	_log(vformat(TTR("Line %d: voice %s (%s)"), run_line_number, p_tag, path.get_file()));
}

void StudioDialogueEditor::_show_portrait(const Dictionary &p_character, const String &p_expression) {
	const String sheet = _get_string(p_character, "portrait_sheet");
	// Assigned in an if, not a ?: expression: Ref<Resource> and Ref<Texture2D> have no common type (MSVC C2445).
	Ref<Texture2D> texture;
	if (!sheet.is_empty() && ResourceLoader::exists(sheet, "Texture2D")) {
		texture = ResourceLoader::load(sheet, "Texture2D");
	}
	if (texture.is_null()) {
		portrait_rect->set_texture(Ref<Texture2D>());
		if (!sheet.is_empty()) {
			_log(vformat(TTR("Line %d: can't load the portrait sheet %s."), run_line_number, sheet));
		}
		return;
	}

	// Expression names match case-insensitively. No expression means "neutral", or slot 0.
	const Variant expressions_value = p_character.get("expressions", Dictionary());
	const Dictionary expressions = expressions_value.get_type() == Variant::DICTIONARY ? Dictionary(expressions_value) : Dictionary();
	const String wanted = p_expression.is_empty() ? String("neutral") : p_expression.to_lower();
	int slot = -1;
	const Array names = expressions.keys();
	for (int i = 0; i < names.size(); i++) {
		if (String(names[i]).to_lower() == wanted) {
			slot = expressions[names[i]];
		}
	}
	if (slot < 0) {
		if (!p_expression.is_empty()) {
			_log(vformat(TTR("Line %d: %s has no \"%s\" expression."), run_line_number, _get_string(p_character, "display_name"), p_expression));
			return; // Keep the current face.
		}
		slot = 0;
	}

	const Size2 cell(texture->get_width() / PORTRAIT_COLUMNS, texture->get_height() / PORTRAIT_ROWS);
	portrait_atlas->set_atlas(texture);
	portrait_atlas->set_region(Rect2(Vector2(slot % PORTRAIT_COLUMNS, slot / PORTRAIT_COLUMNS) * cell, cell));
	portrait_rect->set_texture(portrait_atlas);
}

// ---------------------------------------------------------------------------

void StudioDialogueEditor::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED) {
		if (!is_visible_in_tree()) {
			type_timer->stop();
			voice_player->stop();
			return;
		}
		_load_project_data();
		_refresh_dialogue_list();
		if (dialogue_open && !dirty && !loaded_path.is_empty() && FileAccess::exists(loaded_path)) {
			_open_dialogue_file(loaded_path); // Pick up edits made outside Studio. Unsaved edits are kept.
		}
	}
}

void StudioDialogueEditor::set_installment_id(const String &p_installment_id) {
	if (installment_id == p_installment_id) {
		return;
	}
	installment_id = p_installment_id;
	if (is_visible_in_tree()) {
		_refresh_dialogue_list(); // For example, right after "Initialize Installment" creates res://dialogue.
	}
}

void StudioDialogueEditor::open_or_prepare(const String &p_dialogue_id, const String &p_scene_id) {
	const String path = String(DIALOGUE_DIR).path_join(p_dialogue_id + ".json");
	if (path == loaded_path && dialogue_open) {
		return; // Already open.
	}
	if (dirty) {
		pending_action = PENDING_PREPARE;
		pending_prepare_id = p_dialogue_id;
		pending_prepare_scene_id = p_scene_id;
		discard_dialog->popup_centered();
		return;
	}
	_open_or_prepare_now(p_dialogue_id, p_scene_id);
}

StudioDialogueEditor::StudioDialogueEditor() {
	// Left column: dialogue browser and notes.
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(220, 0) * EDSCALE);
	add_child(left);

	Label *list_heading = memnew(Label);
	list_heading->set_text(TTRC("Dialogue"));
	left->add_child(list_heading);

	dialogue_list = memnew(ItemList);
	dialogue_list->set_v_size_flags(SIZE_EXPAND_FILL);
	dialogue_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioDialogueEditor::_dialogue_list_selected));
	left->add_child(dialogue_list);

	new_button = memnew(Button);
	new_button->set_text(TTRC("+ New Dialogue"));
	new_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_new_pressed));
	left->add_child(new_button);

	save_button = memnew(Button);
	save_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_save_dialogue));
	left->add_child(save_button);

	HBoxContainer *text_buttons = memnew(HBoxContainer);
	left->add_child(text_buttons);
	export_button = memnew(Button);
	export_button->set_text(TTRC("Export .txt"));
	export_button->set_h_size_flags(SIZE_EXPAND_FILL);
	export_button->set_tooltip_text(TTRC("Save the script as plain text for proofreading."));
	export_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_export_pressed));
	text_buttons->add_child(export_button);
	import_button = memnew(Button);
	import_button->set_text(TTRC("Import .txt"));
	import_button->set_h_size_flags(SIZE_EXPAND_FILL);
	import_button->set_tooltip_text(TTRC("Replace the script with a proofread text file. Nothing is saved until you press Save Dialogue."));
	import_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_import_pressed));
	text_buttons->add_child(import_button);

	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	left->add_child(memnew(HSeparator));
	Label *notes_heading = memnew(Label);
	notes_heading->set_text(TTRC("Notes in Script"));
	left->add_child(notes_heading);
	notes_list = memnew(ItemList);
	notes_list->set_custom_minimum_size(Size2(0, 120) * EDSCALE);
	notes_list->set_tooltip_text(TTRC("Click a note to jump to its line."));
	notes_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioDialogueEditor::_note_selected));
	left->add_child(notes_list);

	// Center column: dialogue info, tag bar and script editor.
	VBoxContainer *center = memnew(VBoxContainer);
	center->set_h_size_flags(SIZE_EXPAND_FILL);
	center->set_stretch_ratio(2);
	add_child(center);
	editor_column = center;

	GridContainer *info = memnew(GridContainer);
	info->set_columns(4);
	center->add_child(info);
	const auto add_info = [&](const String &p_label, Control *p_field) {
		Label *label = memnew(Label);
		label->set_text(p_label);
		info->add_child(label);
		p_field->set_h_size_flags(SIZE_EXPAND_FILL);
		info->add_child(p_field);
	};
	id_edit = memnew(LineEdit);
	id_edit->set_placeholder("rm_ch01_dlg_dorm_wake");
	id_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDialogueEditor::_info_text_changed));
	add_info(TTRC("Dialogue ID"), id_edit);
	title_edit = memnew(LineEdit);
	title_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDialogueEditor::_info_text_changed));
	add_info(TTRC("Title"), title_edit);
	scene_id_edit = memnew(LineEdit);
	scene_id_edit->set_placeholder("rm_ch01_scene_dorm_room");
	scene_id_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDialogueEditor::_info_text_changed));
	add_info(TTRC("Scene ID"), scene_id_edit);
	lock_movement_check = memnew(CheckBox);
	lock_movement_check->set_text(TTRC("Player can't move during this dialogue"));
	lock_movement_check->connect(SceneStringName(toggled), callable_mp(this, &StudioDialogueEditor::_lock_movement_toggled));
	add_info(TTRC("Lock Movement"), lock_movement_check);

	HBoxContainer *notes_row = memnew(HBoxContainer);
	center->add_child(notes_row);
	Label *notes_label = memnew(Label);
	notes_label->set_text(TTRC("Dialogue Notes"));
	notes_row->add_child(notes_label);
	notes_edit = memnew(LineEdit);
	notes_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	notes_edit->set_placeholder(TTRC("Author notes for this dialogue (never exported to the game)"));
	notes_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDialogueEditor::_info_text_changed));
	notes_row->add_child(notes_edit);

	// Tag bar: seven categorized dropdowns. Wraps on narrow screens.
	HFlowContainer *tag_bar = memnew(HFlowContainer);
	center->add_child(tag_bar);
	for (int p = 0; p < PICKER_MAX; p++) {
		pickers[p] = memnew(OptionButton);
		pickers[p]->set_tooltip_text(PICKER_TOOLTIPS[p]);
		pickers[p]->connect(SceneStringName(item_selected), callable_mp(this, &StudioDialogueEditor::_picker_selected).bind(p));
		tag_bar->add_child(pickers[p]);
	}

	script_edit = memnew(TextEdit);
	script_edit->set_v_size_flags(SIZE_EXPAND_FILL);
	script_edit->set_placeholder(TTRC("Nova [Happy]: Good morning![WAIT60] Ready?\n@choice \"Yes\" -> set rm_ch01_ready = true\n# Notes start with #"));
	script_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDialogueEditor::_script_changed));
	center->add_child(script_edit);

	// Right column: live MZ-style dialogue box.
	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(SIZE_EXPAND_FILL);
	add_child(right);

	Label *preview_heading = memnew(Label);
	preview_heading->set_text(TTRC("Preview"));
	right->add_child(preview_heading);

	HBoxContainer *preview_buttons = memnew(HBoxContainer);
	right->add_child(preview_buttons);
	play_button = memnew(Button);
	play_button->set_text(TTRC("Play / Restart"));
	play_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_play_pressed));
	preview_buttons->add_child(play_button);
	next_button = memnew(Button);
	next_button->set_text(TTRC("Next / Advance"));
	next_button->set_tooltip_text(TTRC("Shows the rest of the line, or moves to the next one."));
	next_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_next_pressed));
	preview_buttons->add_child(next_button);

	Ref<StyleBoxFlat> box_style;
	box_style.instantiate();
	box_style->set_bg_color(Color(0.05, 0.05, 0.12, 0.92));
	box_style->set_border_color(Color(0.85, 0.85, 0.95));
	box_style->set_border_width_all(2 * EDSCALE);
	box_style->set_corner_radius_all(6 * EDSCALE);
	box_style->set_content_margin_all(12 * EDSCALE);
	PanelContainer *dialogue_box = memnew(PanelContainer);
	dialogue_box->add_theme_style_override(SceneStringName(panel), box_style);
	right->add_child(dialogue_box);

	HBoxContainer *box_row = memnew(HBoxContainer);
	dialogue_box->add_child(box_row);
	portrait_atlas.instantiate();
	portrait_rect = memnew(TextureRect);
	portrait_rect->set_custom_minimum_size(Size2(PORTRAIT_CELL, PORTRAIT_CELL) * EDSCALE);
	portrait_rect->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	portrait_rect->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	box_row->add_child(portrait_rect);

	VBoxContainer *box_text = memnew(VBoxContainer);
	box_text->set_h_size_flags(SIZE_EXPAND_FILL);
	box_row->add_child(box_text);
	speaker_label = memnew(Label);
	speaker_label->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.85, 0.4));
	box_text->add_child(speaker_label);
	text_label = memnew(Label);
	text_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	text_label->set_custom_minimum_size(Size2(0, 96) * EDSCALE);
	text_label->set_vertical_alignment(VERTICAL_ALIGNMENT_TOP);
	text_label->add_theme_color_override(SceneStringName(font_color), Color(1, 1, 1));
	box_text->add_child(text_label);

	choice_box = memnew(VBoxContainer);
	right->add_child(choice_box);

	Label *sections_heading = memnew(Label);
	sections_heading->set_text(TTRC("Sections"));
	right->add_child(sections_heading);
	sections_list = memnew(ItemList);
	sections_list->set_custom_minimum_size(Size2(0, 90) * EDSCALE);
	sections_list->set_tooltip_text(TTRC("Click a section to jump to it and play it, up to the next \"@ \" header."));
	sections_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioDialogueEditor::_section_selected));
	right->add_child(sections_list);

	right->add_child(memnew(HSeparator));
	Label *log_heading = memnew(Label);
	log_heading->set_text(TTRC("Preview Log"));
	right->add_child(log_heading);
	preview_log_label = memnew(Label);
	preview_log_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	preview_log_label->set_v_size_flags(SIZE_EXPAND_FILL);
	preview_log_label->set_vertical_alignment(VERTICAL_ALIGNMENT_TOP);
	right->add_child(preview_log_label);

	type_timer = memnew(Timer);
	type_timer->set_wait_time(1.0 / PREVIEW_FPS);
	type_timer->connect("timeout", callable_mp(this, &StudioDialogueEditor::_type_tick));
	add_child(type_timer);

	voice_player = memnew(AudioStreamPlayer);
	add_child(voice_player);

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_access(FileDialog::ACCESS_FILESYSTEM); // Proofreading copies can live outside the project.
	file_dialog->add_filter("*.txt", TTRC("Text Files"));
	file_dialog->connect("file_selected", callable_mp(this, &StudioDialogueEditor::_file_selected));
	add_child(file_dialog);

	discard_dialog = memnew(ConfirmationDialog);
	discard_dialog->set_title(TTRC("Unsaved Dialogue"));
	discard_dialog->set_text(TTRC("This dialogue has unsaved changes. Discard them?"));
	discard_dialog->set_ok_button_text(TTRC("Discard"));
	discard_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioDialogueEditor::_discard_confirmed));
	add_child(discard_dialog);

	_set_dirty(false);
	_rebuild_pickers();
	_fill_fields();
}
