// The Prop Maker's linked material presets and the extra material channels (StudioAssetsPage).

#include "studio_assets_page.h"

#include "core/object/callable_mp.h"
#include "editor/plugins/studio_material_presets.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/spin_box.h"
#include "scene/scene_string_names.h"

// The extra map slots, by their texture_dialog_face codes -4, -5 and -6.
static const char *EXTRA_MAP_KEYS[3] = { "metallic_texture_path", "ao_texture_path", "emission_texture_path" };
static constexpr int EXTRA_MAP_FIRST_CODE = -4;

static void _preset_row(GridContainer *p_grid, const String &p_label, Control *p_control) {
	Label *label = memnew(Label);
	label->set_text(p_label);
	p_grid->add_child(label);
	p_control->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(p_control);
}

static SpinBox *_preset_spin(double p_min, double p_max, double p_step, double p_value) {
	SpinBox *spin = memnew(SpinBox);
	spin->set_min(p_min);
	spin->set_max(p_max);
	spin->set_step(p_step);
	spin->set_value_no_signal(p_value);
	return spin;
}

static Button *_preset_button(const String &p_text, const String &p_tooltip) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->set_tooltip_text(p_tooltip);
	return button;
}

static String _linked_id(const Dictionary &p_material) {
	return String(p_material.get("preset", ""));
}

static void _add_preset_item(OptionButton *p_option, const String &p_text, const String &p_id) {
	p_option->add_item(p_text);
	p_option->set_item_metadata(p_option->get_item_count() - 1, p_id);
}

static void _select_preset_item(OptionButton *p_option, const String &p_id) {
	for (int i = 0; i < p_option->get_item_count(); i++) {
		if (String(p_option->get_item_metadata(i)) == p_id) {
			p_option->select(i);
			return;
		}
	}
	_add_preset_item(p_option, vformat(TTR("%s (missing)"), p_id), p_id);
	p_option->select(p_option->get_item_count() - 1);
}

String StudioAssetsPage::_map_key_for_code(int p_code) const {
	const int index = EXTRA_MAP_FIRST_CODE - p_code;
	return index >= 0 && index < 3 ? String(EXTRA_MAP_KEYS[index]) : String();
}

