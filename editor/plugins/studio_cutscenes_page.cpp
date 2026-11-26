/**************************************************************************/
/*  studio_cutscenes_page.cpp                                             */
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

#include "studio_cutscenes_page.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/themes/editor_scale.h"
#include "scene/gui/aspect_ratio_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/video_stream_player.h"
#include "scene/resources/video_stream.h"
#include "scene/scene_string_names.h"

static constexpr const char *CUTSCENES_DIR = "res://cutscenes";
static constexpr const char *CUTSCENES_DATA_PATH = "res://data/cutscenes.json";
static constexpr int CUTSCENES_SCHEMA_VERSION = 1;

static Dictionary _read_cutscene_data() {
	if (!FileAccess::exists(CUTSCENES_DATA_PATH)) {
		return Dictionary();
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(CUTSCENES_DATA_PATH)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return json->get_data();
}

// {path, title, skippable, volume} with defaults filled in. Unknown keys are kept.
static Dictionary _normalize_cutscene(const Dictionary &p_entry, const String &p_path) {
	Dictionary entry = p_entry.duplicate(true);
	entry["path"] = p_path;
	const Variant title = entry.get("title", Variant());
	entry["title"] = (title.get_type() == Variant::STRING && !String(title).is_empty()) ? String(title) : p_path.get_file().get_basename();
	const Variant skippable = entry.get("skippable", true);
	entry["skippable"] = skippable.get_type() == Variant::BOOL ? bool(skippable) : true;
	const Variant volume = entry.get("volume", 1.0);
	entry["volume"] = CLAMP((volume.get_type() == Variant::INT || volume.get_type() == Variant::FLOAT) ? double(volume) : 1.0, 0.0, 1.0);
	return entry;
}

static String _format_time(double p_seconds) {
	const int total = int(MAX(0.0, p_seconds));
	return vformat("%d:%s", total / 60, String::num_int64(total % 60).pad_zeros(2));
}

Dictionary StudioCutscenesPage::find_cutscene(const String &p_path) {
	const Variant list = _read_cutscene_data().get("cutscenes", Variant());
	if (list.get_type() == Variant::ARRAY) {
		const Array rows = list;
		for (int i = 0; i < rows.size(); i++) {
			if (rows[i].get_type() == Variant::DICTIONARY && String(Dictionary(rows[i]).get("path", "")) == p_path) {
				return _normalize_cutscene(rows[i], p_path);
			}
		}
	}
	return _normalize_cutscene(Dictionary(), p_path);
}

void StudioCutscenesPage::_set_dirty(bool p_dirty) {
	dirty = p_dirty;
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioCutscenesPage::set_dirty_callback(const Callable &p_callback) {
	dirty_callback = p_callback;
}

bool StudioCutscenesPage::save_if_dirty(String &r_summary) {
	if (!dirty) {
		return true;
	}
	if (!_save_cutscenes()) {
		return false;
	}
	r_summary = status_label->get_text();
	return true;
}

void StudioCutscenesPage::_set_status(const String &p_text) {
	status_label->set_text(p_text);
}

Dictionary StudioCutscenesPage::_get_entry() const {
	return (current >= 0 && current < entries.size()) ? Dictionary(entries[current]) : Dictionary();
}

// Every .ogv in res://cutscenes, with its saved settings; then saved entries whose file is gone.
void StudioCutscenesPage::_load() {
	const String previous = _get_entry().get("path", String());
	file_data = _read_cutscene_data();
	Dictionary saved; // path -> entry
	const Variant list = file_data.get("cutscenes", Variant());
	if (list.get_type() == Variant::ARRAY) {
		const Array rows = list;
		for (int i = 0; i < rows.size(); i++) {
			if (rows[i].get_type() == Variant::DICTIONARY) {
				saved[String(Dictionary(rows[i]).get("path", ""))] = rows[i];
			}
		}
	}
	entries = Array();
	PackedStringArray listed;
	if (DirAccess::dir_exists_absolute(CUTSCENES_DIR)) {
		PackedStringArray files = DirAccess::get_files_at(CUTSCENES_DIR);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() != "ogv") {
				continue;
			}
			const String path = String(CUTSCENES_DIR).path_join(file);
			listed.push_back(path);
			entries.push_back(_normalize_cutscene(saved.get(path, Dictionary()), path));
		}
	}
	const Array saved_paths = saved.keys();
	for (int i = 0; i < saved_paths.size(); i++) {
		const String path = saved_paths[i];
		if (!path.is_empty() && !listed.has(path)) {
			Dictionary missing = _normalize_cutscene(saved[path], path);
			missing["_missing"] = true; // Shown greyed; never written back.
			entries.push_back(missing);
		}
	}
	_set_dirty(false);
	_rebuild_list();
	int select = entries.is_empty() ? -1 : 0;
	for (int i = 0; i < entries.size(); i++) {
		if (String(Dictionary(entries[i])["path"]) == previous) {
			select = i;
		}
	}
	_select(select);
	_set_status(DirAccess::dir_exists_absolute(CUTSCENES_DIR) ? vformat(TTR("%d videos in %s."), listed.size(), CUTSCENES_DIR) : TTR("There's no res://cutscenes folder yet. Use \"Initialize Installment\", then add .ogv files."));
}

