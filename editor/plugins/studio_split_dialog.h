#pragma once

#include "core/math/aabb.h"
#include "core/math/transform_3d.h"
#include "scene/gui/dialogs.h"

class CheckBox;
class Label;
class LineEdit;
class MeshInstance3D;
class Node;
class Node3D;
class OptionButton;
class SpinBox;
class StudioPropViewport;
class Tree;
class TreeItem;

// Split GLB into Props (STUDIO_SPEC.md, "Split GLB into Props"). The .glb is a warehouse that is never
// changed; res://props only gets the pieces the user ticks. Repeated pieces collapse into one group, filters
// hide clutter, a 3D preview shows one piece (or the whole pack, where a click ticks a mesh), and a large
// save asks first. Every written prop is tagged "pack:<model file name>".
class StudioSplitDialog : public ConfirmationDialog {
	GDCLASS(StudioSplitDialog, ConfirmationDialog);

	struct Piece {
		String node_path;
		String name; // The node's name.
		String id;
		String display_name;
		String family; // The name without its trailing number.
		String shape_key; // Vertex count and rounded size.
		uint64_t mesh_id = 0; // The Mesh resource, when the piece is a single mesh.
		Transform3D within; // In the model's space.
		AABB bounds; // As the prop will measure it: rotation and scale kept, origin reset.
		AABB world_bounds;
		int group = 0;
		bool keep = false;
	};

	struct PickMesh {
		MeshInstance3D *node = nullptr;
		Transform3D xform;
		int piece = -1;
	};

	Vector<Piece> pieces;
	Vector<PickMesh> pick_meshes;
	String model_path;
	Node *source = nullptr; // The model, instantiated once and never put in the tree.
	Callable done_callback; // (last_path, status).

	OptionButton *nodes_option = nullptr;
	OptionButton *group_option = nullptr;
	LineEdit *prefix_edit = nullptr;
	LineEdit *search_edit = nullptr;
	LineEdit *exclude_edit = nullptr;
	SpinBox *min_size_spin = nullptr;
	Tree *tree = nullptr;
	Label *notice = nullptr;
	OptionButton *pivot_option = nullptr;
	CheckBox *collision_check = nullptr;
	CheckBox *overwrite_check = nullptr;
	CheckBox *whole_pack_check = nullptr;
	StudioPropViewport *preview = nullptr;
	MeshInstance3D *highlight = nullptr;
	ConfirmationDialog *cap_dialog = nullptr;
	Point2 click_from;
	int shown_piece = -1;

	void _free_source();
	void _scan();
	void _assign_ids();
	void _assign_groups();
	void _fill_tree();
	void _update_notice();
	bool _excluded(const Piece &p_piece) const; // By size or keyword: never saved.
	bool _matches_search(const Piece &p_piece) const;
	Vector<int> _checked() const;
	Vector<int> _one_per_group(const Vector<int> &p_pieces) const;
	void _set_visible_checked(bool p_checked);
	void _pick_sample();
	void _pick_all_samples();
	void _item_edited();
	void _item_selected();
	void _show_piece(int p_piece);
	void _show_whole_pack(bool p_frame);
	void _whole_pack_toggled(bool p_pressed);
	void _set_highlight(int p_piece);
	void _preview_input(const Ref<InputEvent> &p_event);
	TreeItem *_find_row(int p_piece) const;
	void _confirmed();
	void _cap_save_samples();
	void _cap_action(const StringName &p_action);
	void _write(const Vector<int> &p_pieces);

protected:
	void _notification(int p_what);

public:
	void set_done_callback(const Callable &p_callback) { done_callback = p_callback; }
	void open(const String &p_model_path);

	StudioSplitDialog();
	~StudioSplitDialog();
};
