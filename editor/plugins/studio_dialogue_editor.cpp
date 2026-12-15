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
#include "editor/plugins/studio_dialogue_boxes.h"
#include "editor/plugins/studio_rm_glossy_screen.h" // rm-studio only.
#include "editor/plugins/studio_ui_fx.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/plugins/studio_folder_tree.h"
#include "editor/plugins/studio_dock_window.h"
#include "editor/themes/editor_scale.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_stream.h"

static constexpr const char *DIALOGUE_DIR = "res://dialogue";
static constexpr const char *EVENTS_DIR = "res://events";
static constexpr const char *CHARACTERS_PATH = "res://data/characters.json";
static constexpr const char *FLAGS_PATH = "res://data/flags.json";
static constexpr int DIALOGUE_SCHEMA_VERSION = 1;
static constexpr int PREVIEW_FPS = 60; // [WAITn] counts frames at this rate.
static constexpr int DEFAULT_PORTRAIT_COLUMNS = 4; // MZ face sheet: 2 rows x 4 columns, unless the character sets its own.
static constexpr int DEFAULT_PORTRAIT_ROWS = 2;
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

// Dialogue Commands entries: menu text, inserted text, and whether it goes on its own line.
struct DialogueSnippet {
	const char *label;
	const char *text;
	bool line_start;
};

// Dialogue Commands popup categories, in display order.
enum CommandCategory {
	CATEGORY_SPEAKER,
	CATEGORY_EXPRESSION,
	CATEGORY_VOICE,
	CATEGORY_TIMING,
	CATEGORY_STRUCTURE,
	CATEGORY_FLAG,
	CATEGORY_BOX, // `& <BOX_ID>` lines (the Database's Dialogue Boxes).
	CATEGORY_MAX,
};

static constexpr const char *CATEGORY_TITLES[] = { TTRC("Speaker"), TTRC("Expression"), TTRC("Voice"), TTRC("Timing & Style"), TTRC("Choices & Structure"), TTRC("Switch"), TTRC("Dialogue Box") };

// Always offered under Expression, before the names found in characters.json.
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

// World changes (@set / @if, [SFX], [MUSIC], [CAMERA], fades) belong to events, so they aren't offered here.
// Older scripts that use them still run (see STUDIO_SPEC.md, "Dialogue format decisions").
static const DialogueSnippet STRUCTURE_SNIPPETS[] = {
	{ "@choice \"Option\"", "@choice \"Option\"", true },
	{ "@choice \"Option\" -> set flag_id = true", "@choice \"Option\" -> set flag_id = true", true },
	{ "@ Section Title", "@ Section Title", true },
	{ "# Note: ...", "# Note: ", true },
};

static String _capitalize_first(const String &p_text) {
	return p_text.is_empty() ? p_text : p_text.substr(0, 1).to_upper() + p_text.substr(1);
}

static String _get_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

