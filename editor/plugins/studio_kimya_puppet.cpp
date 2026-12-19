/**************************************************************************/
/*  studio_kimya_puppet.cpp                                               */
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

#include "studio_kimya_puppet.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/input/input_event.h"
#include "core/io/image.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/templates/hash_set.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/plugins/studio_kimya_graph.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/node_3d.h"
#include "scene/3d/sprite_3d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/split_container.h"
#include "scene/resources/image_texture.h"

static constexpr double PART_Z_STEP = 0.002; // Metres between parts in list order, so they never z-fight.

static bool _is_number(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

static Array _pair(double p_x, double p_y) {
	Array array;
	array.push_back(p_x);
	array.push_back(p_y);
	return array;
}

static Vector2 _vec2(const Variant &p_value, const Vector2 &p_default) {
	if (p_value.get_type() != Variant::ARRAY) {
		return p_default;
	}
	const Array array = p_value;
	return (array.size() >= 2 && _is_number(array[0]) && _is_number(array[1])) ? Vector2(array[0], array[1]) : p_default;
}

static double _number(const Variant &p_value, double p_default) {
	return _is_number(p_value) ? double(p_value) : p_default;
}

static Array _rect_array(const Rect2i &p_rect) {
	Array array;
	array.push_back(p_rect.position.x);
	array.push_back(p_rect.position.y);
	array.push_back(p_rect.size.x);
	array.push_back(p_rect.size.y);
	return array;
}

static Rect2i _rect(const Variant &p_value) {
	if (p_value.get_type() != Variant::ARRAY || Array(p_value).size() < 4) {
		return Rect2i();
	}
	const Array a = p_value;
	return Rect2i(int(_number(a[0], 0)), int(_number(a[1], 0)), int(_number(a[2], 0)), int(_number(a[3], 0)));
}

String StudioKimyaPuppet::folder_for(const String &p_id) {
	return String(PUPPETS_DIR).path_join(p_id);
}

String StudioKimyaPuppet::rig_path(const String &p_id) {
	return folder_for(p_id).path_join("puppet.json");
}

PackedStringArray StudioKimyaPuppet::list_puppets() {
	PackedStringArray ids;
	if (DirAccess::dir_exists_absolute(PUPPETS_DIR)) {
		ids = DirAccess::get_directories_at(PUPPETS_DIR);
		ids.sort();
	}
	return ids;
}

Dictionary StudioKimyaPuppet::default_rig(const String &p_id) {
	Dictionary rig;
	rig["schema_version"] = SCHEMA_VERSION;
	rig["id"] = p_id;
	rig["name"] = p_id.capitalize();
	rig["canvas"] = _pair(0, 0); // Set from the PNGs on import.
	rig["origin"] = _pair(0, 0); // The feet point in canvas pixels: the node's origin.
	rig["pixel_size"] = 0.01; // Metres per canvas pixel.
	rig["parts"] = Array();
	return rig;
}

Dictionary StudioKimyaPuppet::default_part(const String &p_name, const String &p_texture, const Rect2i &p_crop) {
	Dictionary part;
	part["name"] = p_name;
	part["texture"] = p_texture; // A file in the puppet's folder.
	part["crop"] = _rect_array(p_crop); // Its non-transparent rect, canvas pixels.
	part["parent_part"] = "";
	const Vector2 center = Vector2(p_crop.position) + Vector2(p_crop.size) * 0.5;
	part["pivot"] = _pair(Math::round(center.x), Math::round(center.y)); // Canvas pixels.
	part["offset"] = _pair(0, 0); // Canvas pixels, added to its place.
	part["z_offset"] = 0.0; // Metres toward the camera, on top of the list order.
	part["default_rot_deg"] = 0.0; // Counter-clockwise.
	part["default_scale"] = _pair(1, 1);
	part["swaps"] = Array(); // [{texture, crop}]: what swap_texture 1, 2, ... shows.
	return part;
}

int StudioKimyaPuppet::find_part(const Dictionary &p_rig, const String &p_name) {
	const Array parts = p_rig.get("parts", Array());
	for (int i = 0; i < parts.size(); i++) {
		if (String(Dictionary(parts[i]).get("name", String())) == p_name) {
			return i;
		}
	}
	return -1;
}

Dictionary StudioKimyaPuppet::normalize(const Dictionary &p_rig) {
	Dictionary rig = default_rig(p_rig.get("id", String()));
	const Array keys = p_rig.keys();
	for (int i = 0; i < keys.size(); i++) {
		rig[keys[i]] = p_rig[keys[i]];
	}
	rig = rig.duplicate(true);
	rig["schema_version"] = SCHEMA_VERSION;
	const Vector2 canvas = _vec2(rig["canvas"], Vector2()).maxf(0);
	rig["canvas"] = _pair(canvas.x, canvas.y);
	const Vector2 origin = _vec2(rig["origin"], Vector2(canvas.x * 0.5, canvas.y));
	rig["origin"] = _pair(origin.x, origin.y);
	rig["pixel_size"] = CLAMP(_number(rig["pixel_size"], 0.01), 0.0001, 1.0);

	Array parts;
	HashSet<String> names;
	const Variant list = rig["parts"];
	const Array source = list.get_type() == Variant::ARRAY ? Array(list) : Array();
	for (int i = 0; i < source.size(); i++) {
		if (source[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary from = source[i];
		const String texture = from.get("texture", String());
		if (texture.is_empty()) {
			continue;
		}
		String name = from.get("name", texture.get_basename());
		for (int n = 2; names.has(name) || name.is_empty(); n++) {
			name = String(from.get("name", "part")) + "_" + itos(n);
		}
		names.insert(name);
		Dictionary part = default_part(name, texture, _rect(from.get("crop", Variant())));
		const Array part_keys = from.keys();
		for (int k = 0; k < part_keys.size(); k++) {
			if (String(part_keys[k]) != "name") {
				part[part_keys[k]] = from[part_keys[k]];
			}
		}
		part["name"] = name;
		part["pivot"] = _pair(_vec2(part["pivot"], Vector2()).x, _vec2(part["pivot"], Vector2()).y);
		part["offset"] = _pair(_vec2(part["offset"], Vector2()).x, _vec2(part["offset"], Vector2()).y);
		part["default_scale"] = _pair(_vec2(part["default_scale"], Vector2(1, 1)).x, _vec2(part["default_scale"], Vector2(1, 1)).y);
		part["z_offset"] = _number(part["z_offset"], 0.0);
		part["default_rot_deg"] = _number(part["default_rot_deg"], 0.0);
		Array swaps;
		if (part["swaps"].get_type() == Variant::ARRAY) {
			const Array swap_list = part["swaps"];
			for (int s = 0; s < swap_list.size(); s++) {
				if (swap_list[s].get_type() == Variant::DICTIONARY && !String(Dictionary(swap_list[s]).get("texture", "")).is_empty()) {
					swaps.push_back(swap_list[s]);
				}
			}
		}
		part["swaps"] = swaps;
		parts.push_back(part);
	}
	// Parents must exist and never loop back.
	for (int i = 0; i < parts.size(); i++) {
		Dictionary part = parts[i];
		const String parent = part.get("parent_part", String());
		if (parent.is_empty()) {
			continue;
		}
		bool ok = names.has(parent) && parent != String(part["name"]);
		String walk = parent;
		for (int depth = 0; ok && !walk.is_empty() && depth <= parts.size(); depth++) {
			int index = -1;
			for (int j = 0; j < parts.size(); j++) {
				if (String(Dictionary(parts[j])["name"]) == walk) {
					index = j;
				}
			}
			if (index < 0) {
				break;
			}
			walk = Dictionary(parts[index]).get("parent_part", String());
			ok = walk != String(part["name"]) && depth < parts.size();
		}
		if (!ok) {
			part["parent_part"] = "";
		}
	}
	rig["parts"] = parts;
	return rig;
}

Dictionary StudioKimyaPuppet::read_rig(const String &p_id, String &r_error) {
	r_error = String();
	const String path = rig_path(p_id);
	if (p_id.is_empty()) {
		r_error = TTR("No puppet chosen.");
		return default_rig(p_id);
	}
	if (!FileAccess::exists(path)) {
		r_error = vformat(TTR("%s doesn't exist yet (open the Rig Editor and import the parts)."), path);
		return default_rig(p_id);
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		r_error = vformat(TTR("%s can't be read (line %d: %s)."), path, json->get_error_line(), json->get_error_message());
		return default_rig(p_id);
	}
	Dictionary rig = normalize(json->get_data());
	rig["id"] = p_id;
	return rig;
}

String StudioKimyaPuppet::write_rig(const String &p_id, const Dictionary &p_rig) {
	const Error dir_err = DirAccess::make_dir_recursive_absolute(folder_for(p_id));
	if (dir_err != OK && dir_err != ERR_ALREADY_EXISTS) {
		return vformat(TTR("Couldn't create the folder %s (error %d)."), folder_for(p_id), dir_err);
	}
	const String path = rig_path(p_id);
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return vformat(TTR("Couldn't write %s (error %d)."), path, err != OK ? err : ERR_CANT_CREATE);
	}
	if (!file->store_string(JSON::stringify(normalize(p_rig), "\t", false) + "\n")) {
		return vformat(TTR("Couldn't write %s (error %d)."), path, ERR_FILE_CANT_WRITE);
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
	return String();
}

Rect2i StudioKimyaPuppet::used_rect(const String &p_path, Size2i &r_canvas) {
	Ref<Image> image;
	image.instantiate();
	if (image->load(ProjectSettings::get_singleton()->globalize_path(p_path)) != OK || image->is_empty()) {
		r_canvas = Size2i();
		return Rect2i();
	}
	r_canvas = image->get_size();
	const Rect2i rect = image->get_used_rect();
	return rect.size.x > 0 && rect.size.y > 0 ? rect : Rect2i(0, 0, 1, 1); // A fully transparent part keeps one pixel.
}

Ref<Texture2D> StudioKimyaPuppet::load_part_texture(const String &p_path) {
	if (ResourceLoader::exists(p_path, "Texture2D")) {
		return ResourceLoader::load(p_path, "Texture2D");
	}
	// Not imported yet (just copied in): read the PNG itself.
	Ref<Image> image;
	image.instantiate();
	if (image->load(ProjectSettings::get_singleton()->globalize_path(p_path)) != OK) {
		return Ref<Texture2D>();
	}
	return ImageTexture::create_from_image(image);
}

String StudioKimyaPuppet::import_parts(Dictionary &r_rig, const String &p_id) {
	const String folder = folder_for(p_id);
	if (!DirAccess::dir_exists_absolute(folder)) {
		return vformat(TTR("%s doesn't exist. Put the part PNGs there first."), folder);
	}
	PackedStringArray files = DirAccess::get_files_at(folder);
	files.sort();
	Array parts = r_rig.get("parts", Array());
	const bool first_import = parts.is_empty();
	int added = 0;
	int refreshed = 0;
	Size2i canvas;
	for (const String &file : files) {
		if (file.get_extension().to_lower() != "png") {
			continue;
		}
		Size2i size;
		const Rect2i crop = used_rect(folder.path_join(file), size);
		if (size == Size2i()) {
			continue;
		}
		canvas = canvas == Size2i() ? size : canvas;
		bool known = false;
		for (int i = 0; i < parts.size() && !known; i++) {
			Dictionary part = parts[i];
			if (String(part.get("texture", "")) == file) {
				part["crop"] = _rect_array(crop); // The pivot stays where it was on the canvas.
				known = true;
			}
			const Array swaps = part.get("swaps", Array());
			for (int s = 0; s < swaps.size() && !known; s++) {
				Dictionary swap = swaps[s];
				if (String(swap.get("texture", "")) == file) {
					swap["crop"] = _rect_array(crop);
					known = true;
				}
			}
		}
		if (known) {
			refreshed++;
			continue;
		}
		String name = StudioPropBuilder::slugify(file.get_basename());
		for (int n = 2; find_part(r_rig, name) >= 0; n++) {
			name = StudioPropBuilder::slugify(file.get_basename()) + "_" + itos(n);
		}
		parts.push_back(default_part(name.is_empty() ? String("part") : name, file, crop));
		r_rig["parts"] = parts;
		added++;
	}
	r_rig["parts"] = parts;
	if (canvas != Size2i()) {
		r_rig["canvas"] = _pair(canvas.x, canvas.y);
		if (first_import) {
			r_rig["origin"] = _pair(canvas.x / 2, canvas.y); // Bottom centre.
		}
	}
	return vformat(TTR("Added %d part(s), refreshed %d crop(s) from %s."), added, refreshed, folder);
}

Variant StudioKimyaPuppet::channel_default(const String &p_channel) {
	if (p_channel == "offset") {
		return _pair(0, 0);
	} else if (p_channel == "scale") {
		return _pair(1, 1);
	} else if (p_channel == "visible") {
		return 1; // A number so it can be keyed (stepped): 0 hides the part.
	}
	return p_channel == "swap_texture" ? Variant(0) : Variant(0.0);
}

void StudioKimyaPuppet::sync_params(Dictionary &r_params, const Dictionary &p_rig) {
	const Array parts = p_rig.get("parts", Array());
	for (int i = 0; i < parts.size(); i++) {
		const String name = Dictionary(parts[i]).get("name", String());
		for (const char *channel : CHANNELS) {
			const String key = "part." + name + "." + channel;
			if (!r_params.has(key)) {
				r_params[key] = channel_default(channel);
			}
		}
	}
}

Node3D *StudioKimyaPuppet::build(const String &p_id, String &r_problem) {
	String error;
	const Dictionary rig = read_rig(p_id, error);
	if (!error.is_empty()) {
		r_problem = error;
		return nullptr;
	}
	const Array parts = rig["parts"];
	if (parts.is_empty()) {
		r_problem = vformat(TTR("Puppet %s has no parts yet."), p_id);
	}
	Node3D *root = memnew(Node3D);
	root->set_name("Puppet");
	root->set_meta("kimya_rig", rig);
	HashMap<String, Node3D *> made;
	for (int i = 0; i < parts.size(); i++) {
		const String name = Dictionary(parts[i])["name"];
		Node3D *part = memnew(Node3D);
		part->set_name(name.validate_node_name());
		Sprite3D *sprite = memnew(Sprite3D);
		sprite->set_name("Sprite");
		StudioScene3D::configure_sprite(sprite, false);
		sprite->set_draw_flag(SpriteBase3D::FLAG_SHADED, true);
		sprite->set_centered(true);
		part->add_child(sprite);
		made[name] = part;
	}
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary part = parts[i];
		const String parent = part.get("parent_part", String());
		(made.has(parent) ? made[parent] : root)->add_child(made[String(part["name"])]);
	}
	return root;
}

static Node3D *_find_part_node(Node *p_root, const String &p_name) {
	return Object::cast_to<Node3D>(p_root->find_child(p_name.validate_node_name(), true, false));
}

void StudioKimyaPuppet::apply(Node3D *p_holder, const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps) {
	Node3D *root = Object::cast_to<Node3D>(p_holder->get_node_or_null(NodePath("Puppet")));
	if (!root || !root->has_meta("kimya_rig")) {
		return;
	}
	const Dictionary rig = root->get_meta("kimya_rig");
	const String folder = folder_for(rig.get("id", String()));
	const double pixel = rig.get("pixel_size", 0.01);
	const Vector2 origin = _vec2(rig["origin"], Vector2());
	Dictionary textures = root->get_meta("kimya_textures", Dictionary()); // Path -> texture, for PNGs read directly.
	const Array parts = rig["parts"];
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary part = parts[i];
		const String name = part["name"];
		Node3D *node = _find_part_node(root, name);
		Sprite3D *sprite = node ? Object::cast_to<Sprite3D>(node->get_node_or_null(NodePath("Sprite"))) : nullptr;
		if (!sprite) {
			continue;
		}
		const String prefix = "part." + name + ".";
		const auto channel = [&](const char *p_channel) { return StudioKimyaGraph::evaluate(p_shot, p_node, prefix + p_channel, p_time, p_fps); };
		const String parent_name = part.get("parent_part", String());
		const int parent_index = find_part(rig, parent_name);
		const Vector2 pivot = _vec2(part["pivot"], Vector2());
		const Vector2 parent_pivot = parent_index >= 0 ? _vec2(Dictionary(parts[parent_index])["pivot"], Vector2()) : origin;
		const Vector2 offset = _vec2(part["offset"], Vector2()) + _vec2(channel("offset"), Vector2());
		const double rotation = double(part["default_rot_deg"]) + _number(channel("rot_deg"), 0.0);
		const Vector2 scale = _vec2(part["default_scale"], Vector2(1, 1)) * _vec2(channel("scale"), Vector2(1, 1));
		const double parent_z = parent_index >= 0 ? double(Dictionary(parts[parent_index])["z_offset"]) + parent_index * PART_Z_STEP : 0.0;
		const double z = double(part["z_offset"]) + i * PART_Z_STEP - parent_z; // Local, so the world depth follows list order.
		const Vector3 position((pivot.x - parent_pivot.x + offset.x) * pixel, -(pivot.y - parent_pivot.y + offset.y) * pixel, z);
		const Vector2 safe_scale(Math::abs(scale.x) < 0.0001 ? 0.0001 : scale.x, Math::abs(scale.y) < 0.0001 ? 0.0001 : scale.y);
		node->set_transform(Transform3D(Basis(Vector3(0, 0, 1), Math::deg_to_rad(rotation)) * Basis::from_scale(Vector3(safe_scale.x, safe_scale.y, 1)), position));
		node->set_visible(_number(channel("visible"), 1.0) >= 0.5);

		// swap_texture 0 is the part's own PNG; 1, 2, ... its swaps.
		String file = part["texture"];
		Rect2i crop = _rect(part["crop"]);
		const int swap = int(Math::round(_number(channel("swap_texture"), 0.0)));
		const Array swaps = part.get("swaps", Array());
		if (swap >= 1 && swap <= swaps.size()) {
			file = Dictionary(swaps[swap - 1]).get("texture", file);
			crop = _rect(Dictionary(swaps[swap - 1]).get("crop", Variant()));
		}
		const String path = folder.path_join(file);
		Ref<Texture2D> texture = textures.get(path, Ref<Texture2D>());
		if (texture.is_null()) {
			texture = load_part_texture(path);
			textures[path] = texture;
		}
		sprite->set_texture(texture);
		sprite->set_region_enabled(true);
		sprite->set_region_rect(Rect2(crop));
		sprite->set_pixel_size(pixel);
		const Vector2 center = Vector2(crop.position) + Vector2(crop.size) * 0.5;
		sprite->set_position(Vector3((center.x - pivot.x) * pixel, -(center.y - pivot.y) * pixel, 0));
	}
	root->set_meta("kimya_textures", textures);
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaRigPreview.

Transform2D StudioKimyaRigPreview::_canvas_to_view() const {
	Vector2 canvas = _vec2(rig.get("canvas", Variant()), Vector2());
	if (canvas.x <= 0 || canvas.y <= 0) {
		canvas = Vector2(512, 512);
	}
	const Size2 size = get_size();
	const real_t scale = MIN(size.x / canvas.x, size.y / canvas.y) * 0.95;
	const Vector2 offset = (size - canvas * scale) * 0.5;
	return Transform2D(0, Size2(scale, scale), 0, offset);
}

void StudioKimyaRigPreview::set_rig(const Dictionary &p_rig, int p_selected) {
	rig = p_rig;
	selected = p_selected;
	queue_redraw();
}

void StudioKimyaRigPreview::set_callbacks(const Callable &p_select, const Callable &p_pivot) {
	select_callback = p_select;
	pivot_callback = p_pivot;
}

void StudioKimyaRigPreview::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	draw_rect(Rect2(Point2(), get_size()), Color(0.1, 0.11, 0.13));
	const Transform2D xform = _canvas_to_view();
	const Vector2 canvas = _vec2(rig.get("canvas", Variant()), Vector2(512, 512));
	draw_rect(Rect2(xform.xform(Vector2()), canvas * xform.get_scale()), Color(1, 1, 1, 0.25), false);
	const String folder = StudioKimyaPuppet::folder_for(rig.get("id", String()));
	const Array parts = rig.get("parts", Array());
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary part = parts[i];
		const String path = folder.path_join(String(part.get("texture", "")));
		if (!textures.has(path)) {
			textures[path] = StudioKimyaPuppet::load_part_texture(path);
		}
		const Ref<Texture2D> texture = textures[path];
		const Rect2i crop = _rect(part.get("crop", Variant()));
		if (texture.is_valid()) {
			draw_texture_rect_region(texture, Rect2(xform.xform(Vector2(crop.position)), Vector2(crop.size) * xform.get_scale()), Rect2(crop), Color(1, 1, 1, i == selected || selected < 0 ? 1.0 : 0.7));
		}
		if (i == selected) {
			draw_rect(Rect2(xform.xform(Vector2(crop.position)), Vector2(crop.size) * xform.get_scale()), Color(1, 0.85, 0.3, 0.8), false, 1.0);
		}
	}
	// Bones: each pivot to its parent's.
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary part = parts[i];
		const int parent = StudioKimyaPuppet::find_part(rig, part.get("parent_part", String()));
		const Vector2 pivot = xform.xform(_vec2(part["pivot"], Vector2()));
		if (parent >= 0) {
			draw_line(pivot, xform.xform(_vec2(Dictionary(parts[parent])["pivot"], Vector2())), Color(0.6, 0.8, 1.0, 0.6), 1.5);
		}
		const real_t r = (i == selected ? 7 : 5) * EDSCALE;
		const Color color = i == selected ? Color(1, 0.85, 0.3) : Color(0.6, 0.8, 1.0);
		draw_line(pivot - Vector2(r, 0), pivot + Vector2(r, 0), color, 2);
		draw_line(pivot - Vector2(0, r), pivot + Vector2(0, r), color, 2);
	}
	draw_circle(xform.xform(_vec2(rig.get("origin", Variant()), Vector2())), 4 * EDSCALE, Color(0.4, 1.0, 0.5));
}

