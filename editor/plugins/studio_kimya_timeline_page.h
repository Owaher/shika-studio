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
#include "editor/plugins/studio_kimya_video.h"
#include "scene/gui/box_container.h"

class AspectRatioContainer;
class PopupPanel;
class StudioKimyaClipInspector;
class StudioKimyaCompositor;
class Button;
class CheckBox;
class ConfirmationDialog;
class EditorFileDialog;
class Label;
class LineEdit;
class OptionButton;
class PopupMenu;
class StudioDragNumber;
class StudioKimyaDock;
class TextureRect;

// The Timeline page's tracks: a ruler, the video tracks (top one first) and the audio tracks, each with a header
// (name, Mute, Solo). Drag clips to move them (also between tracks), their edges to trim; a drop or trim over
// another clip overwrites it. Right-click for the menu, double-click a shot clip to open it.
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
		DRAG_MARQUEE,
	};

	Dictionary data; // Shared with the page.
	HashMap<String, Vector<float>> peaks; // Waveforms by audio path, 0..1; missing draws placeholder bars.
	double time = 0.0;
	double fps = 12.0;
	double pixels_per_second = 60.0;
	double view_start = 0.0; // Seconds at the left edge.
	real_t scroll = 0.0; // Vertical, when there are more tracks than fit.
	String selected_clip;
	String selected_track;
	int selected_marker = -1;
	DragMode drag = DRAG_NONE;
	bool drag_moved = false;
	Point2 press;
	Point2 mouse;
	HashMap<String, Dictionary> originals; // The dragged clips as they were at the press, by ID.
	PackedStringArray selection; // Every selected clip; selected_clip is the one last clicked.
	PackedStringArray marquee_base; // What a Shift box adds to.
	bool blade = false;
	bool linked = true; // Edits reach a clip's link partners.
	Callable beats_callback; // (screen position): the ruler's Beats label.

	Callable seek_callback; // (seconds)
	Callable changed_callback; // ()
	Callable open_callback; // (clip id)
	Callable menu_callback; // (screen position, seconds, track id, clip id)
	Callable resized_callback; // (clip id): a trim drag ended.
	Callable rename_callback; // (track id)

	Array _clips() const;
	Array _tracks() const;
	Array _markers() const;
	Vector<Dictionary> _rows() const; // Video tracks, then audio tracks.
	real_t _gutter() const;
	real_t _time_to_x(double p_time) const;
	double _x_to_time(real_t p_x) const;
	real_t _row_height(const Dictionary &p_track) const;
	real_t _row_top(const String &p_track_id) const;
	String _track_at(real_t p_y) const;
	String _clip_at(const Point2 &p_position, int &r_edge) const; // r_edge: -1 the left edge, 1 the right, 0 the body.
	int _marker_at(real_t p_x) const;
	Rect2 _flag_rect(const String &p_track_id, int p_flag) const; // The header's M (0), S (1) or L (2) box.
	double _snap(double p_time, const PackedStringArray &p_exclude) const; // Beats, clip edges, the playhead, else whole frames.
	// Where the dragged clips would land: the time they all shift by and each one's track.
	void _move_targets(double &r_shift, HashMap<String, String> &r_tracks) const;
	PackedStringArray _with_links(const PackedStringArray &p_ids) const;
	bool _any_locked(const PackedStringArray &p_ids) const;
	Rect2 _marquee_rect() const;
	void _draw_clip(const Dictionary &p_clip, const Rect2 &p_box, bool p_selected, const Ref<Font> &p_font, int p_font_size);
	void _trim();
	void _changed();