// Reads a JSON object file. Returns an empty Dictionary if it's missing or not an object.
static Dictionary _read_json_object(const String &p_path) {
	Ref<JSON> json;
	json.instantiate();
	if (!FileAccess::exists(p_path) || json->parse(FileAccess::get_file_as_string(p_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return json->get_data();
}

// Titles match ignoring case and surrounding spaces.
static String _title_key(const String &p_title) {
	return p_title.strip_edges().to_lower();
}

// "# Note: text" or "# text" -> "text".
static String _note_text(const String &p_line) {
	String text = p_line.substr(1).strip_edges();
	if (text.to_lower().begins_with("note:")) {
		text = text.substr(5).strip_edges();
	}
	return text;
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
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioDialogueEditor::set_dirty_callback(const Callable &p_callback) {
	dirty_callback = p_callback;
}

bool StudioDialogueEditor::save_if_dirty(String &r_summary) {
	if (!dirty) {
		return true;
	}
	if (!_save_dialogue()) {
		return false;
	}
	r_summary = status_label->get_text();
	return true;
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
	_rebuild_commands();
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
// Shared lookups.

String StudioDialogueEditor::slugify_title(const String &p_title) {
	const String lower = p_title.strip_edges().to_lower();
	String slug;
	bool pending_underscore = false;
	for (int i = 0; i < lower.length(); i++) {
		const char32_t c = lower[i];
		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
			if (pending_underscore && !slug.is_empty()) {
				slug += "_";
			}
			pending_underscore = false;
			slug += String::chr(c);
		} else {
			pending_underscore = true; // A run of anything else becomes one "_", and none at either end.
		}
	}
	return slug.is_empty() ? String("untitled") : slug;
}

Array StudioDialogueEditor::list_dialogues() {
	Array result;
	if (!DirAccess::dir_exists_absolute(DIALOGUE_DIR)) {
		return result;
	}
	PackedStringArray files = DirAccess::get_files_at(DIALOGUE_DIR);
	files.sort();
	for (const String &file : files) {
		if (file.get_extension().to_lower() != "json") {
			continue;
		}
		// Unreadable files are listed by file name, so the Dialogue tab can report what's wrong with them.
		const String path = String(DIALOGUE_DIR).path_join(file);
		const Dictionary data = _read_json_object(path);
		Dictionary entry;
		const String title = _get_string(data, "title");
		entry["title"] = title.is_empty() ? file.get_basename() : title;
		entry["path"] = path;
		entry["notes"] = data.is_empty() ? TTR("(This file can't be read.)") : _get_string(data, "notes");
		// An older file's own lock_movement (the Dialogue tab's checkbox before it moved to the command).
		const Variant lock = data.get("lock_movement", true);
		entry["lock_movement"] = lock.get_type() == Variant::BOOL ? bool(lock) : true;
		const Variant script = data.get("script", Array());
		entry["script"] = script.get_type() == Variant::ARRAY ? Array(script) : Array();
		entry["folder"] = _get_string(data, "folder");
		entry["created"] = StudioFolders::get_created(data, int64_t(FileAccess::get_modified_time(path)));
		result.push_back(entry);
	}
	return result;
}

String StudioDialogueEditor::find_dialogue_path(const String &p_key) {
	const String key = _title_key(p_key);
	if (key.is_empty()) {
		return String();
	}
	const Array dialogues = list_dialogues();
	for (int i = 0; i < dialogues.size(); i++) {
		const Dictionary entry = dialogues[i];
		if (_title_key(entry["title"]) == key) {
			return entry["path"];
		}
	}
	// Older references (a trigger's dialogue_id) name the file.
	const String legacy = String(DIALOGUE_DIR).path_join(p_key.strip_edges() + ".json");
	return FileAccess::exists(legacy) ? legacy : String();
}

PackedStringArray StudioDialogueEditor::find_events_using(const String &p_title) {
	PackedStringArray result;
	const String key = _title_key(p_title);
	if (key.is_empty() || !DirAccess::dir_exists_absolute(EVENTS_DIR)) {
		return result;
	}
	for (const String &file : DirAccess::get_files_at(EVENTS_DIR)) {
		if (file.get_extension().to_lower() != "json") {
			continue;
		}
		const String path = String(EVENTS_DIR).path_join(file);
		const Variant commands = _read_json_object(path).get("commands", Array());
		if (commands.get_type() != Variant::ARRAY) {
			continue;
		}
		const Array list = commands;
		for (int i = 0; i < list.size(); i++) {
			if (list[i].get_type() == Variant::DICTIONARY && _get_string(list[i], "cmd") == "dialogue" && _title_key(_get_string(list[i], "title")) == key) {
				result.push_back(path);
				break;
			}
		}
	}
	return result;
}

// ---------------------------------------------------------------------------
// Dialogue files.

void StudioDialogueEditor::_refresh_dialogue_list() {
	dialogue_files.clear();
	const bool folder_exists = DirAccess::dir_exists_absolute(DIALOGUE_DIR);
	const Array dialogues = list_dialogues();
	Array entries;
	for (int i = 0; i < dialogues.size(); i++) {
		const Dictionary dialogue_entry = dialogues[i];
		dialogue_files.push_back(dialogue_entry["path"]);
		Dictionary entry;
		entry["label"] = dialogue_entry["title"];
		entry["key"] = dialogue_entry["path"];
		entry["folder"] = dialogue_entry["folder"];
		entry["created"] = dialogue_entry["created"];
		entry["tooltip"] = dialogue_entry["path"];
		entries.push_back(entry);
	}
	dialogue_tree->set_entries(entries);
	new_button->set_disabled(!folder_exists);
	if (!folder_exists) {
		_set_status(TTR("There's no res://dialogue folder yet. Use \"Initialize Installment\" in the bar above."));
	}
	_select_loaded_in_list();
}

void StudioDialogueEditor::_select_loaded_in_list() {
	dialogue_tree->select_index(loaded_path.is_empty() ? -1 : dialogue_files.find(loaded_path));
}

// Moving writes "folder" straight to each file; the open dialogue gets it in memory too, so its other
// unsaved edits stay unsaved and a later save keeps the folder.
static String _write_dialogue_json(const String &p_path, const Dictionary &p_data) {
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

// Copies each dialogue with "<Title> (Copy)" (then "(Copy 2)", ...) as its title, which is its ID, saved
// to the file that title names. An open dialogue's unsaved edits aren't copied.
void StudioDialogueEditor::_duplicate_dialogues(const PackedInt32Array &p_indices) {
	PackedStringArray made;
	PackedStringArray errors;
	bool unsaved = false;
	for (int index : p_indices) {
		if (index < 0 || index >= dialogue_files.size()) {
			continue;
		}
		const String path = dialogue_files[index];
		Dictionary data = _read_json_object(path);
		if (data.is_empty()) {
			errors.push_back(vformat(TTR("%s can't be read, so it wasn't copied."), path));
			continue;
		}
		const String old_title = _get_string(data, "title").is_empty() ? path.get_file().get_basename() : _get_string(data, "title");
		String title = vformat(TTR("%s (Copy)"), old_title);
		for (int n = 2; !find_dialogue_path(title).is_empty() || FileAccess::exists(String(DIALOGUE_DIR).path_join(slugify_title(title) + ".json")); n++) {
			title = vformat(TTR("%s (Copy %d)"), old_title, n);
		}
		data["title"] = title;
		data["created"] = StudioFolders::now();
		const String new_path = String(DIALOGUE_DIR).path_join(slugify_title(title) + ".json");
		const String error = _write_dialogue_json(new_path, data);
		if (error.is_empty()) {
			made.push_back(title);
			unsaved = unsaved || (dirty && path == loaded_path);
		} else {
			errors.push_back(error);
		}
	}
	_refresh_dialogue_list();
	String status = vformat(TTR("Duplicated %d dialogue(s): %s"), made.size(), String(", ").join(made));
	if (unsaved) {
		status += "\n" + TTR("The open dialogue's unsaved edits weren't copied; the copy is its saved file.");
	}
	if (!errors.is_empty()) {
		status += "\n" + String("\n").join(errors);
	}
	_set_status(status);
}

// Deletes each dialogue file (to the system trash when it can). The open dialogue closes if deleted.
void StudioDialogueEditor::_delete_dialogues(const PackedInt32Array &p_indices) {
	PackedStringArray paths;
	for (int index : p_indices) {
		if (index >= 0 && index < dialogue_files.size()) {
			paths.push_back(dialogue_files[index]);
		}
	}
	PackedStringArray deleted;
	PackedStringArray errors;
	int referenced = 0;
	for (const String &path : paths) {
		const String title = _get_string(_read_json_object(path), "title");
		const String error = StudioAreas::remove(path);
		if (error.is_empty()) {
			deleted.push_back(path);
			referenced += title.is_empty() ? 0 : find_events_using(title).size();
		} else {
			errors.push_back(error);
		}
	}
	if (dialogue_open && !loaded_path.is_empty() && deleted.has(loaded_path)) {
		dialogue = Dictionary();
		loaded_path = String();
		loaded_title = String();
		dialogue_open = false;
		_set_dirty(false);
		_fill_fields();
	}
	_refresh_dialogue_list();
	String status = vformat(TTR("Deleted %d dialogue(s)."), deleted.size());
	if (referenced > 0) {
		status += "\n" + vformat(TTR("%d event command(s) still name a deleted title. Update them in the Events tab."), referenced);
	}
	if (!errors.is_empty()) {
		status += "\n" + String("\n").join(errors);
	}
	_set_status(status);
}

void StudioDialogueEditor::_move_dialogues(const PackedInt32Array &p_indices, const String &p_folder) {
	PackedStringArray errors;
	int moved = 0;
	for (int index : p_indices) {
		if (index < 0 || index >= dialogue_files.size()) {
			continue;
		}
		const String path = dialogue_files[index];
		if (dialogue_open && path == loaded_path) {
			if (p_folder.is_empty()) {
				dialogue.erase("folder");
			} else {
				dialogue["folder"] = p_folder;
			}
		}
		const String error = StudioFolders::set_file_folder(path, p_folder);
		if (error.is_empty()) {
			moved++;
		} else {
			errors.push_back(error);
		}
	}
	_refresh_dialogue_list();
	String status = p_folder.is_empty() ? vformat(TTR("Moved %d dialogue(s) out of their folder."), moved) : vformat(TTR("Moved %d dialogue(s) to %s."), moved, p_folder);
	if (!errors.is_empty()) {
		status += "\n" + String("\n").join(errors);
	}
	_set_status(status);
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

	// Rebuilt in spec key order, then any unknown keys. An older file's "id" and "scene_id" are left
	// out, so they disappear on the next save (see STUDIO_SPEC.md, "Dialogue format decisions").
	const Dictionary loaded = json->get_data();
	const String file_title = _get_string(loaded, "title");
	dialogue = Dictionary();
	dialogue["schema_version"] = loaded.get("schema_version", DIALOGUE_SCHEMA_VERSION);
	dialogue["title"] = file_title.is_empty() ? p_path.get_file().get_basename() : file_title;
	dialogue["notes"] = _get_string(loaded, "notes");
	dialogue["script"] = loaded.get("script", Array());
	const Array keys = loaded.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String key = keys[i];
		if (!dialogue.has(key) && key != "id" && key != "scene_id") {
			dialogue[key] = loaded[key];
		}
	}

	loaded_path = p_path;
	loaded_title = dialogue["title"];
	dialogue_open = true;
	_fill_fields();
	_set_dirty(false);
	_select_loaded_in_list();
	String status = vformat(TTR("Opened %s."), p_path);
	if (file_title.is_empty()) {
		status += "\n" + TTR("It had no title, so its file name is used. Saving keeps it.");
	} else if (p_path.get_file().get_basename() != slugify_title(file_title)) {
		status += "\n" + vformat(TTR("Saving moves it to res://dialogue/%s.json, named after its title."), slugify_title(file_title));
	}
	_set_status(status);
}

void StudioDialogueEditor::_create_dialogue(const String &p_title) {
	Array script;
	script.push_back("# Note: " + TTR("Lines starting with # are notes. They never reach the game."));
	script.push_back("");

	// Key order here is the order written to the file (see STUDIO_SPEC.md, "Dialogue format decisions").
	dialogue = Dictionary();
	dialogue["schema_version"] = DIALOGUE_SCHEMA_VERSION;
	dialogue["title"] = p_title;
	dialogue["notes"] = "";
	dialogue["script"] = script;
	dialogue["created"] = StudioFolders::now(); // For the Most Recent sort.

	loaded_path = String();
	loaded_title = String();
	dialogue_open = true;
	_fill_fields();
	_set_dirty(true);
	_select_loaded_in_list();
	_set_status(vformat(TTR("New dialogue \"%s\". It's saved to res://dialogue/%s.json when you press Save All (Ctrl+S)."), p_title, slugify_title(p_title)));
}

String StudioDialogueEditor::_next_free_title() const {
	for (int n = 1;; n++) {
		const String title = n == 1 ? TTR("New Dialogue") : vformat(TTR("New Dialogue %d"), n);
		if (find_dialogue_path(title).is_empty() && !FileAccess::exists(String(DIALOGUE_DIR).path_join(slugify_title(title) + ".json"))) {
			return title;
		}
	}
}

void StudioDialogueEditor::_open_or_prepare_now(const String &p_key) {
	const String path = find_dialogue_path(p_key);
	if (!path.is_empty()) {
		_open_dialogue_file(path);
	} else {
		_create_dialogue(p_key.strip_edges());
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
	_create_dialogue(_next_free_title());
}

void StudioDialogueEditor::_discard_confirmed() {
	const PendingAction action = pending_action;
	pending_action = PENDING_NONE;
	_set_dirty(false);
	if (action == PENDING_OPEN && pending_index >= 0 && pending_index < dialogue_files.size()) {
		_open_dialogue_file(dialogue_files[pending_index]);
	} else if (action == PENDING_NEW) {
		_create_dialogue(_next_free_title());
	} else if (action == PENDING_PREPARE) {
		_open_or_prepare_now(pending_prepare_key);
	}
}

bool StudioDialogueEditor::_save_dialogue() {
	if (!dialogue_open) {
		return false;
	}
	const String title = String(dialogue["title"]).strip_edges();
	if (title.is_empty()) {
		EditorNode::get_singleton()->show_warning(TTR("Give the dialogue a Title. The Title is how events find it."), TTR("Dialogue Not Saved"));
		return false;
	}
	// The Title is the ID: no other dialogue may use it (ignoring case), or a title with the same file name.
	const String path = String(DIALOGUE_DIR).path_join(slugify_title(title) + ".json");
	const Array others = list_dialogues();
	for (int i = 0; i < others.size(); i++) {
		const Dictionary other = others[i];
		const String other_path = other["path"];
		if (other_path == loaded_path) {
			continue;
		}
		if (_title_key(other["title"]) == _title_key(title)) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("%s already has the title \"%s\". Titles must be unique."), other_path, String(other["title"])), TTR("Dialogue Not Saved"));
			return false;
		}
		if (other_path == path) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("\"%s\" would be saved as %s, which \"%s\" already uses. Change the title."), title, path, String(other["title"])), TTR("Dialogue Not Saved"));
			return false;
		}
	}
	if (!DirAccess::dir_exists_absolute(DIALOGUE_DIR)) {
		DirAccess::make_dir_recursive_absolute(DIALOGUE_DIR);
	}
	dialogue["title"] = title;

	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(dialogue, "\t", false) + "\n")) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), path, file.is_null() ? err : ERR_FILE_CANT_WRITE));
		return false;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}

	String status = vformat(TTR("Saved %s."), path);
	if (!loaded_path.is_empty() && loaded_path != path) {
		// The title changed the file name: the new file is written, so the old one can go.
		const Error remove_err = DirAccess::remove_absolute(loaded_path);
		if (remove_err == OK) {
			if (EditorFileSystem::get_singleton()) {
				EditorFileSystem::get_singleton()->update_file(loaded_path);
			}
			status += "\n" + vformat(TTR("Moved from %s."), loaded_path);
		} else {
			status += "\n" + vformat(TTR("Couldn't remove the old file %s (error %d). Delete it by hand."), loaded_path, remove_err);
		}
	}
	if (!loaded_title.is_empty() && _title_key(loaded_title) != _title_key(title)) {
		const int using_old = find_events_using(loaded_title).size();
		if (using_old > 0) {
			status += "\n" + vformat(TTR("%d event(s) still name the old title \"%s\". Update them in the Events tab."), using_old, loaded_title);
		}
	}
	loaded_path = path;
	loaded_title = title;
	clean_script_text = script_edit->get_text();
	_set_dirty(false);
	_refresh_dialogue_list();
	_set_status(status);
	return true;
}

