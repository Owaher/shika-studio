#pragma once

#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/callable.h"
#include "core/variant/dictionary.h"
#include "scene/gui/box_container.h"

class Button;
class GridContainer;
class Label;
class SpinBox;

// The 3D editor's controls for the optional lighting and atmosphere settings (see STUDIO_SPEC.md,
// "Reflections, atmosphere and post-processing"), kept out of studio_scene3d_editor.cpp. ENVIRONMENT shows
// the scene's extra environment blocks and camera.dof; ITEM shows a selected light's shadow bias and colour
// temperature, or a reflection probe's or a decal's settings. A key is written only when its control is used.
class StudioScene3DEnvPanel : public VBoxContainer {
	GDCLASS(StudioScene3DEnvPanel, VBoxContainer);

public:
	enum Mode {
		ENVIRONMENT,
		ITEM,
	};

private:
	struct Row {
		String path; // The dictionary under the shown one ("environment.fog"; "" for the item itself).
		String key;
		int type = 0;
		Variant fallback;
		Vector<String> options;
		Control *label = nullptr;
		Control *control = nullptr;
		SpinBox *spin = nullptr; // Shadow bias: the value beside its override box.
		int section = 0;
	};

	Mode mode = ENVIRONMENT;
	Vector<Row> rows;
	Vector<Button *> section_buttons;
	Vector<GridContainer *> section_grids;
	Label *note = nullptr;
	Dictionary target; // The scene (ENVIRONMENT) or the selected item (ITEM), shared with the editor.
	SpinBox *kelvin_spin = nullptr;
	String light_type;
	bool updating = false;
	bool locked = false; // ITEM: a locked light or probe is shown, not changed.
	Callable before_change; // (undo_key: String)
	Callable after_change; // ()

	int _add_section(const String &p_title, bool p_open);
	void _add_row(const String &p_path, const String &p_key, const String &p_title, int p_type, const Variant &p_fallback, double p_min = 0, double p_max = 1, double p_step = 0.01, const String &p_options = String(), const String &p_tooltip = String());
	void _section_toggled(bool p_open, int p_section);
	Dictionary _block(const String &p_path, bool p_create) const;
	void _write(int p_row, const Variant &p_value);
	void _number_changed(double p_value, int p_row);
	void _bool_changed(bool p_value, int p_row);
	void _color_changed(const Color &p_color, int p_row);
	void _option_selected(int p_index, int p_row);
	void _text_committed(int p_row);
	void _text_submitted(const String &p_text, int p_row);
	void _bias_toggled(bool p_on, int p_row);
	void _bias_changed(double p_value, int p_row);
	void _kelvin_pressed();
	void _refresh();

public:
	void set_callbacks(const Callable &p_before_change, const Callable &p_after_change);
	// ENVIRONMENT: p_scene. ITEM: the selected light, probe or decal; anything else (or empty) hides the panel.
	void show_target(const Dictionary &p_target, bool p_locked = false);

	StudioScene3DEnvPanel(Mode p_mode);
};
