/**************************************************************************/
/*  studio_tiles_3d.cpp                                                   */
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

#include "studio_tiles_3d.h"

#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/plugins/studio_prop_builder.h" // slugify().
#include "editor/themes/editor_scale.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/scroll_container.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/resources/material.h"
#include "scene/scene_string_names.h"

static constexpr real_t FLOOR_TILE_LIFT = real_t(0.004); // Above the ground texture, which is above the floor.
static constexpr real_t GROUND_LIFT = real_t(0.001);

static double _tile_number(const Variant &p_value, double p_default) {
	return (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) ? double(p_value) : p_default;
}

static Vector2 _tile_pair(const Dictionary &p_dict, const String &p_key, const Vector2 &p_default) {
	const Variant value = p_dict.get(p_key, Variant());
	if (value.get_type() == Variant::ARRAY) {
		const Array array = value;
		if (array.size() >= 2) {
			return Vector2(_tile_number(array[0], p_default.x), _tile_number(array[1], p_default.y));
		}
	}
	return p_default;
}

static Array _tile_array(double p_a, double p_b) {
	Array array;
	array.push_back(p_a);
	array.push_back(p_b);
	return array;
}

static Rect2 _tile_region(const Dictionary &p_dict) {
	const Variant value = p_dict.get("uv_rect", Variant());
	if (value.get_type() == Variant::ARRAY) {
		const Array array = value;
		if (array.size() >= 4) {
			return Rect2(_tile_number(array[0], 0), _tile_number(array[1], 0), _tile_number(array[2], 0), _tile_number(array[3], 0));
		}
	}
	return Rect2();
}

