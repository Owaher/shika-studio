/**************************************************************************/
/*  studio_raw_assets_page.cpp                                                */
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


#include "studio_raw_assets_page.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioInstallment.
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/separator.h"
#include "scene/gui/tree.h"
#include "scene/scene_string_names.h"

// Import presets, in dropdown order. Index 0 routes each file by its type and name.
static constexpr const char *ASSET_FOLDERS[] = { "res://characters", "res://backgrounds", "res://props", "res://music", "res://sfx", "res://cutscenes", "res://tilesets" };
static constexpr const char *ASSET_PRESET_LABELS[] = { TTRC("Auto (by file type and name)"), TTRC("characters/  (sprite sheets, portraits)"), TTRC("backgrounds/  (scene layers)"), TTRC("props/  (prop images)"), TTRC("music/  (tracks)"), TTRC("sfx/  (sound effects)"), TTRC("cutscenes/  (videos)"), TTRC("tilesets/  (tile atlases)") };
static constexpr const char *ASSET_EXTENSIONS[] = { "png", "jpg", "jpeg", "webp", "svg", "ogg", "mp3", "wav", "ogv", "gdshader" };
// Where Scan Unused Assets looks for references.
static constexpr const char *REFERENCE_DIRS[] = { "res://scenes", "res://maps", "res://events", "res://dialogue", "res://data" };

static bool _asset_has_extension(const String &p_file) {
	const String extension = p_file.get_extension().to_lower();
	for (const char *known : ASSET_EXTENSIONS) {
		if (extension == known) {
			return true;
		}
	}
	return false;
}

static void _asset_collect(const String &p_dir, PackedStringArray &r_files, bool p_assets_only, int p_depth = 0) {
	if (p_depth > 8 || !DirAccess::dir_exists_absolute(p_dir)) {
		return;
	}
	PackedStringArray files = DirAccess::get_files_at(p_dir);
	files.sort();
	for (const String &file : files) {
		if (p_assets_only ? _asset_has_extension(file) : file.get_extension().to_lower() == "json") {
			r_files.push_back(p_dir.path_join(file));
		}
	}
	PackedStringArray dirs = DirAccess::get_directories_at(p_dir);
	dirs.sort();
	for (const String &dir : dirs) {
		if (!dir.begins_with(".")) {
			_asset_collect(p_dir.path_join(dir), r_files, p_assets_only, p_depth + 1);
		}
	}
}

static String _asset_size_text(const String &p_path) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return String();
	}
	return String::humanize_size(file->get_length());
}

PackedStringArray StudioRawAssetsPage::get_asset_folders() {
	PackedStringArray folders;
	for (const char *folder : ASSET_FOLDERS) {
		folders.push_back(folder);
	}
	return folders;
}

PackedStringArray StudioRawAssetsPage::list_asset_files() {
	PackedStringArray files;
	for (const char *folder : ASSET_FOLDERS) {
		_asset_collect(folder, files, true);
	}
	_asset_collect("res://shaders", files, true);
	return files;
}

PackedStringArray StudioRawAssetsPage::find_unused_assets() {
	// Every project JSON, lowercased, as one text to search; plus the Database's own paths.
	PackedStringArray json_files;
	for (const char *dir : REFERENCE_DIRS) {
		_asset_collect(dir, json_files, false);
	}
	String haystack;
	for (const String &path : json_files) {
		haystack += FileAccess::get_file_as_string(path).to_lower() + "\n";
	}
	for (const String &path : StudioDatabasePage::list_referenced_paths()) {
		haystack += path.to_lower() + "\n";
	}
	PackedStringArray unused;
	for (const String &path : list_asset_files()) {
		const String lower = path.to_lower();
		// A full res:// path, or the bare file name (music and SFX may be written as "track.ogg").
		if (!haystack.contains(lower) && !haystack.contains("\"" + lower.get_file() + "\"") && !haystack.contains("/" + lower.get_file()) && !haystack.contains(": " + lower.get_file())) {
			unused.push_back(path);
		}
	}
	return unused;
}

