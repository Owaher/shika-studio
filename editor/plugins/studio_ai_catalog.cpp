/**************************************************************************/
/*  studio_ai_catalog.cpp                                                 */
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

// Asset and texture catalogs. Models are read from their glTF JSON header, never instantiated, and each pack
// is parsed once however many props point into it. Results for each source file are cached under
// res://.godot/studio_ai, keyed by modified time and size, so a repeat call only stats the files.

#include "studio_ai.h"

#include "studio_foliage.h"
#include "studio_lighting_presets.h"
#include "studio_material_presets.h"
#include "studio_prop_builder.h"

#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

namespace {

constexpr const char *CACHE_DIR = "res://.godot/studio_ai";
constexpr int CACHE_VERSION = 1;
constexpr int DEFAULT_LIMIT = 100;
constexpr int MAX_LIMIT = 500;

Dictionary _dict(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value) : Dictionary();
}

Array _array(const Variant &p_value) {
	return p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array();
}

Array _vec(const Vector3 &p_value) {
	Array result;
	result.push_back(Math::snapped(p_value.x, real_t(0.0001)));
	result.push_back(Math::snapped(p_value.y, real_t(0.0001)));
	result.push_back(Math::snapped(p_value.z, real_t(0.0001)));
	return result;
}

Vector3 _read_vec(const Variant &p_value, const Vector3 &p_default) {
	const Array items = _array(p_value);
	return items.size() == 3 ? Vector3(items[0], items[1], items[2]) : p_default;
}

String _stamp(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return "-";
	}
	return String::num_uint64(FileAccess::get_modified_time(p_path)) + ":" + String::num_int64(FileAccess::get_size(p_path));
}

// Every file under p_dir with one of p_extensions. Hidden folders and folders with .gdignore are skipped.
void _walk(const String &p_dir, const PackedStringArray &p_extensions, const PackedStringArray &p_skip, PackedStringArray &r_files, int p_depth) {
	if (p_depth > 8 || FileAccess::exists(p_dir.path_join(".gdignore"))) {
		return;
	}
	PackedStringArray files = DirAccess::get_files_at(p_dir);
	files.sort();
	for (const String &file : files) {
		if (p_extensions.has(file.get_extension().to_lower())) {
			r_files.push_back(p_dir.path_join(file));
		}
	}
	PackedStringArray dirs = DirAccess::get_directories_at(p_dir);
	dirs.sort();
	for (const String &sub : dirs) {
		if (!sub.begins_with(".") && !p_skip.has(sub)) {
			_walk(p_dir.path_join(sub), p_extensions, p_skip, r_files, p_depth + 1);
		}
	}
}

// ---------------------------------------------------------------------------
// glTF metadata.

struct GltfNode {
	String path; // From the imported scene's root, as a prop's node_path.
	AABB global_bounds; // Of this node's subtree, in model space.
	Basis global_basis;
	Vector3 global_origin;
	Vector<int> children;
	int mesh = -1;
	bool has_bounds = false;
	bool approximate = false; // Skinned, quantized or renamed: bounds or path may differ from the import.
	int triangles = 0; // Subtree.
	int meshes = 0; // Subtree.
};

struct GltfDoc {
	String stamp;
	String error;
	Vector<GltfNode> nodes;
	HashMap<String, int> by_path;
	Vector<Dictionary> mesh_info; // {triangles, materials: [names], min, max, approximate}
	Array textures; // Image URIs or names.
	Array materials;
	AABB bounds;
	int triangles = 0;
	int lods = 0;
};

HashMap<String, GltfDoc> gltf_cache;

Dictionary _read_gltf_json(const String &p_path, String &r_error) {
	String text;
	if (p_path.get_extension().to_lower() == "gltf") {
		text = FileAccess::get_file_as_string(p_path);
	} else {
		Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
		if (file.is_null()) {
			r_error = "can't be opened";
			return Dictionary();
		}
		const uint32_t magic = file->get_32();
		file->get_32(); // Version.
		file->get_32(); // Total length.
		const uint32_t length = file->get_32();
		const uint32_t type = file->get_32();
		if (magic != 0x46546C67 || type != 0x4E4F534A || uint64_t(length) > file->get_length()) {
			r_error = "isn't a binary glTF file";
			return Dictionary();
		}
		const Vector<uint8_t> bytes = file->get_buffer(int64_t(length));
		text = String::utf8((const char *)bytes.ptr(), bytes.size());
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(text) != OK) {
		r_error = vformat("has unreadable JSON (line %d: %s)", json->get_error_line(), json->get_error_message());
		return Dictionary();
	}
	return _dict(json->get_data());
}