void StudioAssetsPage::_build_preset_controls(GridContainer *p_grid) {
	const String labels[3] = { TTR("Metallic Map"), TTR("AO Map"), TTR("Emission Map") };
	for (int i = 0; i < 3; i++) {
		const int code = EXTRA_MAP_FIRST_CODE - i;
		HBoxContainer *row = memnew(HBoxContainer);
		LineEdit *edit = memnew(LineEdit);
		edit->set_h_size_flags(SIZE_EXPAND_FILL);
		edit->set_placeholder("res://textures/...png");
		edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioAssetsPage::_extra_map_text_changed).bind(code));
		row->add_child(edit);
		Button *browse = _preset_button(TTR("Browse..."), String());
		browse->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_texture_browse).bind(code));
		row->add_child(browse);
		Button *clear = _preset_button(TTR("Clear"), String());
		clear->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_texture_clear).bind(code));
		row->add_child(clear);
		_preset_row(p_grid, labels[i], row);
		extra_map_edits[i] = edit;
	}
	extra_map_edits[0]->set_tooltip_text(TTR("Multiplies Metallic, so set Metallic above 0."));
	extra_map_edits[2]->set_tooltip_text(TTR("Added to the Emission colour. Needs Emission Energy above 0."));
	ao_affect_spin = _preset_spin(0, 1, 0.05, 0);
	ao_affect_spin->set_tooltip_text(TTR("How much the AO map also darkens direct light."));
	ao_affect_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_extra_number_changed).bind(String("ao_light_affect")));
	_preset_row(p_grid, TTR("AO Light Affect"), ao_affect_spin);

	transparency_option = memnew(OptionButton);
	for (const String &mode : StudioPropBuilder::get_transparency_modes()) {
		transparency_option->add_item(mode.capitalize());
	}
	transparency_option->set_tooltip_text(TTR("Auto blends only when Alpha is below 1."));
	transparency_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_transparency_selected));
	_preset_row(p_grid, TTR("Transparency"), transparency_option);
	cutoff_spin = _preset_spin(0, 1, 0.01, 0.5);
	cutoff_spin->set_tooltip_text(TTR("Alpha Scissor only: pixels below this are not drawn."));
	cutoff_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_extra_number_changed).bind(String("alpha_scissor_threshold")));
	_preset_row(p_grid, TTR("Scissor Threshold"), cutoff_spin);
	cull_option = memnew(OptionButton);
	for (const String &mode : StudioPropBuilder::get_cull_modes()) {
		cull_option->add_item(mode.capitalize());
	}
	cull_option->set_tooltip_text(TTR("Auto draws both sides of a Quad and the outside of everything else."));
	cull_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_cull_selected));
	_preset_row(p_grid, TTR("Culling"), cull_option);
	sharpness_spin = _preset_spin(0.1, 64, 0.1, 4.0);
	sharpness_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_extra_number_changed).bind(String("triplanar_sharpness")));
	_preset_row(p_grid, TTR("Triplanar Sharpness"), sharpness_spin);

	preset_option = memnew(OptionButton);
	preset_option->set_tooltip_text(TTR("Links every selected part to a preset. Editing a value here overrides the preset for that part only. Built-ins have no textures; your own are in res://data/materials."));
	preset_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_preset_selected));
	_preset_row(p_grid, TTR("Preset"), preset_option);
	override_label = memnew(Label);
	override_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	override_label->set_custom_minimum_size(Size2(80, 0) * EDSCALE);
	_preset_row(p_grid, TTR("Overrides"), override_label);

	HBoxContainer *link_row = memnew(HBoxContainer);
	reset_override_button = memnew(MenuButton);
	reset_override_button->set_text(TTR("Reset Override"));
	reset_override_button->set_flat(false);
	reset_override_button->get_popup()->connect("index_pressed", callable_mp(this, &StudioAssetsPage::_reset_override_pressed));
	link_row->add_child(reset_override_button);
	detach_button = _preset_button(TTR("Detach Preset"), TTR("Keeps the current look and removes the link."));
	detach_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_detach_preset_pressed));
	link_row->add_child(detach_button);
	_preset_row(p_grid, String(), link_row);

	HBoxContainer *save_row = memnew(HBoxContainer);
	Button *save_as = _preset_button(TTR("Save as Preset..."), TTR("A new preset in res://data/materials from this part's material."));
	save_as->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_save_preset_pressed));
	save_row->add_child(save_as);
	update_preset_button = _preset_button(TTR("Update Preset..."), TTR("Writes this part's values into its preset. Every part linked to it follows."));
	update_preset_button->connect(SceneStringName(pressed), callable_mp(this, &StudioAssetsPage::_update_preset_pressed));
	save_row->add_child(update_preset_button);
	_preset_row(p_grid, String(), save_row);

	save_preset_dialog = memnew(ConfirmationDialog);
	save_preset_dialog->set_title(TTR("Save as Preset"));
	save_preset_name = memnew(LineEdit);
	save_preset_name->set_placeholder(TTR("Preset name"));
	save_preset_dialog->add_child(save_preset_name);
	save_preset_dialog->register_text_enter(save_preset_name);
	save_preset_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioAssetsPage::_save_preset_confirmed));
	add_child(save_preset_dialog);
	update_preset_dialog = memnew(ConfirmationDialog);
	update_preset_dialog->set_title(TTR("Update Preset"));
	update_preset_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioAssetsPage::_update_preset_confirmed));
	add_child(update_preset_dialog);
}

// Refills the preset lists only when something on disk may have changed (never per frame).
void StudioAssetsPage::_refresh_material_presets(bool p_force) {
	const uint64_t generation = StudioPropBuilder::get_cache_generation();
	if (!p_force && generation == preset_list_generation) {
		return;
	}
	preset_list_generation = generation;
	const Array presets = StudioMaterialPresets::list();
	preset_option->clear();
	_add_preset_item(preset_option, TTR("None"), String());
	for (const FaceRow &row : face_rows) {
		row.preset->clear();
		_add_preset_item(row.preset, TTR("Part preset"), String());
	}
	for (int i = 0; i < presets.size(); i++) {
		const Dictionary preset = presets[i];
		_add_preset_item(preset_option, preset["name"], preset["id"]);
		for (const FaceRow &row : face_rows) {
			_add_preset_item(row.preset, preset["name"], preset["id"]);
		}
	}
}

