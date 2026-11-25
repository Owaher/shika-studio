/**************************************************************************/
/*  studio_editor_plugin.cpp                                              */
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

#include "studio_editor_plugin.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/editor_main_screen.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_characters_page.h"
#include "editor/plugins/studio_maps_page.h"
#include "editor/plugins/studio_story_page.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/control.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/tab_bar.h"
#include "scene/scene_string_names.h"

static constexpr const char *STUDIO_PROJECT_PATH = "res://data/studio_project.json";
static constexpr int STUDIO_SCHEMA_VERSION = 1;

// Created by "Initialize Installment" and listed on the Assets page.
static constexpr const char *INSTALLMENT_FOLDERS[] = {
	"res://backgrounds",
	"res://characters",
	"res://dialogue",
	"res://music",
	"res://cutscenes",
	"res://scenes",
	"res://maps",
	"res://data",
};

// Installment IDs are short lowercase identifiers such as "rm". They prefix readable IDs like rm_ch01_scene_dorm_room.
static bool _is_valid_installment_id(const String &p_id) {
	return p_id.is_valid_ascii_identifier() && p_id == p_id.to_lower();
}

// Writes p_data as tab-indented JSON in insertion order. Never overwrites an existing file.
static Error _write_json_if_missing(const String &p_path, const Dictionary &p_data) {
	if (FileAccess::exists(p_path)) {
		return OK;
	}
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return err != OK ? err : ERR_CANT_CREATE;
	}
	if (!file->store_string(JSON::stringify(p_data, "\t", false) + "\n")) {
		return ERR_FILE_CANT_WRITE;
	}
	return OK;
}

void StudioEditorPlugin::_nav_tab_changed(int p_tab) {
	for (int i = 0; i < pages.size(); i++) {
		pages[i]->set_visible(i == p_tab);
	}
	if (p_tab == PAGE_ASSETS) {
		_refresh_installment_view();
	}
}

void StudioEditorPlugin::_apply_studio_docks() {
	if (!studio_active) {
		return;
	}
	// "Godot Advanced" off hides the side docks. Uses distraction-free mode so the
	// editor's own toggle and shortcut stay in sync. The bottom panel is never hidden.
	EditorNode::get_singleton()->set_distraction_free_mode(!advanced_button->is_pressed());
}

void StudioEditorPlugin::_advanced_toggled(bool p_pressed) {
	_apply_studio_docks();
}

void StudioEditorPlugin::_distraction_free_mode_changed(bool p_enabled) {
	// Keep the button in sync if distraction-free mode is toggled another way while in Studio.
	if (studio_active) {
		advanced_button->set_pressed_no_signal(!p_enabled);
	}
}

Control *StudioEditorPlugin::_create_assets_page() {
	VBoxContainer *assets_page = memnew(VBoxContainer);

	Label *heading = memnew(Label);
	heading->set_text(TTRC("Installment folders"));
	assets_page->add_child(heading);

	for (const char *folder : INSTALLMENT_FOLDERS) {
		Label *folder_label = memnew(Label);
		folder_label->set_text(folder);
		assets_page->add_child(folder_label);
		folder_status_labels.push_back(folder_label);
	}

	Button *open_folder_button = memnew(Button);
	open_folder_button->set_text(TTRC("Open Project Folder"));
	open_folder_button->set_h_size_flags(Control::SIZE_SHRINK_BEGIN);
	open_folder_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEditorPlugin::_open_project_folder));
	assets_page->add_child(open_folder_button);

	return assets_page;
}

void StudioEditorPlugin::_refresh_installment_view() {
	// Assets page: show whether each installment folder exists.
	for (int i = 0; i < folder_status_labels.size(); i++) {
		const String folder = INSTALLMENT_FOLDERS[i];
		const bool found = DirAccess::dir_exists_absolute(folder);
		folder_status_labels[i]->set_text(vformat("%s - %s", folder, found ? TTR("found") : TTR("missing")));
	}

	// Status bar: show the active installment, or the initialize form if there is none.
	bool show_form = false;
	String active_installment_id;
	if (!FileAccess::exists(STUDIO_PROJECT_PATH)) {
		installment_label->set_text(TTR("No installment in this project."));
		show_form = true;
	} else {
		Ref<JSON> json;
		json.instantiate();
		Variant data;
		if (json->parse(FileAccess::get_file_as_string(STUDIO_PROJECT_PATH)) == OK) {
			data = json->get_data();
		}
		const Dictionary project = data.get_type() == Variant::DICTIONARY ? Dictionary(data) : Dictionary();
		const Variant id = project.get("installment_id", Variant());
		if (id.get_type() == Variant::STRING && _is_valid_installment_id(id)) {
			active_installment_id = id;
			const String title = project.get("title", String());
			const int chapter = project.get("current_chapter", 1);
			installment_label->set_text(vformat(TTR("Installment: %s | %s | Chapter %d"), String(id), title, chapter));
		} else {
			installment_label->set_text(vformat(TTR("%s can't be read. Fix or delete it, then reopen the Studio tab."), STUDIO_PROJECT_PATH));
		}
	}
	installment_id_edit->set_visible(show_form);
	initialize_button->set_visible(show_form);
	if (characters_page) {
		characters_page->set_installment_id(active_installment_id); // Prefix for new character IDs.
	}
	if (story_page) {
		story_page->set_installment_id(active_installment_id); // Prefix for new scene IDs.
	}
	if (maps_page) {
		maps_page->set_installment_id(active_installment_id); // Prefix for new map IDs.
	}
}