// Auto routing: by extension, then by name hints for images.
String StudioRawAssetsPage::_auto_folder(const String &p_file) {
	const String extension = p_file.get_extension().to_lower();
	const String name = p_file.get_file().to_lower();
	if (extension == "ogv") {
		return "res://cutscenes";
	}
	if (extension == "gdshader") {
		return "res://shaders";
	}
	if (extension == "ogg" || extension == "mp3" || extension == "wav") {
		const bool sfx = extension == "wav" || name.begins_with("sfx") || name.contains("_sfx") || name.contains("se_") || name.contains("click") || name.contains("step");
		return sfx ? "res://sfx" : "res://music";
	}
	if (name.contains("tileset")) {
		return "res://tilesets";
	}
	if (name.contains("char") || name.contains("portrait") || name.contains("_rpg") || name.contains("sprite") || name.contains("npc")) {
		return "res://characters";
	}
	if (name.contains("prop") || name.contains("item") || name.contains("icon")) {
		return "res://props";
	}
	return "res://backgrounds";
}

void StudioRawAssetsPage::_import_pressed() {
	import_dialog->popup_file_dialog();
}

// Copies each picked file into its preset folder. An existing file is kept (the copy gets _2, _3, ...)
// unless Overwrite is on.
void StudioRawAssetsPage::_files_selected(const PackedStringArray &p_paths) {
	const int preset = preset_option->get_selected();
	report_tree->clear();
	TreeItem *root = report_tree->create_item();
	int copied = 0;
	PackedStringArray errors;
	for (const String &source : p_paths) {
		const String folder = preset <= 0 ? _auto_folder(source) : String(ASSET_FOLDERS[preset - 1]);
		if (!DirAccess::dir_exists_absolute(folder)) {
			DirAccess::make_dir_recursive_absolute(folder);
		}
		String target = folder.path_join(source.get_file());
		if (!overwrite_check->is_pressed()) {
			for (int n = 2; FileAccess::exists(target); n++) {
				target = folder.path_join(vformat("%s_%d.%s", source.get_file().get_basename(), n, source.get_extension()));
			}
		}
		const Error err = DirAccess::copy_absolute(source, ProjectSettings::get_singleton()->globalize_path(target));
		TreeItem *item = report_tree->create_item(root);
		item->set_text(0, target);
		item->set_text(1, err == OK ? TTR("imported") : vformat(TTR("failed (error %d)"), err));
		item->set_text(2, source);
		if (err == OK) {
			copied++;
		} else {
			item->set_custom_color(1, Color(1.0, 0.4, 0.4));
			errors.push_back(source.get_file());
		}
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan(); // So the new files import and show up in pickers.
	}
	status_label->set_text(vformat(TTR("Imported %d of %d file(s)."), copied, p_paths.size()) + (errors.is_empty() ? String() : " " + vformat(TTR("Failed: %s"), String(", ").join(errors))));
}

void StudioRawAssetsPage::_scan_pressed() {
	const PackedStringArray all = list_asset_files();
	const PackedStringArray unused = find_unused_assets();
	report_tree->clear();
	TreeItem *root = report_tree->create_item();
	for (const String &path : unused) {
		TreeItem *item = report_tree->create_item(root);
		item->set_text(0, path);
		item->set_text(1, TTR("unused"));
		item->set_custom_color(1, Color(1.0, 0.85, 0.35));
		item->set_text(2, _asset_size_text(path));
	}
	status_label->set_text(unused.is_empty() ? vformat(TTR("All %d asset file(s) are used somewhere."), all.size()) : vformat(TTR("%d of %d asset file(s) aren't mentioned by any scene, map, event, dialogue or Database file. Check before deleting: code and .tres files aren't scanned."), unused.size(), all.size()));
}

void StudioRawAssetsPage::_refresh_folders() {
	const PackedStringArray folders = StudioInstallment::get_folders();
	for (int i = 0; i < folder_status_labels.size() && i < folders.size(); i++) {
		const bool found = DirAccess::dir_exists_absolute(folders[i]);
		folder_status_labels[i]->set_text(vformat("%s - %s", folders[i], found ? TTR("found") : TTR("missing")));
	}
}

void StudioRawAssetsPage::_open_project_folder() {
	const String path = ProjectSettings::get_singleton()->globalize_path("res://");
	const Error err = OS::get_singleton()->shell_show_in_file_manager(path, true);
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't open %s (error %d)."), path, err));
	}
}