void StudioKimyaRigPreview::gui_input(const Ref<InputEvent> &p_event) {
	const Transform2D xform = _canvas_to_view();
	const Array parts = rig.get("parts", Array());
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		if (!button->is_pressed()) {
			dragging = false;
			accept_event();
			return;
		}
		const Vector2 position = button->get_position();
		int hit = -1;
		real_t best = 10 * EDSCALE;
		for (int i = 0; i < parts.size(); i++) {
			const real_t d = xform.xform(_vec2(Dictionary(parts[i])["pivot"], Vector2())).distance_to(position);
			if (d < best) {
				best = d;
				hit = i;
			}
		}
		dragging = hit >= 0;
		if (hit < 0) {
			// The topmost part under the cursor.
			const Vector2 canvas_point = xform.affine_inverse().xform(position);
			for (int i = parts.size() - 1; i >= 0 && hit < 0; i--) {
				if (Rect2(_rect(Dictionary(parts[i]).get("crop", Variant()))).has_point(canvas_point)) {
					hit = i;
				}
			}
		}
		if (hit >= 0 && select_callback.is_valid()) {
			select_callback.call(hit);
		}
		accept_event();
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && dragging && selected >= 0 && pivot_callback.is_valid()) {
		const Vector2 canvas_point = xform.affine_inverse().xform(motion->get_position()).round();
		pivot_callback.call(selected, canvas_point);
		accept_event();
	}
}