protected:
	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	void set_data(const Dictionary &p_data, double p_fps);
	void set_peaks(const String &p_path, const Vector<float> &p_peaks) { peaks[p_path] = p_peaks; }
	bool has_peaks(const String &p_path) const { return peaks.has(p_path); }
	void clear_peaks() { peaks.clear(); }
	PackedStringArray get_selection() const { return selection; }
	void set_selection(const PackedStringArray &p_ids);
	void set_blade(bool p_blade);
	void set_linked(bool p_linked) { linked = p_linked; }
	bool is_linked() const { return linked; }
	void set_beats_callback(const Callable &p_callback) { beats_callback = p_callback; }
	void set_time(double p_time);
	String get_selected_clip() const { return selected_clip; }
	String get_selected_track() const { return selected_track; }
	void select_clip(const String &p_id);
	// The time and track under a global position (the track may be "").
	void locate(const Point2 &p_global, double &r_time, String &r_track) const;
	bool delete_selection(); // The selected marker or clip.
	void set_callbacks(const Callable &p_seek, const Callable &p_changed, const Callable &p_open, const Callable &p_menu, const Callable &p_resized, const Callable &p_rename);

	StudioKimyaTracks();
};

// Kimya > Timeline: shots, videos and audio on tracks, with a live preview across cuts. Saved through Save All.
class StudioKimyaTimelinePage : public VBoxContainer {
	GDCLASS(StudioKimyaTimelinePage, VBoxContainer);

	Dictionary data;
	bool loaded = false;
	bool dirty = false;
	Callable dirty_callback;
	Callable open_shot_callback; // (shot path, clip id, shot seconds)
	Callable create_shot_callback; // () -> shot path, "" when it couldn't be made.
	Callable get_duration_callback; // (shot path) -> seconds.
	Callable set_duration_callback; // (shot path, seconds)

	double fps = 12.0;
	double time = 0.0; // Always a whole frame.
	double clock = 0.0;
	bool playing = false;
	int video_generation = 0;
	double scrub_left = 0.0; // Seconds of the current scrub snippet still to play.
	Callable send_callback; // (media path): a new Nodes shot showing it.

	StudioKimyaCompositor *compositor = nullptr; // Draws the picture, as Deliver does.

	Array clipboard; // Copied clips.
	double menu_time = 0.0;
	String menu_track;
	String menu_clip;

	OptionButton *shot_option = nullptr;
	Button *play_button = nullptr;
	Label *time_label = nullptr;
	Label *status_label = nullptr;
	Label *clip_label = nullptr;
	StudioDragNumber *bpm_spin = nullptr;
	StudioKimyaClipInspector *inspector = nullptr;
	String inspected; // The clip the inspector shows.
	void _refresh_inspector();
	void _inspector_changed();
	PopupPanel *beats_popup = nullptr;
	Button *blade_button = nullptr;
	Button *select_button = nullptr;
	Button *snap_button = nullptr;
	Button *link_button = nullptr;
	void _set_blade(bool p_blade);
	void _snapping_toggled(bool p_on);
	void _link_toggled(bool p_on);
	void _show_beats(const Vector2 &p_position);
	void _step_frame(int p_direction); // Left / Right: one frame back or forward.
	CheckBox *snap_check = nullptr;
	EditorFileDialog *audio_dialog = nullptr;
	PopupMenu *menu = nullptr;
	ConfirmationDialog *rename_dialog = nullptr;
	LineEdit *rename_edit = nullptr;
	String rename_track;
	StudioKimyaMixer *mixer = nullptr;
	AspectRatioContainer *viewer_frame = nullptr;
	TextureRect *picture = nullptr;
	StudioKimyaTracks *tracks = nullptr;
	StudioKimyaDock *dock = nullptr; // The sub-window workspace.
	// F: the preview alone over the whole page.
	bool fullscreen = false;
	VBoxContainer *fullscreen_host = nullptr;
	Node *viewer_home = nullptr;
	Vector<Control *> fullscreen_hidden;
	Callable fullscreen_callback; // (bool) The Studio hides or shows its own bars.
	void _set_fullscreen(bool p_fullscreen);

