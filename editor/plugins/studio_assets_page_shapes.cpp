// The Prop Maker's "shape_params" rows (studio_prop_shapes.h): built from the shape's parameter table, so a new
// parameter needs no code here.

#include "studio_assets_page.h"

#include "core/object/callable_mp.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/plugins/studio_prop_shapes.h"
#include "scene/gui/box_container.h"
#include "scene/gui/check_box.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/spin_box.h"
#include "scene/scene_string_names.h"

void StudioAssetsPage::_build_shape_fields(Control *p_parent) {
	shape_grid = memnew(GridContainer);
	shape_grid->set_columns(2);
	shape_frame = StudioUI::frame(shape_grid);
	p_parent->add_child(shape_frame);
}

void StudioAssetsPage::_fill_shape_fields(const Dictionary &p_part) {
	const String shape = p_part.get("shape", "box");
	int count = 0;
	const StudioPropShapes::Spec *specs = StudioPropShapes::get_specs(shape, count);
	shape_frame->set_visible(count > 0);
	if (shape != shape_fields_for) {
		shape_fields_for = shape;
		shape_controls.clear();
		while (shape_grid->get_child_count() > 0) {
			Node *child = shape_grid->get_child(0);
			shape_grid->remove_child(child);
			child->queue_free();
		}
		for (int i = 0; i < count; i++) {
			const StudioPropShapes::Spec &spec = specs[i];
			const String key = spec.key;
			Label *label = memnew(Label);
			label->set_text(key.capitalize());
			shape_grid->add_child(label);
			Control *control = nullptr;
			if (spec.type == StudioPropShapes::PARAM_BOOL) {
				CheckBox *check = memnew(CheckBox);
				check->connect(SceneStringName(toggled), callable_mp(this, &StudioAssetsPage::_shape_toggled).bind(key));
				control = check;
			} else if (spec.type == StudioPropShapes::PARAM_ENUM) {
				OptionButton *option = memnew(OptionButton);
				for (const String &value : String(spec.options).split(",")) {
					option->add_item(value.capitalize());
					option->set_item_metadata(option->get_item_count() - 1, value);
				}
				option->connect(SceneStringName(item_selected), callable_mp(this, &StudioAssetsPage::_shape_option_selected).bind(key));
				control = option;
			} else {
				SpinBox *spin = memnew(SpinBox);
				spin->set_min(spec.min);
				spin->set_max(spec.max);
				spin->set_step(spec.type == StudioPropShapes::PARAM_INT ? 1.0 : 0.001);
				spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioAssetsPage::_shape_number_changed).bind(key));
				control = spin;
			}
			control->set_h_size_flags(SIZE_EXPAND_FILL);
			shape_grid->add_child(control);
			shape_controls.insert(key, control);
		}
		path_size_spins[0] = path_size_spins[1] = nullptr;
		path_outline = nullptr;
		path_edit_button = nullptr;
		if (shape == "path") {
			_build_path_fields();
		}
	}
	const Dictionary params = StudioPropShapes::params(shape, p_part.get("shape_params", Variant()));
	for (const KeyValue<String, Control *> &entry : shape_controls) {
		const Variant value = params.get(entry.key, Variant());
		if (CheckBox *check = Object::cast_to<CheckBox>(entry.value)) {
			check->set_pressed_no_signal(value);
		} else if (OptionButton *option = Object::cast_to<OptionButton>(entry.value)) {
			for (int i = 0; i < option->get_item_count(); i++) {
				if (option->get_item_metadata(i) == value) {
					option->select(i);
				}
			}
		} else if (SpinBox *spin = Object::cast_to<SpinBox>(entry.value)) {
			spin->set_value_no_signal(value);
			// Bevel segments mean nothing without a bevel (and aren't saved).
			spin->set_editable(entry.key != "bevel_segments" || double(params["bevel"]) > 0);
		}
	}
	_fill_path_fields(p_part);
}

void StudioAssetsPage::_shape_number_changed(double p_value, const String &p_key) {
	_set_shape_param(p_key, p_value);
}

void StudioAssetsPage::_shape_toggled(bool p_pressed, const String &p_key) {
	_set_shape_param(p_key, p_pressed);
}

void StudioAssetsPage::_shape_option_selected(int p_index, const String &p_key) {
	OptionButton *option = Object::cast_to<OptionButton>(shape_controls.has(p_key) ? shape_controls[p_key] : nullptr);
	if (option) {
		_set_shape_param(p_key, option->get_item_metadata(p_index));
	}
}

void StudioAssetsPage::_set_shape_param(const String &p_key, const Variant &p_value) {
	if (updating || !_has_selection() || _is_part_locked(selected)) {
		return;
	}
	_push_undo("shape_" + p_key);
	Vector<int> edited;
	edited.push_back(selected);
	const Vector<int> twins = _find_twins(edited); // Before the change: twins are matched on their parameters.
	Dictionary part = _part(selected);
	const String shape = part.get("shape", "box");
	Dictionary params = Dictionary(part.get("shape_params", Dictionary())).duplicate();
	params[p_key] = p_value;
	const Dictionary stored = StudioPropShapes::normalize_params(shape, params);
	if (stored.is_empty()) {
		part.erase("shape_params");
	} else {
		part["shape_params"] = stored;
	}
	_sync_twins(edited, twins, true, false);
	_set_dirty(true);
	_rebuild_preview();
	_fill_part_fields();
}