StudioKimyaRigPreview::StudioKimyaRigPreview() {
	set_custom_minimum_size(Size2(420, 420) * EDSCALE);
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_v_size_flags(SIZE_EXPAND_FILL);
	set_clip_contents(true);
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaRigEditor.

Dictionary StudioKimyaRigEditor::_part() const {
	const Array parts = rig.get("parts", Array());
	return selected >= 0 && selected < parts.size() ? Dictionary(parts[selected]) : Dictionary();
}

void StudioKimyaRigEditor::_mark_dirty() {
	dirty = true;
	status_label->set_text(TTR("Unsaved changes. Press Save Rig to write puppet.json."));
}

void StudioKimyaRigEditor::_refresh_puppets() {
	const PackedStringArray ids = StudioKimyaPuppet::list_puppets();
	puppet_option->clear();
	for (int i = 0; i < ids.size(); i++) {
		puppet_option->add_item(ids[i]);
		if (ids[i] == puppet_id) {
			puppet_option->select(i);
		}
	}
	if (ids.is_empty()) {
		puppet_option->add_item(TTR("(no puppets: make one)"));
		puppet_option->set_item_disabled(0, true);
	}
}

void StudioKimyaRigEditor::_puppet_selected(int p_index) {
	const String id = puppet_option->get_item_text(p_index);
	if (dirty && id != puppet_id) {
		status_label->set_text(vformat(TTR("%s has unsaved changes: Save Rig first, or close to drop them."), puppet_id));
		_refresh_puppets();
		return;
	}
	_load(id);
}

void StudioKimyaRigEditor::_load(const String &p_id) {
	puppet_id = p_id;
	String error;
	rig = StudioKimyaPuppet::read_rig(p_id, error);
	selected = -1;
	dirty = false;
	preview->clear_textures();
	status_label->set_text(error.is_empty() ? vformat(TTR("Editing %s."), StudioKimyaPuppet::rig_path(p_id)) : error);
	_refresh_puppets();
	_refresh_parts();
}

void StudioKimyaRigEditor::_create_pressed() {
	const String id = StudioPropBuilder::slugify(new_id_edit->get_text());
	if (id.is_empty()) {
		status_label->set_text(TTR("Type an ID (lowercase letters, digits and _) for the new puppet."));
		return;
	}
	if (dirty) {
		status_label->set_text(TTR("Save Rig first, or close to drop the changes."));
		return;
	}
	const Error err = DirAccess::make_dir_recursive_absolute(StudioKimyaPuppet::folder_for(id));
	if (err != OK && err != ERR_ALREADY_EXISTS) {
		status_label->set_text(vformat(TTR("Couldn't create the folder %s (error %d)."), StudioKimyaPuppet::folder_for(id), err));
		return;
	}
	if (EditorFileSystem::get_singleton() && !EditorFileSystem::get_singleton()->is_scanning()) {
		EditorFileSystem::get_singleton()->scan();
	}
	new_id_edit->clear();
	_load(id);
	status_label->set_text(vformat(TTR("Made %s. Put the part PNGs (all at the full canvas size) in it, then Import PNGs."), StudioKimyaPuppet::folder_for(id)));
}

void StudioKimyaRigEditor::_import_pressed() {
	if (puppet_id.is_empty()) {
		return;
	}
	status_label->set_text(StudioKimyaPuppet::import_parts(rig, puppet_id));
	rig = StudioKimyaPuppet::normalize(rig);
	rig["id"] = puppet_id;
	preview->clear_textures();
	dirty = true;
	_refresh_parts();
}

void StudioKimyaRigEditor::_refresh_parts() {
	part_list->clear();
	const Array parts = rig.get("parts", Array());
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary part = parts[i];
		const String parent_name = part.get("parent_part", String());
		part_list->add_item(String(part["name"]) + (parent_name.is_empty() ? String() : "  <- " + parent_name));
	}
	if (selected >= parts.size()) {
		selected = parts.size() - 1;
	}
	if (selected >= 0) {
		part_list->select(selected);
	}
	_refresh_fields();
}