Transform3D _node_transform(const Dictionary &p_node) {
	const Array m = _array(p_node.get("matrix", Variant()));
	if (m.size() == 16) {
		return Transform3D(Basis(Vector3(m[0], m[1], m[2]), Vector3(m[4], m[5], m[6]), Vector3(m[8], m[9], m[10])),Vector3(m[12], m[13], m[14]));
	}
	const Array r = _array(p_node.get("rotation", Variant()));
	const Quaternion rotation = r.size() == 4 ? Quaternion(r[0], r[1], r[2], r[3]).normalized() : Quaternion();
	return Transform3D(Basis(rotation, _read_vec(p_node.get("scale", Variant()), Vector3(1, 1, 1))), _read_vec(p_node.get("translation", Variant()), Vector3()));
}

void _read_meshes(GltfDoc &r_doc, const Dictionary &p_json) {
	const Array accessors = _array(p_json.get("accessors", Variant()));
	const Array meshes = _array(p_json.get("meshes", Variant()));
	for (int m = 0; m < meshes.size(); m++) {
		Dictionary info;
		int triangles = 0;
		Array materials;
		AABB bounds;
		bool any = false;
		bool approximate = false;
		const Array primitives = _array(_dict(meshes[m]).get("primitives", Variant()));
		for (int p = 0; p < primitives.size(); p++) {
			const Dictionary primitive = _dict(primitives[p]);
			const int position = _dict(primitive.get("attributes", Variant())).get("POSITION", -1);
			int count = 0;
			if (position >= 0 && position < accessors.size()) {
				const Dictionary accessor = _dict(accessors[position]);
				count = accessor.get("count", 0);
				approximate = approximate || bool(accessor.get("normalized", false));
				const Vector3 from = _read_vec(accessor.get("min", Variant()), Vector3());
				const AABB box(from, _read_vec(accessor.get("max", Variant()), Vector3()) - from);
				bounds = any ? bounds.merge(box) : box;
				any = true;
			}
			const int indices = primitive.get("indices", -1);
			if (indices >= 0 && indices < accessors.size()) {
				count = _dict(accessors[indices]).get("count", 0);
			}
			const int mode = primitive.get("mode", 4);
			triangles += mode == 4 ? count / 3 : (mode == 5 || mode == 6 ? MAX(count - 2, 0) : 0);
			const int material = primitive.get("material", -1);
			if (material >= 0 && material < r_doc.materials.size() && !materials.has(r_doc.materials[material])) {
				materials.push_back(r_doc.materials[material]);
			}
		}
		info["triangles"] = triangles;
		info["materials"] = materials;
		info["bounds"] = bounds;
		info["any"] = any;
		info["approximate"] = approximate;
		r_doc.mesh_info.push_back(info);
	}
}

// Fills the subtree totals of node p_index, whose parent's global transform is p_parent.
void _visit_node(GltfDoc &r_doc, const Array &p_nodes, int p_index, const Transform3D &p_parent, const String &p_parent_path, const String &p_name, HashSet<int> &r_seen) {
	r_seen.insert(p_index);
	const Dictionary source = _dict(p_nodes[p_index]);
	const Transform3D global = p_parent * _node_transform(source);
	GltfNode node = r_doc.nodes[p_index];
	node.path = p_parent_path.is_empty() ? p_name : p_parent_path + "/" + p_name;
	node.global_basis = global.basis;
	node.global_origin = global.origin;
	node.mesh = source.get("mesh", -1);
	node.approximate = source.has("skin");
	if (node.mesh >= 0 && node.mesh < r_doc.mesh_info.size()) {
		const Dictionary info = r_doc.mesh_info[node.mesh];
		node.meshes = 1;
		node.triangles = info["triangles"];
		node.approximate = node.approximate || bool(info["approximate"]);
		if (bool(info["any"])) {
			node.global_bounds = global.xform(AABB(info["bounds"]));
			node.has_bounds = true;
		}
	}
	const Array children = _array(source.get("children", Variant()));
	HashSet<String> used;
	for (int i = 0; i < children.size(); i++) {
		const int child = children[i];
		if (child < 0 || child >= p_nodes.size() || r_seen.has(child)) {
			continue;
		}
		String name = String(_dict(p_nodes[child]).get("name", String("Node_") + itos(child))).validate_node_name();
		bool renamed = false;
		const String base = name;
		for (int n = 2; used.has(name); n++) {
			name = base + itos(n);
			renamed = true;
		}
		used.insert(name);
		_visit_node(r_doc, p_nodes, child, global, node.path, name, r_seen);
		const GltfNode &sub = r_doc.nodes[child];
		node.children.push_back(child);
		node.triangles += sub.triangles;
		node.meshes += sub.meshes;
		node.approximate = node.approximate || renamed;
		if (sub.has_bounds) {
			node.global_bounds = node.has_bounds ? node.global_bounds.merge(sub.global_bounds) : sub.global_bounds;
			node.has_bounds = true;
		}
	}
	r_doc.nodes.write[p_index] = node;
	r_doc.by_path[node.path] = p_index;
}

