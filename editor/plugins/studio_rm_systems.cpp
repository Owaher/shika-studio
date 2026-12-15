/**************************************************************************/
/*  studio_rm_systems.cpp                                                 */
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

#include "studio_rm_systems.h"

#include "core/config/project_settings.h"
#include "core/error/error_list.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/keyboard.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_rm_flow_graph.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_ui_fx.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/check_button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/tab_container.h"
#include "scene/main/viewport.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"
#include "servers/display/display_server.h"

// The files, in RmFile order.
static const char *RM_PATHS[StudioRmSystems::RM_FILE_MAX] = {
	"res://data/rm_survival_config.json",
	"res://data/rm_expeditions.json",
	"res://data/rm_actions.json",
	"res://data/rm_trio_config.json",
	"res://data/rm_crafting_config.json",
};
static const char *RM_SECTION_TITLES[StudioRmSystems::SECTION_MAX] = {
	TTRC("Survival & Zones"),
	TTRC("Exploration Areas"),
	TTRC("Actions & Rests"),
	TTRC("Trio & Pushcart"),
	TTRC("Cargo & Crafting"),
};
static const char *RM_CHARACTERS_PATH = "res://data/characters.json";
// Gen Event writes here; the runtime id of a file is its name.
static const char *RM_EVENT_DIR = "res://events";
// Studio's Events tab group for generated events.
static const char *RM_EVENT_FOLDER = "00_RM_Auto";
// The GDScript editor this page replaces; while it is enabled both can write the same files.
static const char *RM_ADDON_CFG = "res://addons/rm_studio/plugin.cfg";
// Same EditorSettings project-metadata key as the add-on, so the choice carries over.
static const char *RM_SETTINGS_SECTION = "rm_systems";
static const char *RM_SETTINGS_SIMPLE = "simple_mode";
static const char *RM_LAST_META = "_rm_last"; // A _commit_edit()'s last committed text.

// Same ids as RMSurvival.ITEM_CATEGORIES.
static PackedStringArray _rm_categories() {
	return PackedStringArray{ "material", "consumable", "tool" };
}
static PackedStringArray _rm_effect_fields() {
	return PackedStringArray{ "nova_stamina", "sora_stamina", "nova_warmth", "sora_warmth", "campfire_ac_add" };
}
static PackedStringArray _rm_characters() {
	return PackedStringArray{ "nova", "sora" };
}
static PackedStringArray _rm_modes() {
	return PackedStringArray{ "story", "repeatable" };
}
static PackedStringArray _rm_campfire_fields() {
	return PackedStringArray{ "ignite_ap_cost", "ignite_stamina_cost", "base_ac_duration", "tend_ap_cost", "tend_stamina_cost", "tend_extend_ac" };
}
static PackedStringArray _rm_action_fields() {
	return PackedStringArray{ "ap_cost", "ac_ticks", "nova_stamina_delta", "sora_stamina_delta", "nova_warmth_delta", "sora_warmth_delta", "discovery_pct_gain" };
}
static PackedStringArray _rm_groups() {
	return PackedStringArray{ "actions", "rests" };
}

// str() of a JSON value: "" for a missing (null) one.
static String _rm_str(const Variant &p_value) {
	return p_value.get_type() == Variant::NIL ? String() : String(p_value);
}

static bool _rm_is_dict(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY;
}

static bool _rm_is_array(const Variant &p_value) {
	return p_value.get_type() == Variant::ARRAY;
}

static PackedStringArray _rm_keys(const Dictionary &p_table) {
	PackedStringArray ids;
	const Array keys = p_table.keys();
	for (int i = 0; i < keys.size(); i++) {
		ids.push_back(String(keys[i]));
	}
	return ids;
}

static Array _rm_to_array(const PackedStringArray &p_values) {
	Array out;
	for (const String &value : p_values) {
		out.push_back(value);
	}
	return out;
}

static PackedStringArray _rm_slice(const Vector<String> &p_parts, int p_from) {
	PackedStringArray out;
	for (int i = p_from; i < p_parts.size(); i++) {
		out.push_back(p_parts[i]);
	}
	return out;
}

bool StudioRmSystems::is_available() {
	return FileAccess::exists(RM_PATHS[RM_SURVIVAL]);
}

// ---------------------------------------------------------------------------
// Load and save.

void StudioRmSystems::reload_from_disk() {
	if (is_inside_tree()) {
		get_viewport()->gui_release_focus(); // A field still being typed in commits into the old data now.
	}
	PackedStringArray errors;
	Dictionary data[RM_FILE_MAX];
	for (int i = 0; i < RM_FILE_MAX; i++) {
		data[i] = _read_json(RM_PATHS[i], errors);
	}
	if (errors.is_empty()) {
		_check_shape(data[RM_SURVIVAL], data[RM_EXPEDITIONS], data[RM_ACTIONS], errors);
		_check_trio_shape(data[RM_TRIO], errors);
		_check_crafting_shape(data[RM_CRAFTING], errors);
	}
	loaded = errors.is_empty();
	for (int i = 0; i < RM_FILE_MAX; i++) {
		files[i] = loaded ? data[i] : Dictionary();
		saved_text[i] = loaded ? _serialize(files[i]) : String();
	}
	mood_ids = StudioDatabasePage::list_ids(StudioDatabasePage::REG_MOODS); // Built-ins first.
	character_ids = _read_character_ids();
	_update_addon_warning();
	_set_dirty(false);
	_rebuild();
	if (loaded) {
		_report(TTR("Loaded RM data from disk."));
	} else {
		_warn(TTR("Load failed, editing is disabled: ") + String("; ").join(errors));
	}
}

bool StudioRmSystems::save_if_dirty(String &r_summary) {
	if (!dirty) {
		return true;
	}
	const bool ok = _save_all();
	r_summary = status_label->get_text();
	return ok;
}

bool StudioRmSystems::_save_all() {
	if (is_inside_tree()) {
		get_viewport()->gui_release_focus(); // Commits a field that is still being typed in.
	}
	if (!loaded) {
		_report(TTR("Nothing saved: the data did not load."), true);
		return false;
	}
	const PackedStringArray problems = _validate();
	if (!problems.is_empty()) {
		const String hint = simple ? TTR(" (turn off Simple Mode to see hidden fields)") : String();
		_report(TTR("Not saved: ") + String("; ").join(problems) + hint, true);
		return false;
	}
	PackedStringArray written;
	for (int i = 0; i < RM_FILE_MAX; i++) {
		const String text = _serialize(files[i]);
		if (text == saved_text[i]) {
			continue;
		}
		if (!_store_text(RM_PATHS[i], text)) {
			_report(vformat(TTR("Could not write %s."), RM_PATHS[i]), true);
			return false;
		}
		saved_text[i] = text;
		written.push_back(String(RM_PATHS[i]).get_file());
	}
	_set_dirty(false);
	if (written.is_empty()) {
		_report(TTR("No changes to save."));
	} else {
		_report(TTR("Saved ") + String(", ").join(written));
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->scan();
		}
	}
	return true;
}

Dictionary StudioRmSystems::_read_json(const String &p_path, PackedStringArray &r_errors) {
	if (!FileAccess::exists(p_path)) {
		r_errors.push_back("missing " + p_path);
		return Dictionary();
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK) {
		r_errors.push_back(vformat("%s line %d: %s", p_path, json->get_error_line(), json->get_error_message()));
		return Dictionary();
	}
	if (!_rm_is_dict(json->get_data())) {
		r_errors.push_back(p_path + " is not a JSON object");
		return Dictionary();
	}
	return json->get_data();
}

void StudioRmSystems::_check_shape(const Dictionary &p_survival, const Dictionary &p_expeditions, const Dictionary &p_actions, PackedStringArray &r_errors) {
	for (const char *key : { "characters", "zones", "campfire" }) {
		if (!_rm_is_dict(p_survival.get(key, Variant()))) {
			r_errors.push_back(vformat("survival.%s must be an object", key));
		}
	}
	if (!_rm_is_array(p_survival.get("time_blocks", Variant()))) {
		r_errors.push_back("survival.time_blocks must be a list");
	}
	if (!_rm_is_dict(p_expeditions.get("expeditions", Variant()))) {
		r_errors.push_back("expeditions.expeditions must be an object");
	}
	for (const String &group : _rm_groups()) {
		if (!_rm_is_dict(p_actions.get(group, Variant()))) {
			r_errors.push_back(vformat("actions.%s must be an object", group));
		}
	}
	if (!r_errors.is_empty()) {
		return;
	}
	const Dictionary list = p_expeditions["expeditions"];
	for (const String &id : _rm_keys(list)) {
		const Variant row = list[id];
		if (!_rm_is_dict(row)) {
			continue;
		}
		const Dictionary entry = row;
		if (entry.get("area_id", "").get_type() != Variant::STRING) {
			r_errors.push_back(id + ".area_id must be a string");
		}
		const Variant linked = entry.get("linked_areas", Array());
		bool linked_ok = _rm_is_array(linked);
		if (linked_ok) {
			const Array values = linked;
			for (int i = 0; i < values.size(); i++) {
				linked_ok = linked_ok && values[i].get_type() == Variant::STRING;
			}
		}
		if (!linked_ok) {
			r_errors.push_back(id + ".linked_areas must be a list of area ids");
		}
	}
	const Dictionary characters = p_survival["characters"];
	for (const String &who : _rm_characters()) {
		if (!_rm_is_dict(characters.get(who, Variant()))) {
			r_errors.push_back(vformat("survival.characters.%s must be an object", who));
		}
	}
	const Array blocks = p_survival["time_blocks"];
	for (int i = 0; i < blocks.size(); i++) {
		if (!_rm_is_dict(blocks[i])) {
			r_errors.push_back("every time block must be an object");
		}
	}
	const Dictionary tables[] = { p_survival["zones"], list, p_actions["actions"], p_actions["rests"] };
	for (const Dictionary &table : tables) {
		for (const String &id : _rm_keys(table)) {
			if (!_rm_is_dict(table[id])) {
				r_errors.push_back(id + " must be an object");
			}
		}
	}
}

void StudioRmSystems::_check_trio_shape(const Dictionary &p_trio, PackedStringArray &r_errors) {
	for (const char *key : { "cart", "carry", "comfort", "safe_spots" }) {
		if (!_rm_is_dict(p_trio.get(key, Variant()))) {
			r_errors.push_back(vformat("trio.%s must be an object", key));
			return;
		}
	}
	const Dictionary cart = p_trio["cart"];
	const Variant seat = cart.get("sora_seat_offset", Variant());
	if (!_rm_is_array(seat) || Array(seat).size() != 3) {
		r_errors.push_back("trio.cart.sora_seat_offset must be [x, y, z]");
	}
	if (!_rm_is_dict(cart.get("wheel_blockers", Variant()))) {
		r_errors.push_back("trio.cart.wheel_blockers must be an object");
		return;
	}
	const Dictionary tables[] = { cart["wheel_blockers"], p_trio["safe_spots"] };
	for (const Dictionary &table : tables) {
		for (const String &id : _rm_keys(table)) {
			if (!_rm_is_dict(table[id])) {
				r_errors.push_back(id + " must be an object");
			}
		}
	}
}

