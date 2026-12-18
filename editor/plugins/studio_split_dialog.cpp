#include "studio_split_dialog.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/math/triangle_mesh.h"
#include "core/object/callable_mp.h"
#include "core/string/char_utils.h"
#include "core/templates/hash_map.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/tree.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/packed_scene.h"
#include "scene/scene_string_names.h"

static constexpr int SAFE_SAVE_COUNT = 50;

// "Crate_001", "Crate.004" and "Crate (12)" are all "Crate".
static String _family_of(const String &p_name) {
	int length = p_name.length();
	while (length > 0) {
		const char32_t c = p_name[length - 1];
		if (!is_digit(c) && c != '_' && c != '.' && c != '-' && c != ' ' && c != '(' && c != ')') {
			break;
		}
		length--;
	}
	return length > 0 ? p_name.substr(0, length) : p_name;
}

// Every mesh from p_node down, with p_xf as p_node's own transform.
static void _collect_meshes(Node *p_node, const Transform3D &p_xf, Vector<MeshInstance3D *> &r_meshes, Vector<Transform3D> &r_xforms) {
	if (MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(p_node)) {
		if (instance->get_mesh().is_valid()) {
			r_meshes.push_back(instance);
			r_xforms.push_back(p_xf);
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Node *child = p_node->get_child(i);
		Transform3D xf = p_xf;
		if (Node3D *child_3d = Object::cast_to<Node3D>(child)) {
			xf = p_xf * child_3d->get_transform();
		}
		_collect_meshes(child, xf, r_meshes, r_xforms);
	}
}

static AABB _merged_bounds(const Vector<MeshInstance3D *> &p_meshes, const Vector<Transform3D> &p_xforms) {
	AABB box;
	for (int i = 0; i < p_meshes.size(); i++) {
		const AABB one = p_xforms[i].xform(p_meshes[i]->get_mesh()->get_aabb()).abs();
		if (i == 0) {
			box = one;
		} else {
			box.merge_with(one);
		}
	}
	return box;
}

static Array _vec_array(const Vector3 &p_value) {
	Array out;
	out.push_back(p_value.x);
	out.push_back(p_value.y);
	out.push_back(p_value.z);
	return out;
}

StudioSplitDialog::StudioSplitDialog() {
	set_title(TTRC("Split GLB into Props"));
	set_ok_button_text(TTRC("Save Props"));
	set_hide_on_ok(false); // The large-save question opens over the selection.

	HBoxContainer *columns = memnew(HBoxContainer);
	add_child(columns);
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	columns->add_child(left);

	HBoxContainer *source_row = memnew(HBoxContainer);
	left->add_child(source_row);
	nodes_option = memnew(OptionButton);
	nodes_option->add_item(TTRC("Top-level children"));
	nodes_option->add_item(TTRC("Individual MeshInstance3D nodes"));
	nodes_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioSplitDialog::_scan).unbind(1));
	source_row->add_child(nodes_option);
	group_option = memnew(OptionButton);
	group_option->add_item(TTRC("Group by name and mesh"));
	group_option->add_item(TTRC("Group by mesh only"));
	group_option->add_item(TTRC("Group by name only"));
	group_option->add_item(TTRC("No grouping"));
	group_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioSplitDialog::_assign_groups).unbind(1));
	source_row->add_child(group_option);
	prefix_edit = memnew(LineEdit);
	prefix_edit->set_placeholder(TTRC("ID prefix (optional)"));
	prefix_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	prefix_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioSplitDialog::_assign_ids).unbind(1));
	source_row->add_child(prefix_edit);

	HBoxContainer *filter_row = memnew(HBoxContainer);
	left->add_child(filter_row);
	search_edit = memnew(LineEdit);
	search_edit->set_placeholder(TTRC("Search"));
	search_edit->set_clear_button_enabled(true);
	search_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	search_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioSplitDialog::_fill_tree).unbind(1));
	filter_row->add_child(search_edit);
	exclude_edit = memnew(LineEdit);
	exclude_edit->set_placeholder(TTRC("Exclude: grass, pebble"));
	exclude_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	exclude_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioSplitDialog::_fill_tree).unbind(1));
	filter_row->add_child(exclude_edit);
	Label *min_label = memnew(Label);
	min_label->set_text(TTRC("Min size (m)"));
	filter_row->add_child(min_label);
	min_size_spin = memnew(SpinBox);
	min_size_spin->set_min(0.0);
	min_size_spin->set_max(100.0);
	min_size_spin->set_step(0.01);
	min_size_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioSplitDialog::_fill_tree).unbind(1));
	filter_row->add_child(min_size_spin);

	HBoxContainer *select_row = memnew(HBoxContainer);
	left->add_child(select_row);
	Button *all = memnew(Button);
	all->set_text(TTRC("Select Shown"));
	all->connect(SceneStringName(pressed), callable_mp(this, &StudioSplitDialog::_set_visible_checked).bind(true));
	select_row->add_child(all);
	Button *none = memnew(Button);
	none->set_text(TTRC("Select None"));
	none->connect(SceneStringName(pressed), callable_mp(this, &StudioSplitDialog::_set_visible_checked).bind(false));
	select_row->add_child(none);
	Button *sample = memnew(Button);
	sample->set_text(TTRC("Pick 1 Sample"));
	sample->set_tooltip_text(TTRC("Ticks one piece of the selected group."));
	sample->connect(SceneStringName(pressed), callable_mp(this, &StudioSplitDialog::_pick_sample));
	select_row->add_child(sample);
	Button *samples = memnew(Button);
	samples->set_text(TTRC("Pick 1 per Group"));
	samples->connect(SceneStringName(pressed), callable_mp(this, &StudioSplitDialog::_pick_all_samples));
	select_row->add_child(samples);

	tree = memnew(Tree);
	tree->set_columns(4);
	tree->set_column_titles_visible(true);
	tree->set_hide_root(true);
	tree->set_select_mode(Tree::SELECT_ROW);
	tree->set_column_title(0, TTRC("Keep / Node"));
	tree->set_column_title(1, TTRC("Prop ID"));
	tree->set_column_title(2, TTRC("Display Name"));
	tree->set_column_title(3, TTRC("Size (m)"));
	tree->set_column_expand_ratio(0, 4);
	tree->set_column_expand_ratio(1, 3);
	tree->set_column_expand_ratio(2, 3);
	tree->set_column_expand_ratio(3, 2);
	tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	tree->set_custom_minimum_size(Size2(560, 260) * EDSCALE);
	tree->connect("item_edited", callable_mp(this, &StudioSplitDialog::_item_edited));
	tree->connect(SceneStringName(item_selected), callable_mp(this, &StudioSplitDialog::_item_selected));
	left->add_child(tree);

	notice = memnew(Label);
	notice->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	notice->set_custom_minimum_size(Size2(560, 0) * EDSCALE);
	left->add_child(notice);

	HBoxContainer *options_row = memnew(HBoxContainer);
	left->add_child(options_row);
	pivot_option = memnew(OptionButton);
	pivot_option->add_item(TTRC("Bottom-Center"));
	pivot_option->add_item(TTRC("Center"));
	pivot_option->add_item(TTRC("Back-Center"));
	options_row->add_child(pivot_option);
	collision_check = memnew(CheckBox);
	collision_check->set_text(TTRC("Collision"));
	collision_check->set_pressed(true);
	options_row->add_child(collision_check);
	overwrite_check = memnew(CheckBox);
	overwrite_check->set_text(TTRC("Overwrite existing"));
	overwrite_check->set_tooltip_text(TTRC("Off: a prop whose ID already exists in res://props is skipped."));
	options_row->add_child(overwrite_check);

	VBoxContainer *right = memnew(VBoxContainer);
	columns->add_child(right);
	whole_pack_check = memnew(CheckBox);
	whole_pack_check->set_text(TTRC("Whole pack: click a mesh to keep it"));
	whole_pack_check->connect(SceneStringName(toggled), callable_mp(this, &StudioSplitDialog::_whole_pack_toggled));
	right->add_child(whole_pack_check);
	preview = memnew(StudioPropViewport);
	preview->set_left_orbit(true);
	preview->set_custom_minimum_size(Size2(360, 360) * EDSCALE);
	preview->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	preview->connect(SceneStringName(gui_input), callable_mp(this, &StudioSplitDialog::_preview_input));
	right->add_child(preview);
	highlight = memnew(MeshInstance3D);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	material->set_albedo(Color(1.0, 0.85, 0.25));
	highlight->set_material_override(material);
	preview->get_overlay_root()->add_child(highlight);

	cap_dialog = memnew(ConfirmationDialog);
	cap_dialog->set_title(TTRC("Save That Many Props?"));
	cap_dialog->add_button(TTRC("Save All"), true, "save_all");
	add_child(cap_dialog);
}

