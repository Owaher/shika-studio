#include "studio_scene3d_env_panel.h"

#include "core/config/project_settings.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/spin_box.h"

namespace {

enum RowType {
	ROW_NUMBER,
	ROW_BOOL,
	ROW_COLOR,
	ROW_OPTION, // "value:Label,..."; the "" value erases the key.
	ROW_PATH,
	ROW_BIAS, // An override box and a number; unticked erases the key.
};

// The colour of a black body at p_kelvin (Tanner Helland's fit, good from 1000 to 40000 K).
Color _kelvin_color(double p_kelvin) {
	const double t = CLAMP(p_kelvin, 1000.0, 40000.0) / 100.0;
	const double r = t <= 66.0 ? 255.0 : 329.698727446 * Math::pow(t - 60.0, -0.1332047592);
	const double g = t <= 66.0 ? 99.4708025861 * Math::log(t) - 161.1195681661 : 288.1221695283 * Math::pow(t - 60.0, -0.0755148492);
	const double b = t >= 66.0 ? 255.0 : (t <= 19.0 ? 0.0 : 138.5177312231 * Math::log(t - 10.0) - 305.0447927307);
	return Color(CLAMP(r, 0.0, 255.0) / 255.0, CLAMP(g, 0.0, 255.0) / 255.0, CLAMP(b, 0.0, 255.0) / 255.0);
}

// The engine's own bias for a light type, shown while a light doesn't override it.
double _engine_bias(const String &p_type, const String &p_key) {
	if (p_key == "shadow_normal_bias") {
		return p_type == "directional" ? 2.0 : 1.0;
	}
	return p_type == "spot" ? 0.03 : 0.1;
}

} // namespace

int StudioScene3DEnvPanel::_add_section(const String &p_title, bool p_open) {
	const int section = section_grids.size();
	Button *button = memnew(Button);
	button->set_text(p_title);
	button->set_flat(true);
	button->set_toggle_mode(true);
	button->set_pressed_no_signal(p_open);
	button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	button->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DEnvPanel::_section_toggled).bind(section));
	add_child(button);
	section_buttons.push_back(button);
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	grid->set_visible(p_open);
	add_child(grid);
	section_grids.push_back(grid);
	return section;
}

void StudioScene3DEnvPanel::_section_toggled(bool p_open, int p_section) {
	section_grids[p_section]->set_visible(p_open);
}