// p_stored: the part's material as saved; p_effective: with its presets applied.
void StudioAssetsPage::_fill_preset_fields(const Dictionary &p_stored, const Dictionary &p_effective) {
	_refresh_material_presets(false);
	for (int i = 0; i < 3; i++) {
		extra_map_edits[i]->set_text(p_effective.get(EXTRA_MAP_KEYS[i], ""));
	}
	ao_affect_spin->set_value_no_signal(double(p_effective.get("ao_light_affect", 0.0)));
	cutoff_spin->set_value_no_signal(double(p_effective.get("alpha_scissor_threshold", 0.5)));
	sharpness_spin->set_value_no_signal(double(p_effective.get("triplanar_sharpness", 4.0)));
	transparency_option->select(MAX(0, StudioPropBuilder::get_transparency_modes().find(String(p_effective.get("transparency", "auto")))));
	cull_option->select(MAX(0, StudioPropBuilder::get_cull_modes().find(String(p_effective.get("cull_mode", "auto")))));

	const String id = _linked_id(p_stored);
	const bool missing = !id.is_empty() && StudioMaterialPresets::find(id).is_empty();
	_select_preset_item(preset_option, id);
	const Array overrides = p_stored.get("preset_overrides", Array());
	PackedStringArray names;
	PopupMenu *popup = reset_override_button->get_popup();
	popup->clear();
	if (!overrides.is_empty()) {
		popup->add_item(TTR("All"));
		popup->set_item_metadata(0, String());
	}
	for (int i = 0; i < overrides.size(); i++) {
		const String key = overrides[i];
		names.push_back(key.capitalize());
		popup->add_item(key.capitalize());
		popup->set_item_metadata(popup->get_item_count() - 1, key);
	}
	if (id.is_empty()) {
		override_label->set_text("-");
	} else if (missing) {
		override_label->set_text(TTR("Preset not found. Showing the values saved on the part."));
	} else {
		override_label->set_text(names.is_empty() ? TTR("None (follows the preset)") : String(", ").join(names));
	}
	_update_preset_buttons();

	const Dictionary face_presets = p_stored.get("face_presets", Dictionary());
	for (const FaceRow &row : face_rows) {
		_select_preset_item(row.preset, face_presets.get(row.face, ""));
	}
}

void StudioAssetsPage::_update_preset_buttons() {
	if (!_has_selection()) {
		return;
	}
	const Dictionary material = Dictionary(_part(selected))["material"];
	const String id = _linked_id(material);
	const bool missing = !id.is_empty() && StudioMaterialPresets::find(id).is_empty();
	reset_override_button->set_disabled(Array(material.get("preset_overrides", Array())).is_empty() || missing);
	detach_button->set_disabled(id.is_empty());
	update_preset_button->set_disabled(id.is_empty() || missing);
}

// Runs p_apply on the material of every unlocked selected part, as one undo step.
template <typename F>
void StudioAssetsPage::_edit_selected_materials(F p_apply) {
	const Vector<int> targets = _unlocked_selection();
	if (targets.is_empty()) {
		return;
	}
	_push_undo();
	const Vector<int> twins = _find_twins(targets);
	for (const int index : targets) {
		Dictionary part = _part(index);
		Dictionary material = part["material"];
		p_apply(material);
	}
	_sync_twins(targets, twins, false, true);
	_set_dirty(true);
	_rebuild_preview();
	_fill_part_fields();
}

void StudioAssetsPage::_preset_selected(int p_index) {
	if (updating || p_index < 0) {
		return;
	}
	const String id = preset_option->get_item_metadata(p_index);
	_edit_selected_materials([&](Dictionary &r_material) {
		if (id.is_empty()) {
			StudioMaterialPresets::detach(r_material);
		} else {
			StudioMaterialPresets::assign(r_material, id);
		}
	});
}

void StudioAssetsPage::_face_preset_selected(int p_index, int p_row) {
	if (updating || p_index < 0 || p_row < 0 || p_row >= face_rows.size() || !_has_selection() || _is_part_locked(selected)) {
		return;
	}
	const String id = face_rows[p_row].preset->get_item_metadata(p_index);
	const String face = face_rows[p_row].face;
	_push_undo();
	Vector<int> edited;
	edited.push_back(selected);
	const Vector<int> twins = _find_twins(edited);
	Dictionary part = _part(selected);
	Dictionary material = part["material"];
	Dictionary faces = Dictionary(material.get("face_presets", Dictionary())).duplicate();
	if (id.is_empty()) {
		faces.erase(face);
	} else {
		faces[face] = id;
	}
	if (faces.is_empty()) {
		material.erase("face_presets");
	} else {
		material["face_presets"] = faces;
	}
	_sync_twins(edited, twins, false, true);
	_set_dirty(true);
	_rebuild_preview();
}

