
#pragma once

#include "scene/gui/box_container.h"

class Button;
class ConfirmationDialog;
class HFlowContainer;
class ItemList;
class Label;
class LineEdit;
class StudioDockCanvas;
class StudioPropViewport;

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
		bool glb = false;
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