// ---------------------------------------------------------------------------
// Script export and re-import (Stage 4D Part 2, see STUDIO_SPEC.md, "Script export and re-import").
// Each exported line carries its script line number ([L012] in .txt, <!-- L012 --> in .md), so a
// proofread file maps back line by line. Commands and choices (lines starting with "@" other than "@ "
// headers) are always kept from the original script, whatever the file says.

static bool _dlg_is_protected(const String &p_line) {
	const String text = p_line.strip_edges();
	String box_id;
	return (text.begins_with("@") && !text.begins_with("@ ")) || StudioDialogueBoxes::parse_directive(text, box_id); // `& <BOX_ID>` too.
}

static String _dlg_line_id(int p_index) {
	return "L" + String::num_int64(p_index + 1).pad_zeros(3);
}

static String _dlg_export(const Dictionary &p_dialogue, const PackedStringArray &p_lines, bool p_markdown) {
	PackedStringArray out;
	const String title = p_dialogue.get("title", String());
	const String notes = p_dialogue.get("notes", String());
	if (p_markdown) {
		out.push_back("# " + title);
		out.push_back("");
		for (const String &note : notes.split("\n", false)) {
			out.push_back("_" + note.strip_edges() + "_");
		}
		out.push_back("");
		out.push_back("<!-- " + TTR("Shika Studio script. Edit the text and keep each Lnnn marker. Lines in backticks are commands and choices: re-import keeps them from the original.") + " -->");
		out.push_back("<!-- shika-script -->");
		out.push_back("");
		for (int i = 0; i < p_lines.size(); i++) {
			const String line = p_lines[i];
			const String text = line.strip_edges();
			const String marker = "<!-- " + _dlg_line_id(i) + " -->";
			String body;
			if (text.is_empty()) {
				body = String();
			} else if (text.begins_with("@ ")) {
				body = "## " + text.substr(2).strip_edges();
			} else if (text.begins_with("#")) {
				body = "> " + text.substr(1).strip_edges();
			} else if (_dlg_is_protected(text)) {
				body = "`" + text + "`";
			} else {
				const int colon = text.find(":");
				const String speaker = colon > 0 ? text.substr(0, colon).strip_edges() : String();
				// "Speaker: text" (a speaker name has no spaces outside its [Expression]).
				if (!speaker.is_empty() && !speaker.get_slicec('[', 0).strip_edges().contains(" ") && !speaker.get_slicec('[', 0).strip_edges().is_empty()) {
					body = "**" + speaker + ":** " + text.substr(colon + 1).strip_edges();
				} else {
					body = text;
				}
			}
			out.push_back(body.is_empty() ? marker : body + "  " + marker);
			out.push_back("");
		}
	} else {
		out.push_back("#! " + TTR("Shika Studio script export. Edit the text after each [Lnnn] marker and keep the markers."));
		out.push_back("#! " + TTR("Lines marked ~ are commands and choices: re-import keeps them from the original script."));
		out.push_back("#! Title: " + title);
		for (const String &note : notes.split("\n", false)) {
			out.push_back("#! Notes: " + note.strip_edges());
		}
		for (int i = 0; i < p_lines.size(); i++) {
			const String line = p_lines[i];
			const String marker = "[" + _dlg_line_id(i) + "]";
			if (line.strip_edges().is_empty()) {
				out.push_back(marker);
			} else {
				out.push_back(marker + (_dlg_is_protected(line) ? " ~ " : " ") + line.strip_edges());
			}
		}
	}
	return String("\n").join(out) + "\n";
}

