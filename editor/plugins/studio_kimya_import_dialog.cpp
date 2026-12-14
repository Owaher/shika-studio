/**************************************************************************/
/*  studio_kimya_import_dialog.cpp                                        */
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

#include "studio_kimya_import_dialog.h"

#include "core/object/callable_mp.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_kimya_project.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/check_box.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/tree.h"

void StudioKimyaImportDialog::start() {
	folder_dialog->popup_file_dialog();
}

void StudioKimyaImportDialog::_folder_selected(const String &p_dir) {
	String error;
	const Array found = StudioKimyaProject::scan_project(p_dir, error);
	if (found.is_empty()) {
		result_dialog->set_text(error);
		result_dialog->popup_centered();
		return;
	}
	source_dir = p_dir;
	items = found;
	rows.clear();
	source_label->set_text(vformat(TTR("From %s"), p_dir));
	search_edit->clear();

	updating = true;
	tree->clear();
	TreeItem *root = tree->create_item();
	const char *kinds[] = { "character", "prop", "set" };
	const char *titles[] = { TTRC("Characters"), TTRC("3D Props"), TTRC("3D Sets") };
	for (int k = 0; k < 3; k++) {
		TreeItem *group = nullptr;
		for (int i = 0; i < items.size(); i++) {
			const Dictionary item = items[i];
			if (String(item["kind"]) != kinds[k]) {
				continue;
			}
			if (!group) {
				group = tree->create_item(root);
				group->set_text(0, TTRGET(titles[k]));
				group->set_selectable(0, false);
				group->set_selectable(1, false);
				group->set_custom_color(0, Color(0.75, 0.85, 1.0));
			}
			TreeItem *row = tree->create_item(group);
			row->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
			row->set_editable(0, true);
			row->set_text(0, String(item["name"]) == String(item["id"]) ? String(item["id"]) : vformat("%s  (%s)", String(item["name"]), String(item["id"])));
			row->set_metadata(0, i);
			const Array needs = item["needs"];
			String detail = bool(item["exists"]) ? TTR("Already here") : String();
			if (!needs.is_empty()) {
				detail += (detail.is_empty() ? String() : String(", ")) + vformat(TTR("uses %d"), needs.size());
			}
			row->set_text(1, detail);
			if (bool(item["exists"])) {
				row->set_custom_color(1, Color(1.0, 0.8, 0.45));
			}
			PackedStringArray uses;
			for (int n = 0; n < needs.size(); n++) {
				uses.push_back(needs[n]);
			}
			row->set_tooltip_text(0, String(item["file"]) + (uses.is_empty() ? String() : "\n" + TTR("Uses: ") + String(", ").join(uses)));
			rows[String(item["kind"]) + ":" + String(item["id"])] = row;
		}
	}
	updating = false;
	_update_count();
	list_dialog->popup_centered_clamped(Size2i(Size2(640, 620) * EDSCALE), 0.85);
}

void StudioKimyaImportDialog::_filter_changed(const String &p_text) {
	const String filter = p_text.strip_edges().to_lower();
	for (const KeyValue<String, TreeItem *> &E : rows) {
		E.value->set_visible(filter.is_empty() || E.value->get_text(0).to_lower().contains(filter) || E.key.to_lower().contains(filter));
	}
}

// Ticking a set ticks the props and characters it uses (they can be unticked again).
void StudioKimyaImportDialog::_item_edited() {
	if (updating) {
		return;
	}
	TreeItem *edited = tree->get_edited();
	if (edited && edited->is_checked(0)) {
		const Dictionary item = items[int(edited->get_metadata(0))];
		const Array needs = item["needs"];
		updating = true;
		for (int i = 0; i < needs.size(); i++) {
			if (rows.has(String(needs[i]))) {
				rows[String(needs[i])]->set_checked(0, true);
			}
		}
		updating = false;
	}
	_update_count();
}