bool StudioCutscenesPage::_save_cutscenes() {
	Dictionary data = file_data.duplicate(true);
	data["schema_version"] = int(data.get("schema_version", CUTSCENES_SCHEMA_VERSION));
	Array rows;
	for (int i = 0; i < entries.size(); i++) {
		Dictionary row = Dictionary(entries[i]).duplicate(true);
		row.erase("_missing");
		rows.push_back(row);
	}
	data["cutscenes"] = rows;
	if (!DirAccess::dir_exists_absolute("res://data")) {
		DirAccess::make_dir_recursive_absolute("res://data");
	}
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(CUTSCENES_DATA_PATH, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(data, "\t", false) + "\n")) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), CUTSCENES_DATA_PATH, file.is_null() ? err : ERR_FILE_CANT_WRITE));
		return false;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(CUTSCENES_DATA_PATH);
	}
	file_data = data;
	_set_dirty(false);
	_set_status(vformat(TTR("Saved %s."), CUTSCENES_DATA_PATH));
	return true;
}

void StudioCutscenesPage::_rebuild_list() {
	video_list->clear();
	for (int i = 0; i < entries.size(); i++) {
		const Dictionary entry = entries[i];
		const bool missing = entry.has("_missing");
		video_list->add_item(missing ? vformat(TTR("%s (missing file)"), String(entry["title"])) : String(entry["title"]));
		video_list->set_item_tooltip(-1, entry["path"]);
		if (missing) {
			video_list->set_item_custom_fg_color(-1, Color(0.6, 0.6, 0.6));
		}
	}
}

void StudioCutscenesPage::_select(int p_index) {
	current = (p_index >= 0 && p_index < entries.size()) ? p_index : -1;
	if (current >= 0) {
		video_list->select(current);
	} else {
		video_list->deselect_all();
	}
	const Dictionary entry = _get_entry();
	fields->set_visible(!entry.is_empty());
	updating = true;
	path_edit->set_text(entry.get("path", String()));
	title_edit->set_text(entry.get("title", String()));
	skippable_check->set_pressed_no_signal(entry.get("skippable", true));
	volume_spin->set_value_no_signal(entry.get("volume", 1.0));
	updating = false;
	_load_preview();
}

void StudioCutscenesPage::_video_selected(int p_index) {
	_select(p_index);
}

void StudioCutscenesPage::_load_preview() {
	_stop_preview();
	const String path = _get_entry().get("path", String());
	Ref<VideoStream> stream;
	if (!path.is_empty() && !_get_entry().has("_missing") && ResourceLoader::exists(path, "VideoStream")) {
		stream = ResourceLoader::load(path, "VideoStream");
	}
	player->set_stream(stream);
	play_button->set_disabled(stream.is_null());
	timeline->set_editable(stream.is_valid());
	if (stream.is_null() && !path.is_empty()) {
		_set_status(vformat(TTR("Can't load %s as a video. Check that it's an Ogg Theora .ogv and has been imported."), path));
	}
	_update_time();
}