void StudioScene3DEnvPanel::_add_row(const String &p_path, const String &p_key, const String &p_title, int p_type, const Variant &p_fallback, double p_min, double p_max, double p_step, const String &p_options, const String &p_tooltip) {
	const int index = rows.size();
	Row row;
	row.path = p_path;
	row.key = p_key;
	row.type = p_type;
	row.fallback = p_fallback;
	row.section = section_grids.size() - 1;
	GridContainer *grid = section_grids[row.section];

	Label *label = memnew(Label);
	label->set_text(p_title);
	label->set_tooltip_text(p_tooltip);
	label->set_mouse_filter(Control::MOUSE_FILTER_PASS);
	grid->add_child(label);
	row.label = label;

	if (p_type == ROW_NUMBER) {
		SpinBox *spin = memnew(SpinBox);
		spin->set_min(p_min);
		spin->set_max(p_max);
		spin->set_step(p_step);
		spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioScene3DEnvPanel::_number_changed).bind(index));
		row.control = spin;
	} else if (p_type == ROW_BOOL) {
		CheckBox *check = memnew(CheckBox);
		check->set_text(TTRC("On"));
		check->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DEnvPanel::_bool_changed).bind(index));
		row.control = check;
	} else if (p_type == ROW_COLOR) {
		ColorPickerButton *picker = memnew(ColorPickerButton);
		picker->set_edit_alpha(p_options == "alpha");
		if (p_options == "alpha") {
			row.options.push_back(p_options); // Saved with its alpha.
		}
		picker->connect("color_changed", callable_mp(this, &StudioScene3DEnvPanel::_color_changed).bind(index));
		row.control = picker;
	} else if (p_type == ROW_OPTION) {
		OptionButton *option = memnew(OptionButton);
		for (const String &entry : p_options.split(",")) {
			option->add_item(entry.get_slicec(':', 1));
			row.options.push_back(entry.get_slicec(':', 0));
		}
		option->connect(SceneStringName(item_selected), callable_mp(this, &StudioScene3DEnvPanel::_option_selected).bind(index));
		row.control = option;
	} else if (p_type == ROW_PATH) {
		LineEdit *edit = memnew(LineEdit);
		edit->set_placeholder("res://...");
		edit->connect(SceneStringName(text_submitted), callable_mp(this, &StudioScene3DEnvPanel::_text_submitted).bind(index));
		edit->connect(SceneStringName(focus_exited), callable_mp(this, &StudioScene3DEnvPanel::_text_committed).bind(index));
		row.control = edit;
	} else {
		HBoxContainer *box = memnew(HBoxContainer);
		CheckBox *check = memnew(CheckBox);
		check->set_text(TTRC("Override"));
		check->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DEnvPanel::_bias_toggled).bind(index));
		box->add_child(check);
		SpinBox *spin = memnew(SpinBox);
		spin->set_min(p_min);
		spin->set_max(p_max);
		spin->set_step(p_step);
		spin->set_h_size_flags(SIZE_EXPAND_FILL);
		spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioScene3DEnvPanel::_bias_changed).bind(index));
		box->add_child(spin);
		row.spin = spin;
		row.control = box;
	}
	row.control->set_h_size_flags(SIZE_EXPAND_FILL);
	row.control->set_tooltip_text(p_tooltip);
	grid->add_child(row.control);
	rows.push_back(row);
}

// The dictionary at p_path under the target; with p_create, missing ones are added on the way.
Dictionary StudioScene3DEnvPanel::_block(const String &p_path, bool p_create) const {
	Dictionary block = target;
	if (p_path.is_empty()) {
		return block;
	}
	for (const String &key : p_path.split(".")) {
		const Variant next = block.get(key, Variant());
		if (next.get_type() == Variant::DICTIONARY) {
			block = next;
			continue;
		}
		if (!p_create) {
			return Dictionary();
		}
		Dictionary added;
		block[key] = added;
		block = added;
	}
	return block;
}

void StudioScene3DEnvPanel::_write(int p_row, const Variant &p_value) {
	if (updating || locked || target.is_empty()) {
		return;
	}
	const Row &row = rows[p_row];
	const Dictionary current = _block(row.path, false);
	const bool erase = p_value.get_type() == Variant::NIL;
	if (erase ? !current.has(row.key) : (current.has(row.key) && current[row.key] == p_value)) {
		return;
	}
	before_change.call(String("panel_") + row.path + "." + row.key);
	Dictionary block = _block(row.path, true);
	if (erase) {
		block.erase(row.key);
	} else {
		block[row.key] = p_value;
	}
	after_change.call();
}

void StudioScene3DEnvPanel::_number_changed(double p_value, int p_row) {
	_write(p_row, p_value);
}

void StudioScene3DEnvPanel::_bool_changed(bool p_value, int p_row) {
	_write(p_row, p_value);
}

void StudioScene3DEnvPanel::_color_changed(const Color &p_color, int p_row) {
	_write(p_row, "#" + p_color.to_html(!rows[p_row].options.is_empty()));
}

void StudioScene3DEnvPanel::_option_selected(int p_index, int p_row) {
	const String value = rows[p_row].options[p_index];
	_write(p_row, value.is_empty() ? Variant() : Variant(value));
}

void StudioScene3DEnvPanel::_text_committed(int p_row) {
	const String text = static_cast<LineEdit *>(rows[p_row].control)->get_text().strip_edges();
	if (text.is_empty() && !_block(rows[p_row].path, false).has(rows[p_row].key)) {
		return;
	}
	_write(p_row, text);
}