const GltfDoc &_gltf(const String &p_path) {
	const String stamp = _stamp(p_path);
	HashMap<String, GltfDoc>::Iterator found = gltf_cache.find(p_path);
	if (found && found->value.stamp == stamp) {
		return found->value;
	}
	GltfDoc doc;
	doc.stamp = stamp;
	const Dictionary json = _read_gltf_json(p_path, doc.error);
	if (doc.error.is_empty()) {
		const Array materials = _array(json.get("materials", Variant()));
		for (int i = 0; i < materials.size(); i++) {
			doc.materials.push_back(_dict(materials[i]).get("name", String("material_") + itos(i)));
		}
		const Array images = _array(json.get("images", Variant()));
		for (int i = 0; i < images.size(); i++) {
			const Dictionary image = _dict(images[i]);
			const String uri = image.get("uri", String());
			doc.textures.push_back(uri.is_empty() || uri.begins_with("data:") ? String(image.get("name", String("image_") + itos(i))) : uri);
		}
		_read_meshes(doc, json);
		const Array nodes = _array(json.get("nodes", Variant()));
		doc.nodes.resize(nodes.size());
		const Array scenes = _array(json.get("scenes", Variant()));
		const int scene = json.get("scene", 0);
		const Array roots = scene >= 0 && scene < scenes.size() ? _array(_dict(scenes[scene]).get("nodes", Variant())) : Array();
		HashSet<int> seen;
		bool any = false;
		for (int i = 0; i < roots.size(); i++) {
			const int root = roots[i];
			if (root < 0 || root >= nodes.size() || seen.has(root)) {
				continue;
			}
			const String name = String(_dict(nodes[root]).get("name", String("Node_") + itos(root))).validate_node_name();
			_visit_node(doc, nodes, root, Transform3D(), String(), name, seen);
			const GltfNode &node = doc.nodes[root];
			doc.triangles += node.triangles;
			if (node.has_bounds) {
				doc.bounds = any ? doc.bounds.merge(node.global_bounds) : node.global_bounds;
				any = true;
			}
		}
		for (const KeyValue<String, int> &entry : doc.by_path) {
			const String lower = entry.key.get_file().to_lower();
			for (int level = 1; level <= 4; level++) {
				if (lower.ends_with("_lod" + itos(level))) {
					doc.lods = MAX(doc.lods, level);
				}
			}
		}
	}
	gltf_cache[p_path] = doc;
	return gltf_cache[p_path];
}

// The bounds of a node as a node_path prop builds it: its rotation and scale kept, its origin reset.
AABB _piece_bounds(const GltfNode &p_node) {
	AABB bounds = p_node.global_bounds;
	bounds.position -= p_node.global_origin;
	return bounds;
}

// ---------------------------------------------------------------------------
// Entries.

void _set_bounds(Dictionary &r_entry, const AABB &p_bounds) {
	Dictionary aabb;
	aabb["min"] = _vec(p_bounds.position);
	aabb["max"] = _vec(p_bounds.get_end());
	aabb["size"] = _vec(p_bounds.size);
	r_entry["aabb"] = aabb;
}

Dictionary _new_entry(const String &p_id, const String &p_name, const String &p_path, const String &p_type) {
	Dictionary entry;
	entry["id"] = p_id;
	entry["name"] = p_name;
	entry["path"] = p_path;
	entry["type"] = p_type;
	entry["tags"] = Array();
	entry["materials"] = Array();
	entry["textures"] = Array();
	entry["meshes"] = 0;
	entry["triangles"] = 0;
	entry["lods"] = 0;
	entry["pivot"] = "";
	entry["collision"] = "";
	entry["approximate"] = false;
	entry["thumbnail"] = Variant(); // Not generated yet.
	return entry;
}