StudioSplitDialog::~StudioSplitDialog() {
	_free_source();
}

void StudioSplitDialog::_notification(int p_what) {
	// Connected here: inherited signals can't be connected from the constructor (see StudioPropViewport).
	if (p_what == NOTIFICATION_ENTER_TREE) {
		const Callable confirmed_callback = callable_mp(this, &StudioSplitDialog::_confirmed);
		if (!is_connected(SceneStringName(confirmed), confirmed_callback)) {
			connect(SceneStringName(confirmed), confirmed_callback);
			cap_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioSplitDialog::_cap_save_samples));
			cap_dialog->connect("custom_action", callable_mp(this, &StudioSplitDialog::_cap_action));
		}
	}
}

void StudioSplitDialog::open(const String &p_model_path) {
	model_path = p_model_path;
	_free_source();
	Ref<PackedScene> scene = ResourceLoader::exists(model_path) ? Ref<PackedScene>(ResourceLoader::load(model_path)) : Ref<PackedScene>();
	source = scene.is_valid() ? scene->instantiate() : nullptr;
	search_edit->set_text(String());
	_scan();
	popup_centered(Size2(1040, 640) * EDSCALE);
}

void StudioSplitDialog::_free_source() {
	if (source) {
		memdelete(source);
		source = nullptr;
	}
}