Array StudioTiles::load_tilesets() {
	Array result;
	if (!FileAccess::exists(TILESETS_PATH)) {
		return result;
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(TILESETS_PATH)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return result;
	}
	const Variant list = Dictionary(json->get_data()).get("tilesets", Variant());
	if (list.get_type() != Variant::ARRAY) {
		return result;
	}
	const Array records = list;
	for (int i = 0; i < records.size(); i++) {
		if (records[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary record = Dictionary(records[i]).duplicate(true);
		if (String(record.get("id", "")).is_empty()) {
			continue;
		}
		if (!record.has("name")) {
			record["name"] = record["id"];
		}
		record["path"] = String(record.get("path", ""));
		record["tile_width"] = MAX(1, int(_tile_number(record.get("tile_width", Variant()), 48)));
		record["tile_height"] = MAX(1, int(_tile_number(record.get("tile_height", Variant()), 48)));
		record["margin"] = MAX(0, int(_tile_number(record.get("margin", Variant()), 0)));
		record["spacing"] = MAX(0, int(_tile_number(record.get("spacing", Variant()), 0)));
		result.push_back(record);
	}
	return result;
}

Error StudioTiles::save_tilesets(const Array &p_tilesets) {
	Dictionary data;
	if (FileAccess::exists(TILESETS_PATH)) {
		Ref<JSON> json;
		json.instantiate();
		if (json->parse(FileAccess::get_file_as_string(TILESETS_PATH)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
			return ERR_PARSE_ERROR;
		}
		data = json->get_data();
	}
	if (!data.has("schema_version")) {
		data["schema_version"] = 1;
	}
	data["tilesets"] = p_tilesets;
	const String dir = String(TILESETS_PATH).get_base_dir();
	if (!DirAccess::dir_exists_absolute(dir)) {
		DirAccess::make_dir_recursive_absolute(dir);
	}
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(TILESETS_PATH, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return err != OK ? err : ERR_CANT_CREATE;
	}
	if (!file->store_string(JSON::stringify(data, "\t", false) + "\n")) {
		return ERR_FILE_CANT_WRITE;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(TILESETS_PATH);
	}
	return OK;
}

Dictionary StudioTiles::default_floor_texture() {
	Dictionary floor;
	floor["enabled"] = false;
	floor["tileset_id"] = "";
	floor["texture_path"] = "";
	Array region;
	region.push_back(0);
	region.push_back(0);
	region.push_back(48);
	region.push_back(48);
	floor["uv_rect"] = region;
	floor["tile_size"] = _tile_array(1, 1);
	floor["extent"] = _tile_array(100, 100);
	return floor;
}

Vector2 StudioTiles::tile_metres(const Dictionary &p_object) {
	return _tile_pair(p_object, "size", Vector2(1, 1)).maxf(0.01);
}

AABB StudioTiles::local_bounds(const Dictionary &p_object) {
	const Vector2 size = tile_metres(p_object);
	if (String(p_object.get("orientation", "floor")) == "wall") {
		return AABB(Vector3(-size.x * 0.5, 0, -0.05), Vector3(size.x, size.y, 0.1));
	}
	return AABB(Vector3(-size.x * 0.5, -0.02, -size.y * 0.5), Vector3(size.x, 0.02, size.y));
}

Ref<Texture2D> StudioTiles::load_texture(const String &p_path) {
	if (p_path.is_empty()) {
		return Ref<Texture2D>();
	}
	if (ResourceLoader::exists(p_path, "Texture2D")) {
		return ResourceLoader::load(p_path, "Texture2D");
	}
	if (!FileAccess::exists(p_path)) {
		return Ref<Texture2D>();
	}
	const Ref<Image> image = Image::load_from_file(p_path);
	if (image.is_null() || image->is_empty()) {
		return Ref<Texture2D>();
	}
	return ImageTexture::create_from_image(image);
}

// p_corners: top left, top right, bottom right, bottom left, as seen from the quad's front.
static Ref<ImmediateMesh> _tile_quad(const Vector3 (&p_corners)[4], const Vector2 (&p_uvs)[4], const Vector3 &p_normal) {
	Ref<ImmediateMesh> mesh;
	mesh.instantiate();
	mesh->surface_begin(Mesh::PRIMITIVE_TRIANGLES);
	static constexpr int ORDER[] = { 0, 1, 2, 0, 2, 3 };
	for (const int i : ORDER) {
		mesh->surface_set_normal(p_normal);
		mesh->surface_set_uv(p_uvs[i]);
		mesh->surface_add_vertex(p_corners[i]);
	}
	mesh->surface_end();
	return mesh;
}

String StudioTiles::batch_key(const Dictionary &p_object) {
	const Vector2 size = tile_metres(p_object);
	const Rect2 region = _tile_region(p_object);
	return vformat("%s|%s|%s %s %s %s|%s %s", String(p_object.get("texture_path", "")), String(p_object.get("orientation", "floor")) == "wall" ? "wall" : "floor",
			region.position.x, region.position.y, region.size.x, region.size.y, size.x, size.y);
}

void StudioTiles::build_tile(const Dictionary &p_object, Ref<Mesh> &r_mesh, Ref<StandardMaterial3D> &r_material) {
	const Vector2 size = tile_metres(p_object);
	const bool wall = String(p_object.get("orientation", "floor")) == "wall";
	const Ref<Texture2D> texture = load_texture(String(p_object.get("texture_path", "")));
	Rect2 uv(0, 0, 1, 1);
	const Rect2 region = _tile_region(p_object);
	if (texture.is_valid() && region.has_area() && texture->get_width() > 0 && texture->get_height() > 0) {
		const Vector2 full(texture->get_width(), texture->get_height());
		uv = Rect2(region.position / full, region.size / full);
	}
	const Vector2 uvs[4] = { uv.position, uv.position + Vector2(uv.size.x, 0), uv.position + uv.size, uv.position + Vector2(0, uv.size.y) };
	const real_t x = size.x * 0.5;
	Ref<ImmediateMesh> mesh;
	if (wall) {
		const Vector3 corners[4] = { Vector3(-x, size.y, 0), Vector3(x, size.y, 0), Vector3(x, 0, 0), Vector3(-x, 0, 0) };
		mesh = _tile_quad(corners, uvs, Vector3(0, 0, 1));
	} else {
		const real_t z = size.y * 0.5;
		const Vector3 corners[4] = { Vector3(-x, FLOOR_TILE_LIFT, -z), Vector3(x, FLOOR_TILE_LIFT, -z), Vector3(x, FLOOR_TILE_LIFT, z), Vector3(-x, FLOOR_TILE_LIFT, z) };
		mesh = _tile_quad(corners, uvs, Vector3(0, 1, 0));
	}
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	if (texture.is_valid()) {
		mat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
		mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR);
	} else {
		mat->set_albedo(Color(1, 0, 1));
	}
	mat->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST);
	mat->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	r_mesh = mesh;
	r_material = mat;
}

MeshInstance3D *StudioTiles::make_tile(const Dictionary &p_object) {
	Ref<Mesh> mesh;
	Ref<StandardMaterial3D> mat;
	build_tile(p_object, mesh, mat);
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_name("Tile");
	instance->set_mesh(mesh);
	instance->set_material_override(mat);
	return instance;
}

MeshInstance3D *StudioTiles::make_ground(const Dictionary &p_floor_texture, real_t p_floor_height) {
	if (!p_floor_texture.get("enabled", false).booleanize()) {
		return nullptr;
	}
	const Ref<Texture2D> texture = load_texture(String(p_floor_texture.get("texture_path", "")));
	if (texture.is_null()) {
		return nullptr;
	}
	Ref<Image> image = texture->get_image();
	if (image.is_null() || image->is_empty()) {
		return nullptr;
	}
	image = image->duplicate();
	if (image->is_compressed() && image->decompress() != OK) {
		return nullptr;
	}
	// The picked region becomes a texture of its own, so it can repeat.
	Rect2i region = Rect2i(_tile_region(p_floor_texture)).intersection(Rect2i(Point2i(), image->get_size()));
	if (!region.has_area()) {
		region = Rect2i(Point2i(), image->get_size());
	}
	image = image->get_region(region);
	image->generate_mipmaps();

	const Vector2 tile = _tile_pair(p_floor_texture, "tile_size", Vector2(1, 1)).maxf(0.01);
	const Vector2 half = _tile_pair(p_floor_texture, "extent", Vector2(100, 100)).maxf(0.1) * 0.5;
	const real_t y = p_floor_height + GROUND_LIFT;
	const Vector3 corners[4] = { Vector3(-half.x, y, -half.y), Vector3(half.x, y, -half.y), Vector3(half.x, y, half.y), Vector3(-half.x, y, half.y) };
	Vector2 uvs[4];
	for (int i = 0; i < 4; i++) {
		uvs[i] = Vector2(corners[i].x, corners[i].z) / tile; // Tiles line up with the world's origin.
	}
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, ImageTexture::create_from_image(image));
	mat->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST_WITH_MIPMAPS);
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_name("Ground");
	instance->set_mesh(_tile_quad(corners, uvs, Vector3(0, 1, 0)));
	instance->set_material_override(mat);
	instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	return instance;
}