void StudioRmSystems::_check_crafting_shape(const Dictionary &p_crafting, PackedStringArray &r_errors) {
	for (const char *key : { "cargo", "items", "recipes" }) {
		if (!_rm_is_dict(p_crafting.get(key, Variant()))) {
			r_errors.push_back(vformat("crafting.%s must be an object", key));
			return;
		}
	}
	const Dictionary items = p_crafting["items"];
	const Dictionary recipes = p_crafting["recipes"];
	for (const Dictionary &table : { items, recipes }) {
		for (const String &id : _rm_keys(table)) {
			if (!_rm_is_dict(table[id])) {
				r_errors.push_back(id + " must be an object");
				return;
			}
		}
	}
	for (const String &id : _rm_keys(items)) {
		const Dictionary item = items[id];
		if (item.has("use_effect") && !_rm_is_dict(item["use_effect"])) {
			r_errors.push_back(id + ".use_effect must be an object");
		}
	}
	for (const String &id : _rm_keys(recipes)) {
		const Dictionary recipe = recipes[id];
		if (!_rm_is_dict(recipe.get("ingredients", Variant()))) {
			r_errors.push_back(id + ".ingredients must be an object");
		}
	}
	if (p_crafting.has("debug")) {
		const Variant debug = p_crafting["debug"];
		if (!_rm_is_dict(debug) || !_rm_is_dict(Dictionary(debug).get("test_items", Dictionary()))) {
			r_errors.push_back("crafting.debug.test_items must be an object");
		}
	}
}

PackedStringArray StudioRmSystems::_read_character_ids() {
	PackedStringArray ids;
	if (!FileAccess::exists(RM_CHARACTERS_PATH)) {
		return ids;
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(RM_CHARACTERS_PATH)) != OK || !_rm_is_dict(json->get_data())) {
		return ids;
	}
	const Variant rows = Dictionary(json->get_data()).get("characters", Variant());
	if (_rm_is_array(rows)) {
		const Array list = rows;
		for (int i = 0; i < list.size(); i++) {
			if (_rm_is_dict(list[i])) {
				const String id = _rm_str(Dictionary(list[i]).get("id", ""));
				if (!id.is_empty()) {
					ids.push_back(id);
				}
			}
		}
	}
	return ids;
}

// debug.test_items of the crafting file (shared), or an empty Dictionary.
static Dictionary _rm_test_items(const Dictionary &p_crafting) {
	const Variant debug = p_crafting.get("debug", Variant());
	if (_rm_is_dict(debug)) {
		const Variant test = Dictionary(debug).get("test_items", Variant());
		if (_rm_is_dict(test)) {
			return test;
		}
	}
	return Dictionary();
}

// References the runtime (RMSurvival) would reject.
PackedStringArray StudioRmSystems::_validate() const {
	PackedStringArray problems;
	const PackedStringArray blocks = _block_ids();
	const Dictionary zones = files[RM_SURVIVAL]["zones"];
	if (blocks.is_empty()) {
		problems.push_back("at least one time block is required");
	}
	Dictionary seen;
	for (const String &id : blocks) {
		if (id.is_empty() || seen.has(id)) {
			problems.push_back("time block ids must be unique and not empty");
		}
		seen[id] = true;
	}
	const Dictionary list = files[RM_EXPEDITIONS]["expeditions"];
	const PackedStringArray modes = _rm_modes();
	for (const String &id : _rm_keys(list)) {
		const Dictionary row = list[id];
		if (!modes.has(_rm_str(row.get("mode", "")))) {
			problems.push_back(id + ": mode must be story or repeatable");
		}
		if (!blocks.has(_rm_str(row.get("start_time_block", "")))) {
			problems.push_back(id + ": start_time_block is not a time block");
		}
		if (!zones.has(_rm_str(row.get("default_zone", "")))) {
			problems.push_back(id + ": default_zone is not a zone");
		}
	}
	Dictionary bound;
	for (const String &id : _rm_keys(list)) {
		const Array areas = _bound_areas(list[id]);
		for (int i = 0; i < areas.size(); i++) {
			const String area = areas[i];
			if (bound.has(area) && String(bound[area]) != id) {
				problems.push_back(vformat("area %s is bound to both %s and %s", area, bound[area], id));
			}
			bound[area] = id;
		}
	}
	_validate_crafting(problems);
	return problems;
}

void StudioRmSystems::_validate_crafting(PackedStringArray &r_problems) const {
	const Dictionary crafting = files[RM_CRAFTING];
	const Dictionary items = crafting["items"];
	if (double(Dictionary(crafting["cargo"]).get("max_stack_per_slot", 0)) < 1) {
		r_problems.push_back("max_stack_per_slot must be at least 1");
	}
	const PackedStringArray categories = _rm_categories();
	for (const String &id : _rm_keys(items)) {
		if (!categories.has(_rm_str(Dictionary(items[id]).get("category", "")))) {
			r_problems.push_back(id + ": category is invalid");
		}
	}
	const Dictionary recipes = crafting["recipes"];
	for (const String &id : _rm_keys(recipes)) {
		const Dictionary row = recipes[id];
		if (!items.has(_rm_str(row.get("output_item_id", "")))) {
			r_problems.push_back(id + ": output item does not exist");
		}
		if (double(row.get("output_qty", 0)) < 1) {
			r_problems.push_back(id + ": output_qty must be at least 1");
		}
		const Dictionary ingredients = row["ingredients"];
		for (const String &item : _rm_keys(ingredients)) {
			if (!items.has(item)) {
				r_problems.push_back(vformat("%s: ingredient %s does not exist", id, item));
			}
			if (double(ingredients[item]) < 1) {
				r_problems.push_back(vformat("%s: ingredient %s needs a quantity", id, item));
			}
		}
	}
	for (const String &group : _rm_groups()) {
		const Dictionary table = files[RM_ACTIONS][group];
		for (const String &id : _rm_keys(table)) {
			const Dictionary row = table[id];
			const String gives = _rm_str(row.get("gives_item_id", ""));
			if (!gives.is_empty() && !items.has(gives)) {
				r_problems.push_back(id + ": Gives Item does not exist");
			} else if (!gives.is_empty() && double(row.get("gives_item_qty", 0)) < 1) {
				r_problems.push_back(id + ": set Gives Qty, or Gives Item to (none)");
			}
		}
	}
	const Dictionary blockers = Dictionary(files[RM_TRIO]["cart"])["wheel_blockers"];
	for (const String &id : _rm_keys(blockers)) {
		const String needs = _rm_str(Dictionary(blockers[id]).get("required_item_id", ""));
		if (!needs.is_empty() && !items.has(needs)) {
			r_problems.push_back(id + ": Required Tool Item does not exist");
		}
	}
	for (const String &item : _rm_keys(_rm_test_items(crafting))) {
		if (!items.has(item)) {
			r_problems.push_back(vformat("debug.test_items: %s does not exist", item));
		}
	}
}

// Keeps key order, and writes whole numbers without a trailing ".0" (JSON parses every number as a
// float). Same output as the add-on's _serialize().
String StudioRmSystems::_serialize(const Dictionary &p_data) {
	return JSON::stringify(_tidy(p_data), "\t", false) + "\n";
}

Variant StudioRmSystems::_tidy(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary source = p_value;
		Dictionary out;
		const Array keys = source.keys();
		for (int i = 0; i < keys.size(); i++) {
			out[keys[i]] = _tidy(source[keys[i]]);
		}
		return out;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array source = p_value;
		Array out;
		for (int i = 0; i < source.size(); i++) {
			out.push_back(_tidy(source[i]));
		}
		return out;
	}
	if (p_value.get_type() == Variant::FLOAT) {
		const double value = p_value;
		if (value == Math::floor(value) && Math::abs(value) < 1e15) {
			return int64_t(value);
		}
	}
	return p_value;
}

bool StudioRmSystems::_store_text(const String &p_path, const String &p_text) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	if (file.is_null()) {
		return false;
	}
	file->store_string(p_text);
	file->flush();
	const Error error = file->get_error();
	file.unref(); // Closes the file.
	return error == OK;
}

// ---------------------------------------------------------------------------
// Shell.

void StudioRmSystems::_request_reload() {
	if (dirty) {
		reload_confirm->popup_centered();
	} else {
		reload_from_disk();
	}
}

void StudioRmSystems::_set_dirty(bool p_dirty) {
	dirty = p_dirty;
	dirty_label->set_visible(p_dirty);
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioRmSystems::_mark_dirty() {
	if (!dirty) {
		_set_dirty(true);
	}
}

void StudioRmSystems::_changed() {
	_mark_dirty();
	_queue_rebuild();
}

void StudioRmSystems::_report(const String &p_message, bool p_error) {
	status_label->set_text(p_message);
	status_label->set_tooltip_text(p_message);
	if (p_error) {
		status_label->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.45, 0.4));
		WARN_PRINT("RM Systems: " + p_message);
	} else {
		status_label->remove_theme_color_override(SceneStringName(font_color));
	}
}

void StudioRmSystems::_warn(const String &p_message) {
	_report(p_message, true);
	StudioUiFx::show_toast(this, p_message, StudioUiFx::TOAST_WARNING);
}

// Deferred, because rebuilds are usually requested by a control that the rebuild frees.
void StudioRmSystems::_queue_rebuild() {
	if (!rebuild_queued) {
		rebuild_queued = true;
		callable_mp(this, &StudioRmSystems::_rebuild).call_deferred();
	}
}

void StudioRmSystems::_rebuild() {
	rebuild_queued = false;
	if (is_inside_tree()) {
		// Commit a field being typed in before it is freed (removing it would commit it mid-rebuild).
		Control *focus = get_viewport()->gui_get_focus_owner();
		if (focus && is_ancestor_of(focus)) {
			get_viewport()->gui_release_focus();
		}
	}
	for (VBoxContainer *box : section_boxes) {
		while (box->get_child_count() > 0) {
			Node *child = box->get_child(0);
			box->remove_child(child);
			child->queue_free();
		}
	}
	if (!loaded) {
		return;
	}
	_build_survival();
	_build_exploration();
	_build_actions();
	_build_trio();
	_build_cargo();
}

void StudioRmSystems::_set_simple_mode(bool p_on) {
	if (is_inside_tree()) {
		get_viewport()->gui_release_focus(); // Commits a field that is still being typed in.
	}
	simple = p_on;
	if (EditorSettings::get_singleton()) {
		EditorSettings::get_singleton()->set_project_metadata(RM_SETTINGS_SECTION, RM_SETTINGS_SIMPLE, p_on);
	}
	_apply_tab_visibility();
	_queue_rebuild();
}

void StudioRmSystems::_apply_tab_visibility() {
	if (simple && tabs->get_current_tab() == SECTION_CARGO) {
		tabs->set_current_tab(SECTION_SURVIVAL);
	}
	tabs->set_tab_hidden(SECTION_CARGO, simple);
}

void StudioRmSystems::_update_addon_warning() {
	bool enabled = false;
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings && settings->has_setting("editor_plugins/enabled")) {
		const PackedStringArray plugins = settings->get("editor_plugins/enabled");
		enabled = plugins.has(RM_ADDON_CFG);
	}
	addon_warning->set_visible(enabled);
}

void StudioRmSystems::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree() && !dirty) {
		reload_from_disk(); // Pick up edits made outside Studio. Unsaved edits are kept.
	}
}

// ---------------------------------------------------------------------------
// Survival & Zones.