// One piece per candidate node, all unticked.
void StudioSplitDialog::_scan() {
	pieces.clear();
	pick_meshes.clear();
	const PackedStringArray paths = StudioPropBuilder::model_node_paths(model_path, nodes_option->get_selected() == 1);
	for (const String &path : paths) {
		Node *target = source ? source->get_node_or_null(NodePath(path)) : nullptr;
		if (!target) {
			continue;
		}
		Piece piece;
		piece.node_path = path;
		piece.name = path.get_file();
		piece.family = _family_of(piece.name);
		for (Node *node = target; node; node = node->get_parent()) {
			if (Node3D *node_3d = Object::cast_to<Node3D>(node)) {
				piece.within = node_3d->get_transform() * piece.within;
			}
		}
		Vector<MeshInstance3D *> meshes;
		Vector<Transform3D> local;
		_collect_meshes(target, Transform3D(), meshes, local);
		int64_t vertices = 0;
		for (int i = 0; i < meshes.size(); i++) {
			const Ref<Mesh> mesh = meshes[i]->get_mesh();
			for (int s = 0; s < mesh->get_surface_count(); s++) {
				vertices += mesh->surface_get_array_len(s);
			}
		}
		const Vector3 local_size = _merged_bounds(meshes, local).size;
		if (!meshes.is_empty()) {
			piece.shape_key = vformat("%d|%.2f|%.2f|%.2f", vertices, local_size.x, local_size.y, local_size.z);
		}
		if (meshes.size() == 1) {
			piece.mesh_id = uint64_t(meshes[0]->get_mesh()->get_instance_id());
		}
		Vector<Transform3D> measured;
		Vector<Transform3D> world;
		for (const Transform3D &xf : local) {
			measured.push_back(Transform3D(piece.within.basis, Vector3()) * xf);
			world.push_back(piece.within * xf);
		}
		piece.bounds = _merged_bounds(meshes, measured);
		piece.world_bounds = _merged_bounds(meshes, world);
		for (int i = 0; i < meshes.size(); i++) {
			PickMesh pick;
			pick.node = meshes[i];
			pick.xform = world[i];
			pick.piece = pieces.size();
			pick_meshes.push_back(pick);
		}
		pieces.push_back(piece);
	}
	shown_piece = -1;
	_set_highlight(-1);
	_assign_ids();
	_assign_groups();
	if (whole_pack_check->is_pressed()) {
		_show_whole_pack(true);
	} else {
		_show_piece(pieces.is_empty() ? -1 : 0);
	}
}