void _fill_from_model(Dictionary &r_entry, const String &p_model, const String &p_node_path, const Vector3 &p_scale) {
	Dictionary source;
	source["glb"] = p_model;
	source["node_path"] = p_node_path;
	r_entry["source"] = source;
	if (!FileAccess::exists(p_model)) {
		return;
	}
	const GltfDoc &doc = _gltf(p_model);
	if (!doc.error.is_empty()) {
		r_entry["error"] = doc.error;
		return;
	}
	AABB bounds = doc.bounds;
	int triangles = doc.triangles;
	Array materials = doc.materials;
	int meshes = doc.mesh_info.size();
	bool approximate = false;
	if (!p_node_path.is_empty()) {
		const HashMap<String, int>::ConstIterator found = doc.by_path.find(p_node_path);
		if (!found) {
			r_entry["approximate"] = true; // The node_path isn't in the glTF hierarchy: whole-model figures.
		} else {
			const GltfNode &node = doc.nodes[found->value];
			bounds = _piece_bounds(node);
			triangles = node.triangles;
			meshes = node.meshes;
			approximate = node.approximate;
			materials = Array();
			Vector<int> stack;
			stack.push_back(found->value);
			while (!stack.is_empty()) {
				const GltfNode &current = doc.nodes[stack[stack.size() - 1]];
				stack.resize(stack.size() - 1);
				if (current.mesh >= 0 && current.mesh < doc.mesh_info.size()) {
					for (const Variant &material : Array(doc.mesh_info[current.mesh]["materials"])) {
						if (!materials.has(material)) {
							materials.push_back(material);
						}
					}
				}
				stack.append_array(current.children);
			}
		}
	}
	bounds.position *= p_scale;
	bounds.size *= p_scale;
	_set_bounds(r_entry, bounds.abs());
	r_entry["materials"] = materials;
	r_entry["textures"] = doc.textures;
	r_entry["meshes"] = meshes;
	r_entry["triangles"] = triangles;
	r_entry["lods"] = doc.lods;
	r_entry["approximate"] = approximate || bool(r_entry["approximate"]);
}

Dictionary _prop_entry(const String &p_path) {
	const Dictionary prop = StudioPropBuilder::read_prop(p_path);
	const String stem = p_path.get_file().get_basename();
	if (prop.is_empty()) {
		Dictionary broken = _new_entry(stem, stem, p_path, "prop");
		broken["error"] = "isn't a readable prop file";
		return broken;
	}
	const bool model = StudioPropBuilder::is_model_prop(prop);
	Dictionary entry = _new_entry(stem, prop.get("name", stem), p_path, model ? "model_prop" : "prop");
	entry["tags"] = prop.get("tags", Array());
	entry["pivot"] = prop.get("pivot_preset", "");
	entry["collision"] = !bool(prop.get("has_collision", true)) ? String("none") : (model ? String(prop.get("collision_mode", "auto")) : String("parts"));
	if (model) {
		_fill_from_model(entry, prop.get("model_path", String()), prop.get("node_path", String()), _read_vec(prop.get("base_scale", Variant()), Vector3(1, 1, 1)));
		return entry;
	}
	AABB bounds = StudioPropBuilder::prop_bounds(prop);
	bounds.position -= StudioPropBuilder::pivot_point(prop);
	_set_bounds(entry, bounds);
	Array materials;
	Array textures;
	const Array parts = prop.get("parts", Array());
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary part = _dict(parts[i]);
		materials.push_back(part.get("name", String()));
		for (const String &path : StudioPropBuilder::part_texture_paths(part)) {
			if (!textures.has(path)) {
				textures.push_back(path);
			}
		}
	}
	entry["materials"] = materials;
	entry["textures"] = textures;
	entry["material_presets"] = StudioPropBuilder::material_preset_ids(prop);
	entry["meshes"] = parts.size();
	return entry;
}

Dictionary _load_cache(const String &p_name) {
	const String path = String(CACHE_DIR).path_join(p_name);
	if (!FileAccess::exists(path)) {
		return Dictionary();
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(path)) != OK) {
		return Dictionary();
	}
	const Dictionary data = _dict(json->get_data());
	return int(data.get("version", 0)) == CACHE_VERSION ? _dict(data.get("entries", Variant())) : Dictionary();
}

void _save_cache(const String &p_name, const Dictionary &p_entries) {
	DirAccess::make_dir_recursive_absolute(CACHE_DIR);
	Dictionary data;
	data["version"] = CACHE_VERSION;
	data["entries"] = p_entries;
	Ref<FileAccess> file = FileAccess::open(String(CACHE_DIR).path_join(p_name), FileAccess::WRITE);
	if (file.is_valid()) {
		file->store_string(JSON::stringify(data));
	}
}