void StudioScene3DEnvPanel::_text_submitted(const String &p_text, int p_row) {
	_text_committed(p_row);
}

void StudioScene3DEnvPanel::_bias_toggled(bool p_on, int p_row) {
	_write(p_row, p_on ? Variant(rows[p_row].spin->get_value()) : Variant());
}

void StudioScene3DEnvPanel::_bias_changed(double p_value, int p_row) {
	if (_block(rows[p_row].path, false).has(rows[p_row].key)) {
		_write(p_row, p_value);
	}
}

void StudioScene3DEnvPanel::_kelvin_pressed() {
	if (locked || target.is_empty()) {
		return;
	}
	const String color = "#" + _kelvin_color(kelvin_spin->get_value()).to_html(false);
	if (String(target.get("color", "")) == color) {
		return;
	}
	before_change.call(String("panel_kelvin"));
	target["color"] = color;
	after_change.call();
}

void StudioScene3DEnvPanel::_refresh() {
	updating = true;
	for (const Row &row : rows) {
		const Dictionary block = _block(row.path, false);
		const Variant value = block.get(row.key, row.fallback);
		switch (row.type) {
			case ROW_NUMBER:
				static_cast<SpinBox *>(row.control)->set_value_no_signal(double(value));
				break;
			case ROW_BOOL:
				static_cast<CheckBox *>(row.control)->set_pressed_no_signal(value.booleanize());
				break;
			case ROW_COLOR:
				static_cast<ColorPickerButton *>(row.control)->set_pick_color(Color::html(String(value)));
				break;
			case ROW_OPTION:
				static_cast<OptionButton *>(row.control)->select(MAX(row.options.find(String(value)), 0));
				break;
			case ROW_PATH: {
				LineEdit *edit = static_cast<LineEdit *>(row.control);
				if (!edit->has_focus() && edit->get_text() != String(value)) {
					edit->set_text(String(value));
				}
			} break;
			case ROW_BIAS: {
				const bool on = block.has(row.key);
				static_cast<CheckBox *>(row.control->get_child(0))->set_pressed_no_signal(on);
				row.spin->set_value_no_signal(on ? double(value) : _engine_bias(light_type, row.key));
				row.spin->set_editable(on);
			} break;
		}
	}
	if (mode == ENVIRONMENT) {
		// The engine applies the depth curve to linear (depth) fog only.
		const bool linear = String(_block("environment.fog", false).get("mode", "exponential")) == "linear";
		for (const Row &row : rows) {
			if (row.key == "depth_curve") {
				static_cast<SpinBox *>(row.control)->set_editable(linear);
			}
		}
		const String renderer = GLOBAL_GET("rendering/renderer/rendering_method");
		note->set_visible(renderer != "forward_plus");
		note->set_text(vformat(TTR("This project renders with %s: SSR, SDFGI, volumetric fog and depth of field may not show. Use Forward+."), renderer));
	}
	updating = false;
}

void StudioScene3DEnvPanel::set_callbacks(const Callable &p_before_change, const Callable &p_after_change) {
	before_change = p_before_change;
	after_change = p_after_change;
}

void StudioScene3DEnvPanel::show_target(const Dictionary &p_target, bool p_locked) {
	target = p_target;
	locked = p_locked;
	light_type = String(p_target.get("type", ""));
	bool visible = !p_target.is_empty();
	if (mode == ITEM) {
		const bool light = light_type == "directional" || light_type == "omni" || light_type == "spot";
		const bool probe = String(p_target.get("kind", "")) == "reflection_probe";
		const bool decal = String(p_target.get("kind", "")) == "decal_3d";
		visible = light || probe || decal;
		for (int i = 0; i < 3; i++) { // Section 0: lights. Section 1: reflection probe. Section 2: decal.
			const bool shown = i == 0 ? light : (i == 1 ? probe : decal);
			section_buttons[i]->set_visible(shown);
			section_grids[i]->set_visible(shown && section_buttons[i]->is_pressed());
		}
	}
	set_visible(visible);
	if (visible) {
		_refresh();
	}
}