void StudioSplitDialog::_assign_ids() {
	const String prefix = StudioPropBuilder::slugify(prefix_edit->get_text());
	HashMap<String, bool> used;
	for (int i = 0; i < pieces.size(); i++) {
		Piece &piece = pieces.write[i];
		String base = StudioPropBuilder::slugify(piece.name);
		if (base.is_empty()) {
			base = "part";
		}
		const String root_id = prefix.is_empty() ? base : prefix + "_" + base;
		String id = root_id;
		for (int n = 2; used.has(id); n++) {
			id = vformat("%s_%d", root_id, n);
		}
		used[id] = true;
		piece.id = id;
		piece.display_name = piece.name.capitalize();
	}
	_fill_tree();
}

static int _root_of(Vector<int> &r_parent, int p_index) {
	while (r_parent[p_index] != p_index) {
		r_parent.write[p_index] = r_parent[r_parent[p_index]];
		p_index = r_parent[p_index];
	}
	return p_index;
}

// Pieces that share any of the chosen keys end up in one group.
void StudioSplitDialog::_assign_groups() {
	const int mode = group_option->get_selected();
	Vector<int> parent;
	parent.resize(pieces.size());
	HashMap<String, int> first;
	for (int i = 0; i < pieces.size(); i++) {
		parent.write[i] = i;
		Vector<String> keys;
		if (mode == 0 || mode == 1) {
			if (pieces[i].mesh_id) {
				keys.push_back("r:" + String::num_uint64(pieces[i].mesh_id));
			}
			if (!pieces[i].shape_key.is_empty()) {
				keys.push_back("s:" + pieces[i].shape_key);
			}
		}
		if (mode == 0 || mode == 2) {
			keys.push_back("f:" + pieces[i].family);
		}
		for (const String &key : keys) {
			if (const int *other = first.getptr(key)) {
				parent.write[_root_of(parent, i)] = _root_of(parent, *other);
			} else {
				first[key] = i;
			}
		}
	}
	for (int i = 0; i < pieces.size(); i++) {
		pieces.write[i].group = _root_of(parent, i);
	}
	_fill_tree();
}

bool StudioSplitDialog::_excluded(const Piece &p_piece) const {
	const Vector3 size = p_piece.bounds.size;
	if (MAX(size.x, MAX(size.y, size.z)) < min_size_spin->get_value()) {
		return true;
	}
	const Vector<String> words = exclude_edit->get_text().to_lower().split(",", false);
	const String path = p_piece.node_path.to_lower();
	for (const String &word : words) {
		if (!word.strip_edges().is_empty() && path.contains(word.strip_edges())) {
			return true;
		}
	}
	return false;
}

bool StudioSplitDialog::_matches_search(const Piece &p_piece) const {
	const String query = search_edit->get_text().strip_edges().to_lower();
	return query.is_empty() || p_piece.node_path.to_lower().contains(query) || p_piece.id.contains(query);
}

void StudioSplitDialog::_fill_tree() {
	tree->clear();
	TreeItem *root = tree->create_item();
	HashMap<int, Vector<int>> groups;
	Vector<int> order;
	for (int i = 0; i < pieces.size(); i++) {
		if (_excluded(pieces[i]) || !_matches_search(pieces[i])) {
			continue;
		}
		if (!groups.has(pieces[i].group)) {
			order.push_back(pieces[i].group);
		}
		groups[pieces[i].group].push_back(i);
	}
	for (int group : order) {
		const Vector<int> &members = groups[group];
		TreeItem *parent = root;
		if (members.size() > 1) {
			parent = tree->create_item(root);
			parent->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
			parent->set_editable(0, true);
			parent->set_text(0, vformat("%s  (x%d)", pieces[members[0]].family, members.size()));
			parent->set_metadata(0, -1);
			int ticked = 0;
			for (int i : members) {
				ticked += pieces[i].keep ? 1 : 0;
			}
			parent->set_checked(0, ticked == members.size());
			parent->set_indeterminate(0, ticked > 0 && ticked < members.size());
			parent->set_collapsed(true);
		}
		for (int i : members) {
			const Piece &piece = pieces[i];
			TreeItem *item = tree->create_item(parent);
			item->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
			item->set_editable(0, true);
			item->set_checked(0, piece.keep);
			item->set_text(0, piece.node_path);
			item->set_metadata(0, i);
			item->set_text(1, piece.id);
			item->set_editable(1, true);
			item->set_text(2, piece.display_name);
			item->set_editable(2, true);
			item->set_text(3, vformat("%.2f x %.2f x %.2f", piece.bounds.size.x, piece.bounds.size.y, piece.bounds.size.z));
		}
	}
	_update_notice();
}