void StudioRmSystems::_build_survival() {
	Dictionary survival = files[RM_SURVIVAL];
	VBoxContainer *page = section_boxes[SECTION_SURVIVAL];

	VBoxContainer *box = _card(page, TTR("Characters"));
	GridContainer *grid = _grid(box, simple ? 3 : 4);
	_label(grid, "");
	_label(grid, "max_stamina");
	_label(grid, "max_warmth");
	if (!simple) {
		_label(grid, "recovery_mult");
	}
	const Dictionary characters = survival["characters"];
	for (const String &who : _rm_characters()) {
		const Dictionary row = characters[who];
		_label(grid, who.capitalize());
		_spin(grid, row, "max_stamina", 1, 1000, 1);
		_spin(grid, row, "max_warmth", 1, 1000, 1);
		if (!simple) {
			_spin(grid, row, "recovery_mult", 0, 10, 0.01, 1.0);
		}
	}

	box = _card(page, TTR("Zones"));
	const Dictionary zones = survival["zones"];
	GridContainer *zone_grid = _grid(box, simple ? 4 : 6);
	_label(zone_grid, "id");
	_label(zone_grid, "warmth_delta_per_ap");
	if (!simple) {
		_label(zone_grid, "passive_warmth_delta");
		_label(zone_grid, "stamina_cost_mult");
	}
	_label(zone_grid, "command");
	_label(zone_grid, "");
	for (const String &id : _rm_keys(zones)) {
		const Dictionary row = zones[id];
		_commit_edit(zone_grid, id, callable_mp(this, &StudioRmSystems::_rename_zone).bind(id));
		_spin(zone_grid, row, "warmth_delta_per_ap", -1000, 1000, 0.1);
		if (!simple) {
			_spin(zone_grid, row, "passive_warmth_delta", -1000, 1000, 0.1);
			_spin(zone_grid, row, "stamina_cost_mult", 0, 10, 0.01, 1.0);
		}
		_command_buttons(zone_grid, TTR("Copy Zone Cmd"), "rm_explore:zone:" + id);
		_button(zone_grid, TTR("Delete"), callable_mp(this, &StudioRmSystems::_delete_zone).bind(id));
	}
	_button(box, TTR("+ Add Zone"), callable_mp(this, &StudioRmSystems::_add_zone))->set_h_size_flags(SIZE_SHRINK_BEGIN);

	if (!simple) {
		_build_time_blocks();
	}

	box = _card(page, TTR("Campfire"));
	const Dictionary fire = survival["campfire"];
	GridContainer *fire_grid = _grid(box, 2);
	for (const String &key : _rm_campfire_fields()) {
		_label(fire_grid, key);
		_spin(fire_grid, fire, key, 0, 1000, 1);
	}
	_command_buttons(box, TTR("Copy Ignite"), "rm_explore:campfire:ignite");
	_command_buttons(box, TTR("Copy Tend"), "rm_explore:campfire:tend");
}

void StudioRmSystems::_build_time_blocks() {
	VBoxContainer *box = _card(section_boxes[SECTION_SURVIVAL], TTR("Time Blocks (in order)"));
	GridContainer *grid = _grid(box, 6);
	for (const char *title : { "id", "label", "hour", "ap_per_block", "mood_preset", "" }) {
		_label(grid, title);
	}
	const Array blocks = files[RM_SURVIVAL]["time_blocks"];
	for (int i = 0; i < blocks.size(); i++) {
		const Dictionary block = blocks[i];
		_commit_edit(grid, _rm_str(block.get("id", "")), callable_mp(this, &StudioRmSystems::_rename_block).bind(block));
		_text_edit(grid, block, "label");
		_spin(grid, block, "hour", 0, 23, 1);
		_spin(grid, block, "ap_per_block", 0, 1000, 1);
		_mood_picker(grid, block);
		HBoxContainer *tools = _row(grid);
		_button(tools, TTR("Up"), callable_mp(this, &StudioRmSystems::_move_block).bind(i, -1))->set_disabled(i == 0);
		_button(tools, TTR("Down"), callable_mp(this, &StudioRmSystems::_move_block).bind(i, 1))->set_disabled(i == blocks.size() - 1);
		_button(tools, TTR("Delete"), callable_mp(this, &StudioRmSystems::_delete_block).bind(i));
	}
	_button(box, TTR("+ Add Time Block"), callable_mp(this, &StudioRmSystems::_add_block))->set_h_size_flags(SIZE_SHRINK_BEGIN);
}

void StudioRmSystems::_mood_picker(Control *p_parent, const Dictionary &p_block) {
	HBoxContainer *holder = memnew(HBoxContainer);
	p_parent->add_child(holder);
	const String current = _rm_str(p_block.get("mood_preset", ""));
	OptionButton *option = memnew(OptionButton);
	option->add_item(TTR("(none)"));
	for (const String &id : mood_ids) {
		option->add_item(id);
	}
	option->add_item(TTR("Custom..."));
	holder->add_child(option);
	LineEdit *custom = _commit_edit(holder, current, callable_mp(this, &StudioRmSystems::_set_mood_custom).bind(p_block));
	custom->set_placeholder(TTR("preset id"));
	const int last = option->get_item_count() - 1;
	int index = current.is_empty() ? 0 : int(mood_ids.find(current)) + 1;
	if (!current.is_empty() && index == 0) {
		index = last;
	}
	option->select(index);
	custom->set_visible(index == last);
	option->connect(SceneStringName(item_selected), callable_mp(this, &StudioRmSystems::_on_mood_selected).bind(option, custom, p_block));
}

void StudioRmSystems::_on_mood_selected(int p_index, OptionButton *p_option, LineEdit *p_custom, const Dictionary &p_block) {
	const bool custom = p_index == p_option->get_item_count() - 1;
	p_custom->set_visible(custom);
	if (custom) {
		p_custom->grab_focus();
		return;
	}
	const String value = p_index == 0 ? String() : p_option->get_item_text(p_index);
	Dictionary block = p_block;
	block["mood_preset"] = value;
	p_custom->set_text(value);
	p_custom->set_meta(RM_LAST_META, value);
	_mark_dirty();
}

void StudioRmSystems::_set_mood_custom(const String &p_text, const Dictionary &p_block) {
	Dictionary block = p_block;
	block["mood_preset"] = p_text;
	_mark_dirty();
}

void StudioRmSystems::_rename_zone(const String &p_new_id, const String &p_old_id) {
	Dictionary zones = files[RM_SURVIVAL]["zones"];
	if (!_can_rename(zones, p_old_id, p_new_id)) {
		return;
	}
	_rename_key(zones, p_old_id, p_new_id);
	const Dictionary list = files[RM_EXPEDITIONS]["expeditions"];
	for (const String &id : _rm_keys(list)) {
		Dictionary row = list[id];
		if (_rm_str(row.get("default_zone", "")) == p_old_id) {
			row["default_zone"] = p_new_id;
		}
	}
	_changed();
}

void StudioRmSystems::_add_zone() {
	Dictionary zones = files[RM_SURVIVAL]["zones"];
	Dictionary row;
	row["warmth_delta_per_ap"] = 0;
	row["passive_warmth_delta"] = 0;
	row["stamina_cost_mult"] = 1.0;
	zones[_unique_id(zones.keys(), "zone")] = row;
	_changed();
}

void StudioRmSystems::_delete_zone(const String &p_id) {
	const PackedStringArray users = _users_of("default_zone", p_id);
	if (!users.is_empty()) {
		_warn(vformat(TTR("Zone %s is the default_zone of: %s"), p_id, String(", ").join(users)));
		return;
	}
	Dictionary zones = files[RM_SURVIVAL]["zones"];
	if (zones.erase(p_id)) {
		_changed();
	}
}

void StudioRmSystems::_rename_block(const String &p_new_id, const Dictionary &p_block) {
	Dictionary block = p_block;
	const String old_id = _rm_str(block.get("id", ""));
	if (p_new_id == old_id) {
		return;
	}
	if (!_valid_id(p_new_id) || _block_ids().has(p_new_id)) {
		_warn(TTR("Time block id must be unique, not empty, and without ':'."));
		_queue_rebuild();
		return;
	}
	block["id"] = p_new_id;
	const Dictionary list = files[RM_EXPEDITIONS]["expeditions"];
	for (const String &id : _rm_keys(list)) {
		Dictionary row = list[id];
		if (_rm_str(row.get("start_time_block", "")) == old_id) {
			row["start_time_block"] = p_new_id;
		}
	}
	_changed();
}

void StudioRmSystems::_add_block() {
	Array blocks = files[RM_SURVIVAL]["time_blocks"];
	const String id = _unique_id(_rm_to_array(_block_ids()), "block");
	Dictionary block;
	block["id"] = id;
	block["label"] = id.capitalize();
	block["hour"] = 12;
	block["ap_per_block"] = 4;
	block["mood_preset"] = "";
	blocks.push_back(block);
	_changed();
}

void StudioRmSystems::_move_block(int p_index, int p_direction) {
	Array blocks = files[RM_SURVIVAL]["time_blocks"];
	const int target = p_index + p_direction;
	if (p_index >= blocks.size() || target < 0 || target >= blocks.size()) {
		return;
	}
	const Variant block = blocks.pop_at(p_index);
	blocks.insert(target, block);
	_changed();
}

void StudioRmSystems::_delete_block(int p_index) {
	Array blocks = files[RM_SURVIVAL]["time_blocks"];
	if (p_index < 0 || p_index >= blocks.size()) {
		return;
	}
	const String id = _rm_str(Dictionary(blocks[p_index]).get("id", ""));
	const PackedStringArray users = _users_of("start_time_block", id);
	if (!users.is_empty()) {
		_warn(vformat(TTR("Time block %s is the start_time_block of: %s"), id, String(", ").join(users)));
		return;
	}
	if (blocks.size() <= 1) {
		_warn(TTR("At least one time block is required."));
		return;
	}
	blocks.remove_at(p_index);
	_changed();
}

PackedStringArray StudioRmSystems::_block_ids() const {
	PackedStringArray ids;
	const Array blocks = files[RM_SURVIVAL]["time_blocks"];
	for (int i = 0; i < blocks.size(); i++) {
		ids.push_back(_rm_str(Dictionary(blocks[i]).get("id", "")));
	}
	return ids;
}

PackedStringArray StudioRmSystems::_users_of(const String &p_key, const String &p_id) const {
	PackedStringArray users;
	const Dictionary list = files[RM_EXPEDITIONS]["expeditions"];
	for (const String &expedition : _rm_keys(list)) {
		if (_rm_str(Dictionary(list[expedition]).get(p_key, "")) == p_id) {
			users.push_back(expedition);
		}
	}
	return users;
}

// ---------------------------------------------------------------------------
// Exploration Areas.

void StudioRmSystems::_build_exploration() {
	const Dictionary list = files[RM_EXPEDITIONS]["expeditions"];
	if (!list.has(selected_expedition)) {
		selected_expedition = list.is_empty() ? String() : String(list.keys()[0]);
	}
	VBoxContainer *master_column = nullptr;
	VBoxContainer *detail_column = nullptr;
	_master_detail(section_boxes[SECTION_EXPLORATION], master_column, detail_column);
	VBoxContainer *master = _card(master_column, TTR("Exploration Areas"));
	VBoxContainer *detail = _card(detail_column, TTR("Exploration Settings"));
	ItemList *items = _item_list(master);
	for (const String &id : _rm_keys(list)) {
		const int index = items->add_item(id);
		if (id == selected_expedition) {
			items->select(index);
		}
	}
	items->connect(SceneStringName(item_selected), callable_mp(this, &StudioRmSystems::_on_expedition_selected).bind(items));
	HBoxContainer *buttons = _row(master);
	_button(buttons, TTR("+ Add"), callable_mp(this, &StudioRmSystems::_add_expedition));
	_button(buttons, TTR("Delete"), callable_mp(this, &StudioRmSystems::_delete_expedition))->set_disabled(selected_expedition.is_empty());

	if (selected_expedition.is_empty()) {
		_label(detail, TTR("No expeditions. Use + Add."));
		return;
	}
	const String id = selected_expedition;
	const Dictionary row = list[id];
	GridContainer *grid = _grid(detail, 2);
	_label(grid, "id");
	_commit_edit(grid, id, callable_mp(this, &StudioRmSystems::_rename_expedition).bind(id));
	const Dictionary areas = _read_area_choices();
	_label(grid, TTR("Target Scene / Map"));
	_area_picker(grid, areas, _rm_str(row.get("area_id", "")), TTR("(manual / event only)"), callable_mp(this, &StudioRmSystems::_set_area_id).bind(row));
	_label(grid, TTR("Linked Rooms"));
	_linked_rooms(grid, areas, row);
	_label(grid, "mode");
	_choice(grid, row, "mode", _rm_modes(), callable_mp(this, &StudioRmSystems::_after_mode_change).bind(row));
	_label(grid, "starting_ap");
	_spin(grid, row, "starting_ap", 0, 10000, 1);
	_label(grid, "start_time_block");
	_choice(grid, row, "start_time_block", _block_ids());
	_label(grid, "default_zone");
	_choice(grid, row, "default_zone", _rm_keys(files[RM_SURVIVAL]["zones"]));
	if (!simple) {
		_label(grid, "naming_unlock_pct");
		_spin(grid, row, "naming_unlock_pct", 0, 100, 1, 60);
		_label(grid, "restore_on_start");
		_check(grid, row, "restore_on_start");
	}
	_command_buttons(detail, TTR("Copy Start Cmd"), "rm_explore:start:" + id);
	_command_buttons(detail, TTR("Copy End Cmd"), "rm_explore:end");
}

