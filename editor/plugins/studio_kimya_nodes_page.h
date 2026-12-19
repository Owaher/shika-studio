/**************************************************************************/
/*  studio_kimya_nodes_page.h                                             */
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
#include "core/variant/typed_array.h"
#include "editor/plugins/studio_gizmo_3d.h"
#include "editor/plugins/studio_kimya_graph.h"
#include "scene/gui/box_container.h"

class ConfirmationDialog;
class EditorFileDialog;
class LineEdit;
class StudioKimyaRigEditor;
class Button;
class GraphEdit;
class ItemList;
class Label;
class MenuButton;
class MeshInstance3D;
class OptionButton;
class PopupMenu;
class ProgressBar;
class StudioDragNumber;
class StudioKimyaDock;
class StudioKimyaKeyframes;
class StudioKimyaMixer;
class StudioKimyaVideoTrimDialog;
class StudioPropViewport;

// Drawn over the Nodes viewport: the output's frame inside a panel of any shape.
class StudioKimyaFrameGuide : public Control {
	GDCLASS(StudioKimyaFrameGuide, Control);

	double aspect = 16.0 / 9.0;
	bool masked = false;

protected:
	void _notification(int p_what);

public:
	static Rect2 fit(const Size2 &p_size, double p_aspect); // The largest centred rectangle of that aspect.
	void set_frame(double p_aspect, bool p_masked); // Masked darkens what the camera doesn't see.
};

// The rubber-band box drawn over the viewer while a left drag selects objects.
class StudioKimyaMarquee : public Control {
	GDCLASS(StudioKimyaMarquee, Control);

	Rect2 box;

protected:
	void _notification(int p_what);

public:
	void set_box(const Rect2 &p_box);
	void clear();
};

// Kimya > Nodes (see KIMYA_SPEC.md, "Nodes page"): a shot's node graph, its inspector and keyframes, and a
// live 16:9 viewer of the Render node's scene with the shared gizmo. Saved through Save All.
class StudioKimyaNodesPage : public VBoxContainer, public StudioGizmo3D::Host {
	GDCLASS(StudioKimyaNodesPage, VBoxContainer);

	Dictionary shot;
	String shot_path;
	bool dirty = false;
	Callable dirty_callback;
	String installment_id;
	String selected_id;
	double time = 0.0; // Always a whole frame: frame / fps.
	double play_clock = 0.0;
	bool playing = false;
	double fps = 12.0;
	StudioKimyaGraph::Build live;
	bool inspector_queued = false;
	bool outliner_queued = false;
	String outliner_primary; // The last item clicked there.
	bool inspector_waiting = false; // A rebuild held while a number box is scrubbed.
	Vector2 add_position;
	HashMap<String, Button *> key_buttons; // Inspector key toggles, by parameter.

	// Undo: whole-shot snapshots. Edits made while the left mouse button is down become one step.
	Vector<Dictionary> undo_stack;
	Vector<Dictionary> redo_stack;
	Dictionary history_state; // The shot as of the newest step.
	bool history_pending = false;

	// Clipboard (kept across shots).
	Array clipboard_nodes;
	Array clipboard_links;
	Vector<String> pending_selection; // Selected after the next graph rebuild.
	bool syncing_selection = false;

	bool graph_visible = true;
	bool overlays_dirty = true;
	int video_generation = 0; // StudioKimyaVideo::poll()'s last number seen.

	// Toolbar.
	OptionButton *shot_option = nullptr;
	StudioDragNumber *duration_spin = nullptr;
	MenuButton *add_node_button = nullptr;
	int tool_mode = 1; // Select, Move, Rotate, Scale: the V / M / R / E keys.
	Button *auto_key_button = nullptr;
	Button *camera_view_button = nullptr;
	StudioKimyaKeyframes *keyframes = nullptr; // The dope sheet and curve editor.
	Label *status_label = nullptr;

	// Workspace.
	GraphEdit *graph = nullptr;
	PopupMenu *graph_menu = nullptr;
	PopupMenu *graph_add_menu = nullptr;
	ItemList *outliner = nullptr;
	MeshInstance3D *overlay_lines = nullptr; // Camera frustums and motion paths.
	VBoxContainer *inspector = nullptr;
	StudioKimyaFrameGuide *frame_guide = nullptr;
	double frame_aspect = 16.0 / 9.0; // The output's.
	real_t view_fov = 40.0; // The camera's own FOV while looked through; the viewport's is widened to fit.
	bool select_mode = false; // No gizmo.
	bool pick_pending = false; // Left button down off the gizmo.
	Point2 pick_press;
	// Phase 9: a left drag across the viewer is a marquee; Shift adds, Shift+click toggles.
	bool marquee_active = false;
	StudioKimyaMarquee *marquee = nullptr;
	void _marquee_select(const Rect2 &p_box, bool p_add);
	void _toggle_selected(const String &p_id);
	// Phase 9: one frame per Left / Right, hide on double-click, rename.
	void _step_frame(int p_direction);
	void _toggle_hidden(const String &p_id);
	ConfirmationDialog *rename_dialog = nullptr;
	LineEdit *rename_edit = nullptr;
	String rename_id;
	void _ask_rename(const String &p_id);
	void _rename_confirmed();
	void _outliner_activated(int p_index);
	Callable import_callback;
	int graph_frame_delay = 0; // Frames until the graph is centred on its nodes.
	StudioPropViewport *viewport = nullptr;
	StudioGizmo3D gizmo;