void StudioKimyaRigEditor::_refresh_fields() {
	const Dictionary part = _part();
	const Array parts = rig.get("parts", Array());
	pixel_size_spin->set_value_no_signal(rig.get("pixel_size", 0.01));
	const Vector2 origin = _vec2(rig.get("origin", Variant()), Vector2());
	origin_spins[0]->set_value_no_signal(origin.x);
	origin_spins[1]->set_value_no_signal(origin.y);
	parent_option->clear();
	swap_target_option->clear();
	parent_option->add_item(TTR("(none)"));
	parent_option->set_item_metadata(0, "");
	for (int i = 0; i < parts.size(); i++) {
		if (i == selected) {
			continue;
		}
		const String name = Dictionary(parts[i])["name"];
		parent_option->add_item(name);
		parent_option->set_item_metadata(parent_option->get_item_count() - 1, name);
		swap_target_option->add_item(name);
		if (name == String(part.get("parent_part", ""))) {
			parent_option->select(parent_option->get_item_count() - 1);
		}
	}
	const bool has = !part.is_empty();
	parent_option->set_disabled(!has);
	for (StudioDragNumber *spin : { pivot_spins[0], pivot_spins[1], offset_spins[0], offset_spins[1], scale_spins[0], scale_spins[1], z_spin, rot_spin }) {
		spin->set_editable(has);
	}
	if (has) {
		const Vector2 pivot = _vec2(part["pivot"], Vector2());
		const Vector2 offset = _vec2(part["offset"], Vector2());
		const Vector2 scale = _vec2(part["default_scale"], Vector2(1, 1));
		pivot_spins[0]->set_value_no_signal(pivot.x);
		pivot_spins[1]->set_value_no_signal(pivot.y);
		offset_spins[0]->set_value_no_signal(offset.x);
		offset_spins[1]->set_value_no_signal(offset.y);
		scale_spins[0]->set_value_no_signal(scale.x);
		scale_spins[1]->set_value_no_signal(scale.y);
		z_spin->set_value_no_signal(part["z_offset"]);
		rot_spin->set_value_no_signal(part["default_rot_deg"]);
		PackedStringArray swap_names;
		const Array swaps = part.get("swaps", Array());
		for (int s = 0; s < swaps.size(); s++) {
			swap_names.push_back(vformat("%d: %s", s + 1, String(Dictionary(swaps[s]).get("texture", ""))));
		}
		swaps_label->set_text(swap_names.is_empty() ? TTR("Swaps: none (swap_texture 0 shows the part's own PNG).") : TTR("Swaps: ") + String(", ").join(swap_names));
	} else {
		swaps_label->set_text(TTR("Select a part."));
	}
	preview->set_rig(rig, selected);
}

