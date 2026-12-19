#include "studio_scene3d_foliage_panel.h"

#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_foliage.h"
#include "editor/plugins/studio_prop_builder.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/spin_box.h"

namespace {

enum RowType {
	ROW_NUMBER,
	ROW_BOOL,
	ROW_COLOR,
	ROW_OPTION, // "value:Label,..."
	ROW_PROP, // A picker of res://props IDs.
};

} // namespace

void StudioScene3DFoliagePanel::_add_row(const String &p_path, const String &p_key, const String &p_title, int p_type, double p_min, double p_max, double p_step, const String &p_options, int p_index, const String &p_tooltip) {
	const int index = rows.size();
	Row row;
	row.path = p_path;
	row.key = p_key;
	row.type = p_type;
	row.index = p_index;

	Label *label = memnew(Label);
	label->set_text(p_title);
	label->set_tooltip_text(p_tooltip);
	label->set_mouse_filter(Control::MOUSE_FILTER_PASS);
	grid->add_child(label);

	if (p_type == ROW_NUMBER) {
		SpinBox *spin = memnew(SpinBox);
		spin->set_min(p_min);
		spin->set_max(p_max);
		spin->set_step(p_step);
		spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioScene3DFoliagePanel::_number_changed).bind(index));
		row.control = spin;
	} else if (p_type == ROW_BOOL) {
		CheckBox *check = memnew(CheckBox);
		check->set_text(TTRC("On"));
		check->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DFoliagePanel::_bool_changed).bind(index));
		row.control = check;
	} else if (p_type == ROW_COLOR) {
		ColorPickerButton *picker = memnew(ColorPickerButton);
		picker->set_edit_alpha(false);
		picker->connect("color_changed", callable_mp(this, &StudioScene3DFoliagePanel::_color_changed).bind(index));
		row.control = picker;
	} else {
		OptionButton *option = memnew(OptionButton);
		option->set_fit_to_longest_item(false);
		if (p_type == ROW_OPTION) {
			for (const String &entry : p_options.split(",")) {
				option->add_item(entry.get_slicec(':', 1));
				row.options.push_back(entry.get_slicec(':', 0));
			}
		}
		option->connect(SceneStringName(item_selected), callable_mp(this, &StudioScene3DFoliagePanel::_option_selected).bind(index));
		row.control = option;
	}
	row.control->set_h_size_flags(SIZE_EXPAND_FILL);
	row.control->set_tooltip_text(p_tooltip);
	grid->add_child(row.control);
	rows.push_back(row);
}

// What a row shows while its key is missing.
Variant StudioScene3DFoliagePanel::_fallback(const Row &p_row) const {
	if (p_row.path == "environment.wind") {
		return StudioFoliage::effective_wind(Variant())[p_row.key];
	}
	const String source = StudioFoliage::scatter_settings(target)["source"];
	if (p_row.path == "material.foliage") {
		Dictionary block = StudioFoliage::default_block(StudioFoliage::builtin_mode(source));
		block["enabled"] = true; // Built-in sources sway unless switched off.
		return block[p_row.key];
	}
	const Variant value = StudioFoliage::scatter_settings(Dictionary())[p_row.key];
	if (p_row.index >= 0) {
		const Vector2 range = value;
		return p_row.index == 0 ? range.x : range.y;
	}
	return value;
}

Dictionary StudioScene3DFoliagePanel::_block(const String &p_path, bool p_create) {
	Dictionary block = target;
	if (p_path.is_empty()) {
		return block;
	}
	for (const String &part : p_path.split(".")) {
		if (block.get(part, Variant()).get_type() != Variant::DICTIONARY) {
			if (!p_create) {
				return Dictionary();
			}
			if (part == "foliage") {
				Dictionary fresh = StudioFoliage::default_block(StudioFoliage::builtin_mode(StudioFoliage::scatter_settings(target)["source"]));
				fresh["enabled"] = true;
				block[part] = fresh;
			} else {
				block[part] = Dictionary();
			}
		}
		block = block[part];
	}
	return block;
}