// {area id: dropdown label} for every scene and map file.
Dictionary StudioRmSystems::_read_area_choices() {
	static const char *AREA_DIRS[][2] = { { "res://scenes", "scene" }, { "res://maps", "map" } };
	Dictionary kinds;
	for (const auto &dir : AREA_DIRS) {
		if (!DirAccess::dir_exists_absolute(dir[0])) {
			continue;
		}
		PackedStringArray names = DirAccess::get_files_at(dir[0]);
		names.sort();
		for (const String &name : names) {
			if (name.get_extension() == "json") {
				const String id = name.get_basename();
				PackedStringArray list = kinds.get(id, PackedStringArray());
				list.push_back(dir[1]);
				kinds[id] = list;
			}
		}
	}
	Dictionary choices;
	for (const String &id : _rm_keys(kinds)) {
		choices[id] = vformat("%s (%s)", id, String(", ").join(PackedStringArray(kinds[id])));
	}
	return choices;
}

// A dropdown of areas. p_none, when given, is a first entry that picks "".
void StudioRmSystems::_area_picker(Control *p_parent, const Dictionary &p_areas, const String &p_current, const String &p_none, const Callable &p_picked) {
	OptionButton *option = memnew(OptionButton);
	Array ids = p_areas.keys();
	if (!p_none.is_empty()) {
		ids.push_front(String());
	}
	if (!ids.has(p_current)) {
		ids.push_back(p_current);
	}
	for (int i = 0; i < ids.size(); i++) {
		const String id = ids[i];
		option->add_item(id.is_empty() ? p_none : String(p_areas.get(id, vformat(TTR("%s (invalid)"), id))));
		option->set_item_metadata(option->get_item_count() - 1, id);
		if (id == p_current) {
			option->select(option->get_item_count() - 1);
		}
	}
	option->connect(SceneStringName(item_selected), callable_mp(this, &StudioRmSystems::_on_area_selected).bind(option, p_picked));
	p_parent->add_child(option);
}

void StudioRmSystems::_on_area_selected(int p_index, OptionButton *p_option, const Callable &p_picked) {
	p_picked.call(String(p_option->get_item_metadata(p_index)));
}

void StudioRmSystems::_set_area_id(const String &p_area, const Dictionary &p_row) {
	Dictionary row = p_row;
	if (p_area.is_empty()) {
		row.erase("area_id");
	} else {
		row["area_id"] = p_area;
	}
	_changed();
}

void StudioRmSystems::_set_linked_area(const String &p_area, const Array &p_linked, int p_index) {
	Array linked = p_linked;
	if (p_index >= 0 && p_index < linked.size()) {
		linked[p_index] = p_area;
		_changed();
	}
}

void StudioRmSystems::_delete_linked_area(const Array &p_linked, int p_index, const Dictionary &p_row) {
	Array linked = p_linked;
	if (p_index < 0 || p_index >= linked.size()) {
		return;
	}
	linked.remove_at(p_index);
	if (linked.is_empty()) {
		Dictionary row = p_row;
		row.erase("linked_areas");
	}
	_changed();
}

void StudioRmSystems::_linked_rooms(Control *p_parent, const Dictionary &p_areas, const Dictionary &p_row) {
	VBoxContainer *box = memnew(VBoxContainer);
	p_parent->add_child(box);
	const Array linked = p_row.get("linked_areas", Array());
	for (int i = 0; i < linked.size(); i++) {
		HBoxContainer *line = _row(box);
		_area_picker(line, p_areas, _rm_str(linked[i]), String(), callable_mp(this, &StudioRmSystems::_set_linked_area).bind(linked, i));
		_button(line, TTR("Delete"), callable_mp(this, &StudioRmSystems::_delete_linked_area).bind(linked, i, p_row));
	}
	_button(box, TTR("+ Add Linked Room"), callable_mp(this, &StudioRmSystems::_add_linked_room).bind(p_areas, p_row))->set_h_size_flags(SIZE_SHRINK_BEGIN);
}

// Adds the first area no Exploration preset uses yet.
void StudioRmSystems::_add_linked_room(const Dictionary &p_areas, const Dictionary &p_row) {
	Array taken;
	const Dictionary list = files[RM_EXPEDITIONS]["expeditions"];
	for (const String &other : _rm_keys(list)) {
		taken.append_array(_bound_areas(list[other]));
	}
	for (const String &id : _rm_keys(p_areas)) {
		if (!taken.has(id)) {
			Dictionary row = p_row;
			Array linked = row.get("linked_areas", Array());
			linked.push_back(id);
			row["linked_areas"] = linked;
			_changed();
			return;
		}
	}
	_warn(TTR("Every scene and map is already bound."));
}

Array StudioRmSystems::_bound_areas(const Dictionary &p_row) {
	Array areas;
	const String area_id = _rm_str(p_row.get("area_id", ""));
	if (!area_id.is_empty()) {
		areas.push_back(area_id);
	}
	const Variant linked = p_row.get("linked_areas", Array());
	if (_rm_is_array(linked)) {
		const Array values = linked;
		for (int i = 0; i < values.size(); i++) {
			if (!_rm_str(values[i]).is_empty()) {
				areas.push_back(values[i]);
			}
		}
	}
	return areas;
}

// The runtime requires these on repeatable expeditions.
void StudioRmSystems::_fill_repeatable(Dictionary p_row) {
	Dictionary defaults;
	defaults["discovery_pct"] = 0;
	defaults["naming_unlock_pct"] = 60;
	defaults["custom_name"] = "";
	defaults["notes"] = "";
	p_row.merge(defaults);
}

void StudioRmSystems::_after_mode_change(const Dictionary &p_row) {
	if (_rm_str(p_row.get("mode", "")) == "repeatable") {
		_fill_repeatable(p_row);
		_queue_rebuild();
	}
}

void StudioRmSystems::_on_expedition_selected(int p_index, ItemList *p_list) {
	selected_expedition = p_list->get_item_text(p_index);
	_queue_rebuild();
}

void StudioRmSystems::_add_expedition() {
	Dictionary list = files[RM_EXPEDITIONS]["expeditions"];
	const PackedStringArray blocks = _block_ids();
	const PackedStringArray zones = _rm_keys(files[RM_SURVIVAL]["zones"]);
	const String id = _unique_id(list.keys(), "expedition");
	Dictionary row;
	row["mode"] = "repeatable";
	row["starting_ap"] = 12;
	row["start_time_block"] = blocks.is_empty() ? String() : blocks[0];
	row["default_zone"] = zones.is_empty() ? String() : zones[0];
	row["restore_on_start"] = true;
	_fill_repeatable(row);
	list[id] = row;
	selected_expedition = id;
	_changed();
}

void StudioRmSystems::_delete_expedition() {
	Dictionary list = files[RM_EXPEDITIONS]["expeditions"];
	if (list.erase(selected_expedition)) {
		selected_expedition = String();
		_changed();
	}
}

void StudioRmSystems::_rename_expedition(const String &p_new_id, const String &p_old_id) {
	Dictionary list = files[RM_EXPEDITIONS]["expeditions"];
	if (!_can_rename(list, p_old_id, p_new_id)) {
		return;
	}
	_rename_key(list, p_old_id, p_new_id);
	if (selected_expedition == p_old_id) {
		selected_expedition = p_new_id;
	}
	_changed();
}

// ---------------------------------------------------------------------------
// Actions & Rests.

void StudioRmSystems::_build_actions() {
	const Dictionary actions_file = files[RM_ACTIONS];
	const PackedStringArray groups = _rm_groups();
	if (!groups.has(selected_group) || !Dictionary(actions_file[selected_group]).has(selected_action)) {
		selected_action = String();
		for (const String &group : groups) {
			const Dictionary table = actions_file[group];
			if (!table.is_empty()) {
				selected_group = group;
				selected_action = String(table.keys()[0]);
				break;
			}
		}
	}
	VBoxContainer *master_column = nullptr;
	VBoxContainer *detail_column = nullptr;
	_master_detail(section_boxes[SECTION_ACTIONS], master_column, detail_column);
	VBoxContainer *master = _card(master_column, TTR("Actions & Rests"));
	VBoxContainer *detail = _card(detail_column, TTR("Settings"));
	ItemList *items = _item_list(master);
	for (const String &group : groups) {
		for (const String &id : _rm_keys(actions_file[group])) {
			const int index = items->add_item(vformat("[%s] %s", group.trim_suffix("s"), id));
			Array picked;
			picked.push_back(group);
			picked.push_back(id);
			items->set_item_metadata(index, picked);
			if (group == selected_group && id == selected_action) {
				items->select(index);
			}
		}
	}
	items->connect(SceneStringName(item_selected), callable_mp(this, &StudioRmSystems::_on_action_selected).bind(items));
	HBoxContainer *buttons = _row(master);
	_button(buttons, TTR("+ Add Action"), callable_mp(this, &StudioRmSystems::_add_action).bind("actions"));
	_button(buttons, TTR("+ Add Rest"), callable_mp(this, &StudioRmSystems::_add_action).bind("rests"));
	_button(buttons, TTR("Delete"), callable_mp(this, &StudioRmSystems::_delete_action))->set_disabled(selected_action.is_empty());

	if (selected_action.is_empty()) {
		_label(detail, TTR("No actions or rests. Use + Add Action or + Add Rest."));
		return;
	}
	const String id = selected_action;
	const Dictionary row = Dictionary(actions_file[selected_group])[id];
	const String kind = selected_group.trim_suffix("s");
	_label(detail, kind.capitalize());
	GridContainer *grid = _grid(detail, 2);
	_label(grid, "id");
	_commit_edit(grid, id, callable_mp(this, &StudioRmSystems::_rename_action).bind(selected_group, id));
	const PackedStringArray fields = simple ? PackedStringArray{ "ap_cost", "nova_stamina_delta", "sora_stamina_delta", "nova_warmth_delta", "sora_warmth_delta" } : _rm_action_fields();
	for (const String &key : fields) {
		_label(grid, key);
		const bool is_signed = key.ends_with("_delta") || key == "discovery_pct_gain";
		_spin(grid, row, key, is_signed ? -1000 : 0, 1000, 1);
	}
	_label(grid, "requires_campfire");
	_check(grid, row, "requires_campfire");
	if (!simple) {
		_label(grid, TTR("Requires Free Hands"));
		_check(grid, row, "requires_free_hands");
		_label(grid, TTR("Gives Item"));
		_optional_choice(grid, row, "gives_item_id", _item_ids());
		_label(grid, TTR("Gives Qty"));
		_spin(grid, row, "gives_item_qty", 0, 1000, 1);
	}
	_command_buttons(detail, TTR("Copy Event Cmd"), vformat("rm_explore:%s:%s", kind, id));
}