void StudioCutscenesPage::_play_pressed() {
	if (player->get_stream().is_null()) {
		return;
	}
	if (!player->is_playing()) {
		player->play();
		player->set_paused(false);
	} else {
		player->set_paused(!player->is_paused());
	}
	play_button->set_text(player->is_playing() && !player->is_paused() ? TTR("Pause") : TTR("Play"));
	set_process(true);
}

void StudioCutscenesPage::_stop_preview() {
	player->stop();
	play_button->set_text(TTR("Play"));
	set_process(false);
}

// Dragging or clicking the timeline seeks. While a drag is held, the playhead doesn't fight it.
void StudioCutscenesPage::_timeline_changed(double p_value) {
	if (updating || player->get_stream().is_null()) {
		return;
	}
	if (!player->is_playing()) {
		player->play(); // Seeking needs a running stream; stay paused on the new frame.
		player->set_paused(true);
		play_button->set_text(TTR("Play"));
		set_process(true);
	}
	player->set_stream_position(p_value);
	_update_time();
}

void StudioCutscenesPage::_timeline_drag_started() {
	scrubbing = true;
}

void StudioCutscenesPage::_timeline_drag_ended(bool p_value_changed) {
	scrubbing = false;
}

void StudioCutscenesPage::_update_time() {
	const double length = player->get_stream().is_valid() ? player->get_stream_length() : 0.0;
	const double position = player->is_playing() ? player->get_stream_position() : 0.0;
	updating = true;
	timeline->set_max(MAX(0.01, length));
	if (!scrubbing) {
		timeline->set_value(position);
	}
	updating = false;
	time_label->set_text(vformat("%s / %s", _format_time(position), _format_time(length)));
}

void StudioCutscenesPage::_title_changed(const String &p_text) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty()) {
		return;
	}
	entry["title"] = p_text.strip_edges();
	video_list->set_item_text(current, entry.has("_missing") ? vformat(TTR("%s (missing file)"), String(entry["title"])) : String(entry["title"]));
	_set_dirty(true);
}

void StudioCutscenesPage::_skippable_toggled(bool p_pressed) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty()) {
		return;
	}
	entry["skippable"] = p_pressed;
	_set_dirty(true);
}

void StudioCutscenesPage::_volume_changed(double p_value) {
	Dictionary entry = _get_entry();
	if (updating || entry.is_empty()) {
		return;
	}
	entry["volume"] = p_value;
	player->set_volume(p_value); // Hear the new level in the preview straight away.
	_set_dirty(true);
}

void StudioCutscenesPage::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (!is_visible_in_tree()) {
				_stop_preview(); // Leaving the tab stops the preview and its sound.
			} else if (!dirty) {
				_load(); // Pick up new or removed videos. Unsaved edits are kept.
			}
		} break;
		case NOTIFICATION_PROCESS: {
			_update_time();
			if (!player->is_playing()) {
				play_button->set_text(TTR("Play"));
				set_process(false); // The video finished.
			}
		} break;
	}
}