// ---------------------------------------------------------------------------------------------
// The palette.

Dictionary StudioTilePalette::_current() const {
	const int index = tileset_option->get_selected();
	return (index >= 0 && index < tilesets.size()) ? Dictionary(tilesets[index]) : Dictionary();
}

// Whole tiles across and down the atlas.
Vector2i StudioTilePalette::_grid_size() const {
	const Dictionary record = _current();
	if (record.is_empty() || texture.is_null()) {
		return Vector2i();
	}
	const int width = record["tile_width"];
	const int height = record["tile_height"];
	const int margin = record["margin"];
	const int spacing = record["spacing"];
	return Vector2i(MAX(0, (texture->get_width() - 2 * margin + spacing) / (width + spacing)), MAX(0, (texture->get_height() - 2 * margin + spacing) / (height + spacing)));
}

// The picked tiles as a rectangle of atlas pixels.
Rect2 StudioTilePalette::_region_pixels() const {
	const Dictionary record = _current();
	if (record.is_empty() || !picked.has_area()) {
		return Rect2();
	}
	const int width = record["tile_width"];
	const int height = record["tile_height"];
	const int margin = record["margin"];
	const int spacing = record["spacing"];
	return Rect2(margin + picked.position.x * (width + spacing), margin + picked.position.y * (height + spacing),
			picked.size.x * (width + spacing) - spacing, picked.size.y * (height + spacing) - spacing);
}

Vector2i StudioTilePalette::_tile_at(const Point2 &p_position) const {
	const Dictionary record = _current();
	const Vector2i grid = _grid_size();
	if (grid.x <= 0 || grid.y <= 0) {
		return Vector2i(-1, -1);
	}
	const Vector2 pixel = p_position / real_t(zoom_spin->get_value()) - Vector2(1, 1) * real_t(int(record["margin"]));
	const int step_x = int(record["tile_width"]) + int(record["spacing"]);
	const int step_y = int(record["tile_height"]) + int(record["spacing"]);
	return Vector2i(CLAMP(int(Math::floor(pixel.x / step_x)), 0, grid.x - 1), CLAMP(int(Math::floor(pixel.y / step_y)), 0, grid.y - 1));
}

