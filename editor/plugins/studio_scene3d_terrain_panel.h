#pragma once

#include "core/input/input_event.h"
#include "core/variant/callable.h"
#include "core/variant/dictionary.h"
#include "editor/plugins/studio_terrain.h"
#include "scene/gui/box_container.h"

class CheckBox;
class ColorPickerButton;
class GridContainer;
class Node3D;
class OptionButton;
class SpinBox;

// The 3D editor's terrain settings and sculpting brushes for a selected terrain_3d (see STUDIO_SPEC.md,
// "Terrain"). A drag sculpts a copy of the heights and rebuilds only the chunks it touched, once per frame;
// releasing writes the heights in one undo step and the editor rebuilds everything else.
class StudioScene3DTerrainPanel : public VBoxContainer {
	GDCLASS(StudioScene3DTerrainPanel, VBoxContainer);

	Dictionary target; // The selected terrain, shared with the editor.
	bool updating = false;
	bool locked = false;
	Callable before_change; // (undo_key: String)
	Callable after_change; // ()

	SpinBox *size_x = nullptr;
	SpinBox *size_z = nullptr;
	SpinBox *cells_x = nullptr;
	SpinBox *cells_z = nullptr;
	SpinBox *uv_scale = nullptr;
	CheckBox *collision = nullptr;
	CheckBox *shadow = nullptr;
	OptionButton *preset = nullptr;
	ColorPickerButton *tint = nullptr;
	OptionButton *mode = nullptr; // 0: off, else StudioTerrain::BrushMode + 1.
	SpinBox *radius = nullptr;
	SpinBox *strength = nullptr;
	SpinBox *flatten_height = nullptr;

	bool stroking = false;
	bool changed = false;
	StudioTerrain::Grid grid; // The heights being sculpted.
	Vector3 brush_at;
	ObjectID holder_id;
	ObjectID ring_id;

	SpinBox *_add_spin(GridContainer *p_grid, const String &p_title, double p_min, double p_max, double p_step, const String &p_tooltip = String());
	void _write(const String &p_key, const Variant &p_value);
	void _layout_changed(double p_value);
	void _number_changed(double p_value, const String &p_key);
	void _bool_changed(bool p_value, const String &p_key);
	void _preset_selected(int p_index);
	void _tint_changed(const Color &p_color);
	void _mode_selected(int p_index);
	Dictionary _material_copy() const;
	bool _hit(const StudioTerrain::Grid &p_grid, const Vector3 &p_origin, const Vector3 &p_direction, Vector3 &r_point) const;
	void _update_ring(const StudioTerrain::Grid &p_grid);
	void _hide_ring();
	void _end_stroke();

protected:
	void _notification(int p_what);

public:
	void set_callbacks(const Callable &p_before_change, const Callable &p_after_change);
	// The selected object; anything but a terrain_3d hides the panel.
	void show_target(const Dictionary &p_target, bool p_locked = false);
	bool is_sculpting() const;
	// A viewport mouse event and its ray. p_holder: the terrain's node in the viewport world. True when used.
	bool sculpt_input(const Ref<InputEvent> &p_event, const Vector3 &p_origin, const Vector3 &p_direction, Node3D *p_holder);
	// Drops a stroke in progress without writing it (undo, redo, closing the scene).
	void cancel_stroke();

	StudioScene3DTerrainPanel();
};
