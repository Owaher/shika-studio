/**************************************************************************/
/*  studio_tiles_3d.h                                                     */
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

#include "core/math/aabb.h"
#include "core/math/rect2i.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "scene/gui/box_container.h"
#include "scene/resources/texture.h"

class Button;
class CheckBox;
class ConfirmationDialog;
class Control;
class EditorFileDialog;
class InputEvent;
class LineEdit;
class Mesh;
class MeshInstance3D;
class OptionButton;
class StudioDragNumber;
class StandardMaterial3D;

// 3D tiles (see STUDIO_SPEC.md, "3D tilesets"). res://data/tilesets.json:
// {"schema_version": 1, "tilesets": [{id, name, path, tile_width, tile_height, margin, spacing}]}.
// A "tile_3d" object carries its own texture_path and uv_rect (pixels), so it draws without the registry.
// runtime/core/scene3d_builder.gd builds the same quads.
namespace StudioTiles {

static constexpr const char *TILESETS_PATH = "res://data/tilesets.json";
static constexpr const char *TILESETS_DIR = "res://tilesets";

// The registry's records with every key present (empty when there is no file).
Array load_tilesets();
// Writes the registry. Refuses (ERR_PARSE_ERROR) to overwrite a file that can't be read.
Error save_tilesets(const Array &p_tilesets);

Dictionary default_floor_texture();

// The imported texture at p_path, else the image file read directly (res:// or filesystem). Null when
// there is neither.
Ref<Texture2D> load_texture(const String &p_path);

// A tile object's [width, height] in metres.
Vector2 tile_metres(const Dictionary &p_object);
// A tile's box before its transform: a floor tile is flat and centred, a wall tile stands on its bottom
// centre facing +Z.
AABB local_bounds(const Dictionary &p_object);
// The textured quad of a tile object, filtered Nearest (magenta when its texture is missing).
MeshInstance3D *make_tile(const Dictionary &p_object);
// make_tile()'s mesh and material, for sharing one pair across a batch of identical tiles.
void build_tile(const Dictionary &p_object, Ref<Mesh> &r_mesh, Ref<StandardMaterial3D> &r_material);
// Tiles with the same key draw the same quad (texture, region, size and orientation), so they can share
// one MultiMesh. Placement is not part of the key.
String batch_key(const Dictionary &p_object);
// The repeating ground of a scene's "floor_texture", or nullptr when it is off or its texture is missing.
MeshInstance3D *make_ground(const Dictionary &p_floor_texture, real_t p_floor_height);

} // namespace StudioTiles

// The 3D editor's Tileset Palette: pick a tileset and drag a region of its atlas, then say how the tile
// stamps (floor or wall, size, collision).
class StudioTilePalette : public VBoxContainer {
	GDCLASS(StudioTilePalette, VBoxContainer);

	Array tilesets;
	Ref<Texture2D> texture;
	Rect2i picked; // In tiles; empty (size zero) until a region is picked.
	Vector2i drag_from;
	bool dragging = false;

	OptionButton *tileset_option = nullptr;
	Control *atlas = nullptr;
	StudioDragNumber *zoom_spin = nullptr;
	OptionButton *orientation_option = nullptr;
	OptionButton *facing_option = nullptr;
	StudioDragNumber *metres_spin = nullptr;
	CheckBox *collision_check = nullptr;

	EditorFileDialog *image_dialog = nullptr;
	ConfirmationDialog *add_dialog = nullptr;
	LineEdit *add_name = nullptr;
	StudioDragNumber *add_width = nullptr;
	StudioDragNumber *add_height = nullptr;
	StudioDragNumber *add_margin = nullptr;
	StudioDragNumber *add_spacing = nullptr;
	String add_path;

	Dictionary _current() const;
	Vector2i _grid_size() const;
	Rect2 _region_pixels() const;
	Vector2i _tile_at(const Point2 &p_position) const;
	void _tileset_selected(int p_index);
	void _zoom_changed(double p_value);
	void _update_atlas_size();
	void _draw_atlas();
	void _atlas_input(const Ref<InputEvent> &p_event);
	void _orientation_selected(int p_index);
	void _add_pressed();
	void _image_selected(const String &p_path);
	void _add_confirmed();

public:
	void refresh();
	bool has_region() const;
	bool is_wall() const;
	// The fields of a new tile_3d object from the picked region (empty when nothing is picked).
	Dictionary make_tile_fields() const;
	// A "floor_texture" that repeats the picked region (empty when nothing is picked).
	Dictionary make_floor_texture() const;

	StudioTilePalette();
};