	void _load();
	void _refresh_view(); // Project output, shot list, fields, media and preview.
	void _refresh_fields();
	void _set_dirty();
	void _tracks_changed();
	void _load_media(); // Waveforms for the audio clips.
	void _scrub(double p_time); // The playhead dragged: seek, and play a moment of the audio there.
	double _length() const;
	void _seek(double p_time);
	void _show_time();
	void _apply_preview();
	void _play_pressed();
	void _stop_pressed();

	String _target_track(const String &p_type, const String &p_preferred) const;
	double _track_end(const String &p_track) const;
	void _place(const Dictionary &p_clip); // Adds it, overwriting what it covers, and selects it.
	void _add_shot(const String &p_path, const String &p_track, double p_start);
	// Returns where the new clip ends, or -1.
	double _add_media(const String &p_path, const String &p_track, double p_start);
	// Copies of clips, moved so the earliest starts at p_at; a single one goes to p_track.
	void _insert_clips(const Array &p_clips, double p_at, const String &p_track);
	Array _selected_clips() const;
	void _link_selected(bool p_link);
	void _add_clip_pressed();
	void _new_shot_clip(const String &p_track, double p_start);
	void _new_shot_pressed();
	void _delete_pressed();
	void _copy();
	void _cut();
	void _paste(const String &p_track, double p_start);
	void _duplicate();
	void _extract_audio(const String &p_clip_id);
	void _add_track_pressed(const String &p_type);
	void _add_audio_pressed();
	void _audio_chosen(const String &p_path);
	void _show_menu(const Vector2 &p_position, double p_time, const String &p_track, const String &p_clip);
	void _menu_pressed(int p_id);
	void _ask_rename(const String &p_track);
	void _renamed();

	void _marker_pressed();
	void _grid_pressed();
	void _clear_markers_pressed();
	void _bpm_changed(double p_value);
	void _snap_toggled(bool p_pressed);
	void _open_clip(const String &p_clip_id);

	// Undo: whole snapshots of data (a drag is one step), with the shot durations a step changed.
	static constexpr int HISTORY_LIMIT = 100;
	Vector<Dictionary> undo_stack; // {data, durations: {shot path: seconds}}
	Vector<Dictionary> redo_stack;
	Dictionary committed; // data as of the last undo step.
	Dictionary pending_durations; // Shot durations from before the edit being made.
	bool history_pending = false;
	void _reset_history();
	void _commit_history();
	void _step_history(Vector<Dictionary> &r_from, Vector<Dictionary> &r_to);
	void _undo();
	void _redo();
	void _split_pressed();
	void _clip_resized(const String &p_clip_id); // The shot's duration follows its clips.

protected:
	void _notification(int p_what);
	// Space, M, Delete, S / Ctrl+B, the clipboard keys and undo while the page is shown and no field has the focus.
	virtual void input(const Ref<InputEvent> &p_event) override;

public:
	void set_send_callback(const Callable &p_callback) { send_callback = p_callback; }
	void set_dirty_callback(const Callable &p_callback) { dirty_callback = p_callback; }
	void set_open_shot_callback(const Callable &p_callback) { open_shot_callback = p_callback; }
	void set_shot_callbacks(const Callable &p_create, const Callable &p_get_duration, const Callable &p_set_duration);
	bool has_unsaved_changes() const { return dirty; }
	bool save_if_dirty(String &r_summary);
	void refresh_output(); // The project bar's Playback FPS or size changed.
	Dictionary get_data(); // The timeline as edited, for the Nodes viewer's audio.
	bool get_autosave(Dictionary &r_data) const; // The timeline when it has unsaved edits.
	void reload_from_disk(); // An autosave was restored over the timeline file.
	void reset_layout();
	void set_fullscreen_callback(const Callable &p_callback) { fullscreen_callback = p_callback; }
	// Files dropped from the OS. False when the position isn't on this page.
	bool drop_files(const PackedStringArray &p_files, const Point2 &p_global);
	// Extracts a video's audio and puts it where a shot shows that video.
	void add_video_audio(const String &p_video, const String &p_shot_path, double p_start_time, double p_in_offset);

	StudioKimyaTimelinePage();
};