void StudioRmSystems::_on_action_selected(int p_index, ItemList *p_list) {
	const Array picked = p_list->get_item_metadata(p_index);
	if (picked.size() == 2) {
		selected_group = String(picked[0]);
		selected_action = String(picked[1]);
		_queue_rebuild();
	}
}

void StudioRmSystems::_add_action(const String &p_group) {
	Dictionary table = files[RM_ACTIONS][p_group];
	const String id = _unique_id(table.keys(), p_group.trim_suffix("s"));
	Dictionary row;
	for (const String &key : _rm_action_fields()) {
		row[key] = 0;
	}
	row["ap_cost"] = 1;
	row["ac_ticks"] = 1;
	row["requires_campfire"] = false;
	table[id] = row;
	selected_group = p_group;
	selected_action = id;
	_changed();
}

void StudioRmSystems::_delete_action() {
	Dictionary table = files[RM_ACTIONS][selected_group];
	if (table.erase(selected_action)) {
		selected_action = String();
		_changed();
	}
}

void StudioRmSystems::_rename_action(const String &p_new_id, const String &p_group, const String &p_old_id) {
	Dictionary table = files[RM_ACTIONS][p_group];
	if (!_can_rename(table, p_old_id, p_new_id)) {
		return;
	}
	_rename_key(table, p_old_id, p_new_id);
	if (selected_group == p_group && selected_action == p_old_id) {
		selected_action = p_new_id;
	}
	_changed();
}

// ---------------------------------------------------------------------------
// Trio & Pushcart.

// Same defaults as RMSurvival.CONTROL_DEFAULTS. "controls" is only written once a value changes.
Variant StudioRmSystems::_control(const String &p_key) const {
	Dictionary defaults;
	defaults["cart_key"] = "G";
	defaults["sora_key"] = "C";
	defaults["interact_radius_m"] = 1.6;
	defaults["require_safe_spot_to_place"] = true;
	const Variant controls = files[RM_TRIO].get("controls", Variant());
	return _rm_is_dict(controls) ? Dictionary(controls).get(p_key, defaults[p_key]) : defaults[p_key];
}

void StudioRmSystems::_set_control(const String &p_key, const Variant &p_value) {
	Dictionary trio = files[RM_TRIO];
	if (!_rm_is_dict(trio.get("controls", Variant()))) {
		trio["controls"] = Dictionary();
	}
	Dictionary controls = trio["controls"];
	controls[p_key] = p_value;
	_mark_dirty();
}

void StudioRmSystems::_set_key_control(const String &p_new_text, const String &p_key, const String &p_other) {
	const Key code = find_keycode(p_new_text);
	if (code == Key::NONE || code == find_keycode(_rm_str(_control(p_other)))) {
		_warn(vformat(TTR("%s: '%s' isn't a key name, or the other Trio action already uses it."), p_key, p_new_text));
	} else {
		_set_control(p_key, keycode_get_string(code));
	}
	_queue_rebuild();
}

void StudioRmSystems::_on_control_value(double p_value, const String &p_key) {
	_set_control(p_key, p_value);
}

void StudioRmSystems::_on_control_toggled(bool p_on, const String &p_key) {
	_set_control(p_key, p_on);
}

void StudioRmSystems::_build_controls() {
	VBoxContainer *box = _card(section_boxes[SECTION_TRIO], TTR("Controls"));
	GridContainer *grid = _grid(box, 2);
	const char *pairs[][2] = { { "cart_key", "sora_key" }, { "sora_key", "cart_key" } };
	for (const auto &pair : pairs) {
		_label(grid, pair[0]);
		LineEdit *edit = _commit_edit(grid, _rm_str(_control(pair[0])), callable_mp(this, &StudioRmSystems::_set_key_control).bind(String(pair[0]), String(pair[1])));
		edit->set_name(pair[0]);
		edit->set_tooltip_text(TTR("A key name, such as G, C, F or Space. Press Enter to apply."));
	}
	_label(grid, "interact_radius_m");
	SpinBox *radius = memnew(SpinBox);
	radius->set_name("interact_radius_m");
	radius->set_max(100);
	radius->set_step(0.1);
	radius->set_allow_greater(true);
	radius->set_custom_minimum_size(Size2(110, 0) * EDSCALE);
	radius->set_value_no_signal(double(_control("interact_radius_m")));
	radius->connect(SceneStringName(value_changed), callable_mp(this, &StudioRmSystems::_on_control_value).bind("interact_radius_m"));
	grid->add_child(radius);
	_label(grid, "require_safe_spot_to_place");
	CheckBox *require = memnew(CheckBox);
	require->set_name("require_safe_spot_to_place");
	require->set_pressed_no_signal(bool(_control("require_safe_spot_to_place")));
	require->connect(SceneStringName(toggled), callable_mp(this, &StudioRmSystems::_on_control_toggled).bind("require_safe_spot_to_place"));
	grid->add_child(require);
}

void StudioRmSystems::_build_trio() {
	_build_controls();
	const Dictionary trio = files[RM_TRIO];
	VBoxContainer *page = section_boxes[SECTION_TRIO];

	const Dictionary cart = trio["cart"];
	VBoxContainer *box = _card(page, TTR("Pushcart"));
	GridContainer *grid = _grid(box, 2);
	_label(grid, "cart_object_id");
	_text_edit(grid, cart, "cart_object_id")->set_tooltip_text(TTR("The cart prop's ID, name or Prop ID."));
	if (!simple) {
		_label(grid, "cart_push_speed_mult");
		_spin(grid, cart, "cart_push_speed_mult", 0, 10, 0.01, 1.0);
		_label(grid, "cart_cargo_slots");
		_spin(grid, cart, "cart_cargo_slots", 0, 1000, 1);
		_label(grid, "follow_distance_m");
		_spin(grid, cart, "follow_distance_m", 0, 100, 0.1);
		_label(grid, "sora_seat_offset (x, y, z)");
		HBoxContainer *seat = _row(grid);
		const Array offset = cart["sora_seat_offset"];
		for (int axis = 0; axis < 3; axis++) {
			_array_spin(seat, offset, axis);
		}
	}
	_command_buttons(box, TTR("Copy Hitch"), "rm_trio:cart:hitch");
	_command_buttons(box, TTR("Copy Park"), "rm_trio:cart:park");
	_command_buttons(box, TTR("Copy Unblock"), "rm_trio:cart:unblock");

	const Dictionary carry = trio["carry"];
	box = _card(page, TTR("Carrying Sora"));
	grid = _grid(box, 2);
	for (const char *key : { "carry_character_id", "sora_character_id" }) {
		_label(grid, key);
		_choice(grid, carry, key, character_ids);
	}
	if (!simple) {
		for (const char *key : { "carry_speed_mult", "carry_sora_warmth_mult", "carry_nova_stamina_mult" }) {
			_label(grid, key);
			_spin(grid, carry, key, 0, 10, 0.01, 1.0);
		}
	}
	_command_buttons(box, TTR("Copy Board Cart"), "rm_trio:sora:board_cart");
	_command_buttons(box, TTR("Copy Carry"), "rm_trio:sora:carry");
	_command_buttons(box, TTR("Copy Place"), "rm_trio:sora:place");

	const Dictionary comfort = trio["comfort"];
	box = _card(page, TTR("Comfort Tether"));
	grid = _grid(box, 2);
	const PackedStringArray comfort_fields = simple
			? PackedStringArray{ "base_comfort_radius_m", "out_of_range_warmth_penalty_per_ap" }
			: PackedStringArray{ "base_comfort_radius_m", "radius_per_comfort_lv_m", "out_of_range_warmth_penalty_per_ap" };
	for (const String &key : comfort_fields) {
		_label(grid, key);
		_spin(grid, comfort, key, 0, 1000, 0.1);
	}
	_label(grid, "max_comfort_lv");
	_spin(grid, comfort, "max_comfort_lv", 0, 100, 1);
	_label(grid, "callout_toast_text");
	_text_edit(grid, comfort, "callout_toast_text")->set_custom_minimum_size(Size2(360, 0) * EDSCALE);
	_command_buttons(box, TTR("Copy Comfort Level Up"), "rm_trio:comfort:level_up");

	if (!simple) {
		_build_blockers(cart["wheel_blockers"]);
	}
	_build_safe_spots();
}

void StudioRmSystems::_build_blockers(const Dictionary &p_blockers) {
	VBoxContainer *box = _card(section_boxes[SECTION_TRIO], TTR("Wheel Blockers"));
	GridContainer *grid = _grid(box, 7);
	for (const char *title : { "id", "label", "clearable", "Required Tool Item", "Consume Tool", "command", "" }) {
		_label(grid, title);
	}
	for (const String &id : _rm_keys(p_blockers)) {
		const Dictionary row = p_blockers[id];
		_commit_edit(grid, id, callable_mp(this, &StudioRmSystems::_rename_entry).bind(p_blockers, id));
		_text_edit(grid, row, "label");
		_check(grid, row, "clearable");
		_optional_choice(grid, row, "required_item_id", _item_ids());
		_check(grid, row, "consume_required_item");
		_command_buttons(grid, TTR("Copy Block Cmd"), "rm_trio:cart:block:" + id);
		_button(grid, TTR("Delete"), callable_mp(this, &StudioRmSystems::_delete_entry).bind(p_blockers, id));
	}
	Dictionary fresh;
	fresh["label"] = "New Blocker";
	fresh["clearable"] = true;
	_button(box, TTR("+ Add Blocker"), callable_mp(this, &StudioRmSystems::_add_entry).bind(p_blockers, "blocker", fresh))->set_h_size_flags(SIZE_SHRINK_BEGIN);
}

void StudioRmSystems::_build_safe_spots() {
	const Dictionary spots = files[RM_TRIO]["safe_spots"];
	VBoxContainer *box = _card(section_boxes[SECTION_TRIO], TTR("Safe Spots"));
	GridContainer *grid = _grid(box, 5);
	for (const char *title : { "id", "label", "sora_warmth_bonus_per_ap", "command", "" }) {
		_label(grid, title);
	}
	for (const String &id : _rm_keys(spots)) {
		const Dictionary row = spots[id];
		_commit_edit(grid, id, callable_mp(this, &StudioRmSystems::_rename_entry).bind(spots, id));
		_text_edit(grid, row, "label");
		_spin(grid, row, "sora_warmth_bonus_per_ap", -1000, 1000, 0.1);
		_command_buttons(grid, TTR("Copy Set Spot"), "rm_trio:spot:set:" + id);
		_button(grid, TTR("Delete"), callable_mp(this, &StudioRmSystems::_delete_entry).bind(spots, id));
	}
	Dictionary fresh;
	fresh["label"] = "New Spot";
	fresh["sora_warmth_bonus_per_ap"] = 0;
	_button(box, TTR("+ Add Safe Spot"), callable_mp(this, &StudioRmSystems::_add_entry).bind(spots, "spot", fresh))->set_h_size_flags(SIZE_SHRINK_BEGIN);
	_command_buttons(box, TTR("Copy Clear Spot"), "rm_trio:spot:clear");
}

void StudioRmSystems::_rename_entry(const String &p_new_id, const Dictionary &p_table, const String &p_old_id) {
	if (_can_rename(p_table, p_old_id, p_new_id)) {
		_rename_key(p_table, p_old_id, p_new_id);
		_changed();
	}
}