// One line of an exported file: false for export header lines. r_id is the 0-based script line it
// came from (-1: a line the writer added); r_text is in script syntax again.
static bool _dlg_parse_line(const String &p_raw, bool p_markdown, int &r_id, String &r_text) {
	r_id = -1;
	String raw = p_raw.strip_edges(false, true);
	if (p_markdown) {
		const int at = raw.rfind("<!-- L");
		if (at >= 0) {
			const int close = raw.find("-->", at);
			const String digits = close > at ? raw.substr(at + 6, close - at - 6).strip_edges() : String();
			if (digits.is_valid_int()) {
				r_id = digits.to_int() - 1;
				raw = raw.substr(0, at).strip_edges(false, true);
			}
		}
		String text = raw.strip_edges();
		if (r_id < 0 && text.is_empty()) {
			return false; // Spacing between paragraphs.
		}
		if (text.begins_with("## ")) {
			text = "@ " + text.substr(3).strip_edges();
		} else if (text.begins_with("> ") || text == ">") {
			text = "# " + text.substr(1).strip_edges();
		} else if (text.begins_with("`") && text.ends_with("`") && text.length() >= 2) {
			text = text.substr(1, text.length() - 2);
		} else if (text.begins_with("**")) {
			const int close = text.find(":**", 2);
			if (close > 2) {
				text = text.substr(2, close - 2).strip_edges() + ": " + text.substr(close + 3).strip_edges();
			}
		}
		r_text = text;
		return true;
	}
	if (raw.begins_with("#!")) {
		return false;
	}
	if (raw.begins_with("[L")) {
		const int close = raw.find("]");
		const String digits = close > 2 ? raw.substr(2, close - 2) : String();
		if (digits.is_valid_int()) {
			r_id = digits.to_int() - 1;
			raw = raw.substr(close + 1);
		}
	} else if (raw.strip_edges().is_empty()) {
		return false;
	}
	String text = raw.strip_edges();
	if (text.begins_with("~ ") || text == "~") {
		text = text.substr(1).strip_edges();
	}
	r_text = text;
	return true;
}

// Merges a proofread export into p_original. Text lines take the file's wording, in the file's order;
// commands and choices keep their original text, and any the file dropped go back after the line
// before them. A file with no markers at all replaces the script (the older plain-text import).
static PackedStringArray _dlg_reimport(const PackedStringArray &p_original, const String &p_file_text, bool p_markdown, String &r_report) {
	PackedStringArray file_lines = p_file_text.replace("\r\n", "\n").split("\n");
	if (p_markdown) {
		// Everything above the <!-- shika-script --> marker is the export's header.
		for (int i = 0; i < file_lines.size(); i++) {
			if (file_lines[i].strip_edges() == "<!-- shika-script -->") {
				file_lines = file_lines.slice(i + 1);
				break;
			}
		}
	}
	bool has_markers = false;
	for (const String &raw : file_lines) {
		int id = -1;
		String text;
		has_markers = has_markers || (_dlg_parse_line(raw, p_markdown, id, text) && id >= 0);
	}
	if (!has_markers) {
		r_report = TTR("No line markers found, so the whole script was replaced by the file.");
		PackedStringArray plain;
		for (const String &raw : p_file_text.replace("\r\n", "\n").split("\n")) {
			plain.push_back(raw);
		}
		while (!plain.is_empty() && plain[plain.size() - 1].strip_edges().is_empty()) {
			plain.resize(plain.size() - 1);
		}
		return plain;
	}
	struct OutLine {
		int origin = -1;
		String text;
	};
	Vector<OutLine> out;
	Vector<bool> seen;
	seen.resize(p_original.size());
	seen.fill(false);
	int changed = 0;
	int added = 0;
	int kept_commands = 0;
	for (const String &raw : file_lines) {
		int id = -1;
		String text;
		if (!_dlg_parse_line(raw, p_markdown, id, text)) {
			continue;
		}
		OutLine line;
		if (id >= 0 && id < p_original.size() && !seen[id]) {
			seen.write[id] = true;
			line.origin = id;
			if (_dlg_is_protected(p_original[id])) {
				line.text = p_original[id]; // Commands and choices never change from a text file.
				kept_commands += text.strip_edges() != p_original[id].strip_edges() ? 1 : 0;
			} else {
				line.text = text;
				changed += text.strip_edges() != p_original[id].strip_edges() ? 1 : 0;
			}
		} else {
			line.text = text; // A line the writer added (or a repeated marker).
			added++;
		}
		out.push_back(line);
	}
	// Commands and choices the file left out go back in, after the closest earlier original line.
	int restored = 0;
	int removed = 0;
	for (int i = 0; i < p_original.size(); i++) {
		if (seen[i]) {
			continue;
		}
		if (!_dlg_is_protected(p_original[i])) {
			removed++;
			continue;
		}
		int at = 0;
		for (int o = 0; o < out.size(); o++) {
			if (out[o].origin >= 0 && out[o].origin < i) {
				at = o + 1;
			}
		}
		OutLine line;
		line.origin = i;
		line.text = p_original[i];
		out.insert(at, line);
		restored++;
	}
	PackedStringArray result;
	for (const OutLine &line : out) {
		result.push_back(line.text);
	}
	r_report = vformat(TTR("%d lines changed, %d added, %d removed. Commands and choices kept as they were (%d edited in the file were ignored, %d missing ones restored)."), changed, added, removed, kept_commands, restored);
	return result;
}

void StudioDialogueEditor::_export_pressed() {
	if (!dialogue_open) {
		return;
	}
	file_action = FILE_EXPORT_TXT;
	file_dialog->set_title(TTRC("Export Script (.txt or .md)"));
	file_dialog->set_file_mode(FileDialog::FILE_MODE_SAVE_FILE);
	file_dialog->set_current_dir(ProjectSettings::get_singleton()->globalize_path(DIALOGUE_DIR));
	file_dialog->set_current_file(slugify_title(dialogue["title"]) + ".txt");
	file_dialog->popup_file_dialog();
}

void StudioDialogueEditor::_import_pressed() {
	if (!dialogue_open) {
		return;
	}
	file_action = FILE_IMPORT_TXT;
	file_dialog->set_title(TTRC("Re-Import a Proofread Script"));
	file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_current_dir(ProjectSettings::get_singleton()->globalize_path(DIALOGUE_DIR));
	file_dialog->popup_file_dialog();
}

void StudioDialogueEditor::_file_selected(const String &p_path) {
	const bool markdown = p_path.get_extension().to_lower() == "md";
	const PackedStringArray lines = script_edit->get_text().split("\n");
	if (file_action == FILE_EXPORT_TXT) {
		// Every line carries its line marker, so re-importing an untouched export changes nothing.
		Error err = OK;
		Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
		if (file.is_null() || !file->store_string(_dlg_export(dialogue, lines, markdown))) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), p_path, file.is_null() ? err : ERR_FILE_CANT_WRITE));
			return;
		}
		_set_status(vformat(TTR("Exported the script to %s (%d lines)."), p_path, lines.size()));
	} else {
		Error err = OK;
		const String text = FileAccess::get_file_as_string(p_path, &err);
		if (err != OK) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't read %s (error %d)."), p_path, err));
			return;
		}
		String report;
		const PackedStringArray merged = _dlg_reimport(lines, text, markdown, report);
		script_edit->set_text(String("\n").join(merged));
		_script_changed();
		_set_status(vformat(TTR("Re-imported %s: %s Press Save All (Ctrl+S) to keep it."), p_path.get_file(), report));
	}
}

// ---------------------------------------------------------------------------
// Editing.