void StudioTilePalette::_update_atlas_size() {
	atlas->set_custom_minimum_size(texture.is_valid() ? Size2(texture->get_width(), texture->get_height()) * real_t(zoom_spin->get_value()) : Size2());
	atlas->queue_redraw();
}

void StudioTilePalette::_tileset_selected(int p_index) {
	const Dictionary record = _current();
	texture = record.is_empty() ? Ref<Texture2D>() : StudioTiles::load_texture(String(record["path"]));
	picked = Rect2i();
	dragging = false;
	if (_grid_size().x > 0 && _grid_size().y > 0) {
		picked = Rect2i(0, 0, 1, 1);
	}
	_update_atlas_size();
}

void StudioTilePalette::_zoom_changed(double p_value) {
	_update_atlas_size();
}

void StudioTilePalette::_draw_atlas() {
	if (texture.is_null()) {
		return;
	}
	const real_t zoom = zoom_spin->get_value();
	atlas->set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
	atlas->draw_texture_rect(texture, Rect2(Point2(), Size2(texture->get_width(), texture->get_height()) * zoom), false);
	const Dictionary record = _current();
	const Vector2i grid = _grid_size();
	const int width = record.get("tile_width", 48);
	const int height = record.get("tile_height", 48);
	const int margin = record.get("margin", 0);
	const int spacing = record.get("spacing", 0);
	for (int y = 0; y < grid.y; y++) {
		for (int x = 0; x < grid.x; x++) {
			const Rect2 cell(Vector2(margin + x * (width + spacing), margin + y * (height + spacing)) * zoom, Vector2(width, height) * zoom);
			atlas->draw_rect(cell, Color(1, 1, 1, 0.2), false, 1.0);
		}
	}
	const Rect2 region = _region_pixels();
	if (region.has_area()) {
		const Rect2 on_screen(region.position * zoom, region.size * zoom);
		atlas->draw_rect(on_screen, Color(1.0, 0.85, 0.25, 0.25), true);
		atlas->draw_rect(on_screen, Color(1.0, 0.85, 0.25), false, 2.0);
	}
}

void StudioTilePalette::_atlas_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		const Vector2i at = _tile_at(button->get_position());
		dragging = button->is_pressed() && at.x >= 0;
		if (dragging) {
			drag_from = at;
			picked = Rect2i(at, Vector2i(1, 1));
			atlas->queue_redraw();
		}
		atlas->accept_event();
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && dragging) {
		const Vector2i at = _tile_at(motion->get_position());
		if (at.x >= 0) {
			const Vector2i low = drag_from.min(at);
			picked = Rect2i(low, drag_from.max(at) - low + Vector2i(1, 1));
			atlas->queue_redraw();
		}
		atlas->accept_event();
	}
}

void StudioTilePalette::_orientation_selected(int p_index) {
	facing_option->set_disabled(p_index != 1);
}

void StudioTilePalette::refresh() {
	const String previous = _current().get("id", "");
	tilesets = StudioTiles::load_tilesets();
	tileset_option->clear();
	int select = tilesets.is_empty() ? -1 : 0;
	for (int i = 0; i < tilesets.size(); i++) {
		const Dictionary record = tilesets[i];
		tileset_option->add_item(String(record["name"]));
		if (String(record["id"]) == previous) {
			select = i;
		}
	}
	const Rect2i kept = picked;
	if (select >= 0) {
		tileset_option->select(select);
	}
	_tileset_selected(select);
	if (!previous.is_empty() && String(_current().get("id", "")) == previous && kept.has_area()) {
		const Vector2i grid = _grid_size();
		if (kept.get_end().x <= grid.x && kept.get_end().y <= grid.y) {
			picked = kept;
			atlas->queue_redraw();
		}
	}
}

bool StudioTilePalette::has_region() const {
	return _region_pixels().has_area() && texture.is_valid();
}

bool StudioTilePalette::is_wall() const {
	return orientation_option->get_selected() == 1;
}