void StudioEditorPlugin::_initialize_installment() {
	const String installment_id = installment_id_edit->get_text().strip_edges();
	if (!_is_valid_installment_id(installment_id)) {
		EditorNode::get_singleton()->show_warning(TTR("The installment ID must use lowercase letters, digits, or underscores, and can't start with a digit (for example \"rm\")."));
		return;
	}
	if (FileAccess::exists(STUDIO_PROJECT_PATH)) {
		_refresh_installment_view(); // Already initialized; never overwrite.
		return;
	}

	for (const char *folder : INSTALLMENT_FOLDERS) {
		const Error err = DirAccess::make_dir_recursive_absolute(folder);
		if (err != OK && err != ERR_ALREADY_EXISTS) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't create the folder %s (error %d)."), folder, err));
			_refresh_installment_view();
			return;
		}
	}

	// Matches the record written by Studio > Characters (see STUDIO_SPEC.md, "Character data decisions").
	Dictionary idle_example;
	idle_example["name"] = "idle";
	idle_example["row"] = 0;
	idle_example["start_frame"] = 0;
	idle_example["frame_count"] = 4;
	idle_example["fps"] = 8;
	idle_example["frames"] = Array();
	Array animation_examples;
	animation_examples.push_back(idle_example);

	Dictionary expression_examples;
	expression_examples["neutral"] = 0;
	expression_examples["happy"] = 1;
	expression_examples["sad"] = 2;
	expression_examples["confused"] = 3;

	Dictionary character_example;
	character_example["id"] = installment_id + "_char_nova";
	character_example["display_name"] = "Nova";
	character_example["sprite_sheet"] = "res://characters/nova_sprites.png";
	character_example["columns"] = 13;
	character_example["rows"] = 4;
	character_example["fps"] = 8;
	character_example["flip_left"] = true;
	character_example["animations"] = animation_examples;
	character_example["portrait_sheet"] = "res://characters/nova_portraits.png";
	character_example["expressions"] = expression_examples;
	character_example["voices"] = Dictionary();
	character_example["rpg_sprite_sheet"] = "";
	character_example["rpg_columns"] = 3;
	character_example["rpg_rows"] = 4;
	character_example["notes"] = "";

	Dictionary characters;
	characters["schema_version"] = STUDIO_SCHEMA_VERSION;
	characters["_comment"] = "Character registry. Add one entry per character to \"characters\". \"_example\" shows the fields and is ignored by Studio.";
	characters["_example"] = character_example;
	characters["characters"] = Array();

	Dictionary flag_example;
	flag_example[installment_id + "_ch01_met_nova"] = false;

	Dictionary flags;
	flags["schema_version"] = STUDIO_SCHEMA_VERSION;
	flags["_comment"] = "Named story switches. Each key is a readable flag ID; the value is its starting state (true or false).";
	flags["_example"] = flag_example;
	flags["flags"] = Dictionary();

	Dictionary project;
	project["installment_id"] = installment_id;
	project["title"] = installment_id.to_upper();
	project["current_chapter"] = 1;
	project["schema_version"] = STUDIO_SCHEMA_VERSION;

	// studio_project.json goes last: it marks the installment as initialized only after everything else exists.
	const String paths[] = { "res://data/characters.json", "res://data/flags.json", STUDIO_PROJECT_PATH };
	const Dictionary contents[] = { characters, flags, project };
	for (int i = 0; i < 3; i++) {
		const Error err = _write_json_if_missing(paths[i], contents[i]);
		if (err != OK) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), paths[i], err));
			_refresh_installment_view();
			return;
		}
	}

	EditorFileSystem *efs = EditorFileSystem::get_singleton();
	if (efs && !efs->is_scanning()) {
		efs->scan(); // Show the new folders and files in the FileSystem dock.
	}
	_refresh_installment_view();
}

void StudioEditorPlugin::_installment_id_submitted(const String &p_text) {
	_initialize_installment();
}

void StudioEditorPlugin::_open_project_folder() {
	const String path = ProjectSettings::get_singleton()->globalize_path("res://");
	const Error err = OS::get_singleton()->shell_show_in_file_manager(path, true);
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't open %s (error %d)."), path, err));
	}
}