void StudioDialogueEditor::_fill_fields() {
	editor_column->set_visible(dialogue_open);
	export_button->set_disabled(!dialogue_open);
	import_button->set_disabled(!dialogue_open);
	_clear_preview();
	if (!dialogue_open) {
		outline_tree->clear();
		return;
	}
	updating_fields = true;
	title_edit->set_text(dialogue["title"]);
	notes_edit->set_text(dialogue["notes"]);
	const PackedStringArray lines = Variant(dialogue["script"]);
	clean_script_text = String("\n").join(lines);
	script_edit->set_text(clean_script_text);
	updating_fields = false;
	_rebuild_outline();
}

// Fills the Dialogue Commands popup: one folding category per kind, with entries from characters.json,
// flags.json and the fixed snippet tables.
void StudioDialogueEditor::_rebuild_commands() {
	commands_tree->clear();
	TreeItem *root = commands_tree->create_item();
	TreeItem *categories[CATEGORY_MAX] = {};
	for (int c = 0; c < CATEGORY_MAX; c++) {
		categories[c] = commands_tree->create_item(root);
		categories[c]->set_text(0, TTRGET(CATEGORY_TITLES[c]));
		categories[c]->set_selectable(0, false);
		categories[c]->set_custom_color(0, Color(1.0, 0.85, 0.4));
	}
	const auto add_entry = [&](int p_category, const String &p_label, const String &p_text, bool p_line_start) {
		TreeItem *item = commands_tree->create_item(categories[p_category]);
		item->set_text(0, p_label);
		Dictionary snippet;
		snippet["text"] = p_text;
		snippet["line_start"] = p_line_start;
		item->set_metadata(0, snippet);
	};
	const auto add_placeholder = [&](int p_category, const String &p_label) {
		TreeItem *item = commands_tree->create_item(categories[p_category]);
		item->set_text(0, p_label);
		item->set_selectable(0, false);
		item->set_custom_color(0, Color(0.6, 0.6, 0.6));
	};

	// Characters, and the expression and voice names they use (no duplicates, ignoring case).
	PackedStringArray expressions_seen;
	for (const char *expression : COMMON_EXPRESSIONS) {
		add_entry(CATEGORY_EXPRESSION, vformat("[%s]", expression), vformat("[%s]", expression), false);
		expressions_seen.push_back(String(expression).to_lower());
	}
	PackedStringArray voices_seen;
	for (int i = 0; i < characters.size(); i++) {
		const Dictionary character = characters[i];
		const String name = _get_string(character, "display_name").is_empty() ? _get_string(character, "id") : _get_string(character, "display_name");
		add_entry(CATEGORY_SPEAKER, name + ":", name + ": ", true);

		const Variant expressions_value = character.get("expressions", Dictionary());
		const Array expression_names = expressions_value.get_type() == Variant::DICTIONARY ? Dictionary(expressions_value).keys() : Array();
		for (int j = 0; j < expression_names.size(); j++) {
			const String expression = _capitalize_first(expression_names[j]);
			if (!expression.is_empty() && !expressions_seen.has(expression.to_lower())) {
				add_entry(CATEGORY_EXPRESSION, vformat("[%s]", expression), vformat("[%s]", expression), false);
				expressions_seen.push_back(expression.to_lower());
			}
		}

		const Variant voices_value = character.get("voices", Dictionary());
		const Array voice_tags = voices_value.get_type() == Variant::DICTIONARY ? Dictionary(voices_value).keys() : Array();
		for (int j = 0; j < voice_tags.size(); j++) {
			const String tag = _capitalize_first(voice_tags[j]);
			if (tag.is_valid_ascii_identifier() && !voices_seen.has(tag.to_lower())) {
				add_entry(CATEGORY_VOICE, vformat(":%s:", tag), vformat(":%s:", tag), false);
				voices_seen.push_back(tag.to_lower());
			}
		}
	}
	if (characters.is_empty()) {
		add_placeholder(CATEGORY_SPEAKER, TTR("(none in characters.json)"));
	}
	if (voices_seen.is_empty()) {
		add_placeholder(CATEGORY_VOICE, TTR("(no voices in characters.json)"));
	}
	for (const DialogueSnippet &snippet : TIMING_SNIPPETS) {
		add_entry(CATEGORY_TIMING, snippet.label, snippet.text, snippet.line_start);
	}
	for (const DialogueSnippet &snippet : STRUCTURE_SNIPPETS) {
		add_entry(CATEGORY_STRUCTURE, snippet.label, snippet.text, snippet.line_start);
	}
	const Array flags = flag_defaults.keys();
	for (int i = 0; i < flags.size(); i++) {
		add_entry(CATEGORY_FLAG, flags[i], flags[i], false);
	}
	if (flags.is_empty()) {
		add_placeholder(CATEGORY_FLAG, TTR("(no switches in the Database)"));
	}
	for (const String &box_id : StudioDialogueBoxes::list_ids()) {
		add_entry(CATEGORY_BOX, "& " + box_id, "& " + box_id, true);
	}
}

// Quick Access: each "@ " header is a top-level entry and the # notes after it are nested under it.
// Notes before the first header go under "(Top)". Item metadata is the script line index.
void StudioDialogueEditor::_rebuild_outline() {
	outline_tree->clear();
	TreeItem *root = outline_tree->create_item();
	TreeItem *current_header = nullptr;
	for (int i = 0; i < script_edit->get_line_count(); i++) {
		const String line = script_edit->get_line(i).strip_edges();
		if (_is_section_header(line)) {
			current_header = outline_tree->create_item(root);
			current_header->set_text(0, vformat("@ %s", line.substr(2).strip_edges()));
			current_header->set_tooltip_text(0, vformat(TTR("Line %d"), i + 1));
			current_header->set_custom_color(0, Color(1.0, 0.85, 0.4));
			current_header->set_metadata(0, i);
		} else if (line.begins_with("#")) {
			if (!current_header) {
				current_header = outline_tree->create_item(root);
				current_header->set_text(0, TTR("(Top)"));
				current_header->set_metadata(0, 0);
			}
			TreeItem *note = outline_tree->create_item(current_header);
			note->set_text(0, vformat("# %s", _note_text(line)));
			note->set_tooltip_text(0, vformat(TTR("Line %d"), i + 1));
			note->set_custom_color(0, Color(0.6, 0.8, 0.6));
			note->set_metadata(0, i);
		}
	}
}

void StudioDialogueEditor::_title_changed(const String &p_text) {
	if (updating_fields || !dialogue_open) {
		return;
	}
	dialogue["title"] = p_text.strip_edges();
	_set_dirty(true);
}

void StudioDialogueEditor::_notes_changed() {
	if (updating_fields || !dialogue_open) {
		return;
	}
	// TextEdit can report set_text() a frame late, so only a real difference counts as an edit.
	const String notes = notes_edit->get_text();
	if (notes != String(dialogue["notes"])) {
		dialogue["notes"] = notes;
		_set_dirty(true);
	}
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
	_rebuild_outline();
}

// Double-clicking blank space (an empty line, after a line's end, or below the text) opens the
// Dialogue Commands popup. Double-clicking on words still selects the word.
void StudioDialogueEditor::_script_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_null() || !mb->is_pressed() || !mb->is_double_click() || mb->get_button_index() != MouseButton::LEFT || !dialogue_open) {
		return;
	}
	const Point2i exact = script_edit->get_line_column_at_pos(mb->get_position(), false, false);
	if (exact.x != -1) {
		return; // On text: TextEdit selects the word.
	}
	const Point2i clamped = script_edit->get_line_column_at_pos(mb->get_position(), true, true);
	command_line = clamped.y;
	command_column = script_edit->get_line(command_line).length();
	script_edit->accept_event(); // The signal runs before TextEdit's own input, so this stops the word selection.
	_load_project_data(); // Pick up new characters, voices and flags.
	commands_dialog->popup_centered_clamped(Size2(360, 480) * EDSCALE, 0.8);
	commands_tree->grab_focus();
}