void StudioScene3DFoliagePanel::_write(int p_row, const Variant &p_value) {
	if (updating || locked || target.is_empty()) {
		return;
	}
	const Row &row = rows[p_row];
	before_change.call(vformat("foliage_%s_%s_%d", row.path, row.key, row.index));
	Dictionary block = _block(row.path, true);
	if (row.index >= 0) {
		const Vector2 current = StudioFoliage::scatter_settings(target)[row.key];
		Array range;
		range.push_back(row.index == 0 ? double(p_value) : double(current.x));
		range.push_back(row.index == 1 ? double(p_value) : double(current.y));
		block[row.key] = range;
	} else {
		block[row.key] = p_value;
	}
	after_change.call_deferred();
}

void StudioScene3DFoliagePanel::_number_changed(double p_value, int p_row) {
	const String key = rows[p_row].key;
	if (key == "seed" || key == "count") {
		_write(p_row, int64_t(p_value));
	} else {
		_write(p_row, Math::snapped(p_value, 0.0001));
	}
}

void StudioScene3DFoliagePanel::_bool_changed(bool p_value, int p_row) {
	_write(p_row, p_value);
}

void StudioScene3DFoliagePanel::_color_changed(const Color &p_color, int p_row) {
	_write(p_row, "#" + p_color.to_html(false));
}

void StudioScene3DFoliagePanel::_option_selected(int p_index, int p_row) {
	const Row &row = rows[p_row];
	if (row.type == ROW_PROP) {
		OptionButton *option = Object::cast_to<OptionButton>(row.control);
		_write(p_row, option->get_item_metadata(p_index));
	} else {
		_write(p_row, row.options[p_index]);
	}
}

void StudioScene3DFoliagePanel::_randomize_pressed() {
	if (locked || target.is_empty()) {
		return;
	}
	before_change.call(String());
	target["seed"] = int64_t(Math::rand() % 1000000);
	after_change.call_deferred();
}

void StudioScene3DFoliagePanel::_resnap_pressed() {
	if (!target.is_empty()) {
		after_change.call_deferred(); // The world rebuild places the instances again.
	}
}

void StudioScene3DFoliagePanel::_fold_toggled(bool p_open) {
	grid->set_visible(p_open);
}

void StudioScene3DFoliagePanel::_preview_toggled(bool p_on) {
	if (preview_changed.is_valid()) {
		preview_changed.call(p_on);
	}
}

void StudioScene3DFoliagePanel::_fill_props(int p_row) {
	OptionButton *option = Object::cast_to<OptionButton>(rows[p_row].control);
	const String current = String(target.get("prop_id", ""));
	option->clear();
	option->add_item(TTR("(none)"));
	option->set_item_metadata(0, String());
	int selected = 0;
	for (const String &path : StudioPropBuilder::list_prop_files()) {
		const String id = path.get_file().get_basename();
		option->add_item(id);
		option->set_item_metadata(option->get_item_count() - 1, id);
		if (id == current) {
			selected = option->get_item_count() - 1;
		}
	}
	if (selected == 0 && !current.is_empty()) {
		option->add_item(vformat(TTR("%s (missing)"), current));
		option->set_item_metadata(option->get_item_count() - 1, current);
		selected = option->get_item_count() - 1;
	}
	option->select(selected);
}

