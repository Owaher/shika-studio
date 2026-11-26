/**************************************************************************/
/*  studio_cutscenes_page.h                                               */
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

class Button;
class CheckBox;
class HSlider;
class ItemList;
class Label;
class LineEdit;
class SpinBox;
class VideoStreamPlayer;

// Studio > Cutscenes: the .ogv videos in res://cutscenes with their settings in
// res://data/cutscenes.json (see STUDIO_SPEC.md, "Cutscene decisions"), and a preview player.
class StudioCutscenesPage : public HBoxContainer {
	GDCLASS(StudioCutscenesPage, HBoxContainer);

	// Data. `entries` holds one {path, title, skippable, volume} per listed video, then entries whose
	// file is gone (kept, so a renamed file can be fixed). `file_data` is the whole file.
	Dictionary file_data;
	Array entries;
	bool dirty = false;
	Callable dirty_callback; // Tells the Studio plugin to refresh this tab's " *" marker.
	bool updating = false;
	int current = -1;
	bool scrubbing = false;

	ItemList *video_list = nullptr;
	Label *status_label = nullptr;
	VideoStreamPlayer *player = nullptr;
	Button *play_button = nullptr;
	HSlider *timeline = nullptr;
	Label *time_label = nullptr;
	Control *fields = nullptr;
	LineEdit *path_edit = nullptr; // Read-only.
	LineEdit *title_edit = nullptr;
	CheckBox *skippable_check = nullptr;
	SpinBox *volume_spin = nullptr;

	void _set_dirty(bool p_dirty);
	void _set_status(const String &p_text);
	Dictionary _get_entry() const;
	void _load();
	bool _save_cutscenes(); // False when saving was refused; the reason is already shown.
	void _rebuild_list();
	void _select(int p_index);
	void _video_selected(int p_index);
	void _load_preview();
	void _play_pressed();
	void _stop_preview();
	void _timeline_changed(double p_value);
	void _timeline_drag_started();
	void _timeline_drag_ended(bool p_value_changed);
	void _update_time();
	void _title_changed(const String &p_text);
	void _skippable_toggled(bool p_pressed);
	void _volume_changed(double p_value);

protected:
	void _notification(int p_what);

public:
	// The settings for the video at p_path ({path, title, skippable, volume}), with the defaults when
	// cutscenes.json has no entry for it. Used by the Play tab.
	static Dictionary find_cutscene(const String &p_path);

	// Studio > Save All (Ctrl+S): saves cutscenes.json if it has unsaved edits. Returns false when
	// saving was refused (the reason is already shown); r_summary gets the status line.
	bool save_if_dirty(String &r_summary);
	bool has_unsaved_changes() const { return dirty; }
	// Called with no arguments whenever the unsaved state changes.
	void set_dirty_callback(const Callable &p_callback);

	StudioCutscenesPage();
};