void StudioRmSystems::_add_entry(const Dictionary &p_table, const String &p_base, const Dictionary &p_row) {
	Dictionary table = p_table;
	table[_unique_id(table.keys(), p_base)] = p_row.duplicate(true);
	_changed();
}

void StudioRmSystems::_delete_entry(const Dictionary &p_table, const String &p_id) {
	Dictionary table = p_table;
	if (table.erase(p_id)) {
		_changed();
	}
}

// ---------------------------------------------------------------------------
// Cargo & Crafting.

void StudioRmSystems::_build_cargo() {
	const Dictionary cargo = files[RM_CRAFTING]["cargo"];
	VBoxContainer *box = _card(section_boxes[SECTION_CARGO], TTR("Cargo"));
	GridContainer *grid = _grid(box, 2);
	_label(grid, "backpack_slots");
	_spin(grid, cargo, "backpack_slots", 0, 1000, 1);
	_label(grid, "max_stack_per_slot");
	_spin(grid, cargo, "max_stack_per_slot", 1, 1000, 1);
	_label(grid, "cart_access_uses_comfort_radius");
	_check(grid, cargo, "cart_access_uses_comfort_radius");
	_command_buttons(box, TTR("Copy Deposit All"), "rm_cargo:deposit_all");
	_build_items_editor();
	_build_recipes_editor();
}

void StudioRmSystems::_build_items_editor() {
	const Dictionary table = files[RM_CRAFTING]["items"];
	if (!table.has(selected_item)) {
		selected_item = table.is_empty() ? String() : String(table.keys()[0]);
	}
	VBoxContainer *master_column = nullptr;
	VBoxContainer *detail_column = nullptr;
	_master_detail(section_boxes[SECTION_CARGO], master_column, detail_column);
	VBoxContainer *master = _card(master_column, TTR("Items"));
	VBoxContainer *detail = _card(detail_column, TTR("Item Settings"));
	_id_list(master, table, selected_item, 0);
	HBoxContainer *buttons = _row(master);
	_button(buttons, TTR("+ Add"), callable_mp(this, &StudioRmSystems::_add_item));
	_button(buttons, TTR("Delete"), callable_mp(this, &StudioRmSystems::_delete_item))->set_disabled(selected_item.is_empty());

	if (selected_item.is_empty()) {
		_label(detail, TTR("No items. Use + Add."));
		return;
	}
	const String id = selected_item;
	const Dictionary row = table[id];
	GridContainer *grid = _grid(detail, 2);
	_label(grid, "id");
	_commit_edit(grid, id, callable_mp(this, &StudioRmSystems::_rename_item).bind(id));
	_label(grid, "label");
	_text_edit(grid, row, "label");
	_label(grid, "category");
	_choice(grid, row, "category", _rm_categories());
	_label(detail, row.has("use_effect") ? String("use_effect") : TTR("use_effect (none: changing a field adds one)"));
	grid = _grid(detail, 2);
	for (const String &key : _rm_effect_fields()) {
		_label(grid, key);
		_effect_spin(grid, row, key);
	}
	_label(grid, "consume_on_use");
	CheckBox *consume = memnew(CheckBox);
	consume->set_pressed_no_signal(bool(Dictionary(row.get("use_effect", Dictionary())).get("consume_on_use", true)));
	consume->connect(SceneStringName(toggled), callable_mp(this, &StudioRmSystems::_on_consume_toggled).bind(row));
	grid->add_child(consume);
	_button(detail, TTR("Clear Use Effect"), callable_mp(this, &StudioRmSystems::_clear_use_effect).bind(row))->set_h_size_flags(SIZE_SHRINK_BEGIN);
	_command_buttons(detail, TTR("Copy Give Cmd"), "rm_cargo:give:" + id);
	_command_buttons(detail, TTR("Copy Use Cmd"), "rm_cargo:use:" + id);
}

// The item's use_effect, added (consuming on use) the first time one of its fields changes.
Dictionary StudioRmSystems::_use_effect(Dictionary p_item) {
	if (!p_item.has("use_effect")) {
		Dictionary effect;
		effect["consume_on_use"] = true;
		p_item["use_effect"] = effect;
	}
	return p_item["use_effect"];
}

void StudioRmSystems::_effect_spin(Control *p_parent, const Dictionary &p_item, const String &p_key) {
	SpinBox *spin = memnew(SpinBox);
	spin->set_min(-1000);
	spin->set_max(1000);
	spin->set_step(1);
	spin->set_allow_greater(true);
	spin->set_allow_lesser(true);
	spin->set_custom_minimum_size(Size2(110, 0) * EDSCALE);
	spin->set_value_no_signal(double(Dictionary(p_item.get("use_effect", Dictionary())).get(p_key, 0)));
	spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioRmSystems::_on_effect_changed).bind(p_item, p_key));
	p_parent->add_child(spin);
}

void StudioRmSystems::_on_effect_changed(double p_value, const Dictionary &p_item, const String &p_key) {
	Dictionary effect = _use_effect(p_item);
	effect[p_key] = p_value;
	_mark_dirty();
}

void StudioRmSystems::_on_consume_toggled(bool p_on, const Dictionary &p_item) {
	Dictionary effect = _use_effect(p_item);
	effect["consume_on_use"] = p_on;
	_mark_dirty();
}

void StudioRmSystems::_clear_use_effect(const Dictionary &p_item) {
	Dictionary item = p_item;
	if (item.erase("use_effect")) {
		_changed();
	}
}

void StudioRmSystems::_add_item() {
	Dictionary table = files[RM_CRAFTING]["items"];
	const String id = _unique_id(table.keys(), "item");
	Dictionary row;
	row["label"] = "New Item";
	row["category"] = _rm_categories()[0];
	table[id] = row;
	selected_item = id;
	_changed();
}

// Where an item id is referenced, for refusing a delete.
PackedStringArray StudioRmSystems::_item_users(const String &p_id) const {
	PackedStringArray users;
	const Dictionary recipes = files[RM_CRAFTING]["recipes"];
	for (const String &recipe : _rm_keys(recipes)) {
		const Dictionary row = recipes[recipe];
		if (_rm_str(row.get("output_item_id", "")) == p_id || Dictionary(row["ingredients"]).has(p_id)) {
			users.push_back("recipe " + recipe);
		}
	}
	for (const String &group : _rm_groups()) {
		const Dictionary table = files[RM_ACTIONS][group];
		for (const String &action : _rm_keys(table)) {
			if (_rm_str(Dictionary(table[action]).get("gives_item_id", "")) == p_id) {
				users.push_back(action);
			}
		}
	}
	const Dictionary blockers = Dictionary(files[RM_TRIO]["cart"])["wheel_blockers"];
	for (const String &blocker : _rm_keys(blockers)) {
		if (_rm_str(Dictionary(blockers[blocker]).get("required_item_id", "")) == p_id) {
			users.push_back("blocker " + blocker);
		}
	}
	if (_rm_test_items(files[RM_CRAFTING]).has(p_id)) {
		users.push_back("debug.test_items");
	}
	return users;
}

void StudioRmSystems::_delete_item() {
	const PackedStringArray users = _item_users(selected_item);
	if (!users.is_empty()) {
		_warn(vformat(TTR("Item %s is used by: %s"), selected_item, String(", ").join(users)));
		return;
	}
	Dictionary table = files[RM_CRAFTING]["items"];
	if (table.erase(selected_item)) {
		selected_item = String();
		_changed();
	}
}

void StudioRmSystems::_rename_item(const String &p_new_id, const String &p_old_id) {
	Dictionary table = files[RM_CRAFTING]["items"];
	if (!_can_rename(table, p_old_id, p_new_id)) {
		return;
	}
	_rename_key(table, p_old_id, p_new_id);
	const Dictionary recipes = files[RM_CRAFTING]["recipes"];
	for (const String &id : _rm_keys(recipes)) {
		Dictionary recipe = recipes[id];
		if (_rm_str(recipe.get("output_item_id", "")) == p_old_id) {
			recipe["output_item_id"] = p_new_id;
		}
		const Dictionary ingredients = recipe["ingredients"];
		if (ingredients.has(p_old_id)) {
			_rename_key(ingredients, p_old_id, p_new_id);
		}
	}
	for (const String &group : _rm_groups()) {
		const Dictionary actions = files[RM_ACTIONS][group];
		for (const String &id : _rm_keys(actions)) {
			Dictionary row = actions[id];
			if (_rm_str(row.get("gives_item_id", "")) == p_old_id) {
				row["gives_item_id"] = p_new_id;
			}
		}
	}
	const Dictionary blockers = Dictionary(files[RM_TRIO]["cart"])["wheel_blockers"];
	for (const String &id : _rm_keys(blockers)) {
		Dictionary row = blockers[id];
		if (_rm_str(row.get("required_item_id", "")) == p_old_id) {
			row["required_item_id"] = p_new_id;
		}
	}
	const Dictionary test = _rm_test_items(files[RM_CRAFTING]);
	if (test.has(p_old_id)) {
		_rename_key(test, p_old_id, p_new_id);
	}
	if (selected_item == p_old_id) {
		selected_item = p_new_id;
	}
	_changed();
}

void StudioRmSystems::_build_recipes_editor() {
	const Dictionary table = files[RM_CRAFTING]["recipes"];
	if (!table.has(selected_recipe)) {
		selected_recipe = table.is_empty() ? String() : String(table.keys()[0]);
	}
	VBoxContainer *master_column = nullptr;
	VBoxContainer *detail_column = nullptr;
	_master_detail(section_boxes[SECTION_CARGO], master_column, detail_column);
	VBoxContainer *master = _card(master_column, TTR("Recipes"));
	VBoxContainer *detail = _card(detail_column, TTR("Recipe Settings"));
	_id_list(master, table, selected_recipe, 1);
	HBoxContainer *buttons = _row(master);
	_button(buttons, TTR("+ Add"), callable_mp(this, &StudioRmSystems::_add_recipe));
	_button(buttons, TTR("Delete"), callable_mp(this, &StudioRmSystems::_delete_recipe))->set_disabled(selected_recipe.is_empty());

	if (selected_recipe.is_empty()) {
		_label(detail, TTR("No recipes. Use + Add."));
		return;
	}
	const String id = selected_recipe;
	const Dictionary row = table[id];
	GridContainer *grid = _grid(detail, 2);
	_label(grid, "id");
	_commit_edit(grid, id, callable_mp(this, &StudioRmSystems::_rename_recipe).bind(id));
	_label(grid, "label");
	_text_edit(grid, row, "label");
	_label(grid, "output_item_id");
	_choice(grid, row, "output_item_id", _item_ids());
	for (const char *key : { "output_qty", "ap_cost", "ac_ticks" }) {
		_label(grid, key);
		_spin(grid, row, key, String(key) == "output_qty" ? 1 : 0, 1000, 1);
	}
	for (const char *key : { "requires_campfire", "requires_free_hands" }) {
		_label(grid, key);
		_check(grid, row, key);
	}

	_label(detail, TTR("Ingredients"));
	const Dictionary ingredients = row["ingredients"];
	grid = _grid(detail, 3);
	for (const char *title : { "item", "qty", "" }) {
		_label(grid, title);
	}
	for (const String &item : _rm_keys(ingredients)) {
		Dictionary picked;
		picked["item"] = item;
		_choice(grid, picked, "item", _item_ids(), callable_mp(this, &StudioRmSystems::_swap_ingredient).bind(ingredients, item, picked));
		_spin(grid, ingredients, item, 1, 1000, 1);
		_button(grid, TTR("Delete"), callable_mp(this, &StudioRmSystems::_delete_entry).bind(ingredients, item));
	}
	_button(detail, TTR("+ Add Ingredient"), callable_mp(this, &StudioRmSystems::_add_ingredient).bind(ingredients))->set_h_size_flags(SIZE_SHRINK_BEGIN);
	_command_buttons(detail, TTR("Copy Craft Cmd"), "rm_craft:make:" + id);
}

