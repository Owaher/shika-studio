/**************************************************************************/
/*  studio_kimya_puppet.h                                                 */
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

#pragma once

#include "core/math/rect2.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "scene/gui/control.h"
#include "scene/gui/dialogs.h"
#include "scene/resources/texture.h"

class Button;
class ItemList;
class Label;
class LineEdit;
class Node3D;
class OptionButton;
class StudioDragNumber;

// Kimya puppets (see KIMYA_SPEC.md, "Puppets"): res://puppets/<puppet_id>/<part>.png, every part exported at the
// full canvas size, and res://puppets/<puppet_id>/puppet.json with the rig. Coordinates are canvas pixels
// (x right, y down); a part's crop is its PNG's non-transparent rect, so nothing is rewritten on import.
namespace StudioKimyaPuppet {

inline constexpr const char *PUPPETS_DIR = "res://puppets";
inline constexpr int SCHEMA_VERSION = 1;
// The per-part channels a Puppet graph node keys, as "part.<name>.<channel>" parameters.
inline constexpr const char *CHANNELS[] = { "rot_deg", "offset", "scale", "visible", "swap_texture" };

String folder_for(const String &p_id);
String rig_path(const String &p_id);
PackedStringArray list_puppets(); // Every folder in res://puppets, sorted.
Dictionary default_rig(const String &p_id);
Dictionary default_part(const String &p_name, const String &p_texture, const Rect2i &p_crop);
// Every key present; parts without a texture dropped; a parent that is missing (or would loop) cleared.
Dictionary normalize(const Dictionary &p_rig);
// The rig, or default_rig() with r_error set when puppet.json is missing or unreadable.
Dictionary read_rig(const String &p_id, String &r_error);
String write_rig(const String &p_id, const Dictionary &p_rig); // An error message, or "".
// Adds every PNG in the puppet's folder that isn't a part or a swap yet (cropped to its used rect, pivot at
// the crop's centre) and refreshes the crops of the rest. Returns a one-line report.
String import_parts(Dictionary &r_rig, const String &p_id);
// The PNG's non-transparent rect in canvas pixels (empty when the image can't be read).
Rect2i used_rect(const String &p_path, Size2i &r_canvas);
Ref<Texture2D> load_part_texture(const String &p_path);
int find_part(const Dictionary &p_rig, const String &p_name); // -1 when none.

// Graph parameters: adds "part.<name>.<channel>" for every part (existing values are kept).
void sync_params(Dictionary &r_params, const Dictionary &p_rig);
Variant channel_default(const String &p_channel);

// A Node3D "Puppet" whose part nodes nest by parent_part, each with a "Sprite" child; nullptr with r_problem
// when the rig can't be read. Rotating or scaling a part turns its children about its pivot.
Node3D *build(const String &p_id, String &r_problem);
// Poses the built puppet (under p_holder) for p_time: the rig's defaults combined with the node's part keys.
void apply(Node3D *p_holder, const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps);

} // namespace StudioKimyaPuppet

// The canvas preview of the Rig Editor: every part at its crop, pivots as crosses (drag to move the selected one).
class StudioKimyaRigPreview : public Control {
	GDCLASS(StudioKimyaRigPreview, Control);

	Dictionary rig;
	int selected = -1;
	bool dragging = false;
	Callable select_callback; // (index)
	Callable pivot_callback; // (index, Vector2 canvas pixels)
	HashMap<String, Ref<Texture2D>> textures;

	Transform2D _canvas_to_view() const;

protected:
	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	void set_rig(const Dictionary &p_rig, int p_selected);
	void set_callbacks(const Callable &p_select, const Callable &p_pivot);
	void clear_textures() { textures.clear(); }
	StudioKimyaRigPreview();
};

// Puppet Rig Editor: pick or make a puppet, import its folder of PNGs, order the parts, set each part's parent,
// pivot, offset, depth, default pose and swap textures, and save puppet.json.
class StudioKimyaRigEditor : public ConfirmationDialog {
	GDCLASS(StudioKimyaRigEditor, ConfirmationDialog);

	String puppet_id;
	Dictionary rig;
	int selected = -1;
	bool dirty = false;
	Callable saved_callback; // (puppet_id)

	OptionButton *puppet_option = nullptr;
	LineEdit *new_id_edit = nullptr;
	Label *status_label = nullptr;
	ItemList *part_list = nullptr;
	OptionButton *parent_option = nullptr;
	StudioDragNumber *pivot_spins[2] = {};
	StudioDragNumber *offset_spins[2] = {};
	StudioDragNumber *scale_spins[2] = {};
	StudioDragNumber *z_spin = nullptr;
	StudioDragNumber *rot_spin = nullptr;
	StudioDragNumber *pixel_size_spin = nullptr;
	StudioDragNumber *origin_spins[2] = {};
	Label *swaps_label = nullptr;
	OptionButton *swap_target_option = nullptr;
	StudioKimyaRigPreview *preview = nullptr;

	void _refresh_puppets();
	void _puppet_selected(int p_index);
	void _load(const String &p_id);
	void _create_pressed();
	void _import_pressed();
	void _refresh_parts();
	void _refresh_fields();
	void _part_selected(int p_index);
	void _move_part(int p_direction);
	void _remove_part();
	void _parent_selected(int p_index);
	void _field_changed(double p_value);
	void _pivot_dragged(int p_index, const Vector2 &p_pivot);
	void _make_swap();
	void _clear_swaps();
	void _save();
	void _mark_dirty();
	Dictionary _part() const;

public:
	void set_saved_callback(const Callable &p_callback) { saved_callback = p_callback; }
	void open(const String &p_puppet_id);
	StudioKimyaRigEditor();
};