void StudioDialogueEditor::_outline_selected() {
	TreeItem *item = outline_tree->get_selected();
	if (item) {
		_jump_to_line(item->get_metadata(0));
	}
}

void StudioDialogueEditor::_jump_to_line(int p_line) {
	if (p_line < 0 || p_line >= script_edit->get_line_count()) {
		return;
	}
	script_edit->set_caret_line(p_line);
	script_edit->set_caret_column(0);
	script_edit->center_viewport_to_caret();
	script_edit->grab_focus();
}

// Double-click (or OK) on an entry in the Dialogue Commands popup inserts it where the script was double-clicked.
void StudioDialogueEditor::_command_activated() {
	TreeItem *item = commands_tree->get_selected();
	if (!item || item->get_metadata(0).get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary snippet = item->get_metadata(0);
	commands_dialog->hide();
	if (command_line >= 0 && command_line < script_edit->get_line_count()) {
		script_edit->set_caret_line(command_line);
		script_edit->set_caret_column(command_column);
	}
	_insert_snippet(snippet["text"], snippet["line_start"]);
}

// The Dialogue Box menu above the script lists DEFAULT and every registered box, fresh from the Database.
void StudioDialogueEditor::_box_menu_about_to_popup() {
	PopupMenu *popup = box_menu->get_popup();
	popup->clear();
	box_menu_ids = StudioDialogueBoxes::list_ids();
	for (int i = 0; i < box_menu_ids.size(); i++) {
		const Dictionary box = StudioDialogueBoxes::find(box_menu_ids[i]);
		const String name = box.get("name", String()).get_type() == Variant::STRING ? String(box.get("name", String())) : String();
		popup->add_item(name.is_empty() ? "& " + box_menu_ids[i] : vformat("& %s  (%s)", box_menu_ids[i], name), i);
	}
}

// Inserts `& <BOX_ID>` on its own line at the caret.
void StudioDialogueEditor::_box_menu_id_pressed(int p_id) {
	if (p_id >= 0 && p_id < box_menu_ids.size()) {
		_insert_snippet("& " + box_menu_ids[p_id], true);
	}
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

// `& <BOX_ID>` (see STUDIO_SPEC.md, "Dialogue boxes"): the preview box switches frames for the lines after it.
// DEFAULT, an image-less box or an unknown ID draws the code-drawn box. p_line_number 0: a reset, not logged.
void StudioDialogueEditor::_apply_box(const String &p_id, int p_line_number) {
	if (!dialogue_box_panel) {
		return;
	}
	const String id = p_id.is_empty() ? String(StudioDialogueBoxes::DEFAULT_ID) : p_id.to_upper();
	dialogue_box_panel->add_theme_style_override(SceneStringName(panel), StudioDialogueBoxes::style_for(id, box_default_style, EDSCALE));
	StudioRmGlossyScreen::apply(dialogue_box_panel, id, EDSCALE); // rm-studio only: the RM glossy screen (RM_SCREEN and glossy boxes).
	if (p_line_number <= 0) {
		return;
	}
	if (StudioDialogueBoxes::is_known(id)) {
		_log(vformat(TTR("Line %d: dialogue box %s."), p_line_number, id));
	} else {
		_log(vformat(TTR("Line %d: no dialogue box \"%s\" in the Database; the default box is used."), p_line_number, id));
	}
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
	legacy_hint_logged = false;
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
	_apply_box(StudioDialogueBoxes::DEFAULT_ID, 0); // Every run starts on the code-drawn box.
	text_label->set_text(TTR("Press Play / Restart to preview the script."));
	text_label->set_visible_characters(-1);
	next_button->set_disabled(true);
	preview_log.clear();
	preview_log_label->set_text(String());
}

// World changes in a dialogue still run, but new scripts should use the matching event command.
void StudioDialogueEditor::_legacy_hint(const String &p_what, const String &p_event_command) {
	if (legacy_hint_logged) {
		return;
	}
	legacy_hint_logged = true;
	_log(vformat(TTR("Line %d: %s still works here, but new scripts should use the Events tab's \"%s\" command."), run_line_number, p_what, p_event_command));
}

void StudioDialogueEditor::_play_pressed() {
	_play_from(0, false);
}

// Plays the section holding the caret: from the nearest "@ " header at or above it, to the next one.
void StudioDialogueEditor::_play_section_pressed() {
	for (int i = script_edit->get_caret_line(); i >= 0; i--) {
		if (_is_section_header(script_edit->get_line(i).strip_edges())) {
			_play_from(i, true);
			return;
		}
	}
	_play_from(0, false); // No header above the caret: the "(Top)" part plays from the start.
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
		// The box a full run would have here: the last `& <BOX_ID>` line above the section.
		for (int i = p_line - 1; i >= 0; i--) {
			String box_id;
			if (StudioDialogueBoxes::parse_directive(run_lines[i], box_id)) {
				_apply_box(box_id, i + 1);
				break;
			}
		}
		_log(vformat(TTR("Playing section: %s (switches start at their Database defaults)."), section_title));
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
		String box_id;
		if (StudioDialogueBoxes::parse_directive(line, box_id)) {
			_apply_box(box_id, line_number);
			continue;
		}
		if (line.begins_with("@set ")) {
			run_line_number = line_number;
			_legacy_hint("@set", TTR("Control Switches..."));
			String flag;
			bool value = false;
			if (_parse_flag_assignment(line.substr(5), "=", flag, value)) {
				if (!flag_defaults.has(flag)) {
					_log(vformat(TTR("Line %d: switch \"%s\" isn't in the Database."), line_number, flag));
				}
				run_flags[flag] = value;
				_log(vformat(TTR("Line %d: @set %s = %s"), line_number, flag, value ? "true" : "false"));
			} else {
				_log(vformat(TTR("Line %d: can't read \"%s\". Use @set <flag> = true|false."), line_number, line));
			}
			continue;
		}
		if (line.begins_with("@if ")) {
			run_line_number = line_number;
			_legacy_hint("@if", TTR("If Condition..."));
			String flag;
			bool value = false;
			if (!_parse_flag_assignment(line.substr(4), "==", flag, value)) {
				_log(vformat(TTR("Line %d: can't read \"%s\". Use @if <flag> == true|false."), line_number, line));
				continue;
			}
			if (!run_flags.has(flag)) {
				_log(vformat(TTR("Line %d: switch \"%s\" isn't in the Database, so it counts as OFF."), line_number, flag));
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
			_legacy_hint("[SFX: ...]", TTR("Play SFX..."));
			_log(vformat(TTR("Line %d: SFX %s (not played in the preview)"), run_line_number, p_event.value));
			break;
		case EVENT_CAMERA: {
			_legacy_hint("[CAMERA: ...]", TTR("Camera Zoom... / Camera Focus... / Camera Shake... / Camera Reset"));
			// The preview has no camera, so check the command and describe what the Play tab will do.
			const String command = p_event.value.strip_edges();
			const String lower = command.to_lower();
			if (lower == "shake" || lower == "reset") {
				_log(vformat(TTR("Line %d: camera %s (not shown in the preview)"), run_line_number, lower));
			} else if (lower.begins_with("zoom ")) {
				const String factor = command.substr(5).strip_edges();
				_log(factor.is_valid_float() ? vformat(TTR("Line %d: camera zoom x%s of the area's base zoom (not shown in the preview)"), run_line_number, factor) : vformat(TTR("Line %d: [CAMERA: zoom %s] needs a number, such as 1.3."), run_line_number, factor));
			} else if (lower.begins_with("focus ")) {
				// <who> matches a character_id or a display name (case-insensitive), like speaker names.
				const String who = command.substr(6).strip_edges();
				const bool known = who.to_lower() == "player" || !_find_character(who).is_empty();
				_log(known ? vformat(TTR("Line %d: camera focus %s (not shown in the preview)"), run_line_number, who) : vformat(TTR("Line %d: camera focus \"%s\" isn't a character ID or name in characters.json."), run_line_number, who));
			} else {
				_log(vformat(TTR("Line %d: unknown camera command \"%s\". Use shake, zoom <factor>, focus <who> or reset."), run_line_number, command));
			}
		} break;
		case EVENT_AUTO:
			auto_advance = true;
			break;
		case EVENT_THOUGHT:
			break; // Styled for the whole line in _start_line().
		case EVENT_MUSIC:
			_legacy_hint("[MUSIC: ...]", TTR("Play/Fade Music..."));
			_log(vformat(TTR("Line %d: music %s (not played in the preview)"), run_line_number, p_event.value));
			break;
		case EVENT_FADE_OUT:
			_legacy_hint("[FADE_OUT]", TTR("Fade Screen Out/In"));
			_log(vformat(TTR("Line %d: fade out (not shown in the preview)"), run_line_number));
			break;
		case EVENT_FADE_IN:
			_legacy_hint("[FADE_IN]", TTR("Fade Screen Out/In"));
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

	const int portrait_columns = CLAMP(int(p_character.get("portrait_columns", DEFAULT_PORTRAIT_COLUMNS)), 1, 8);
	const int portrait_rows = CLAMP(int(p_character.get("portrait_rows", DEFAULT_PORTRAIT_ROWS)), 1, 8);
	const Size2 cell(texture->get_width() / portrait_columns, texture->get_height() / portrait_rows);
	portrait_atlas->set_atlas(texture);
	portrait_atlas->set_region(Rect2(Vector2(slot % portrait_columns, slot / portrait_columns) * cell, cell));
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

void StudioDialogueEditor::reveal(const String &p_key, int p_line) {
	open_or_prepare(p_key); // Asks first when another dialogue has unsaved edits.
	const String path = find_dialogue_path(p_key);
	if (dialogue_open && !path.is_empty() && loaded_path == path && p_line >= 0 && p_line < script_edit->get_line_count()) {
		script_edit->set_caret_line(p_line);
		script_edit->set_caret_column(0);
		script_edit->center_viewport_to_caret();
		script_edit->grab_focus();
	}
}

void StudioDialogueEditor::open_or_prepare(const String &p_key) {
	const String path = find_dialogue_path(p_key);
	if (dialogue_open && ((!path.is_empty() && path == loaded_path) || (loaded_path.is_empty() && _title_key(dialogue["title"]) == _title_key(p_key)))) {
		return; // Already open (saved, or the unsaved new one with this title).
	}
	if (dirty) {
		pending_action = PENDING_PREPARE;
		pending_prepare_key = p_key;
		discard_dialog->popup_centered();
		return;
	}
	_open_or_prepare_now(p_key);
}

StudioDialogueEditor::StudioDialogueEditor() {
	// Three FL Studio-style sub-windows (studio_dock_window.h): the Dialogues Browser, the Dialogue Tree /
	// Editor and the Line & Choice Inspector.
	dock_canvas = memnew(StudioDockCanvas);
	dock_canvas->set_page_id("dialogue");
	add_child(dock_canvas);

	// Left column: dialogue browser and the Quick Access outline.
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(180, 0) * EDSCALE);
	dock_canvas->add_window("browser", TTR("Dialogues Browser"), StudioUI::frame(left), Rect2(0, 0, 0.2, 1), Size2(180, 140));

	Label *list_heading = memnew(Label);
	list_heading->set_text(TTRC("Dialogues"));
	left->add_child(list_heading);

	dialogue_tree = memnew(StudioFolderTree);
	dialogue_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	dialogue_tree->set_tooltip_text(TTRC("Ctrl+Click or Shift+Click selects several dialogues; drag them onto a folder."));
	dialogue_tree->connect("entry_selected", callable_mp(this, &StudioDialogueEditor::_dialogue_list_selected));
	dialogue_tree->connect("move_requested", callable_mp(this, &StudioDialogueEditor::_move_dialogues));
	dialogue_tree->connect("duplicate_requested", callable_mp(this, &StudioDialogueEditor::_duplicate_dialogues));
	dialogue_tree->connect("delete_requested", callable_mp(this, &StudioDialogueEditor::_delete_dialogues));
	dialogue_tree->set_delete_confirmation(true, TTRC("The files go to the system trash. Events that name these titles will need another dialogue, and a deleted open dialogue's unsaved edits are lost."));
	dialogue_tree->set_list_key("dialogue");
	left->add_child(dialogue_tree);

	new_button = memnew(Button);
	new_button->set_text(TTRC("+ New Dialogue"));
	new_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_new_pressed));
	left->add_child(new_button);


	HBoxContainer *text_buttons = memnew(HBoxContainer);
	left->add_child(text_buttons);
	export_button = memnew(Button);
	export_button->set_text(TTRC("Export Script..."));
	export_button->set_h_size_flags(SIZE_EXPAND_FILL);
	export_button->set_tooltip_text(TTRC("Save the script as .txt or .md for proofreading. Each line keeps a marker so Re-Import Script can map edits back."));
	export_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_export_pressed));
	text_buttons->add_child(export_button);
	import_button = memnew(Button);
	import_button->set_text(TTRC("Re-Import Script..."));
	import_button->set_h_size_flags(SIZE_EXPAND_FILL);
	import_button->set_tooltip_text(TTRC("Merge a proofread .txt or .md export back in: headers, notes and spoken lines take the file's text; commands and choices stay as they are. Nothing is saved until you press Save All (Ctrl+S)."));
	import_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_import_pressed));
	text_buttons->add_child(import_button);

	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	left->add_child(memnew(HSeparator));
	Label *outline_heading = memnew(Label);
	outline_heading->set_text(TTRC("Quick Access"));
	left->add_child(outline_heading);
	outline_tree = memnew(Tree);
	outline_tree->set_hide_root(true);
	outline_tree->set_allow_reselect(true); // Clicking the selected entry again jumps again.
	outline_tree->set_custom_minimum_size(Size2(0, 160) * EDSCALE);
	outline_tree->set_tooltip_text(TTRC("@ headers, with their # notes under them. Click one to jump to its line."));
	outline_tree->connect("item_selected", callable_mp(this, &StudioDialogueEditor::_outline_selected));
	left->add_child(outline_tree);

	// Center column: dialogue info and script editor.
	VBoxContainer *center = memnew(VBoxContainer);
	center->set_h_size_flags(SIZE_EXPAND_FILL);
	center->set_stretch_ratio(2);
	dock_canvas->add_window("editor", TTR("Dialogue Tree / Editor"), StudioUI::frame(center), Rect2(0.2, 0, 0.45, 1), Size2(320, 220));
	editor_column = center;

	GridContainer *info = memnew(GridContainer);
	info->set_columns(4);
	center->add_child(StudioUI::frame(info));
	const auto add_info = [&](const String &p_label, Control *p_field) {
		Label *label = memnew(Label);
		label->set_text(p_label);
		info->add_child(label);
		p_field->set_h_size_flags(SIZE_EXPAND_FILL);
		info->add_child(p_field);
	};
	title_edit = memnew(LineEdit);
	title_edit->set_placeholder(TTRC("Dorm Wake-Up"));
	title_edit->set_tooltip_text(TTRC("The Title is this dialogue's ID: events find it by Title. It's saved as res://dialogue/<title_in_snake_case>.json."));
	title_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDialogueEditor::_title_changed));
	add_info(TTRC("Title"), title_edit);

	Label *notes_label = memnew(Label);
	notes_label->set_text(TTRC("Notes / Outline"));
	// Notes over the script, with a draggable split.
	VSplitContainer *center_split = memnew(VSplitContainer);
	center_split->set_v_size_flags(SIZE_EXPAND_FILL);
	center->add_child(center_split);
	VBoxContainer *notes_box = memnew(VBoxContainer);
	center_split->add_child(notes_box);
	VBoxContainer *script_box = memnew(VBoxContainer);
	script_box->set_v_size_flags(SIZE_EXPAND_FILL);
	center_split->add_child(script_box);
	notes_box->add_child(notes_label);
	notes_edit = memnew(TextEdit);
	notes_edit->set_custom_minimum_size(Size2(0, 64) * EDSCALE);
	notes_edit->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_BOUNDARY);
	notes_edit->set_placeholder(TTRC("What happens in this conversation. Shown in the Event Manager's dialogue picker, never in the game."));
	notes_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDialogueEditor::_notes_changed));
	notes_edit->set_v_size_flags(SIZE_EXPAND_FILL);
	notes_box->add_child(notes_edit);

	HBoxContainer *script_bar = memnew(HBoxContainer);
	script_box->add_child(script_bar);
	Label *script_hint = memnew(Label);
	script_hint->set_text(TTRC("Script (double-click blank space for Dialogue Commands)"));
	script_hint->set_h_size_flags(SIZE_EXPAND_FILL);
	script_hint->set_clip_text(true);
	script_bar->add_child(script_hint);
	box_menu = memnew(MenuButton);
	box_menu->set_text(TTRC("Dialogue Box"));
	box_menu->set_flat(false);
	box_menu->set_tooltip_text(TTRC("Insert an \"& <BOX_ID>\" line: the lines after it use that box (Database > Dialogue Boxes) until the next \"& <BOX_ID>\" line. Every dialogue starts on DEFAULT."));
	box_menu->connect("about_to_popup", callable_mp(this, &StudioDialogueEditor::_box_menu_about_to_popup));
	box_menu->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &StudioDialogueEditor::_box_menu_id_pressed));
	script_bar->add_child(box_menu);
	StudioUiFx::watch_popup(box_menu->get_popup());
	script_edit = memnew(TextEdit);
	script_edit->set_v_size_flags(SIZE_EXPAND_FILL);
	script_edit->set_placeholder(TTRC("@ Waking Up\n# Note: Nova is still half asleep.\nNova [Happy]: Good morning![WAIT60] Ready?\n@choice \"Yes\" -> set rm_ch01_ready = true"));
	script_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioDialogueEditor::_script_changed));
	script_edit->connect(SceneStringName(gui_input), callable_mp(this, &StudioDialogueEditor::_script_gui_input));
	script_box->add_child(script_edit);

	// Right column: live MZ-style dialogue box.
	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(SIZE_EXPAND_FILL);
	dock_canvas->add_window("inspector", TTR("Line & Choice Inspector"), StudioUI::frame(right), Rect2(0.65, 0, 0.35, 1), Size2(240, 200));

	Label *preview_heading = memnew(Label);
	preview_heading->set_text(TTRC("Preview"));
	right->add_child(preview_heading);

	HBoxContainer *preview_buttons = memnew(HBoxContainer);
	right->add_child(StudioUI::frame(preview_buttons)); // Toolbar.
	play_button = memnew(Button);
	play_button->set_text(TTRC("Play / Restart"));
	play_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_play_pressed));
	preview_buttons->add_child(play_button);
	play_section_button = memnew(Button);
	play_section_button->set_text(TTRC("Play Section"));
	play_section_button->set_tooltip_text(TTRC("Play the section the caret is in, up to the next \"@ \" header."));
	play_section_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_play_section_pressed));
	preview_buttons->add_child(play_section_button);
	next_button = memnew(Button);
	next_button->set_text(TTRC("Next / Advance"));
	next_button->set_tooltip_text(TTRC("Shows the rest of the line, or moves to the next one."));
	next_button->connect(SceneStringName(pressed), callable_mp(this, &StudioDialogueEditor::_next_pressed));
	preview_buttons->add_child(next_button);

	// The code-drawn box (shared with the Play tab and the Database preview); `& <BOX_ID>` lines swap in a
	// 9-slice frame from the Database's Dialogue Boxes.
	box_default_style = StudioDialogueBoxes::make_editor_default_style();
	dialogue_box_panel = memnew(PanelContainer);
	dialogue_box_panel->add_theme_style_override(SceneStringName(panel), box_default_style);
	right->add_child(dialogue_box_panel);

	HBoxContainer *box_row = memnew(HBoxContainer);
	dialogue_box_panel->add_child(box_row);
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

	// The Preview Log under a draggable split. It scrolls, so a long log can't stretch the page.
	VSplitContainer *right_split = memnew(VSplitContainer);
	right_split->set_v_size_flags(SIZE_EXPAND_FILL);
	right->add_child(right_split);
	Control *split_spacer = memnew(Control); // The top pane: room for a tall dialogue box and choices.
	split_spacer->set_custom_minimum_size(Size2(0, 24) * EDSCALE);
	right_split->add_child(split_spacer);
	VBoxContainer *log_box = memnew(VBoxContainer);
	log_box->set_v_size_flags(SIZE_EXPAND_FILL);
	right_split->add_child(StudioUI::frame(log_box));
	Label *log_heading = memnew(Label);
	log_heading->set_text(TTRC("Preview Log"));
	log_box->add_child(log_heading);
	ScrollContainer *log_scroll = memnew(ScrollContainer);
	log_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	log_scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	log_box->add_child(log_scroll);
	preview_log_label = memnew(Label);
	preview_log_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	preview_log_label->set_h_size_flags(SIZE_EXPAND_FILL);
	preview_log_label->set_vertical_alignment(VERTICAL_ALIGNMENT_TOP);
	log_scroll->add_child(preview_log_label);

	type_timer = memnew(Timer);
	type_timer->set_wait_time(1.0 / PREVIEW_FPS);
	type_timer->connect("timeout", callable_mp(this, &StudioDialogueEditor::_type_tick));
	add_child(type_timer);

	voice_player = memnew(AudioStreamPlayer);
	add_child(voice_player);

	// Dialogue Commands popup: categories fold; double-click an entry (or select it and press Insert).
	commands_dialog = memnew(AcceptDialog);
	StudioUiFx::watch_popup(commands_dialog); // Fade / rise and the PopupOpen sound.
	commands_dialog->set_title(TTRC("Dialogue Commands"));
	commands_dialog->set_ok_button_text(TTRC("Insert"));
	commands_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioDialogueEditor::_command_activated));
	add_child(commands_dialog);
	commands_tree = memnew(Tree);
	commands_tree->set_hide_root(true);
	commands_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	commands_tree->connect("item_activated", callable_mp(this, &StudioDialogueEditor::_command_activated));
	commands_dialog->add_child(commands_tree);

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_access(FileDialog::ACCESS_FILESYSTEM); // Proofreading copies can live outside the project.
	file_dialog->add_filter("*.txt", TTRC("Text Files"));
	file_dialog->add_filter("*.md", TTRC("Markdown Files"));
	file_dialog->connect("file_selected", callable_mp(this, &StudioDialogueEditor::_file_selected));
	add_child(file_dialog);

	discard_dialog = memnew(ConfirmationDialog);
	discard_dialog->set_title(TTRC("Unsaved Dialogue"));
	discard_dialog->set_text(TTRC("This dialogue has unsaved changes. Discard them?"));
	discard_dialog->set_ok_button_text(TTRC("Discard"));
	discard_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioDialogueEditor::_discard_confirmed));
	add_child(discard_dialog);

	_set_dirty(false);
	_rebuild_commands();
	_fill_fields();
}