Vector<int> StudioSplitDialog::_checked() const {
	Vector<int> out;
	for (int i = 0; i < pieces.size(); i++) {
		if (pieces[i].keep && !_excluded(pieces[i])) {
			out.push_back(i);
		}
	}
	return out;
}

Vector<int> StudioSplitDialog::_one_per_group(const Vector<int> &p_pieces) const {
	Vector<int> out;
	HashMap<int, bool> seen;
	for (int i : p_pieces) {
		if (!seen.has(pieces[i].group)) {
			seen[pieces[i].group] = true;
			out.push_back(i);
		}
	}
	return out;
}

void StudioSplitDialog::_update_notice() {
	int excluded = 0;
	int hidden_ticked = 0;
	for (const Piece &piece : pieces) {
		excluded += _excluded(piece) ? 1 : 0;
		hidden_ticked += piece.keep && !_excluded(piece) && !_matches_search(piece) ? 1 : 0;
	}
	const int selected = _checked().size();
	String text = vformat(TTR("%d pieces, %d ticked. Nothing is saved until you tick it."), pieces.size(), selected);
	if (excluded > 0) {
		text += " " + vformat(TTR("%d left out by size or keyword."), excluded);
	}
	if (hidden_ticked > 0) {
		text += " " + vformat(TTR("%d ticked pieces are hidden by the search and will still be saved."), hidden_ticked);
	}
	notice->set_text(text);
	get_ok_button()->set_disabled(selected == 0);
	get_ok_button()->set_text(vformat(TTR("Save %d Props"), selected));
}

void StudioSplitDialog::_set_visible_checked(bool p_checked) {
	for (int i = 0; i < pieces.size(); i++) {
		// Select None clears everything, so nothing stays ticked out of sight.
		if (!p_checked || (!_excluded(pieces[i]) && _matches_search(pieces[i]))) {
			pieces.write[i].keep = p_checked;
		}
	}
	_fill_tree();
}

void StudioSplitDialog::_pick_sample() {
	TreeItem *item = tree->get_selected();
	if (!item) {
		return;
	}
	int index = item->get_metadata(0);
	if (index < 0) { // A group row.
		index = item->get_first_child() ? int(item->get_first_child()->get_metadata(0)) : -1;
	}
	if (index < 0) {
		return;
	}
	const int group = pieces[index].group;
	for (int i = 0; i < pieces.size(); i++) {
		if (pieces[i].group == group) {
			pieces.write[i].keep = i == index;
		}
	}
	_fill_tree();
	_show_piece(index);
}

void StudioSplitDialog::_pick_all_samples() {
	Vector<int> shown;
	for (int i = 0; i < pieces.size(); i++) {
		if (!_excluded(pieces[i]) && _matches_search(pieces[i])) {
			shown.push_back(i);
			pieces.write[i].keep = false;
		}
	}
	for (int i : _one_per_group(shown)) {
		pieces.write[i].keep = true;
	}
	_fill_tree();
}