void StudioRmSystems::_swap_ingredient(const Dictionary &p_ingredients, const String &p_old_id, const Dictionary &p_picked) {
	const String new_id = _rm_str(p_picked.get("item", ""));
	if (new_id == p_old_id) {
		return;
	}
	if (p_ingredients.has(new_id)) {
		_warn(vformat(TTR("%s is already an ingredient."), new_id));
		_queue_rebuild();
		return;
	}
	_rename_key(p_ingredients, p_old_id, new_id);
	_changed();
}

void StudioRmSystems::_add_ingredient(const Dictionary &p_ingredients) {
	Dictionary ingredients = p_ingredients;
	for (const String &item : _item_ids()) {
		if (!ingredients.has(item)) {
			ingredients[item] = 1;
			_changed();
			return;
		}
	}
	_warn(TTR("Every item is already an ingredient."));
}

void StudioRmSystems::_add_recipe() {
	Dictionary table = files[RM_CRAFTING]["recipes"];
	const PackedStringArray items = _item_ids();
	const String id = _unique_id(table.keys(), "recipe");
	Dictionary row;
	row["label"] = "New Recipe";
	row["output_item_id"] = items.is_empty() ? String() : items[0];
	row["output_qty"] = 1;
	row["ingredients"] = Dictionary();
	row["ap_cost"] = 1;
	row["ac_ticks"] = 1;
	row["requires_campfire"] = false;
	row["requires_free_hands"] = false;
	table[id] = row;
	selected_recipe = id;
	_changed();
}

void StudioRmSystems::_delete_recipe() {
	Dictionary table = files[RM_CRAFTING]["recipes"];
	if (table.erase(selected_recipe)) {
		selected_recipe = String();
		_changed();
	}
}

void StudioRmSystems::_rename_recipe(const String &p_new_id, const String &p_old_id) {
	Dictionary table = files[RM_CRAFTING]["recipes"];
	if (!_can_rename(table, p_old_id, p_new_id)) {
		return;
	}
	_rename_key(table, p_old_id, p_new_id);
	if (selected_recipe == p_old_id) {
		selected_recipe = p_new_id;
	}
	_changed();
}

PackedStringArray StudioRmSystems::_item_ids() const {
	return _rm_keys(files[RM_CRAFTING]["items"]);
}

// A master list of a table's ids; picking one selects it (p_which 0: items, 1: recipes) and rebuilds.
void StudioRmSystems::_id_list(Control *p_parent, const Dictionary &p_table, const String &p_selected, int p_which) {
	ItemList *list = _item_list(p_parent);
	for (const String &id : _rm_keys(p_table)) {
		const int index = list->add_item(id);
		if (id == p_selected) {
			list->select(index);
		}
	}
	list->connect(SceneStringName(item_selected), callable_mp(this, &StudioRmSystems::_on_id_selected).bind(list, p_which));
}

void StudioRmSystems::_on_id_selected(int p_index, ItemList *p_list, int p_which) {
	const String id = p_list->get_item_text(p_index);
	if (p_which == 0) {
		selected_item = id;
	} else {
		selected_recipe = id;
	}
	_queue_rebuild();
}

// ---------------------------------------------------------------------------
// Copy and Gen Event.

void StudioRmSystems::_command_buttons(Control *p_parent, const String &p_copy_label, const String &p_command) {
	HBoxContainer *row = _row(p_parent);
	_button(row, p_copy_label, callable_mp(this, &StudioRmSystems::_copy).bind(p_command));
	Button *gen = _button(row, TTR("Gen Event"), callable_mp(this, &StudioRmSystems::_gen_event).bind(p_command));
	gen->set_tooltip_text(vformat(TTR("Write %s/%s.json"), RM_EVENT_DIR, _event_name(p_command)));
}

// rm_explore:action:survey -> rm_act_survey, rm_trio:cart:hitch -> rm_trio_cart_hitch.
String StudioRmSystems::_event_name(const String &p_command) {
	Vector<String> parts = p_command.split(":");
	if (parts.size() > 1 && parts[0] == "rm_explore") {
		String short_name = parts[1];
		if (short_name == "action") {
			short_name = "act";
		} else if (short_name == "start") {
			short_name = "exp_start";
		} else if (short_name == "end") {
			short_name = "exp_end";
		} else if (short_name == "campfire") {
			short_name = "fire";
		}
		parts.set(0, "rm");
		parts.set(1, short_name);
	}
	return String("_").join(parts).validate_filename();
}

// rm_explore:action:survey -> "RM: Survey", rm_trio:cart:hitch -> "RM: Cart Hitch".
String StudioRmSystems::_event_title(const String &p_command) {
	const Vector<String> parts = p_command.split(":");
	PackedStringArray words = _rm_slice(parts, 1);
	const String head = parts.is_empty() ? String() : parts[0];
	const String verb = parts.size() > 1 ? parts[1] : String();
	if (head == "rm_explore") {
		if (verb == "action") {
			words = _rm_slice(parts, 2);
		} else if (verb == "campfire") {
			words = _rm_slice(parts, 2);
			words.push_back("campfire");
		} else if (verb == "end") {
			words = PackedStringArray{ "end", "expedition" };
		}
	} else if (head == "rm_cargo") {
		words.insert(0, "cargo");
	} else if (head == "rm_craft") {
		words = _rm_slice(parts, 2);
		words.insert(0, "craft");
	}
	return "RM: " + String(" ").join(words).capitalize();
}

Dictionary StudioRmSystems::_event_data(const String &p_command) {
	Dictionary command;
	command["cmd"] = "minigame";
	command["minigame_id"] = p_command;
	Array commands;
	commands.push_back(command);
	Dictionary event;
	event["schema_version"] = 1;
	event["id"] = _event_name(p_command);
	event["title"] = _event_title(p_command);
	event["folder"] = RM_EVENT_FOLDER;
	event["commands"] = commands;
	return event;
}

void StudioRmSystems::_copy(const String &p_command) {
	DisplayServer::get_singleton()->clipboard_set(p_command);
	_report(TTR("Copied: ") + p_command);
	StudioUiFx::show_toast(this, TTR("Copied: ") + p_command, StudioUiFx::TOAST_INFO);
}

void StudioRmSystems::_gen_event(const String &p_command) {
	const String path = String(RM_EVENT_DIR).path_join(_event_name(p_command) + ".json");
	const String text = _serialize(_event_data(p_command));
	if (!FileAccess::exists(path)) {
		_write_event(path, text);
		return;
	}
	const Variant existing = JSON::parse_string(FileAccess::get_file_as_string(path));
	if (_rm_is_dict(existing) && _serialize(existing) == text) {
		_report(vformat(TTR("%s is already up to date."), path));
		StudioUiFx::show_toast(this, vformat(TTR("%s is already up to date."), path.get_file()), StudioUiFx::TOAST_INFO);
		return;
	}
	pending_event_path = path;
	pending_event_text = text;
	overwrite_confirm->set_text(vformat(TTR("%s has other contents. Overwrite it with the single command?"), path));
	overwrite_confirm->popup_centered();
}

void StudioRmSystems::_overwrite_confirmed() {
	_write_event(pending_event_path, pending_event_text);
}

void StudioRmSystems::_write_event(const String &p_path, const String &p_text) {
	const Error error = DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	if (error != OK) {
		_warn(vformat(TTR("Could not create %s: %s"), p_path.get_base_dir(), error_names[error]));
		return;
	}
	if (!_store_text(p_path, p_text)) {
		_warn(vformat(TTR("Could not write %s."), p_path));
		return;
	}
	_report(vformat(TTR("Generated %s%s"), p_path, dirty ? TTR(" (save RM data so the game knows this id)") : String()));
	StudioUiFx::show_toast(this, vformat(TTR("Generated %s."), p_path.get_file()), StudioUiFx::TOAST_SUCCESS);
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan();
	}
}

// ---------------------------------------------------------------------------
// Ids.

// Ids are used inside "rm_explore:<verb>:<id>" commands.
bool StudioRmSystems::_valid_id(const String &p_id) {
	return !p_id.is_empty() && !p_id.contains(":");
}

bool StudioRmSystems::_can_rename(const Dictionary &p_table, const String &p_old_id, const String &p_new_id) {
	if (p_new_id == p_old_id || !p_table.has(p_old_id)) {
		return false;
	}
	if (!_valid_id(p_new_id) || p_table.has(p_new_id)) {
		_warn(vformat(TTR("Id '%s' is empty, contains ':', or is already used."), p_new_id));
		_queue_rebuild();
		return false;
	}
	return true;
}

// Renames in place, keeping the key order.
void StudioRmSystems::_rename_key(Dictionary p_table, const String &p_old_id, const String &p_new_id) {
	const Dictionary copy = p_table.duplicate();
	p_table.clear();
	const Array keys = copy.keys();
	for (int i = 0; i < keys.size(); i++) {
		const Variant &key = keys[i];
		p_table[String(key) == p_old_id ? Variant(p_new_id) : key] = copy[key];
	}
}

String StudioRmSystems::_unique_id(const Array &p_taken, const String &p_base) {
	int n = 1;
	while (p_taken.has(vformat("%s_%d", p_base, n))) {
		n++;
	}
	return vformat("%s_%d", p_base, n);
}

// ---------------------------------------------------------------------------
// Widgets.

// An outlined section with a bold title; returns the box its contents go in.
VBoxContainer *StudioRmSystems::_card(Control *p_parent, const String &p_title) {
	PanelContainer *panel = memnew(PanelContainer);
	panel->set_h_size_flags(SIZE_EXPAND_FILL);
	panel->set_v_size_flags(SIZE_FILL);
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_bg_color(Color(1, 1, 1, 0.035));
	style->set_border_color(Color(1, 1, 1, 0.24));
	style->set_border_width_all(1);
	style->set_corner_radius_all(6);
	style->set_content_margin_all(14 * EDSCALE);
	panel->add_theme_style_override(SceneStringName(panel), style);
	p_parent->add_child(panel);
	VBoxContainer *box = _column(panel);
	Label *heading = _label(box, p_title);
	heading->set_theme_type_variation("HeaderSmall");
	return box;
}

VBoxContainer *StudioRmSystems::_column(Control *p_parent) {
	VBoxContainer *box = memnew(VBoxContainer);
	box->set_h_size_flags(SIZE_EXPAND_FILL);
	box->set_v_size_flags(SIZE_EXPAND_FILL);
	box->add_theme_constant_override("separation", int(12 * EDSCALE));
	p_parent->add_child(box);
	return box;
}

HBoxContainer *StudioRmSystems::_row(Control *p_parent) {
	HBoxContainer *row = memnew(HBoxContainer);
	row->add_theme_constant_override("separation", int(10 * EDSCALE));
	p_parent->add_child(row);
	return row;
}

GridContainer *StudioRmSystems::_grid(Control *p_parent, int p_columns) {
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(p_columns);
	grid->add_theme_constant_override("h_separation", int(12 * EDSCALE));
	grid->add_theme_constant_override("v_separation", int(10 * EDSCALE));
	p_parent->add_child(grid);
	return grid;
}

Label *StudioRmSystems::_label(Control *p_parent, const String &p_text) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	p_parent->add_child(label);
	return label;
}

