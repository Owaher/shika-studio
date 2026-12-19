
#pragma once

#include "scene/gui/box_container.h"

class Button;
class CheckBox;
class ColorPickerButton;
class ConfirmationDialog;
class EditorFileDialog;
class HFlowContainer;
class HSlider;
class OptionButton;
class StudioDragNumber;
class ItemList;
class Label;
class LineEdit;
class StudioDockCanvas;
class StudioPropViewport;
class StudioSplitDialog;
class Tree;

// Studio > Database > Prop Library (Milestone 1, see STUDIO_SPEC.md, "3D props"): the 3D props in
// res://props (the Prop Maker's .json files and any .glb models), searchable and filterable by tag,
// with Open in Prop Maker, Duplicate and Delete, and a 360 degree preview with Daylight, Night / Dark
// and Collision Wireframe views. The 2D registry that Story and Maps place from is "Prop Presets (2D)".
class StudioPropLibrary : public HBoxContainer {
	GDCLASS(StudioPropLibrary, HBoxContainer);

	StudioDockCanvas *dock_canvas = nullptr;

	struct Entry {
		String path;
		String name;
		PackedStringArray tags;
		bool glb = false; // A bare .glb with no blueprint.
		bool model = false; // A blueprint (.json) with a model_path.
		String model_path;
	};

	Vector<Entry> entries;
	PackedStringArray active_tags;
	String current_path;
	String pending_delete_path;
	Callable open_callback; // (path): Open in Prop Maker.

	LineEdit *search_edit = nullptr;
	HFlowContainer *tag_box = nullptr;
	ItemList *list = nullptr;
	Button *open_button = nullptr;
	Button *duplicate_button = nullptr;
	Button *delete_button = nullptr;
	Label *status_label = nullptr;
	StudioPropViewport *viewport = nullptr;
	Button *day_button = nullptr;
	Button *night_button = nullptr;
	Button *wireframe_button = nullptr;
	Label *info_label = nullptr;
	ConfirmationDialog *delete_dialog = nullptr;

	// 3D model import and the Prop Blueprint inspector (STUDIO_SPEC.md, "3D model props").
	Button *import_button = nullptr;
	EditorFileDialog *import_dialog = nullptr;
	String pending_model_path; // Copied into the project and waiting for Godot to import it.
	VBoxContainer *model_box = nullptr;
	Label *model_path_label = nullptr;
	LineEdit *model_name_edit = nullptr;
	LineEdit *model_tags_edit = nullptr;
	StudioDragNumber *scale_spin[3] = {};
	CheckBox *scale_lock = nullptr;
	OptionButton *pivot_option = nullptr;
	CheckBox *collision_check = nullptr;
	OptionButton *collision_mode_option = nullptr;
	HBoxContainer *custom_size_row = nullptr;
	HBoxContainer *custom_offset_row = nullptr;
	StudioDragNumber *collision_size_spin[3] = {};
	StudioDragNumber *collision_offset_spin[3] = {};
	ColorPickerButton *tint_button = nullptr;
	HSlider *opacity_slider = nullptr;
	bool updating_blueprint = false;
	LineEdit *node_path_edit = nullptr; // The blueprint's node_path: one node inside the model ("" is the whole model).

	// Split GLB into Props (studio_split_dialog.h), and bulk cleanup of what it made.
	Button *split_button = nullptr;
	StudioSplitDialog *split_dialog = nullptr;
	ConfirmationDialog *source_dialog = nullptr;
	OptionButton *source_option = nullptr;
	PackedStringArray pending_delete_paths; // A bulk delete waiting for its confirmation.

	void _split_pressed();
	void _split_done(const String &p_last_path, const String &p_status);
	void _manage_source_pressed();
	void _source_chosen();
	void _item_multi_selected(int p_index, bool p_selected);

	void _import_pressed();
	void _import_file_selected(const String &p_path);
	void _import_filesystem_changed();
	void _wait_for_import();
	void _finish_import(const String &p_model_path);
	void _populate_blueprint(const Dictionary &p_prop);
	void _blueprint_changed();
	void _collision_mode_changed(int p_mode);
	void _scale_changed(double p_value, int p_axis);
	void _name_tags_committed();
	HBoxContainer *_make_vec3_row(const String &p_label, StudioDragNumber **r_spins, double p_min, double p_max, double p_step, bool p_is_scale);

	void _refresh_entries();
	void _rebuild_tag_buttons();
	void _apply_filter();
	void _item_selected(int p_index);
	void _tag_toggled(bool p_pressed, const String &p_tag);
	void _show_current(bool p_reframe);
	void _update_buttons();
	void _lighting_pressed(int p_lighting);
	void _wireframe_toggled(bool p_pressed);
	void _open_pressed();
	void _duplicate_pressed();
	void _delete_pressed();
	void _delete_confirmed();
	const Entry *_find_entry(const String &p_path) const;

protected:
	void _notification(int p_what);

public:
	void set_open_callback(const Callable &p_callback) { open_callback = p_callback; }
	// Reloads the folder and selects p_select_path when it's there.
	void refresh(const String &p_select_path = String());

	StudioPropLibrary();
};