void StudioSplitDialog::_item_edited() {
	TreeItem *item = tree->get_edited();
	if (!item) {
		return;
	}
	const int column = tree->get_edited_column();
	const int index = item->get_metadata(0);
	if (index < 0) {
		// A group row ticks or clears all of its rows.
		const bool keep = item->is_checked(0);
		item->set_indeterminate(0, false);
		for (TreeItem *child = item->get_first_child(); child; child = child->get_next()) {
			child->set_checked(0, keep);
			pieces.write[int(child->get_metadata(0))].keep = keep;
		}
	} else if (column == 0) {
		pieces.write[index].keep = item->is_checked(0);
		TreeItem *parent = item->get_parent();
		if (parent && parent != tree->get_root()) {
			int ticked = 0;
			int total = 0;
			for (TreeItem *child = parent->get_first_child(); child; child = child->get_next()) {
				ticked += child->is_checked(0) ? 1 : 0;
				total++;
			}
			parent->set_checked(0, ticked == total);
			parent->set_indeterminate(0, ticked > 0 && ticked < total);
		}
	} else if (column == 1) {
		pieces.write[index].id = item->get_text(1);
	} else if (column == 2) {
		pieces.write[index].display_name = item->get_text(2);
	}
	_update_notice();
}

void StudioSplitDialog::_item_selected() {
	TreeItem *item = tree->get_selected();
	const int index = item ? int(item->get_metadata(0)) : -1;
	if (index < 0 || index == shown_piece) {
		return;
	}
	if (whole_pack_check->is_pressed()) {
		shown_piece = index;
		_set_highlight(index);
	} else {
		_show_piece(index);
	}
}

// Solo preview: a copy of just that subtree, on the turntable.
void StudioSplitDialog::_show_piece(int p_piece) {
	shown_piece = p_piece;
	_set_highlight(-1);
	Node *target = source && p_piece >= 0 ? source->get_node_or_null(NodePath(pieces[p_piece].node_path)) : nullptr;
	Node3D *copy = target ? Object::cast_to<Node3D>(target->duplicate()) : nullptr;
	if (!copy) {
		preview->set_prop(nullptr);
		return;
	}
	copy->set_transform(Transform3D(pieces[p_piece].within.basis, Vector3()));
	Node3D *holder = memnew(Node3D);
	holder->add_child(copy);
	preview->set_prop(holder);
	preview->frame_prop();
}

void StudioSplitDialog::_show_whole_pack(bool p_frame) {
	Node *copy = source ? source->duplicate() : nullptr;
	if (!copy) {
		preview->set_prop(nullptr);
		return;
	}
	Node3D *holder = memnew(Node3D);
	holder->add_child(copy);
	preview->set_prop(holder);
	if (p_frame) {
		preview->frame_prop();
	}
}

void StudioSplitDialog::_whole_pack_toggled(bool p_pressed) {
	const int piece = shown_piece;
	if (p_pressed) {
		_show_whole_pack(true);
		_set_highlight(piece);
	} else {
		_show_piece(piece);
	}
}

void StudioSplitDialog::_set_highlight(int p_piece) {
	Ref<ImmediateMesh> lines;
	lines.instantiate();
	if (p_piece >= 0 && p_piece < pieces.size()) {
		const AABB box = pieces[p_piece].world_bounds;
		lines->surface_begin(Mesh::PRIMITIVE_LINES);
		for (int i = 0; i < 8; i++) {
			for (int bit = 1; bit <= 4; bit <<= 1) {
				if ((i ^ bit) > i) {
					lines->surface_add_vertex(box.get_endpoint(i));
					lines->surface_add_vertex(box.get_endpoint(i ^ bit));
				}
			}
		}
		lines->surface_end();
	}
	highlight->set_mesh(lines);
}

TreeItem *StudioSplitDialog::_find_row(int p_piece) const {
	TreeItem *root = tree->get_root();
	for (TreeItem *item = root ? root->get_first_child() : nullptr; item; item = item->get_next()) {
		if (int(item->get_metadata(0)) == p_piece) {
			return item;
		}
		for (TreeItem *child = item->get_first_child(); child; child = child->get_next()) {
			if (int(child->get_metadata(0)) == p_piece) {
				return child;
			}
		}
	}
	return nullptr;
}