void StudioKimyaRigEditor::_part_selected(int p_index) {
	selected = p_index;
	_refresh_parts();
}

void StudioKimyaRigEditor::_move_part(int p_direction) {
	Array parts = rig.get("parts", Array());
	const int target = selected + p_direction;
	if (selected < 0 || target < 0 || target >= parts.size()) {
		return;
	}
	const Variant moving = parts[selected];
	parts[selected] = parts[target];
	parts[target] = moving;
	selected = target;
	_mark_dirty();
	_refresh_parts();
}

void StudioKimyaRigEditor::_remove_part() {
	Array parts = rig.get("parts", Array());
	if (selected < 0 || selected >= parts.size()) {
		return;
	}
	const String name = Dictionary(parts[selected])["name"];
	parts.remove_at(selected);
	for (int i = 0; i < parts.size(); i++) {
		Dictionary part = parts[i];
		if (String(part.get("parent_part", "")) == name) {
			part["parent_part"] = ""; // Its children become roots; the PNG stays in the folder.
		}
	}
	selected = -1;
	_mark_dirty();
	_refresh_parts();
}

void StudioKimyaRigEditor::_parent_selected(int p_index) {
	Dictionary part = _part();
	if (part.is_empty()) {
		return;
	}
	part["parent_part"] = parent_option->get_item_metadata(p_index);
	rig = StudioKimyaPuppet::normalize(rig); // Drops a parent that would loop.
	rig["id"] = puppet_id;
	_mark_dirty();
	_refresh_parts();
}