// Every prop and unwrapped model, from the cache where the files haven't changed.
Array _index_assets(int &r_rebuilt, bool p_verify) {
	HashMap<String, String> md5s; // Props often share one model: hash it once.
	const auto md5 = [&md5s](const String &p_file) -> String {
		if (p_file.is_empty() || !FileAccess::exists(p_file)) {
			return String();
		}
		if (!md5s.has(p_file)) {
			md5s[p_file] = FileAccess::get_md5(p_file);
		}
		return md5s[p_file];
	};
	if (p_verify) {
		gltf_cache.clear(); // A model can change under an unchanged stamp.
	}
	const Dictionary cache = _load_cache("asset_cache.json");
	Dictionary next;
	Array entries;
	r_rebuilt = 0;
	bool changed = false;
	HashSet<String> wrapped;

	PackedStringArray prop_files;
	_walk("res://props", String("json").split(","), PackedStringArray(), prop_files, 0);
	PackedStringArray model_files;
	_walk("res://props", String("glb,gltf").split(","), PackedStringArray(), model_files, 0);
	_walk("res://assets", String("glb,gltf").split(","), PackedStringArray(), model_files, 0);

	for (const String &path : prop_files) {
		const String stamp = _stamp(path);
		const Dictionary old = _dict(cache.get(path, Variant()));
		Dictionary record;
		// Small prop files are read again when verifying, so they are never hashed.
		if (!p_verify && !old.is_empty() && String(old.get("stamp", "")) == stamp && String(old.get("model_stamp", "")) == _stamp(old.get("model", String()))) {
			record = old;
		} else {
			record["stamp"] = stamp;
			const Dictionary entry = _prop_entry(path);
			const String model = _dict(entry.get("source", Variant())).get("glb", String());
			record["model"] = model;
			record["model_stamp"] = _stamp(model);
			record["entry"] = entry;
			r_rebuilt++;
			changed = true;
		}
		wrapped.insert(record["model"]);
		next[path] = record;
		entries.push_back(record["entry"]);
	}
	for (const String &path : model_files) {
		const String stamp = _stamp(path);
		const Dictionary old = _dict(cache.get(path, Variant()));
		Dictionary record;
		if (!old.is_empty() && String(old.get("stamp", "")) == stamp && (!p_verify || String(old.get("md5", "")) == md5(path))) {
			record = old;
		} else {
			gltf_cache.erase(path); // Its stamp can match while the content differs.
			record["stamp"] = stamp;
			record["md5"] = md5(path);
			const String stem = path.get_file().get_basename();
			Dictionary entry = _new_entry(StudioPropBuilder::slugify(stem), stem, path, "model");
			entry["collision"] = "auto";
			_fill_from_model(entry, path, String(), Vector3(1, 1, 1));
			record["entry"] = entry;
			r_rebuilt++;
			changed = true;
		}
		next[path] = record;
		if (!wrapped.has(path)) {
			entries.push_back(record["entry"]);
		}
	}
	if (changed || next.size() != cache.size()) {
		_save_cache("asset_cache.json", next);
	}
	return entries;
}

// The nodes with geometry inside every model the entries came from.
void _append_nodes(Array &r_entries, const String &p_source_filter) {
	PackedStringArray models;
	_walk("res://props", String("glb,gltf").split(","), PackedStringArray(), models, 0);
	_walk("res://assets", String("glb,gltf").split(","), PackedStringArray(), models, 0);
	for (const String &model : models) {
		if (!p_source_filter.is_empty() && !model.containsn(p_source_filter)) {
			continue;
		}
		const GltfDoc &doc = _gltf(model);
		for (const GltfNode &node : doc.nodes) {
			if (node.path.is_empty() || !node.has_bounds) {
				continue;
			}
			const String name = node.path.get_file();
			Dictionary entry = _new_entry(model.get_file().get_basename() + ":" + node.path, name, model, "glb_node");
			Dictionary source;
			source["glb"] = model;
			source["node_path"] = node.path;
			entry["source"] = source;
			_set_bounds(entry, _piece_bounds(node).abs());
			entry["meshes"] = node.meshes;
			entry["triangles"] = node.triangles;
			entry["approximate"] = node.approximate;
			r_entries.push_back(entry);
		}
	}
}

bool _matches(const Dictionary &p_entry, const Dictionary &p_args) {
	const String name = p_args.get("name", String());
	if (!name.is_empty() && !String(p_entry["name"]).containsn(name) && !String(p_entry["id"]).containsn(name)) {
		return false;
	}
	const String tag = p_args.get("tag", String());
	if (!tag.is_empty() && !Array(p_entry["tags"]).has(tag)) {
		return false;
	}
	const String type = p_args.get("type", String());
	if (!type.is_empty() && type != String(p_entry["type"])) {
		return false;
	}
	const String source = p_args.get("source", String());
	if (!source.is_empty() && !String(_dict(p_entry.get("source", Variant())).get("glb", String())).containsn(source)) {
		return false;
	}
	if (p_args.has("min_size") || p_args.has("max_size")) {
		if (!p_entry.has("aabb")) {
			return false;
		}
		const Vector3 size = _read_vec(Dictionary(p_entry["aabb"])["size"], Vector3());
		const Vector3 least = _read_vec(p_args.get("min_size", Variant()), Vector3());
		const Vector3 most = _read_vec(p_args.get("max_size", Variant()), Vector3(1e9, 1e9, 1e9));
		for (int axis = 0; axis < 3; axis++) {
			if (size[axis] < least[axis] || size[axis] > most[axis]) {
				return false;
			}
		}
	}
	return true;
}

