/**************************************************************************/
/*  studio_kimya_timeline_page.h                                          */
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

#include "core/templates/hash_map.h"
#include "editor/plugins/studio_kimya_graph.h"
#include "editor/plugins/studio_kimya_timeline.h"
#include "scene/gui/box_container.h"

class AspectRatioContainer;
class AudioStreamPlayer;
class Button;
class CheckBox;
class EditorFileDialog;
class Label;
class LineEdit;
class OptionButton;
class SpinBox;
class StudioPropViewport;

// The Timeline page's tracks: a ruler, the Video / Shot track (drag a clip to reorder, its edges to trim,
// double-click to open) and the Audio track (waveform and beat markers).
class StudioKimyaTracks : public Control {
	GDCLASS(StudioKimyaTracks, Control);

	enum DragMode {
		DRAG_NONE,
		DRAG_PLAYHEAD,
		DRAG_CLIP,
		DRAG_IN,
		DRAG_OUT,
		DRAG_MARKER,
		DRAG_PAN,
	};

	Dictionary data; // Shared with the page.
	Vector<float> peaks; // 0..1 across the whole audio file; empty draws placeholder bars.
	double audio_length = 0.0;
	double time = 0.0;
	double fps = 12.0;
	double pixels_per_second = 60.0;
	double view_start = 0.0; // Seconds at the left edge.
	int selected_clip = -1;
	int selected_marker = -1;
	DragMode drag = DRAG_NONE;
	bool drag_moved = false;
	real_t press_x = 0.0;
	real_t mouse_x = 0.0;
	double drag_origin = 0.0; // The dragged in / out value at the press.

	Callable seek_callback; // (seconds)
	Callable changed_callback; // ()
	Callable open_callback; // (shot path)

	Array _clips() const;
	Array _markers() const;
	real_t _gutter() const;
	real_t _time_to_x(double p_time) const;
	double _x_to_time(real_t p_x) const;
	int _clip_at(real_t p_x, int &r_edge) const; // r_edge: -1 the left edge, 1 the right, 0 the body.
	int _marker_at(real_t p_x) const;
	int _drop_index(real_t p_x) const;
	void _trim(real_t p_x);
	void _changed();

protected:
	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	void set_data(const Dictionary &p_data, double p_fps);
	void set_audio(const Vector<float> &p_peaks, double p_length);
	void set_time(double p_time);
	int get_selected_clip() const { return selected_clip; }
	bool delete_selection(); // The selected marker or clip.
	void set_callbacks(const Callable &p_seek, const Callable &p_changed, const Callable &p_open);

	StudioKimyaTracks();
};

// Kimya > Timeline: shots in order against the music, with a live preview of the active shot across cuts.
// Saved through Save All.
class StudioKimyaTimelinePage : public VBoxContainer {
	GDCLASS(StudioKimyaTimelinePage, VBoxContainer);

	Dictionary data;
	bool loaded = false;
	bool dirty = false;
	bool updating = false; // Fields are being filled from data.
	Callable dirty_callback;
	Callable open_shot_callback;

	double fps = 12.0;
	double time = 0.0; // Always a whole frame.
	double clock = 0.0;
	bool playing = false;
	int video_generation = 0;

	// The shot on screen.
	HashMap<String, Dictionary> shots; // Read from disk; dropped when the page is shown again.
	String live_path;
	Dictionary live_shot;
	StudioKimyaGraph::Build live;

	double audio_length = 0.0;
	String audio_loaded; // The path the player and waveform were made from.

	OptionButton *shot_option = nullptr;
	Button *play_button = nullptr;
	Label *time_label = nullptr;
	Label *status_label = nullptr;
	Label *clip_label = nullptr;
	LineEdit *audio_edit = nullptr;
	SpinBox *offset_spin = nullptr;
	SpinBox *bpm_spin = nullptr;
	CheckBox *snap_check = nullptr;
	EditorFileDialog *audio_dialog = nullptr;
	AudioStreamPlayer *player = nullptr;
	AspectRatioContainer *viewer_frame = nullptr;
	StudioPropViewport *viewport = nullptr;
	StudioKimyaTracks *tracks = nullptr;

	void _load();
	void _refresh_view(); // Project output, shot list, fields, audio and preview.
	void _refresh_fields();
	void _set_dirty();
	void _tracks_changed();
	void _load_audio();
	double scrub_left = 0.0; // Seconds of the current scrub snippet still to play.
	void _scrub(double p_time); // The playhead dragged: seek, and play a moment of the music there.
	double _length() const; // The clips, else the audio.
	void _seek(double p_time);
	void _show_time();
	void _apply_preview();
	void _play_pressed();
	void _stop_pressed();
	void _sync_audio();
	void _add_clip_pressed();
	void _delete_pressed();
	void _marker_pressed();
	void _grid_pressed();
	void _clear_markers_pressed();
	void _choose_audio_pressed();
	void _audio_chosen(const String &p_path);
	void _audio_submitted(const String &p_text);
	void _offset_changed(double p_value);
	void _bpm_changed(double p_value);
	void _snap_toggled(bool p_pressed);
	void _open_shot(const String &p_path);

	// Kimya Phase 7: undo (whole snapshots of data; a drag is one step) and splitting.
	static constexpr int HISTORY_LIMIT = 100;
	Vector<Dictionary> undo_stack;
	Vector<Dictionary> redo_stack;
	Dictionary committed; // data as of the last undo step.
	bool history_pending = false;
	void _reset_history();
	void _commit_history();
	void _restore(const Dictionary &p_data);
	void _undo();
	void _redo();
	void _split_pressed();

protected:
	void _notification(int p_what);
	// Space, M, Delete, S / Ctrl+B and undo while the page is shown and no field has the focus.
	virtual void input(const Ref<InputEvent> &p_event) override;

public:
	void set_dirty_callback(const Callable &p_callback) { dirty_callback = p_callback; }
	void set_open_shot_callback(const Callable &p_callback) { open_shot_callback = p_callback; }
	bool has_unsaved_changes() const { return dirty; }
	bool save_if_dirty(String &r_summary);

	StudioKimyaTimelinePage();
};