void StudioAssetsPage::_reset_override_pressed(int p_index) {
	const String key = reset_override_button->get_popup()->get_item_metadata(p_index);
	_edit_selected_materials([&](Dictionary &r_material) {
		StudioMaterialPresets::reset_override(r_material, key);
	});
}

void StudioAssetsPage::_detach_preset_pressed() {
	_edit_selected_materials([](Dictionary &r_material) {
		StudioMaterialPresets::detach(r_material);
	});
}

void StudioAssetsPage::_save_preset_pressed() {
	if (!_has_selection()) {
		return;
	}
	save_preset_name->set_text(String());
	save_preset_dialog->popup_centered(Size2(320, 0) * EDSCALE);
	save_preset_name->grab_focus();
}

void StudioAssetsPage::_save_preset_confirmed() {
	const String name = save_preset_name->get_text().strip_edges();
	if (name.is_empty() || !_has_selection()) {
		_set_status(TTR("Give the preset a name."));
		return;
	}
	const Dictionary effective = StudioPropBuilder::effective_material(Dictionary(_part(selected))["material"]);
	// The surface values always, and whatever else differs from a new material. The rest stays each part's own.
	const Dictionary defaults = StudioPropBuilder::default_material();
	const PackedStringArray surface = String("tint,roughness,metallic,alpha,emission_color,emission_energy").split(",");
	Dictionary values;
	for (const String &key : StudioMaterialPresets::get_keys()) {
		if (effective.has(key) && (surface.has(key) || effective[key] != defaults[key])) {
			values[key] = effective[key];
		}
	}
	const String id = StudioMaterialPresets::make_id(name);
	const String error = StudioMaterialPresets::save(id, name, values);
	if (!error.is_empty()) {
		_set_status(error);
		return;
	}
	preset_list_generation = UINT64_MAX;
	_edit_selected_materials([&](Dictionary &r_material) {
		StudioMaterialPresets::assign(r_material, id);
	});
	_set_status(vformat(TTR("Saved the material preset %s to %s."), name, StudioMaterialPresets::path_for_id(id)));
}

void StudioAssetsPage::_update_preset_pressed() {
	if (!_has_selection()) {
		return;
	}
	const String id = _linked_id(Dictionary(_part(selected))["material"]);
	const Dictionary preset = StudioMaterialPresets::find(id);
	if (preset.is_empty()) {
		return;
	}
	update_preset_dialog->set_text(vformat(TTR("Write this part's values into the preset \"%s\"? Every part linked to it changes."), String(preset["name"])));
	update_preset_dialog->popup_centered();
}

void StudioAssetsPage::_update_preset_confirmed() {
	if (!_has_selection()) {
		return;
	}
	const Dictionary stored = Dictionary(_part(selected))["material"];
	const String id = _linked_id(stored);
	const Dictionary preset = StudioMaterialPresets::find(id);
	if (preset.is_empty()) {
		return;
	}
	// The keys the preset already decides, plus the ones this part overrides.
	const Dictionary effective = StudioPropBuilder::effective_material(stored);
	const Dictionary old_values = preset["material"];
	const Array overrides = stored.get("preset_overrides", Array());
	Dictionary values;
	for (const String &key : StudioMaterialPresets::get_keys()) {
		if (effective.has(key) && (old_values.has(key) || overrides.has(key))) {
			values[key] = effective[key];
		}
	}
	const String error = StudioMaterialPresets::save(id, preset["name"], values);
	if (!error.is_empty()) {
		_set_status(error);
		return;
	}
	preset_list_generation = UINT64_MAX;
	_edit_selected_materials([](Dictionary &r_material) {
		StudioMaterialPresets::reset_override(r_material);
	});
	_set_status(vformat(TTR("Updated the material preset %s."), String(preset["name"])));
}

void StudioAssetsPage::_extra_map_text_changed(const String &p_text, int p_code) {
	_set_material_value(_map_key_for_code(p_code), p_text.strip_edges(), _map_key_for_code(p_code));
}

void StudioAssetsPage::_extra_number_changed(double p_value, const String &p_key) {
	_set_material_value(p_key, p_value, p_key);
}

void StudioAssetsPage::_transparency_selected(int p_index) {
	const PackedStringArray modes = StudioPropBuilder::get_transparency_modes();
	_set_material_value("transparency", modes[CLAMP(p_index, 0, modes.size() - 1)], String());
}

void StudioAssetsPage::_cull_selected(int p_index) {
	const PackedStringArray modes = StudioPropBuilder::get_cull_modes();
	_set_material_value("cull_mode", modes[CLAMP(p_index, 0, modes.size() - 1)], String());
}