StudioScene3DEnvPanel::StudioScene3DEnvPanel(Mode p_mode) {
	mode = p_mode;
	set_h_size_flags(SIZE_EXPAND_FILL);

	if (mode == ITEM) {
		_add_section(TTR("Shadow Bias & Colour Temperature"), true);
		Label *label = memnew(Label);
		label->set_text(TTRC("Kelvin"));
		section_grids[0]->add_child(label);
		HBoxContainer *kelvin_row = memnew(HBoxContainer);
		kelvin_row->set_h_size_flags(SIZE_EXPAND_FILL);
		kelvin_spin = memnew(SpinBox);
		kelvin_spin->set_min(1000);
		kelvin_spin->set_max(12000);
		kelvin_spin->set_step(100);
		kelvin_spin->set_value(5500);
		kelvin_spin->set_h_size_flags(SIZE_EXPAND_FILL);
		kelvin_row->add_child(kelvin_spin);
		Button *apply = memnew(Button);
		apply->set_text(TTRC("Set Color"));
		apply->set_tooltip_text(TTRC("Writes the colour of this temperature to the light (2700 warm bulb, 5500 daylight, 9000 blue sky). Only the colour is saved."));
		apply->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEnvPanel::_kelvin_pressed));
		kelvin_row->add_child(apply);
		section_grids[0]->add_child(kelvin_row);
		_add_row("", "shadow_bias", TTR("Shadow Bias"), ROW_BIAS, 0.1, 0, 10, 0.001, "", TTR("Raise to remove shadow acne; too much detaches shadows. Unticked keeps the engine's default."));
		_add_row("", "shadow_normal_bias", TTR("Normal Bias"), ROW_BIAS, 1.0, 0, 10, 0.01);

		_add_section(TTR("Reflection Probe"), true);
		_add_row("", "intensity", TTR("Intensity"), ROW_NUMBER, 1.0, 0, 1, 0.01);
		_add_row("", "max_distance", TTR("Max Distance (m)"), ROW_NUMBER, 0.0, 0, 16384, 0.1, "", TTR("0: as far as the box."));
		_add_row("", "box_projection", TTR("Box Projection"), ROW_BOOL, true, 0, 1, 1, "", TTR("For rooms: reflections line up with the box walls."));
		_add_row("", "interior", TTR("Interior"), ROW_BOOL, false, 0, 1, 1, "", TTR("Leaves the sky out."));
		_add_row("", "update_mode", TTR("Update"), ROW_OPTION, "once", 0, 1, 1, "once:Once (cheap),always:Always (expensive)");
		_add_row("", "enable_shadows", TTR("Shadows In Capture"), ROW_BOOL, false);

		_add_section(TTR("Decal"), true);
		_add_row("", "albedo_path", TTR("Albedo (res://)"), ROW_PATH, "", 0, 1, 1, "", TTR("Projected along the box's -Y. Normal and ORM maps need it."));
		_add_row("", "normal_path", TTR("Normal Map"), ROW_PATH, "");
		_add_row("", "orm_path", TTR("ORM Map"), ROW_PATH, "", 0, 1, 1, "", TTR("Occlusion, roughness, metallic."));
		_add_row("", "emission_path", TTR("Emission Map"), ROW_PATH, "");
		_add_row("", "emission_energy", TTR("Emission Energy"), ROW_NUMBER, 1.0, 0, 16, 0.05);
		_add_row("", "modulate", TTR("Modulate"), ROW_COLOR, "#ffffffff", 0, 1, 1, "alpha");
		_add_row("", "albedo_mix", TTR("Albedo Mix"), ROW_NUMBER, 1.0, 0, 1, 0.01, "", TTR("0: only the normal and ORM maps change the surface."));
		_add_row("", "normal_fade", TTR("Normal Fade"), ROW_NUMBER, 0.0, 0, 0.999, 0.001, "", TTR("Fades on surfaces turned away from the projection."));
		_add_row("", "upper_fade", TTR("Upper Fade"), ROW_NUMBER, 0.3, 0, 8, 0.01);
		_add_row("", "lower_fade", TTR("Lower Fade"), ROW_NUMBER, 0.3, 0, 8, 0.01);
		_add_row("distance_fade", "enabled", TTR("Distance Fade"), ROW_BOOL, false);
		_add_row("distance_fade", "begin", TTR("Fade Begin (m)"), ROW_NUMBER, 40.0, 0, 4096, 0.1);
		_add_row("distance_fade", "length", TTR("Fade Length (m)"), ROW_NUMBER, 10.0, 0, 4096, 0.1);
		_add_row("", "cull_mask", TTR("Cull Mask (layer bits)"), ROW_NUMBER, 1048575.0, 0, 1048575, 1, "", TTR("Which render layers receive the decal. Everything is on layer 1 today, sprites included."));
		_add_row("", "affect_sprites", TTR("Affect Sprites"), ROW_BOOL, false, 0, 1, 1, "", TTR("Off: cutouts, characters, their blob shadows and balloons (render layer 20) are never painted."));
		return;
	}

	note = memnew(Label);
	note->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	note->set_visible(false);
	add_child(note);

	const Dictionary extra = StudioScene3D::optional_environment();
	const Dictionary dof = StudioScene3D::default_dof();
	const auto block_row = [&](const char *p_block, const char *p_key, const String &p_title, int p_type, double p_min = 0, double p_max = 1, double p_step = 0.01, const String &p_tooltip = String()) {
		_add_row(String("environment.") + p_block, p_key, p_title, p_type, Dictionary(extra[p_block])[p_key], p_min, p_max, p_step, String(), p_tooltip);
	};

	_add_section(TTR("Ambient & Reflections"), false);
	_add_row("environment", "ambient_source", TTR("Ambient Source"), ROW_OPTION, "", 0, 1, 1, ":Default,background:Background,disabled:Disabled,color:Ambient Color,sky:Sky", TTR("Default keeps the Sky Lights Ambient rule."));
	_add_row("environment", "reflected_light_source", TTR("Reflected Light"), ROW_OPTION, "", 0, 1, 1, ":Default,background:Background,disabled:Disabled,sky:Sky");

	_add_section(TTR("Fog Extras (needs Fog on)"), false);
	block_row("fog", "sky_affect", TTR("Sky Affect"), ROW_NUMBER, 0, 1);
	block_row("fog", "height", TTR("Fog Height (m)"), ROW_NUMBER, -1024, 1024, 0.1);
	block_row("fog", "height_density", TTR("Height Density"), ROW_NUMBER, -16, 16, 0.001);
	block_row("fog", "depth_curve", TTR("Depth Curve"), ROW_NUMBER, 0.05, 16, 0.05, TTR("Linear fog only; exponential fog ignores it."));
	block_row("fog", "sun_scatter", TTR("Sun Scatter"), ROW_NUMBER, 0, 8);
	block_row("fog", "aerial_perspective", TTR("Aerial Perspective"), ROW_NUMBER, 0, 1, 0.001);

	_add_section(TTR("Volumetric Fog"), false);
	block_row("volumetric_fog", "enabled", TTR("Volumetric Fog"), ROW_BOOL, 0, 1, 1, TTR("Forward+ only. A moderate GPU cost; keep Length short on small sets."));
	block_row("volumetric_fog", "density", TTR("Density"), ROW_NUMBER, 0, 1, 0.001);
	block_row("volumetric_fog", "albedo", TTR("Albedo"), ROW_COLOR);
	block_row("volumetric_fog", "emission", TTR("Emission"), ROW_COLOR);
	block_row("volumetric_fog", "emission_energy", TTR("Emission Energy"), ROW_NUMBER, 0, 16, 0.05);
	block_row("volumetric_fog", "anisotropy", TTR("Anisotropy"), ROW_NUMBER, -0.9, 0.9);
	block_row("volumetric_fog", "length", TTR("Length (m)"), ROW_NUMBER, 0.5, 1024, 0.5);
	block_row("volumetric_fog", "ambient_inject", TTR("Ambient Inject"), ROW_NUMBER, 0, 16);
	block_row("volumetric_fog", "sky_affect", TTR("Sky Affect"), ROW_NUMBER, 0, 1);
	block_row("volumetric_fog", "detail_spread", TTR("Detail Spread"), ROW_NUMBER, 0.5, 6, 0.1);

	_add_section(TTR("Screen-Space Reflections"), false);
	block_row("ssr", "enabled", TTR("SSR"), ROW_BOOL, 0, 1, 1, TTR("Forward+ only. Reflects what is on screen; worth it for glossy floors."));
	block_row("ssr", "max_steps", TTR("Max Steps"), ROW_NUMBER, 32, 512, 1);
	block_row("ssr", "fade_in", TTR("Fade In"), ROW_NUMBER, 0, 16);
	block_row("ssr", "fade_out", TTR("Fade Out"), ROW_NUMBER, 0, 128, 0.1);
	block_row("ssr", "depth_tolerance", TTR("Depth Tolerance"), ROW_NUMBER, 0.01, 128, 0.01);

	_add_section(TTR("SDFGI (heavy)"), false);
	block_row("sdfgi", "enabled", TTR("SDFGI"), ROW_BOOL, 0, 1, 1, TTR("Forward+ only, and heavy on a laptop GPU. Thin walls leak light; avoid stacking it with SSIL."));
	block_row("sdfgi", "cascades", TTR("Cascades"), ROW_NUMBER, 1, 8, 1);
	block_row("sdfgi", "min_cell_size", TTR("Min Cell Size (m)"), ROW_NUMBER, 0.01, 64, 0.01);
	block_row("sdfgi", "use_occlusion", TTR("Occlusion"), ROW_BOOL);
	block_row("sdfgi", "energy", TTR("Energy"), ROW_NUMBER, 0, 16, 0.05);

	_add_section(TTR("Color Adjustments"), false);
	block_row("adjustments", "enabled", TTR("Adjustments"), ROW_BOOL);
	block_row("adjustments", "brightness", TTR("Brightness"), ROW_NUMBER, 0, 8);
	block_row("adjustments", "contrast", TTR("Contrast"), ROW_NUMBER, 0, 8);
	block_row("adjustments", "saturation", TTR("Saturation"), ROW_NUMBER, 0, 8);
	_add_row("environment.adjustments", "color_correction", TTR("LUT / Gradient"), ROW_PATH, "", 0, 1, 1, "", TTR("A res:// 3D LUT (imported as Texture3D) or GradientTexture1D. A bad path is ignored with a warning."));

	_add_section(TTR("Depth of Field (Camera Mode)"), false);
	for (int i = 0; i < 2; i++) {
		const String side = i == 0 ? "far" : "near";
		const Dictionary values = dof[side];
		const String path = "camera.dof." + side;
		_add_row(path, "enabled", i == 0 ? TTR("Far Blur") : TTR("Near Blur"), ROW_BOOL, values["enabled"]);
		_add_row(path, "distance", i == 0 ? TTR("Far Distance (m)") : TTR("Near Distance (m)"), ROW_NUMBER, values["distance"], 0.01, 8192, 0.1);
		_add_row(path, "transition", i == 0 ? TTR("Far Transition (m)") : TTR("Near Transition (m)"), ROW_NUMBER, values["transition"], 0, 8192, 0.1);
	}
	_add_row("camera.dof", "amount", TTR("Blur Amount"), ROW_NUMBER, dof["amount"], 0, 1, 0.005);
}