void StudioRawAssetsPage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		_refresh_folders();
	}
}

StudioRawAssetsPage::StudioRawAssetsPage() {
	Label *folders_heading = memnew(Label);
	folders_heading->set_text(TTRC("Installment folders"));
	add_child(folders_heading);
	for (const String &folder : StudioInstallment::get_folders()) {
		Label *folder_label = memnew(Label);
		folder_label->set_text(folder);
		add_child(folder_label);
		folder_status_labels.push_back(folder_label);
	}
	Button *open_folder_button = memnew(Button);
	open_folder_button->set_text(TTRC("Open Project Folder"));
	open_folder_button->set_h_size_flags(SIZE_SHRINK_BEGIN);
	open_folder_button->connect(SceneStringName(pressed), callable_mp(this, &StudioRawAssetsPage::_open_project_folder));
	add_child(open_folder_button);

	add_child(memnew(HSeparator));
	Label *heading = memnew(Label);
	heading->set_text(TTRC("Import Assets"));
	add_child(heading);

	HBoxContainer *import_row = memnew(HBoxContainer);
	add_child(import_row);
	Label *preset_label = memnew(Label);
	preset_label->set_text(TTRC("Route to"));
	import_row->add_child(preset_label);
	preset_option = memnew(OptionButton);
	for (const char *label : ASSET_PRESET_LABELS) {
		preset_option->add_item(TTRGET(label));
	}
	preset_option->set_tooltip_text(TTRC("Auto: videos to cutscenes/, .wav and sfx-named audio to sfx/, other audio to music/, images named tileset to tilesets/, images named char / portrait / sprite / npc / _rpg to characters/, prop / item / icon to props/, the rest to backgrounds/."));
	import_row->add_child(preset_option);
	overwrite_check = memnew(CheckBox);
	overwrite_check->set_text(TTRC("Overwrite"));
	overwrite_check->set_tooltip_text(TTRC("Off: a file that's already there is kept, and the import gets _2, _3, ... after its name."));
	import_row->add_child(overwrite_check);
	import_button = memnew(Button);
	import_button->set_text(TTRC("Import Files..."));
	import_button->connect(SceneStringName(pressed), callable_mp(this, &StudioRawAssetsPage::_import_pressed));
	import_row->add_child(import_button);
	scan_button = memnew(Button);
	scan_button->set_text(TTRC("Scan Unused Assets"));
	scan_button->set_tooltip_text(TTRC("Lists files in the asset folders that no scene, map, event, dialogue or Database file mentions."));
	scan_button->connect(SceneStringName(pressed), callable_mp(this, &StudioRawAssetsPage::_scan_pressed));
	import_row->add_child(scan_button);

	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	add_child(status_label);

	report_tree = memnew(Tree);
	report_tree->set_columns(3);
	report_tree->set_hide_root(true);
	report_tree->set_column_titles_visible(true);
	report_tree->set_column_title(0, TTRC("File"));
	report_tree->set_column_title(1, TTRC("Status"));
	report_tree->set_column_title(2, TTRC("Source / Size"));
	report_tree->set_column_expand(1, false);
	report_tree->set_column_custom_minimum_width(1, 120 * EDSCALE);
	report_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	report_tree->set_custom_minimum_size(Size2(0, 200) * EDSCALE);
	add_child(report_tree);

	import_dialog = memnew(EditorFileDialog);
	import_dialog->set_title(TTRC("Import Assets"));
	import_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILES);
	import_dialog->set_access(FileDialog::ACCESS_FILESYSTEM);
	import_dialog->add_filter("*.png, *.jpg, *.jpeg, *.webp, *.svg", TTRC("Images"));
	import_dialog->add_filter("*.ogg, *.mp3, *.wav", TTRC("Audio"));
	import_dialog->add_filter("*.ogv", TTRC("Videos"));
	import_dialog->add_filter("*.gdshader", TTRC("Shaders"));
	import_dialog->connect("files_selected", callable_mp(this, &StudioRawAssetsPage::_files_selected));
	add_child(import_dialog);
}