void StudioScene3DFoliagePanel::_refresh() {
	updating = true;
	for (int i = 0; i < rows.size(); i++) {
		const Row &row = rows[i];
		if (row.type == ROW_PROP) {
			_fill_props(i);
			Object::cast_to<OptionButton>(row.control)->set_disabled(locked);
			continue;
		}
		const Dictionary block = _block(row.path, false);
		Variant value = block.get(row.key, Variant());
		if (row.index >= 0 && value.get_type() == Variant::ARRAY && Array(value).size() > row.index) {
			value = Array(value)[row.index];
		} else if (row.index >= 0 || value.get_type() == Variant::NIL) {
			value = _fallback(row);
		}
		if (row.type == ROW_NUMBER) {
			SpinBox *spin = Object::cast_to<SpinBox>(row.control);
			spin->set_value_no_signal(double(value));
			spin->set_editable(!locked);
		} else if (row.type == ROW_BOOL) {
			CheckBox *check = Object::cast_to<CheckBox>(row.control);
			check->set_pressed_no_signal(value.booleanize());
			check->set_disabled(locked);
		} else if (row.type == ROW_COLOR) {
			ColorPickerButton *picker = Object::cast_to<ColorPickerButton>(row.control);
			const Color color = value.get_type() == Variant::COLOR ? Color(value) : Color::from_string(String(value), Color(1, 1, 1));
			picker->set_pick_color(color);
			picker->set_disabled(locked);
		} else {
			OptionButton *option = Object::cast_to<OptionButton>(row.control);
			option->select(MAX(row.options.find(String(value)), 0));
			option->set_disabled(locked);
		}
	}
	updating = false;
}

void StudioScene3DFoliagePanel::set_callbacks(const Callable &p_before_change, const Callable &p_after_change, const Callable &p_preview_changed) {
	before_change = p_before_change;
	after_change = p_after_change;
	preview_changed = p_preview_changed;
}

void StudioScene3DFoliagePanel::show_target(const Dictionary &p_target, bool p_locked) {
	target = p_target;
	locked = p_locked;
	bool shown = !p_target.is_empty();
	if (mode == ITEM) {
		shown = shown && String(p_target.get("kind", "")) == "scatter_3d";
	}
	set_visible(shown);
	if (shown) {
		_refresh();
	}
}