	// Shots.
	void _refresh_project();
	void _refresh_shot_list();
	void _shot_selected(int p_index);
	void _load_shot(const String &p_path);
	void _new_shot();
	bool _save_shot(String &r_summary);
	void _set_dirty();
	void _duration_changed(double p_value);

	// Graph.
	Dictionary _node(const String &p_id) const;
	void _add_node(int p_type_index);
	void _add_menu_about_to_popup();
	void _graph_popup_request(const Vector2 &p_position);
	void _rebuild_graph();
	String _node_summary(const Dictionary &p_node) const;
	void _connection_request(const String &p_from, int p_from_port, const String &p_to, int p_to_port);
	void _disconnection_request(const String &p_from, int p_from_port, const String &p_to, int p_to_port);
	void _node_selected(Object *p_node);
	void _node_dragged(const Vector2 &p_from, const Vector2 &p_to, const String &p_id);
	void _delete_nodes_request(const TypedArray<StringName> &p_nodes);
	void _select(const String &p_id);
	void _graph_changed(); // Graph, scene, inspector and curves after a structural edit.

	// Live scene and time.
	void _rebuild_scene();
	void _apply_time();
	void _seek(double p_time);
	void _play_pressed();
	void _stop_pressed();
	void _update_time_ui();
	void _camera_view_toggled(bool p_pressed);
	bool _camera_pose(const String &p_id, Transform3D &r_transform, real_t &r_fov) const;
	String _view_camera_id() const; // The render camera, or a camera node when none is wired to Render.
	void _update_overlays();

	// Keyframes.
	void _refresh_keys();
	void _keys_changed();
	void _set_status(const String &p_text);

	// Selection, clipboard, context menu, outliner and undo.
	Vector<String> _selected_ids() const;
	void _select_only(const String &p_id);
	void _node_deselected(Object *p_node);
	void _delete_nodes(const Vector<String> &p_ids);
	void _collect_nodes(const Vector<String> &p_ids, Array &r_nodes, Array &r_links) const;
	void _paste_nodes(const Array &p_nodes, const Array &p_links);
	void _copy_selection();
	void _cut_selection();
	void _paste_clipboard();
	void _duplicate_selection();
	void _disconnect_selection();
	void _graph_node_input(const Ref<InputEvent> &p_event, const String &p_id);
	void _show_graph_menu(const Vector2 &p_screen_position);
	void _graph_menu_pressed(int p_id);
	void _graph_toggle_pressed();
	void _update_graph_panel();
	void _rebuild_outliner();
	void _sync_outliner();
	void _outliner_multi_selected(int p_index, bool p_selected);
	void _apply_outliner_selection();
	void _outliner_clicked(int p_index, const Vector2 &p_position, int p_button);
	void _reset_history();
	void _commit_history();
	void _restore_history();
	void _undo();
	void _redo();

	// Inspector. A scope names what a field edits: "node", "param", "mod:<index>" or "move:<index>".
	void _queue_inspector();
	void _rebuild_inspector();
	PackedStringArray _choices_for(const String &p_key, const Dictionary &p_node, const Dictionary &p_owner) const;
	void _add_field(Control *p_parent, const String &p_scope, const String &p_key, const Variant &p_value, const Dictionary &p_node, const Dictionary &p_owner, bool p_keyable);
	Variant _base_value(const Dictionary &p_node, const String &p_param) const;
	Variant _scope_value(const String &p_scope, const String &p_key) const;
	void _field_number(double p_value, const String &p_scope, const String &p_key, int p_component);
	void _field_bool(bool p_value, const String &p_scope, const String &p_key);
	void _field_color(const Color &p_value, const String &p_scope, const String &p_key);
	void _field_text(const String &p_value, const String &p_scope, const String &p_key);
	void _field_choice(int p_index, Object *p_option, const String &p_scope, const String &p_key);
	void _animation_restart_toggled(bool p_pressed); // The animation key at the current time.
	void _write_value(const String &p_scope, const String &p_key, const Variant &p_value);
	void _key_toggled(bool p_pressed, const String &p_param);
	void _refresh_key_buttons();
	void _add_camera_move();
	void _remove_camera_move(int p_index);

	// Kimya Phase 3: puppet rigs and lyric / subtitle cues.
	StudioKimyaRigEditor *rig_editor = nullptr;
	EditorFileDialog *lyrics_dialog = nullptr;
	void _edit_rig_pressed();
	void _rig_saved(const String &p_puppet_id);
	void _import_lyrics_pressed();
	void _lyrics_selected(const String &p_path);
	void _clear_cues();