void StudioKimyaRigEditor::_field_changed(double p_value) {
	rig["pixel_size"] = pixel_size_spin->get_value();
	rig["origin"] = _pair(origin_spins[0]->get_value(), origin_spins[1]->get_value());
	Dictionary part = _part();
	if (!part.is_empty()) {
		part["pivot"] = _pair(pivot_spins[0]->get_value(), pivot_spins[1]->get_value());
		part["offset"] = _pair(offset_spins[0]->get_value(), offset_spins[1]->get_value());
		part["default_scale"] = _pair(scale_spins[0]->get_value(), scale_spins[1]->get_value());
		part["z_offset"] = z_spin->get_value();
		part["default_rot_deg"] = rot_spin->get_value();
	}
	_mark_dirty();
	preview->set_rig(rig, selected);
}

void StudioKimyaRigEditor::_pivot_dragged(int p_index, const Vector2 &p_pivot) {
	const Array parts = rig.get("parts", Array());
	if (p_index < 0 || p_index >= parts.size()) {
		return;
	}
	Dictionary part = parts[p_index];
	part["pivot"] = _pair(p_pivot.x, p_pivot.y);
	_mark_dirty();
	_refresh_fields();
}

// The selected part becomes a swap texture of the chosen part (and leaves the part list).
void StudioKimyaRigEditor::_make_swap() {
	Array parts = rig.get("parts", Array());
	const Dictionary part = _part();
	if (part.is_empty() || swap_target_option->get_selected() < 0) {
		return;
	}
	const String target_name = swap_target_option->get_item_text(swap_target_option->get_selected());
	const int target = StudioKimyaPuppet::find_part(rig, target_name);
	if (target < 0) {
		return;
	}
	Dictionary swap;
	swap["texture"] = part["texture"];
	swap["crop"] = part["crop"];
	Dictionary target_part = parts[target];
	Array swaps = target_part.get("swaps", Array());
	swaps.push_back(swap);
	target_part["swaps"] = swaps;
	const String name = part["name"];
	for (int i = 0; i < parts.size(); i++) {
		Dictionary other = parts[i];
		if (String(other.get("parent_part", "")) == name) {
			other["parent_part"] = target_name;
		}
	}
	parts.remove_at(selected);
	selected = StudioKimyaPuppet::find_part(rig, target_name);
	_mark_dirty();
	_refresh_parts();
}