StudioScene3DFoliagePanel::StudioScene3DFoliagePanel(Mode p_mode) {
	mode = p_mode;
	set_h_size_flags(SIZE_EXPAND_FILL);

	fold = memnew(Button);
	fold->set_text(mode == WIND ? TTR("Scene Wind") : TTR("Vegetation Scatter"));
	fold->set_flat(true);
	fold->set_toggle_mode(true);
	fold->set_pressed_no_signal(mode == ITEM);
	fold->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	fold->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DFoliagePanel::_fold_toggled));
	add_child(fold);
	grid = memnew(GridContainer);
	grid->set_columns(2);
	grid->set_visible(mode == ITEM);
	add_child(grid);

	if (mode == WIND) {
		const String path = "environment.wind";
		_add_row(path, "enabled", TTR("Wind"), ROW_BOOL);
		_add_row(path, "strength", TTR("Strength"), ROW_NUMBER, 0, 2, 0.01);
		_add_row(path, "direction_deg", TTR("Direction (deg)"), ROW_NUMBER, -360, 360, 1, String(), -1, TTR("0 blows toward +Z, 90 toward +X."));
		_add_row(path, "speed", TTR("Speed"), ROW_NUMBER, 0, 8, 0.05);
		_add_row(path, "gust", TTR("Gust"), ROW_NUMBER, 0, 1, 0.01);
		Label *label = memnew(Label);
		label->set_text(TTRC("Preview Wind"));
		grid->add_child(label);
		preview = memnew(CheckBox);
		preview->set_text(TTRC("On"));
		preview->set_pressed_no_signal(true);
		preview->set_tooltip_text(TTRC("Editor only, not saved: off holds the foliage still while you work."));
		preview->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DFoliagePanel::_preview_toggled));
		grid->add_child(preview);
		return;
	}

	_add_row("", "region_shape", TTR("Region"), ROW_OPTION, 0, 1, 1, "rect:Rectangle,circle:Circle");
	_add_row("", "source", TTR("Source"), ROW_OPTION, 0, 1, 1, "grass_clump:Grass Clump,shrub_cluster:Shrub Cluster,vine_drape:Vine Drape,prop:Prop");
	_add_row("", "prop_id", TTR("Prop"), ROW_PROP, 0, 1, 1, String(), -1, TTR("Used when Source is Prop. Rigged models can't be scattered."));
	_add_row("", "seed", TTR("Seed"), ROW_NUMBER, 0, 2147483647, 1);
	Label *spacer = memnew(Label);
	grid->add_child(spacer);
	Button *randomize = memnew(Button);
	randomize->set_text(TTRC("Randomize"));
	randomize->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DFoliagePanel::_randomize_pressed));
	grid->add_child(randomize);
	_add_row("", "count", TTR("Count"), ROW_NUMBER, 1, StudioFoliage::MAX_COUNT, 1, String(), -1, TTR("Above 1000 is heavy on a mid-range GPU."));
	_add_row("", "scale_range", TTR("Scale Min"), ROW_NUMBER, 0.01, 20, 0.01, String(), 0);
	_add_row("", "scale_range", TTR("Scale Max"), ROW_NUMBER, 0.01, 20, 0.01, String(), 1);
	_add_row("", "yaw_range_deg", TTR("Yaw Min"), ROW_NUMBER, -360, 360, 1, String(), 0);
	_add_row("", "yaw_range_deg", TTR("Yaw Max"), ROW_NUMBER, -360, 360, 1, String(), 1);
	_add_row("", "tilt_max_deg", TTR("Max Tilt (deg)"), ROW_NUMBER, 0, 90, 0.5);
	_add_row("", "min_spacing", TTR("Min Spacing (m)"), ROW_NUMBER, 0, 10, 0.01);
	_add_row("", "ground_snap", TTR("Ground Snap"), ROW_BOOL, 0, 1, 1, String(), -1, TTR("Drops each instance onto the floor or solid geometry inside the box. Vines hang from the box's top."));
	_add_row("", "require_ground", TTR("Require Ground"), ROW_BOOL);
	_add_row("", "max_slope_deg", TTR("Max Slope (deg)"), ROW_NUMBER, 0, 90, 1);
	_add_row("", "align_to_normal", TTR("Align To Surface"), ROW_BOOL);
	_add_row("", "cast_shadow", TTR("Cast Shadows"), ROW_BOOL, 0, 1, 1, String(), -1, TTR("Costly above 250 instances."));
	_add_row("", "visibility_range_end", TTR("Visible To (m)"), ROW_NUMBER, 0, 4096, 0.5, String(), -1, TTR("0: always drawn."));
	_add_row("", "visibility_range_fade_margin", TTR("Fade Margin (m)"), ROW_NUMBER, 0, 512, 0.5);
	_add_row("", "color_a", TTR("Color A"), ROW_COLOR);
	_add_row("", "color_b", TTR("Color B"), ROW_COLOR);
	const String foliage = "material.foliage";
	_add_row(foliage, "enabled", TTR("Sway Shader"), ROW_BOOL, 0, 1, 1, String(), -1, TTR("Built-in sources only; a prop keeps its own materials."));
	_add_row(foliage, "sway_strength", TTR("Sway Strength"), ROW_NUMBER, 0, 2, 0.01);
	_add_row(foliage, "sway_speed", TTR("Sway Speed"), ROW_NUMBER, 0, 10, 0.05);
	_add_row(foliage, "sway_frequency", TTR("Sway Frequency"), ROW_NUMBER, 0, 10, 0.05);
	_add_row(foliage, "gust_strength", TTR("Gust Response"), ROW_NUMBER, 0, 2, 0.01);
	_add_row(foliage, "backlight_color", TTR("Backlight Color"), ROW_COLOR);
	_add_row(foliage, "backlight_strength", TTR("Backlight"), ROW_NUMBER, 0, 4, 0.05);
	_add_row(foliage, "double_sided", TTR("Double Sided"), ROW_BOOL);

	resnap = memnew(Button);
	resnap->set_text(TTRC("Resnap / Rebuild"));
	resnap->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DFoliagePanel::_resnap_pressed));
	add_child(resnap);
}