	// Kimya Phase 5: the VideoPlane node's file.
	EditorFileDialog *video_dialog = nullptr;
	void _choose_video_pressed();
	void _video_chosen(const String &p_path);

	// Kimya Phase 6: the grouped video inspector, the trim dialog and conversion progress.
	StudioKimyaVideoTrimDialog *video_trim = nullptr;
	ProgressBar *video_progress = nullptr; // In the inspector; null unless a VideoPlane is shown.
	Label *video_status = nullptr;
	void _build_video_inspector(const Dictionary &p_node);
	void _add_video_audio_pressed();
	// Kimya Phase 8C.
	void _match_video_resolution();
	void _frame_camera_on_plane(); // A VideoPlane or an ImagePlane.
	// ImagePlane and ImageOverlay: the texture file, the grouped inspector and Match Image Resolution.
	EditorFileDialog *image_dialog = nullptr;
	void _choose_image_pressed();
	void _image_chosen(const String &p_path);
	void _build_image_inspector(const Dictionary &p_node);
	void _match_image_resolution();
	void _viewport_context_menu(const Vector2 &p_position);
	StudioKimyaDock *dock = nullptr; // The sub-window workspace.
	void _layout_changed();
	// In the viewer's margins: view toggles left of the output frame, the selection's transform right of it.
	Control *hud_left = nullptr;
	Control *hud_right = nullptr;
	Button *hud_camera = nullptr;
	Button *hud_grid = nullptr;
	Button *hud_snap = nullptr;
	Label *hud_status = nullptr;
	void _grid_toggled(bool p_pressed);
	// F: the viewer alone over the whole page.
	bool fullscreen = false;
	VBoxContainer *fullscreen_host = nullptr;
	Node *viewer_home = nullptr;
	Vector<Control *> fullscreen_hidden;
	Callable fullscreen_callback; // (bool) The Studio hides or shows its own bars.
	void _set_fullscreen(bool p_fullscreen);
	void _toggle_fullscreen();
	void _build_hud();
	void _layout_hud();
	void _sync_hud();
	void _hud_camera_pressed();
	void _hud_auto_key_pressed();
	void _hud_key(const String &p_param); // "" keys position, rotation and scale.
	void _hud_step_key(int p_direction);
	void _lit_toggled(bool p_pressed);
	void _open_video_trim();
	void _video_edited(const String &p_param, const Variant &p_value);
	void _update_video_progress();

	// Kimya Phase 8B: the timeline's audio under the viewer, and new shots made from the Timeline page.
	Callable timeline_data_callback; // () -> the timeline.
	Callable video_audio_callback; // (video path, shot path, start_time_sec, in_offset_sec)
	String opened_clip; // The timeline clip this shot was opened from.
	StudioKimyaMixer *mixer = nullptr;
	void _play_audio();
	int _free_shot_number(const String &p_prefix) const;
	String _shot_prefix() const;

	// Viewer.
	Node3D *_selected_holder() const;
	void _viewport_input(const Ref<InputEvent> &p_event);
	void _mode_pressed(int p_mode);
	void _viewport_resized();
	void _import_pressed();
	String _pick_node(const Point2 &p_position) const; // The nearest object under the pointer, or "".
	void _frame_selected();
	void _frame_graph();

protected:
	void _notification(int p_what);
	// Tab, Delete / Backspace, the clipboard keys and undo, before the GUI (and the editor's shortcuts) see them.
	virtual void input(const Ref<InputEvent> &p_event) override;

public:
	virtual StudioGizmo3D::State gizmo_get_state() const override;
	virtual void gizmo_set_state(const StudioGizmo3D::State &p_state) override;
	virtual void gizmo_drag_begin() override {}

	void set_installment_id(const String &p_id) { installment_id = p_id; }
	void set_dirty_callback(const Callable &p_callback) { dirty_callback = p_callback; }
	bool has_unsaved_changes() const { return dirty; }
	bool save_if_dirty(String &r_summary);
	void open_shot(const String &p_path, const String &p_clip_id, double p_time = -1.0); // From the Timeline page.
	void new_shot_with_media(const String &p_path); // A new shot showing a video or image, opened.
	void set_timeline_callbacks(const Callable &p_data, const Callable &p_video_audio);
	String create_shot(); // Writes a new default shot and returns its path, "" when it can't.
	double get_shot_duration(const String &p_path); // 0 when the shot can't be read.
	void set_shot_duration(const String &p_path, double p_seconds);
	void refresh_output(); // The project bar's Playback FPS or size changed.
	// The open shot when it has unsaved edits, for the autosave.
	bool get_autosave(String &r_path, Dictionary &r_data) const;
	void reload_from_disk(const String &p_path); // An autosave was restored over p_path.
	void reset_layout();
	void set_fullscreen_callback(const Callable &p_callback) { fullscreen_callback = p_callback; }
	// Files dropped from the OS. False when the position isn't on this page.
	bool drop_files(const PackedStringArray &p_files, const Point2 &p_global);
	void set_import_callback(const Callable &p_callback) { import_callback = p_callback; } // Import from Project.

	StudioKimyaNodesPage();
};