Dictionary _page(const Array &p_matches, const Dictionary &p_args) {
	const int offset = MAX(int(p_args.get("offset", 0)), 0);
	const int limit = CLAMP(int(p_args.get("limit", DEFAULT_LIMIT)), 1, MAX_LIMIT);
	Array items;
	for (int i = offset; i < p_matches.size() && items.size() < limit; i++) {
		items.push_back(Dictionary(p_matches[i]).duplicate());
	}
	Dictionary result;
	result["ok"] = true;
	result["schema_version"] = StudioAI::SCHEMA_VERSION;
	result["total"] = p_matches.size();
	result["offset"] = offset;
	result["items"] = items;
	return result;
}

// ---------------------------------------------------------------------------
// Textures.

// Width and height from the file's header, without decoding it. Zero for formats not read here.
Size2i _image_size(const String &p_path) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return Size2i();
	}
	uint8_t head[32] = {};
	const uint64_t read = file->get_buffer(head, sizeof(head));
	const String extension = p_path.get_extension().to_lower();
	if (extension == "png" && read >= 24) {
		return Size2i((head[16] << 24) | (head[17] << 16) | (head[18] << 8) | head[19], (head[20] << 24) | (head[21] << 16) | (head[22] << 8) | head[23]);
	}
	if (extension == "webp" && read >= 30) {
		if (head[15] == 'X') {
			return Size2i(1 + (head[24] | (head[25] << 8) | (head[26] << 16)), 1 + (head[27] | (head[28] << 8) | (head[29] << 16)));
		}
		if (head[15] == 'L') {
			const uint32_t bits = head[21] | (head[22] << 8) | (head[23] << 16) | (uint32_t(head[24]) << 24);
			return Size2i(1 + (bits & 0x3FFF), 1 + ((bits >> 14) & 0x3FFF));
		}
		return Size2i((head[26] | (head[27] << 8)) & 0x3FFF, (head[28] | (head[29] << 8)) & 0x3FFF);
	}
	if (extension == "jpg" || extension == "jpeg") {
		uint64_t at = 2;
		while (at + 9 < file->get_length()) {
			file->seek(at);
			uint8_t segment[9] = {};
			file->get_buffer(segment, sizeof(segment));
			if (segment[0] != 0xFF) {
				break;
			}
			const uint8_t marker = segment[1];
			if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
				return Size2i((segment[7] << 8) | segment[8], (segment[5] << 8) | segment[6]);
			}
			at += 2 + ((segment[2] << 8) | segment[3]);
		}
	}
	return Size2i();
}

struct TextureSuffix {
	const char *suffix;
	const char *type;
};

const TextureSuffix TEXTURE_SUFFIXES[] = {
	{ "color", "albedo" }, { "albedo", "albedo" }, { "basecolor", "albedo" }, { "diffuse", "albedo" }, { "diff", "albedo" },
	{ "normalgl", "normal" }, { "normaldx", "normal" }, { "normal", "normal" }, { "nor", "normal" },
	{ "roughness", "roughness" }, { "rough", "roughness" },
	{ "metalness", "metallic" }, { "metallic", "metallic" },
	{ "ambientocclusion", "ao" }, { "ao", "ao" },
	{ "displacement", "height" }, { "height", "height" },
	{ "emission", "emission" }, { "emissive", "emission" },
	{ "opacity", "transparency" }, { "alpha", "transparency" },
};

Dictionary _texture_entry(const String &p_path) {
	const String stem = p_path.get_file().get_basename();
	const String lower = stem.to_lower();
	String type = "other";
	String set_name = stem;
	for (const TextureSuffix &item : TEXTURE_SUFFIXES) {
		const String suffix = item.suffix;
		if (lower.ends_with("_" + suffix) || lower.ends_with("-" + suffix)) {
			type = item.type;
			set_name = stem.substr(0, stem.length() - suffix.length() - 1);
			break;
		}
	}
	const Size2i size = _image_size(p_path);
	Dictionary entry;
	entry["path"] = p_path;
	entry["name"] = stem;
	entry["width"] = size.x;
	entry["height"] = size.y;
	entry["type"] = type;
	entry["set"] = type == "other" ? String() : p_path.get_base_dir().path_join(set_name);
	return entry;
}

} // namespace

void StudioAI::clear_caches() {
	clear_import_jobs();
	gltf_cache.clear();
	StudioPropBuilder::clear_prop_cache();
	StudioPropBuilder::clear_model_cache();
}

