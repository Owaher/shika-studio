#pragma once

#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/callable.h"
#include "core/variant/dictionary.h"
#include "scene/gui/box_container.h"

class Button;
class CheckBox;
class GridContainer;

// The 3D editor's vegetation controls (see STUDIO_SPEC.md, "Vegetation and wind"). WIND shows the scene's
// "environment.wind" and the Preview Wind toggle; ITEM shows a selected scatter_3d's settings. A key is written
// only when its control is used.
class StudioScene3DFoliagePanel : public VBoxContainer {
	GDCLASS(StudioScene3DFoliagePanel, VBoxContainer);

public:
	enum Mode {
		WIND,
		ITEM,
	};

private:
	struct Row {
		String path; // The dictionary under the shown one ("environment.wind", "material.foliage", "").
		String key;
		int type = 0;
		int index = -1; // For a [min, max] range.
		Vector<String> options;
		Control *control = nullptr;
	};

	Mode mode = WIND;
	Vector<Row> rows;
	GridContainer *grid = nullptr;
	Button *fold = nullptr;
	Button *resnap = nullptr;
	CheckBox *preview = nullptr;
	Dictionary target; // The scene (WIND) or the selected scatter (ITEM), shared with the editor.
	bool updating = false;
	bool locked = false;
	Callable before_change; // (undo_key: String)
	Callable after_change; // ()
	Callable preview_changed; // (on: bool)

	void _add_row(const String &p_path, const String &p_key, const String &p_title, int p_type, double p_min = 0, double p_max = 1, double p_step = 0.01, const String &p_options = String(), int p_index = -1, const String &p_tooltip = String());
	Variant _fallback(const Row &p_row) const;
	Dictionary _block(const String &p_path, bool p_create);
	void _write(int p_row, const Variant &p_value);
	void _number_changed(double p_value, int p_row);
	void _bool_changed(bool p_value, int p_row);
	void _color_changed(const Color &p_color, int p_row);
	void _option_selected(int p_index, int p_row);
	void _randomize_pressed();
	void _resnap_pressed();
	void _fold_toggled(bool p_open);
	void _preview_toggled(bool p_on);
	void _fill_props(int p_row);
	void _refresh();

public:
	void set_callbacks(const Callable &p_before_change, const Callable &p_after_change, const Callable &p_preview_changed = Callable());
	// WIND: p_scene. ITEM: the selected object; anything but a scatter_3d hides the panel.
	void show_target(const Dictionary &p_target, bool p_locked = false);

	StudioScene3DFoliagePanel(Mode p_mode);
};