StudioCutscenesPage::StudioCutscenesPage() {
	// Three framed columns with draggable splits: videos, preview, settings.
	HSplitContainer *columns = StudioUI::make_columns();
	add_child(columns);

	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	columns->add_child(StudioUI::frame(left));
	Label *list_heading = memnew(Label);
	list_heading->set_text(TTRC("Cutscenes (res://cutscenes)"));
	left->add_child(list_heading);
	video_list = memnew(ItemList);
	video_list->set_v_size_flags(SIZE_EXPAND_FILL);
	video_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioCutscenesPage::_video_selected));
	left->add_child(video_list);
	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);

	VBoxContainer *center = memnew(VBoxContainer);
	center->set_h_size_flags(SIZE_EXPAND_FILL);
	center->set_stretch_ratio(2);
	columns->add_child(StudioUI::frame(center));
	AspectRatioContainer *video_frame = memnew(AspectRatioContainer);
	video_frame->set_ratio(16.0 / 9.0);
	video_frame->set_stretch_mode(AspectRatioContainer::STRETCH_FIT);
	video_frame->set_v_size_flags(SIZE_EXPAND_FILL);
	// The video over its transport bar, with a draggable split.
	VSplitContainer *center_split = memnew(VSplitContainer);
	center_split->set_v_size_flags(SIZE_EXPAND_FILL);
	center->add_child(center_split);
	center_split->add_child(StudioUI::frame(video_frame));
	player = memnew(VideoStreamPlayer);
	player->set_expand(true);
	player->set_custom_minimum_size(Size2(320, 180) * EDSCALE);
	video_frame->add_child(player);

	HBoxContainer *transport = memnew(HBoxContainer);
	VBoxContainer *below_video = memnew(VBoxContainer);
	center_split->add_child(below_video);
	below_video->add_child(StudioUI::frame(transport));
	play_button = memnew(Button);
	play_button->set_text(TTRC("Play"));
	play_button->set_custom_minimum_size(Size2(80, 0) * EDSCALE);
	play_button->connect(SceneStringName(pressed), callable_mp(this, &StudioCutscenesPage::_play_pressed));
	transport->add_child(play_button);
	timeline = memnew(HSlider);
	timeline->set_h_size_flags(SIZE_EXPAND_FILL);
	timeline->set_v_size_flags(SIZE_SHRINK_CENTER);
	timeline->set_step(0.01);
	timeline->connect(SceneStringName(value_changed), callable_mp(this, &StudioCutscenesPage::_timeline_changed));
	timeline->connect("drag_started", callable_mp(this, &StudioCutscenesPage::_timeline_drag_started));
	timeline->connect("drag_ended", callable_mp(this, &StudioCutscenesPage::_timeline_drag_ended));
	transport->add_child(timeline);
	time_label = memnew(Label);
	time_label->set_custom_minimum_size(Size2(90, 0) * EDSCALE);
	transport->add_child(time_label);

	VBoxContainer *right = memnew(VBoxContainer);
	right->set_custom_minimum_size(Size2(260, 0) * EDSCALE);
	columns->add_child(StudioUI::frame(right));
	Label *settings_heading = memnew(Label);
	settings_heading->set_text(TTRC("Cutscene Settings"));
	right->add_child(settings_heading);
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	right->add_child(grid);
	fields = grid;
	const auto add_row = [&](const String &p_label, Control *p_field) {
		Label *label = memnew(Label);
		label->set_text(p_label);
		grid->add_child(label);
		p_field->set_h_size_flags(SIZE_EXPAND_FILL);
		grid->add_child(p_field);
	};
	path_edit = memnew(LineEdit);
	path_edit->set_editable(false);
	add_row(TTRC("File"), path_edit);
	title_edit = memnew(LineEdit);
	title_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioCutscenesPage::_title_changed));
	add_row(TTRC("Title"), title_edit);
	skippable_check = memnew(CheckBox);
	skippable_check->set_text(TTRC("E / Enter / Space can skip it"));
	skippable_check->connect(SceneStringName(toggled), callable_mp(this, &StudioCutscenesPage::_skippable_toggled));
	add_row(TTRC("Skippable"), skippable_check);
	HBoxContainer *volume_row = memnew(HBoxContainer);
	HSlider *volume_slider = memnew(HSlider);
	volume_slider->set_h_size_flags(SIZE_EXPAND_FILL);
	volume_slider->set_v_size_flags(SIZE_SHRINK_CENTER);
	volume_row->add_child(volume_slider);
	volume_spin = memnew(SpinBox);
	volume_spin->set_min(0.0);
	volume_spin->set_max(1.0);
	volume_spin->set_step(0.01);
	volume_spin->share(volume_slider); // The slider takes the SpinBox's range and value.
	volume_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioCutscenesPage::_volume_changed));
	volume_row->add_child(volume_spin);
	add_row(TTRC("Volume"), volume_row);

	set_process(false);
	_select(-1);
}