PackedStringArray StudioAI::gltf_dependencies(const String &p_path) {
	PackedStringArray result;
	String error;
	const Dictionary json = _read_gltf_json(p_path, error);
	for (const String &key : String("images,buffers").split(",")) {
		const Array items = _array(json.get(key, Variant()));
		for (int i = 0; i < items.size(); i++) {
			const String uri = _dict(items[i]).get("uri", String());
			if (uri.is_empty() || uri.begins_with("data:")) {
				continue;
			}
			const String path = p_path.get_base_dir().path_join(uri.uri_decode()).simplify_path();
			if (path.begins_with("res://") && FileAccess::exists(path) && !result.has(path)) {
				result.push_back(path);
			}
		}
	}
	return result;
}

void StudioAI::invalidate_paths(const PackedStringArray &p_paths) {
	for (const String &path : p_paths) {
		gltf_cache.erase(path);
	}
	// The model bounds cache keys on the source time, so a replacement with the same time would keep the old mesh.
	StudioPropBuilder::clear_model_cache();
	StudioPropBuilder::clear_prop_cache();
	for (const String &name : String("asset_cache.json,texture_cache.json").split(",")) {
		Dictionary entries = _load_cache(name);
		bool changed = false;
		const Array keys = entries.keys();
		for (const Variant &key : keys) {
			if (p_paths.has(key) || p_paths.has(_dict(entries[key]).get("model", String()))) {
				entries.erase(key);
				changed = true;
			}
		}
		if (changed) {
			_save_cache(name, entries);
		}
	}
}

String StudioAI::import_status(const String &p_path, bool p_verify) {
	const bool exists = FileAccess::exists(p_path);
	if (!exists) {
		return ResourceLoader::exists(p_path) ? "ok" : "missing";
	}
	static const char *IMPORTED[] = { "png", "jpg", "jpeg", "webp", "svg", "tga", "bmp", "exr", "hdr", "glb", "gltf" };
	const String extension = p_path.get_extension().to_lower();
	bool imported = false;
	for (const char *item : IMPORTED) {
		imported = imported || extension == item;
	}
	if (!imported) {
		return "ok";
	}
	Ref<ConfigFile> config;
	config.instantiate();
	if (!FileAccess::exists(p_path + ".import") || config->load(p_path + ".import") != OK) {
		return "unimported";
	}
	if (!bool(config->get_value("remap", "valid", true))) {
		return "error";
	}
	if (String(config->get_value("remap", "importer", String())) == "keep") {
		return "ok";
	}
	const Array outputs = config->get_value("deps", "dest_files", Array());
	if (outputs.is_empty()) {
		return "unimported";
	}
	for (const Variant &output : outputs) {
		if (!FileAccess::exists(output)) {
			return "unimported";
		}
	}
	const String output = outputs[0];
	if (!p_verify && FileAccess::get_modified_time(p_path) <= FileAccess::get_modified_time(output)) {
		return "ok";
	}
	// Newer than its import, or verifying: compare the checksum the importer recorded ("<name>-<32 hex>.md5").
	const int name_length = p_path.get_file().length() + 1 + 32;
	const String record = output.get_base_dir().path_join(output.get_file().substr(0, name_length) + ".md5");
	const String actual = FileAccess::get_md5(p_path);
	return FileAccess::exists(record) && FileAccess::get_file_as_string(record).contains(actual) ? "ok" : "stale";
}