// A map trigger's "Edit Dialogue": show the Story tab in Dialogue Script mode for that dialogue.
// The Maps page passes both IDs as Strings (the map ID via _get_string(map, "id")).
void StudioEditorPlugin::_edit_dialogue_from_map(const String &p_dialogue_id, const String &p_map_id) {
	nav_tabs->set_current_tab(PAGE_STORY); // Emits tab_changed, which shows the Story page.
	story_page->edit_dialogue(p_dialogue_id, p_map_id);
}

void StudioEditorPlugin::make_visible(bool p_visible) {
	main_vbox->set_visible(p_visible);

	if (p_visible) {
		_refresh_installment_view();
		studio_active = true;
		distraction_free_before_studio = EditorNode::get_singleton()->is_distraction_free_mode_enabled();
		// Deferred: EditorMainScreen::select() calls update_distraction_free_mode() after this.
		callable_mp(this, &StudioEditorPlugin::_apply_studio_docks).call_deferred();
	} else if (studio_active) {
		studio_active = false;
		EditorNode::get_singleton()->set_distraction_free_mode(distraction_free_before_studio);
	}
}

StudioEditorPlugin::StudioEditorPlugin() {
	main_vbox = memnew(VBoxContainer);
	main_vbox->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	EditorNode::get_singleton()->get_editor_main_screen()->get_control()->add_child(main_vbox);
	main_vbox->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	main_vbox->hide();

	// Top navigation bar: sub-tabs on the left, "Godot Advanced" toggle on the right.
	HBoxContainer *nav_bar = memnew(HBoxContainer);
	main_vbox->add_child(nav_bar);

	nav_tabs = memnew(TabBar);
	nav_tabs->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	nav_bar->add_child(nav_tabs);

	advanced_button = memnew(Button);
	advanced_button->set_text(TTRC("Godot Advanced"));
	advanced_button->set_toggle_mode(true);
	advanced_button->set_tooltip_text(TTRC("Show Godot's side docks (Scene, Inspector, FileSystem) while in the Studio tab."));
	advanced_button->connect(SceneStringName(toggled), callable_mp(this, &StudioEditorPlugin::_advanced_toggled));
	nav_bar->add_child(advanced_button);

	// Installment status bar: active installment, or an ID box and "Initialize Installment".
	HBoxContainer *installment_bar = memnew(HBoxContainer);
	main_vbox->add_child(installment_bar);

	installment_label = memnew(Label);
	installment_bar->add_child(installment_label);

	installment_id_edit = memnew(LineEdit);
	installment_id_edit->set_text("rm");
	installment_id_edit->set_placeholder(TTRC("Installment ID"));
	installment_id_edit->set_custom_minimum_size(Size2(120, 0) * EDSCALE);
	installment_id_edit->connect("text_submitted", callable_mp(this, &StudioEditorPlugin::_installment_id_submitted));
	installment_bar->add_child(installment_id_edit);

	initialize_button = memnew(Button);
	initialize_button->set_text(TTRC("Initialize Installment"));
	initialize_button->set_tooltip_text(TTRC("Create the installment folders and starter data files in res://. Existing files are never overwritten."));
	initialize_button->connect(SceneStringName(pressed), callable_mp(this, &StudioEditorPlugin::_initialize_installment));
	installment_bar->add_child(initialize_button);

	// Page host: one placeholder panel per sub-tab, stacked; only the current one is visible.
	Control *page_host = memnew(Control);
	page_host->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main_vbox->add_child(page_host);

	const char *page_names[PAGE_MAX] = {
		TTRC("Story"),
		TTRC("Maps"),
		TTRC("Database"),
		TTRC("Characters"),
		TTRC("Assets"),
		TTRC("Cutscenes"),
		TTRC("Play"),
	};
	for (int i = 0; i < PAGE_MAX; i++) {
		nav_tabs->add_tab(page_names[i]);

		Control *page = nullptr;
		if (i == PAGE_STORY) {
			story_page = memnew(StudioStoryPage);
			page = story_page;
		} else if (i == PAGE_MAPS) {
			maps_page = memnew(StudioMapsPage);
			maps_page->set_edit_dialogue_callback(callable_mp(this, &StudioEditorPlugin::_edit_dialogue_from_map));
			page = maps_page;
		} else if (i == PAGE_ASSETS) {
			page = _create_assets_page();
		} else if (i == PAGE_CHARACTERS) {
			characters_page = memnew(StudioCharactersPage);
			page = characters_page;
		} else {
			Label *placeholder = memnew(Label);
			placeholder->set_text(String(page_names[i]) + "\n(placeholder)");
			placeholder->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
			placeholder->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
			page = placeholder;
		}
		page_host->add_child(page);
		page->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		pages.push_back(page);
	}
	nav_tabs->connect("tab_changed", callable_mp(this, &StudioEditorPlugin::_nav_tab_changed));
	// Show only page 0 (Story) at launch, matching the TabBar's initial current tab.
	_nav_tab_changed(nav_tabs->get_current_tab());

	EditorNode::get_singleton()->connect("distraction_free_mode_changed", callable_mp(this, &StudioEditorPlugin::_distraction_free_mode_changed));
}