Dictionary StudioTilePalette::make_tile_fields() const {
	Dictionary fields;
	if (!has_region()) {
		return fields;
	}
	const Dictionary record = _current();
	const Rect2 region = _region_pixels();
	Array uv;
	uv.push_back(int(region.position.x));
	uv.push_back(int(region.position.y));
	uv.push_back(int(region.size.x));
	uv.push_back(int(region.size.y));
	const double metres = metres_spin->get_value();
	Array rotation;
	rotation.push_back(0.0);
	rotation.push_back(is_wall() ? double(facing_option->get_selected_id()) : 0.0);
	rotation.push_back(0.0);
	fields["name"] = vformat("%s %d,%d", String(record["name"]), picked.position.x, picked.position.y);
	fields["tileset_id"] = record["id"];
	fields["texture_path"] = record["path"];
	fields["uv_rect"] = uv;
	fields["size"] = _tile_array(picked.size.x * metres, picked.size.y * metres);
	fields["orientation"] = is_wall() ? "wall" : "floor";
	fields["has_collision"] = collision_check->is_pressed();
	fields["rotation_deg"] = rotation;
	return fields;
}

Dictionary StudioTilePalette::make_floor_texture() const {
	const Dictionary fields = make_tile_fields();
	if (fields.is_empty()) {
		return Dictionary();
	}
	Dictionary floor = StudioTiles::default_floor_texture();
	floor["enabled"] = true;
	floor["tileset_id"] = fields["tileset_id"];
	floor["texture_path"] = fields["texture_path"];
	floor["uv_rect"] = fields["uv_rect"];
	floor["tile_size"] = fields["size"];
	return floor;
}

void StudioTilePalette::_add_pressed() {
	image_dialog->set_current_dir(DirAccess::dir_exists_absolute(StudioTiles::TILESETS_DIR) ? String(StudioTiles::TILESETS_DIR) : String("res://"));
	image_dialog->popup_file_dialog();
}

void StudioTilePalette::_image_selected(const String &p_path) {
	add_path = p_path;
	add_name->set_text(p_path.get_file().get_basename().capitalize());
	add_dialog->popup_centered(Size2(360, 0) * EDSCALE);
	add_name->grab_focus();
}

void StudioTilePalette::_add_confirmed() {
	const String name = add_name->get_text().strip_edges();
	String base = StudioPropBuilder::slugify(name);
	if (base.is_empty()) {
		base = "tileset";
	}
	Array records = StudioTiles::load_tilesets();
	String id = base;
	for (int n = 2;; n++) {
		bool taken = false;
		for (int i = 0; i < records.size(); i++) {
			taken = taken || String(Dictionary(records[i])["id"]) == id;
		}
		if (!taken) {
			break;
		}
		id = vformat("%s_%d", base, n);
	}
	Dictionary record;
	record["id"] = id;
	record["name"] = name.is_empty() ? id : name;
	record["path"] = add_path;
	record["tile_width"] = int(add_width->get_value());
	record["tile_height"] = int(add_height->get_value());
	record["margin"] = int(add_margin->get_value());
	record["spacing"] = int(add_spacing->get_value());
	records.push_back(record);
	const Error err = StudioTiles::save_tilesets(records);
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), StudioTiles::TILESETS_PATH, err));
		return;
	}
	refresh();
	for (int i = 0; i < tilesets.size(); i++) {
		if (String(Dictionary(tilesets[i])["id"]) == id) {
			tileset_option->select(i);
			_tileset_selected(i);
		}
	}
}