Dictionary StudioAI::get_asset_catalog(const Dictionary &p_args) {
	// Material presets aren't files to import: built-ins and res://data/materials, listed on request only.
	if (String(p_args.get("type", String())) == "material_preset") {
		const String wanted = p_args.get("name", String());
		Array presets;
		String problem;
		for (const Variant &value : StudioMaterialPresets::list(&problem)) {
			Dictionary entry = Dictionary(value).duplicate(true);
			entry["type"] = "material_preset";
			if (wanted.is_empty() || String(entry["id"]).containsn(wanted) || String(entry["name"]).containsn(wanted)) {
				presets.push_back(entry);
			}
		}
		Dictionary listed = _page(presets, p_args);
		if (!problem.is_empty()) {
			listed["problem"] = problem;
		}
		return listed;
	}
	// Built-in scatter_3d sources: meshes made in code, listed on request only.
	if (String(p_args.get("type", String())) == "foliage_source") {
		const String wanted = p_args.get("name", String());
		Array sources;
		for (const String &id : StudioFoliage::get_sources()) {
			if (id == "prop" || (!wanted.is_empty() && !id.containsn(wanted))) {
				continue;
			}
			const Ref<ArrayMesh> mesh = StudioFoliage::builtin_mesh(id);
			Dictionary entry;
			entry["type"] = "foliage_source";
			entry["id"] = id;
			entry["mode"] = StudioFoliage::builtin_mode(id);
			entry["triangles"] = mesh->surface_get_array_len(0) / 3;
			entry["size"] = _vec(mesh->get_aabb().size);
			entry["anchor"] = id == "vine_drape" ? "top" : "bottom";
			sources.push_back(entry);
		}
		return _page(sources, p_args);
	}
	// Lighting presets likewise: the built-ins and res://data/lighting_presets.json.
	if (String(p_args.get("type", String())) == "lighting_preset") {
		const String wanted = p_args.get("name", String());
		Array presets;
		String problem;
		for (const Variant &value : StudioLightingPresets::list(&problem)) {
			Dictionary entry = Dictionary(value).duplicate(true);
			entry["type"] = "lighting_preset";
			if (wanted.is_empty() || String(entry["id"]).containsn(wanted) || String(entry["name"]).containsn(wanted)) {
				presets.push_back(entry);
			}
		}
		Dictionary listed = _page(presets, p_args);
		if (!problem.is_empty()) {
			listed["problem"] = problem;
		}
		return listed;
	}
	int rebuilt = 0;
	const bool verify = p_args.get("verify_checksums", false);
	Array entries = _index_assets(rebuilt, verify);
	const bool nodes = bool(p_args.get("include_nodes", false)) || String(p_args.get("type", String())) == "glb_node";
	if (nodes) {
		_append_nodes(entries, p_args.get("source", String()));
	}
	Array matches;
	for (int i = 0; i < entries.size(); i++) {
		if (_matches(entries[i], p_args)) {
			matches.push_back(entries[i]);
		}
	}
	Dictionary result = _page(matches, p_args);
	result["reindexed"] = rebuilt;
	// Import status is checked for the returned page only; a pack shared by many props once.
	HashMap<String, String> statuses;
	Array items = result["items"];
	for (int i = 0; i < items.size(); i++) {
		Dictionary item = items[i];
		const String model = _dict(item.get("source", Variant())).get("glb", String());
		const String file = model.is_empty() ? String(item["path"]) : model;
		if (!statuses.has(file)) {
			statuses[file] = import_status(file, verify);
		}
		item["import"] = statuses[file];
	}
	return result;
}

Dictionary StudioAI::get_texture_catalog(const Dictionary &p_args) {
	const Dictionary cache = _load_cache("texture_cache.json");
	Dictionary next;
	bool changed = false;
	int rebuilt = 0;
	PackedStringArray files;
	_walk("res://", String("png,jpg,jpeg,webp,tga,exr,hdr,svg").split(","), String("addons").split(","), files, 0);
	Array all;
	for (const String &path : files) {
		const String stamp = _stamp(path);
		const Dictionary old = _dict(cache.get(path, Variant()));
		Dictionary record;
		if (!old.is_empty() && String(old.get("stamp", "")) == stamp) {
			record = old;
		} else {
			record["stamp"] = stamp;
			record["entry"] = _texture_entry(path);
			changed = true;
			rebuilt++;
		}
		next[path] = record;
		all.push_back(record["entry"]);
	}
	if (changed || next.size() != cache.size()) {
		_save_cache("texture_cache.json", next);
	}

	const String name = p_args.get("name", String());
	const String type = p_args.get("type", String());
	const String set_name = p_args.get("set", String());
	Array matches;
	for (int i = 0; i < all.size(); i++) {
		const Dictionary entry = all[i];
		if ((name.is_empty() || String(entry["name"]).containsn(name)) && (type.is_empty() || type == String(entry["type"])) && (set_name.is_empty() || String(entry["set"]).containsn(set_name))) {
			matches.push_back(entry);
		}
	}
	Dictionary result = _page(matches, p_args);
	result["reindexed"] = rebuilt;
	Array items = result["items"];
	for (int i = 0; i < items.size(); i++) {
		Dictionary item = items[i];
		item["import"] = import_status(item["path"]);
	}

	if (bool(p_args.get("write", false))) {
		// The whole catalog, sets grouped, for tools that read the file instead of calling this.
		Dictionary sets;
		for (int i = 0; i < all.size(); i++) {
			const Dictionary entry = all[i];
			const String key = entry["set"];
			if (key.is_empty()) {
				continue;
			}
			Dictionary maps = sets.get(key, Dictionary());
			maps[entry["type"]] = entry["path"];
			sets[key] = maps;
		}
		Dictionary catalog;
		catalog["schema_version"] = SCHEMA_VERSION;
		catalog["count"] = all.size();
		catalog["textures"] = all;
		catalog["sets"] = sets;
		DirAccess::make_dir_recursive_absolute("res://data");
		Ref<FileAccess> file = FileAccess::open("res://data/texture_catalog.json", FileAccess::WRITE);
		if (file.is_null()) {
			result["ok"] = false;
			result["error"] = "Can't write res://data/texture_catalog.json.";
			return result;
		}
		file->store_string(JSON::stringify(catalog, "\t", false) + "\n");
		result["written"] = "res://data/texture_catalog.json";
	}
	return result;
}