Button *StudioRmSystems::_button(Control *p_parent, const String &p_text, const Callable &p_action) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->connect(SceneStringName(pressed), p_action);
	p_parent->add_child(button);
	return button;
}

// A missing key shows p_default and is only written once the user changes the value.
void StudioRmSystems::_spin(Control *p_parent, const Dictionary &p_row, const String &p_key, double p_low, double p_high, double p_step, double p_default) {
	SpinBox *spin = memnew(SpinBox);
	spin->set_min(p_low);
	spin->set_max(p_high);
	spin->set_step(p_step);
	spin->set_allow_greater(true);
	spin->set_allow_lesser(p_low < 0);
	spin->set_custom_minimum_size(Size2(110, 0) * EDSCALE);
	const Variant value = p_row.get(p_key, p_default);
	const bool is_number = value.get_type() == Variant::FLOAT || value.get_type() == Variant::INT;
	spin->set_value_no_signal(is_number ? double(value) : p_default);
	spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioRmSystems::_on_spin_changed).bind(p_row, p_key));
	p_parent->add_child(spin);
}

void StudioRmSystems::_array_spin(Control *p_parent, const Array &p_values, int p_index) {
	SpinBox *spin = memnew(SpinBox);
	spin->set_min(-100);
	spin->set_max(100);
	spin->set_step(0.05);
	spin->set_allow_greater(true);
	spin->set_allow_lesser(true);
	spin->set_custom_minimum_size(Size2(90, 0) * EDSCALE);
	spin->set_value_no_signal(double(p_values[p_index]));
	spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioRmSystems::_on_array_spin_changed).bind(p_values, p_index));
	p_parent->add_child(spin);
}

void StudioRmSystems::_check(Control *p_parent, const Dictionary &p_row, const String &p_key) {
	CheckBox *box = memnew(CheckBox);
	box->set_pressed_no_signal(bool(p_row.get(p_key, false)));
	box->connect(SceneStringName(toggled), callable_mp(this, &StudioRmSystems::_on_check_toggled).bind(p_row, p_key));
	p_parent->add_child(box);
}

LineEdit *StudioRmSystems::_line(Control *p_parent, const String &p_text) {
	LineEdit *edit = memnew(LineEdit);
	edit->set_text(p_text);
	edit->set_custom_minimum_size(Size2(150, 0) * EDSCALE);
	p_parent->add_child(edit);
	return edit;
}

// Writes to row[key] on every keystroke.
LineEdit *StudioRmSystems::_text_edit(Control *p_parent, const Dictionary &p_row, const String &p_key) {
	LineEdit *edit = _line(p_parent, _rm_str(p_row.get(p_key, "")));
	edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioRmSystems::_on_text_changed).bind(p_row, p_key));
	return edit;
}

// Calls p_commit(text) on Enter or when focus leaves, if the text changed. Used for ids.
LineEdit *StudioRmSystems::_commit_edit(Control *p_parent, const String &p_text, const Callable &p_commit) {
	LineEdit *edit = _line(p_parent, p_text);
	edit->set_meta(RM_LAST_META, p_text);
	edit->connect(SceneStringName(text_submitted), callable_mp(this, &StudioRmSystems::_on_commit_submitted).bind(edit, p_commit));
	edit->connect(SceneStringName(focus_exited), callable_mp(this, &StudioRmSystems::_on_commit_focus_exited).bind(edit, p_commit));
	return edit;
}

// A value that isn't among the choices stays selected and is flagged, rather than silently replaced.
void StudioRmSystems::_choice(Control *p_parent, const Dictionary &p_row, const String &p_key, const PackedStringArray &p_choices, const Callable &p_after) {
	OptionButton *option = memnew(OptionButton);
	for (const String &choice : p_choices) {
		option->add_item(choice);
		option->set_item_metadata(option->get_item_count() - 1, choice);
	}
	const String current = _rm_str(p_row.get(p_key, ""));
	if (!p_choices.has(current)) {
		option->add_item(vformat(TTR("%s (invalid)"), current));
		option->set_item_metadata(option->get_item_count() - 1, current);
	}
	for (int i = 0; i < option->get_item_count(); i++) {
		if (String(option->get_item_metadata(i)) == current) {
			option->select(i);
		}
	}
	option->connect(SceneStringName(item_selected), callable_mp(this, &StudioRmSystems::_on_choice_selected).bind(option, p_row, p_key, p_after));
	p_parent->add_child(option);
}

// A dropdown for an optional id: "(none)" stores "", and nothing is written until the user picks.
void StudioRmSystems::_optional_choice(Control *p_parent, const Dictionary &p_row, const String &p_key, const PackedStringArray &p_choices) {
	OptionButton *option = memnew(OptionButton);
	option->add_item(TTR("(none)"));
	option->set_item_metadata(0, String());
	const String current = _rm_str(p_row.get(p_key, ""));
	PackedStringArray listed = p_choices;
	if (!current.is_empty() && !listed.has(current)) {
		listed.push_back(current);
	}
	for (const String &choice : listed) {
		option->add_item(p_choices.has(choice) ? choice : vformat(TTR("%s (invalid)"), choice));
		option->set_item_metadata(option->get_item_count() - 1, choice);
		if (choice == current) {
			option->select(option->get_item_count() - 1);
		}
	}
	option->connect(SceneStringName(item_selected), callable_mp(this, &StudioRmSystems::_on_choice_selected).bind(option, p_row, p_key, Callable()));
	p_parent->add_child(option);
}

void StudioRmSystems::_master_detail(Control *p_parent, VBoxContainer *&r_master, VBoxContainer *&r_detail) {
	HBoxContainer *split = _row(p_parent);
	split->set_v_size_flags(SIZE_EXPAND_FILL);
	r_master = _column(split);
	r_master->set_h_size_flags(SIZE_FILL);
	r_master->set_custom_minimum_size(Size2(300, 0) * EDSCALE);
	r_detail = _column(split);
}

ItemList *StudioRmSystems::_item_list(Control *p_parent) {
	ItemList *items = memnew(ItemList);
	items->set_v_size_flags(SIZE_EXPAND_FILL);
	items->set_custom_minimum_size(Size2(0, 180) * EDSCALE);
	p_parent->add_child(items);
	return items;
}

void StudioRmSystems::_on_spin_changed(double p_value, const Dictionary &p_row, const String &p_key) {
	Dictionary row = p_row;
	row[p_key] = p_value;
	_mark_dirty();
}

void StudioRmSystems::_on_array_spin_changed(double p_value, const Array &p_values, int p_index) {
	Array values = p_values;
	if (p_index >= 0 && p_index < values.size()) {
		values[p_index] = p_value;
		_mark_dirty();
	}
}

void StudioRmSystems::_on_check_toggled(bool p_on, const Dictionary &p_row, const String &p_key) {
	Dictionary row = p_row;
	row[p_key] = p_on;
	_mark_dirty();
}

void StudioRmSystems::_on_text_changed(const String &p_text, const Dictionary &p_row, const String &p_key) {
	Dictionary row = p_row;
	row[p_key] = p_text;
	_mark_dirty();
}

void StudioRmSystems::_on_commit_submitted(const String &p_text, LineEdit *p_edit, const Callable &p_commit) {
	_on_commit_focus_exited(p_edit, p_commit);
}

void StudioRmSystems::_on_commit_focus_exited(LineEdit *p_edit, const Callable &p_commit) {
	const String value = p_edit->get_text().strip_edges();
	if (value != String(p_edit->get_meta(RM_LAST_META, String()))) {
		p_edit->set_meta(RM_LAST_META, value);
		p_commit.call(value);
	}
}

void StudioRmSystems::_on_choice_selected(int p_index, OptionButton *p_option, const Dictionary &p_row, const String &p_key, const Callable &p_after) {
	Dictionary row = p_row;
	row[p_key] = String(p_option->get_item_metadata(p_index));
	_mark_dirty();
	if (p_after.is_valid()) {
		p_after.call();
	}
}

// ---------------------------------------------------------------------------

StudioRmSystems::StudioRmSystems() {
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_v_size_flags(SIZE_EXPAND_FILL);
	add_theme_constant_override("separation", int(6 * EDSCALE));

	addon_warning = memnew(Label);
	addon_warning->set_text(TTR("The RM Systems add-on (addons/rm_studio) is also enabled, so two editors can write the same files. Turn it off in Project Settings > Plugins once this tab works for you."));
	addon_warning->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	addon_warning->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.75, 0.3));
	addon_warning->hide();
	add_child(addon_warning);

	HBoxContainer *bar = memnew(HBoxContainer);
	add_child(bar);
	_button(bar, TTR("Reload from Disk"), callable_mp(this, &StudioRmSystems::_request_reload));
	if (EditorSettings::get_singleton()) {
		simple = bool(EditorSettings::get_singleton()->get_project_metadata(RM_SETTINGS_SECTION, RM_SETTINGS_SIMPLE, true));
	}
	simple_check = memnew(CheckButton);
	simple_check->set_name("SimpleMode");
	simple_check->set_text(TTR("Simple Mode"));
	simple_check->set_tooltip_text(TTR("Show only the core creative settings. Hidden values are kept."));
	simple_check->set_pressed_no_signal(simple);
	simple_check->connect(SceneStringName(toggled), callable_mp(this, &StudioRmSystems::_set_simple_mode));
	bar->add_child(simple_check);
	dirty_label = _label(bar, "*");
	dirty_label->set_tooltip_text(TTR("Unsaved changes (Save All, Ctrl+S)"));
	dirty_label->set_mouse_filter(MOUSE_FILTER_STOP);
	dirty_label->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.75, 0.2));
	dirty_label->hide();
	status_label = _label(bar, "");
	status_label->set_h_size_flags(SIZE_EXPAND_FILL);
	status_label->set_clip_text(true);
	status_label->set_mouse_filter(MOUSE_FILTER_STOP);

	tabs = memnew(TabContainer);
	tabs->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(tabs);
	for (int i = 0; i < SECTION_MAX; i++) {
		ScrollContainer *scroll = memnew(ScrollContainer);
		tabs->add_child(scroll);
		tabs->set_tab_title(i, TTRGET(RM_SECTION_TITLES[i]));
		MarginContainer *margin = memnew(MarginContainer);
		margin->set_h_size_flags(SIZE_EXPAND_FILL);
		margin->set_v_size_flags(SIZE_EXPAND_FILL);
		for (const char *side : { "margin_left", "margin_top", "margin_right", "margin_bottom" }) {
			margin->add_theme_constant_override(side, int(10 * EDSCALE));
		}
		scroll->add_child(margin);
		section_boxes[i] = _column(margin);
	}
	// Topology Graph: scenes, maps and expeditions as connected nodes (studio_rm_flow_graph.h).
	StudioRmTopologyGraph *topology_graph = memnew(StudioRmTopologyGraph);
	topology_graph->set_v_size_flags(SIZE_EXPAND_FILL);
	tabs->add_child(topology_graph);
	tabs->set_tab_title(SECTION_MAX, TTRC("Topology Graph"));
	_apply_tab_visibility();

	reload_confirm = memnew(ConfirmationDialog);
	reload_confirm->set_text(TTR("Discard unsaved RM changes and reload from disk?"));
	reload_confirm->connect(SceneStringName(confirmed), callable_mp(this, &StudioRmSystems::reload_from_disk));
	add_child(reload_confirm);

	overwrite_confirm = memnew(ConfirmationDialog);
	overwrite_confirm->set_ok_button_text(TTR("Overwrite"));
	overwrite_confirm->connect(SceneStringName(confirmed), callable_mp(this, &StudioRmSystems::_overwrite_confirmed));
	add_child(overwrite_confirm);
}