void StudioKimyaRigEditor::_clear_swaps() {
	Dictionary part = _part();
	if (!part.is_empty()) {
		part["swaps"] = Array(); // The PNGs come back as parts on the next import.
		_mark_dirty();
		_refresh_fields();
	}
}

void StudioKimyaRigEditor::_save() {
	if (puppet_id.is_empty()) {
		return;
	}
	const String error = StudioKimyaPuppet::write_rig(puppet_id, rig);
	if (!error.is_empty()) {
		status_label->set_text(error);
		return;
	}
	dirty = false;
	if (saved_callback.is_valid()) {
		saved_callback.call(puppet_id);
	}
}

void StudioKimyaRigEditor::open(const String &p_puppet_id) {
	if (!dirty || p_puppet_id != puppet_id) {
		if (p_puppet_id.is_empty()) {
			puppet_id = String();
			rig = StudioKimyaPuppet::default_rig(String());
			_refresh_puppets();
			_refresh_parts();
			status_label->set_text(TTR("Pick a puppet, or type an ID and press Create."));
		} else {
			_load(p_puppet_id);
		}
	}
	popup_centered_clamped(Size2(1100, 700) * EDSCALE, 0.9);
}

static StudioDragNumber *_rig_spin(Control *p_parent, double p_min, double p_max, double p_step) {
	StudioDragNumber *spin = memnew(StudioDragNumber);
	spin->set_min(p_min);
	spin->set_max(p_max);
	spin->set_step(p_step);
	spin->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_parent->add_child(spin);
	spin->set_default_value(0.0);
	return spin;
}

static HBoxContainer *_rig_row(GridContainer *p_grid, const String &p_label) {
	Label *label = memnew(Label);
	label->set_text(p_label);
	p_grid->add_child(label);
	HBoxContainer *row = memnew(HBoxContainer);
	row->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(row);
	return row;
}