void StudioKimyaImportDialog::_update_count() {
	int checked = 0;
	PackedStringArray missing;
	for (const KeyValue<String, TreeItem *> &E : rows) {
		if (!E.value->is_checked(0)) {
			continue;
		}
		checked++;
		const Array needs = Dictionary(items[int(E.value->get_metadata(0))])["needs"];
		for (int i = 0; i < needs.size(); i++) {
			if (!rows.has(String(needs[i])) && !missing.has(String(needs[i]))) {
				missing.push_back(needs[i]);
			}
		}
	}
	String text = vformat(TTR("%d selected."), checked);
	if (!missing.is_empty()) {
		text += " " + vformat(TTR("Not in that project (the set will need them here): %s"), String(", ").join(missing));
	}
	count_label->set_text(text);
	list_dialog->get_ok_button()->set_disabled(checked == 0);
}

void StudioKimyaImportDialog::_import() {
	Array chosen;
	for (const KeyValue<String, TreeItem *> &E : rows) {
		if (E.value->is_checked(0)) {
			chosen.push_back(items[int(E.value->get_metadata(0))]);
		}
	}
	PackedStringArray report;
	const int imported = StudioKimyaProject::import_items(source_dir, chosen, replace_check->is_pressed(), report);
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan(); // The copied images get imported.
	}
	result_dialog->set_text(vformat(TTR("Imported %d of %d."), imported, chosen.size()) + "\n\n" + String("\n").join(report));
	result_dialog->popup_centered_clamped(Size2i(Size2(560, 300) * EDSCALE), 0.8);
	if (imported > 0 && imported_callback.is_valid()) {
		imported_callback.call();
	}
}

StudioKimyaImportDialog::StudioKimyaImportDialog() {
	list_dialog = memnew(ConfirmationDialog);
	list_dialog->set_title(TTR("Import from Project"));
	list_dialog->set_ok_button_text(TTR("Import"));
	list_dialog->connect("confirmed", callable_mp(this, &StudioKimyaImportDialog::_import));
	add_child(list_dialog);

	VBoxContainer *box = memnew(VBoxContainer);
	list_dialog->add_child(box);
	source_label = memnew(Label);
	source_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	box->add_child(source_label);
	search_edit = memnew(LineEdit);
	search_edit->set_placeholder(TTR("Filter by name or ID"));
	search_edit->set_clear_button_enabled(true);
	search_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioKimyaImportDialog::_filter_changed));
	box->add_child(search_edit);
	tree = memnew(Tree);
	tree->set_columns(2);
	tree->set_column_expand(1, false);
	tree->set_column_custom_minimum_width(1, 150 * EDSCALE);
	tree->set_hide_root(true);
	tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	tree->set_custom_minimum_size(Size2(480, 320) * EDSCALE);
	tree->connect("item_edited", callable_mp(this, &StudioKimyaImportDialog::_item_edited));
	box->add_child(tree);
	replace_check = memnew(CheckBox);
	replace_check->set_text(TTR("Replace existing (same ID)"));
	replace_check->set_tooltip_text(TTR("Off: items whose ID this project already has are skipped."));
	box->add_child(replace_check);
	count_label = memnew(Label);
	count_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	count_label->set_custom_minimum_size(Size2(480, 0) * EDSCALE);
	box->add_child(count_label);
	Label *hint = memnew(Label);
	hint->set_text(TTR("Files they use are copied into res://assets/imported/<project>/ and their paths rewritten."));
	hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	hint->add_theme_color_override(SceneStringName(font_color), Color(1, 1, 1, 0.5));
	box->add_child(hint);

	folder_dialog = memnew(EditorFileDialog);
	folder_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_DIR);
	folder_dialog->set_access(FileDialog::ACCESS_FILESYSTEM);
	folder_dialog->set_title(TTR("Choose a Shika or Kimya Project Folder"));
	folder_dialog->connect("dir_selected", callable_mp(this, &StudioKimyaImportDialog::_folder_selected));
	add_child(folder_dialog);
	result_dialog = memnew(AcceptDialog);
	result_dialog->set_title(TTR("Import from Project"));
	add_child(result_dialog);
}