StudioTilePalette::StudioTilePalette() {
	HBoxContainer *top = memnew(HBoxContainer);
	add_child(top);
	tileset_option = memnew(OptionButton);
	tileset_option->set_h_size_flags(SIZE_EXPAND_FILL);
	tileset_option->set_clip_text(true);
	tileset_option->set_tooltip_text(TTRC("The tilesets in res://data/tilesets.json."));
	tileset_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioTilePalette::_tileset_selected));
	top->add_child(tileset_option);
	Button *add_button = memnew(Button);
	add_button->set_text(TTRC("Add Tileset..."));
	add_button->set_tooltip_text(TTRC("Register an image (usually in res://tilesets) as a tileset."));
	add_button->connect(SceneStringName(pressed), callable_mp(this, &StudioTilePalette::_add_pressed));
	top->add_child(add_button);

	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_custom_minimum_size(Size2(0, 200) * EDSCALE);
	add_child(scroll);
	atlas = memnew(Control);
	atlas->set_tooltip_text(TTRC("Click a tile, or drag across several."));
	atlas->connect("draw", callable_mp(this, &StudioTilePalette::_draw_atlas));
	atlas->connect(SceneStringName(gui_input), callable_mp(this, &StudioTilePalette::_atlas_input));
	scroll->add_child(atlas);

	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	add_child(grid);
	auto row = [&](const String &p_text, Control *p_control) {
		Label *label = memnew(Label);
		label->set_text(p_text);
		grid->add_child(label);
		p_control->set_h_size_flags(SIZE_EXPAND_FILL);
		grid->add_child(p_control);
	};
	zoom_spin = memnew(StudioDragNumber);
	zoom_spin->set_min(0.25);
	zoom_spin->set_max(8);
	zoom_spin->set_step(0.25);
	zoom_spin->set_default_value(1.0);
	zoom_spin->set_value_no_signal(1);
	zoom_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioTilePalette::_zoom_changed));
	row(TTR("Palette Zoom"), zoom_spin);
	orientation_option = memnew(OptionButton);
	orientation_option->add_item(TTR("Floor (flat)"));
	orientation_option->add_item(TTR("Wall (upright)"));
	orientation_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioTilePalette::_orientation_selected));
	row(TTR("Stamp As"), orientation_option);
	facing_option = memnew(OptionButton);
	facing_option->add_item(TTR("Front (+Z)"), 0);
	facing_option->add_item(TTR("Right (+X)"), 90);
	facing_option->add_item(TTR("Back (-Z)"), 180);
	facing_option->add_item(TTR("Left (-X)"), 270);
	facing_option->set_disabled(true);
	row(TTR("Wall Faces"), facing_option);
	metres_spin = memnew(StudioDragNumber);
	metres_spin->set_min(0.05);
	metres_spin->set_max(100);
	metres_spin->set_step(0.05);
	metres_spin->set_default_value(1.0);
	metres_spin->set_value_no_signal(1);
	row(TTR("Metres per Tile"), metres_spin);
	collision_check = memnew(CheckBox);
	row(TTR("Collision"), collision_check);

	image_dialog = memnew(EditorFileDialog);
	image_dialog->set_title(TTRC("Choose a Tileset Image"));
	image_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	image_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	image_dialog->add_filter("*.png, *.jpg, *.jpeg, *.webp, *.svg", TTRC("Images"));
	image_dialog->connect("file_selected", callable_mp(this, &StudioTilePalette::_image_selected));
	add_child(image_dialog);

	add_dialog = memnew(ConfirmationDialog);
	add_dialog->set_title(TTRC("Add Tileset"));
	add_dialog->set_ok_button_text(TTRC("Add"));
	GridContainer *fields = memnew(GridContainer);
	fields->set_columns(2);
	add_dialog->add_child(fields);
	auto field = [&](const String &p_text, Control *p_control) {
		Label *label = memnew(Label);
		label->set_text(p_text);
		fields->add_child(label);
		p_control->set_h_size_flags(SIZE_EXPAND_FILL);
		fields->add_child(p_control);
	};
	auto pixels = [&](int p_min, int p_value) {
		StudioDragNumber *spin = memnew(StudioDragNumber);
		spin->set_min(p_min);
		spin->set_max(4096);
		spin->set_step(1);
		spin->set_value_no_signal(p_value);
		spin->set_default_value(p_value);
		spin->set_suffix("px");
		return spin;
	};
	add_name = memnew(LineEdit);
	field(TTR("Name"), add_name);
	add_width = pixels(1, 48);
	field(TTR("Tile Width"), add_width);
	add_height = pixels(1, 48);
	field(TTR("Tile Height"), add_height);
	add_margin = pixels(0, 0);
	field(TTR("Margin"), add_margin);
	add_spacing = pixels(0, 0);
	field(TTR("Spacing"), add_spacing);
	add_dialog->register_text_enter(add_name);
	add_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioTilePalette::_add_confirmed));
	add_child(add_dialog);
}