StudioKimyaRigEditor::StudioKimyaRigEditor() {
	set_title(TTR("Puppet Rig Editor"));
	set_ok_button_text(TTR("Save Rig"));
	set_cancel_button_text(TTR("Close"));
	set_hide_on_ok(true);
	connect(SceneStringName(confirmed), callable_mp(this, &StudioKimyaRigEditor::_save));

	VBoxContainer *main = memnew(VBoxContainer);
	add_child(main);

	HBoxContainer *top = memnew(HBoxContainer);
	main->add_child(top);
	Label *puppet_label = memnew(Label);
	puppet_label->set_text(TTR("Puppet:"));
	top->add_child(puppet_label);
	puppet_option = memnew(OptionButton);
	puppet_option->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	puppet_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaRigEditor::_puppet_selected));
	top->add_child(puppet_option);
	new_id_edit = memnew(LineEdit);
	new_id_edit->set_placeholder(TTR("new_puppet_id"));
	new_id_edit->set_custom_minimum_size(Size2(140, 0) * EDSCALE);
	top->add_child(new_id_edit);
	Button *create = memnew(Button);
	create->set_text(TTR("Create"));
	create->set_tooltip_text(TTR("Make res://puppets/<id>/ for a new puppet's PNGs."));
	create->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaRigEditor::_create_pressed));
	top->add_child(create);
	Button *import_button = memnew(Button);
	import_button->set_text(TTR("Import PNGs"));
	import_button->set_tooltip_text(TTR("Add every PNG in the puppet's folder as a part (cropped to its visible pixels; the canvas position is kept) and refresh the crops of existing parts."));
	import_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaRigEditor::_import_pressed));
	top->add_child(import_button);
	Label *pixel_label = memnew(Label);
	pixel_label->set_text(TTR("Metres per px:"));
	top->add_child(pixel_label);
	pixel_size_spin = _rig_spin(top, 0.0001, 1.0, 0.0001);
	pixel_size_spin->set_default_value(0.01);
	Label *origin_label = memnew(Label);
	origin_label->set_text(TTR("Feet (px):"));
	origin_label->set_tooltip_text(TTR("The canvas point that sits at the Puppet node's origin (the green dot)."));
	top->add_child(origin_label);
	origin_spins[0] = _rig_spin(top, -100000, 100000, 1);
	origin_spins[1] = _rig_spin(top, -100000, 100000, 1);

	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	main->add_child(status_label);

	HSplitContainer *columns = memnew(HSplitContainer);
	columns->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main->add_child(columns);

	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	columns->add_child(left);
	Label *parts_label = memnew(Label);
	parts_label->set_text(TTR("Parts (drawn in this order, last on top):"));
	left->add_child(parts_label);
	part_list = memnew(ItemList);
	part_list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	part_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaRigEditor::_part_selected));
	left->add_child(part_list);
	HBoxContainer *list_buttons = memnew(HBoxContainer);
	left->add_child(list_buttons);
	Button *up = memnew(Button);
	up->set_text(TTR("Up"));
	up->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaRigEditor::_move_part).bind(-1));
	list_buttons->add_child(up);
	Button *down = memnew(Button);
	down->set_text(TTR("Down"));
	down->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaRigEditor::_move_part).bind(1));
	list_buttons->add_child(down);
	Button *remove = memnew(Button);
	remove->set_text(TTR("Remove"));
	remove->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaRigEditor::_remove_part));
	list_buttons->add_child(remove);

	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	grid->set_custom_minimum_size(Size2(300, 0) * EDSCALE);
	columns->add_child(grid);
	parent_option = memnew(OptionButton);
	parent_option->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	parent_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaRigEditor::_parent_selected));
	_rig_row(grid, TTR("Parent"))->add_child(parent_option);
	HBoxContainer *pivot_row = _rig_row(grid, TTR("Pivot (px)"));
	pivot_spins[0] = _rig_spin(pivot_row, -100000, 100000, 1);
	pivot_spins[1] = _rig_spin(pivot_row, -100000, 100000, 1);
	HBoxContainer *offset_row = _rig_row(grid, TTR("Offset (px)"));
	offset_spins[0] = _rig_spin(offset_row, -100000, 100000, 1);
	offset_spins[1] = _rig_spin(offset_row, -100000, 100000, 1);
	z_spin = _rig_spin(_rig_row(grid, TTR("Z offset (m)")), -10, 10, 0.001);
	rot_spin = _rig_spin(_rig_row(grid, TTR("Default rotation")), -360, 360, 0.1);
	HBoxContainer *scale_row = _rig_row(grid, TTR("Default scale"));
	scale_spins[0] = _rig_spin(scale_row, -100, 100, 0.01);
	scale_spins[1] = _rig_spin(scale_row, -100, 100, 0.01);
	scale_spins[0]->set_default_value(1.0);
	scale_spins[1]->set_default_value(1.0);
	for (StudioDragNumber *spin : { pixel_size_spin, origin_spins[0], origin_spins[1], pivot_spins[0], pivot_spins[1], offset_spins[0], offset_spins[1], z_spin, rot_spin, scale_spins[0], scale_spins[1] }) {
		spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaRigEditor::_field_changed));
	}
	swaps_label = memnew(Label);
	swaps_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	swaps_label->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	_rig_row(grid, TTR("Swaps"))->add_child(swaps_label);
	HBoxContainer *swap_row = _rig_row(grid, TTR("Make a swap of"));
	swap_target_option = memnew(OptionButton);
	swap_target_option->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	swap_row->add_child(swap_target_option);
	Button *make_swap = memnew(Button);
	make_swap->set_text(TTR("Move"));
	make_swap->set_tooltip_text(TTR("The selected PNG becomes an alternative texture of the chosen part (its swap_texture 1, 2, ...), e.g. mouth shapes or hands."));
	make_swap->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaRigEditor::_make_swap));
	swap_row->add_child(make_swap);
	Button *clear_swaps = memnew(Button);
	clear_swaps->set_text(TTR("Clear Swaps"));
	clear_swaps->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaRigEditor::_clear_swaps));
	_rig_row(grid, String())->add_child(clear_swaps);

	preview = memnew(StudioKimyaRigPreview);
	preview->set_tooltip_text(TTR("Click a part to select it; drag a pivot cross to move it. The green dot is the feet point."));
	preview->set_callbacks(callable_mp(this, &StudioKimyaRigEditor::_part_selected), callable_mp(this, &StudioKimyaRigEditor::_pivot_dragged));
	columns->add_child(preview);

	rig = StudioKimyaPuppet::default_rig(String());
}