// Whole pack: a click (not an orbit drag) on a mesh toggles Keep on its piece and jumps to its row.
void StudioSplitDialog::_preview_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_null() || button->get_button_index() != MouseButton::LEFT || !whole_pack_check->is_pressed()) {
		return;
	}
	if (button->is_pressed()) {
		click_from = button->get_position();
		return;
	}
	if (click_from.distance_to(button->get_position()) > 4.0) {
		return;
	}
	const Vector3 origin = preview->get_ray_origin(button->get_position());
	const Vector3 direction = preview->get_ray_direction(button->get_position());
	int best = -1;
	real_t best_distance = Math::INF;
	for (const PickMesh &pick : pick_meshes) {
		if (_excluded(pieces[pick.piece])) {
			continue;
		}
		const Transform3D inverse = pick.xform.affine_inverse();
		const Vector3 local_origin = inverse.xform(origin);
		const Vector3 local_direction = inverse.basis.xform(direction).normalized();
		const Ref<TriangleMesh> triangles = pick.node->get_mesh()->generate_triangle_mesh();
		Vector3 point;
		Vector3 normal;
		if (triangles.is_null() || !triangles->intersect_ray(local_origin, local_direction, point, normal)) {
			continue;
		}
		const real_t distance = origin.distance_to(pick.xform.xform(point));
		if (distance < best_distance) {
			best_distance = distance;
			best = pick.piece;
		}
	}
	if (best < 0) {
		return;
	}
	pieces.write[best].keep = !pieces[best].keep;
	if (!_matches_search(pieces[best])) {
		search_edit->set_text(String());
	}
	_fill_tree();
	shown_piece = best;
	_set_highlight(best);
	if (TreeItem *row = _find_row(best)) {
		if (row->get_parent() && row->get_parent() != tree->get_root()) {
			row->get_parent()->set_collapsed(false);
		}
		row->select(0);
		tree->scroll_to_item(row);
	}
}

void StudioSplitDialog::_confirmed() {
	const Vector<int> selected = _checked();
	if (selected.size() <= SAFE_SAVE_COUNT) {
		hide();
		_write(selected);
		return;
	}
	const int groups = _one_per_group(selected).size();
	cap_dialog->set_text(vformat(TTR("This writes %d prop files into res://props.\nSaving one representative per group writes %d instead."), selected.size(), groups));
	cap_dialog->set_ok_button_text(vformat(TTR("Save 1 per Group (%d)"), groups));
	cap_dialog->popup_centered();
}

void StudioSplitDialog::_cap_save_samples() {
	hide();
	_write(_one_per_group(_checked()));
}

void StudioSplitDialog::_cap_action(const StringName &p_action) {
	if (p_action == StringName("save_all")) {
		cap_dialog->hide();
		hide();
		_write(_checked());
	}
}

void StudioSplitDialog::_write(const Vector<int> &p_pieces) {
	const String tag = "pack:" + model_path.get_file().get_basename().replace(",", "_");
	int written = 0;
	int skipped = 0;
	String last_path;
	for (int index : p_pieces) {
		const Piece &piece = pieces[index];
		const String id = StudioPropBuilder::slugify(piece.id);
		if (id.is_empty()) {
			skipped++;
			continue;
		}
		const String path = StudioPropBuilder::path_for_id(id);
		const String resolved = StudioPropBuilder::resolve_prop_id(id);
		// An ID another file already owns is never overwritten; this folder's own file only when asked.
		if ((!resolved.is_empty() && resolved != path) || (FileAccess::exists(path) && !overwrite_check->is_pressed())) {
			skipped++;
			continue;
		}
		Dictionary box;
		box["position"] = _vec_array(piece.bounds.position);
		box["size"] = _vec_array(piece.bounds.size);
		Array tags;
		tags.push_back(tag);
		String display_name = piece.display_name.strip_edges();
		if (display_name.is_empty()) {
			display_name = id.capitalize();
		}
		Dictionary prop;
		prop["id"] = id;
		prop["name"] = display_name;
		prop["model_path"] = model_path;
		prop["node_path"] = piece.node_path;
		prop["pivot_preset"] = StudioPropBuilder::get_pivot_presets()[MAX(pivot_option->get_selected(), 0)];
		prop["has_collision"] = collision_check->is_pressed();
		prop["tags"] = tags;
		prop["model_aabb"] = box;
		const Error err = StudioPropBuilder::write_prop(path, StudioPropBuilder::normalize(prop));
		if (err != OK) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), path, err));
			break;
		}
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->update_file(path);
		}
		last_path = path;
		written++;
	}
	if (done_callback.is_valid()) {
		done_callback.call(last_path, vformat(TTR("Split into %d props (%d skipped)."), written, skipped));
	}
}
