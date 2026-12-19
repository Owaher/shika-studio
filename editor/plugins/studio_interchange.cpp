/**************************************************************************/
/*  studio_interchange.cpp                                                */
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

#include "studio_interchange.h"

#include "core/string/char_utils.h"
#include "core/string/char_utils.h"
#include "editor/plugins/studio_prop_shapes.h"
#include "editor/plugins/studio_scene3d_builder.h"

namespace StudioInterchange {

static constexpr const char *REQUIRES_KEY = "studio_requires";
// Sorted. Adding a name here also means adding it to interchange.gd and STUDIO_SPEC.md.
static constexpr const char *FEATURES[] = { "decal_3d", "foliage", "geometry_shapes", "path_shape", "reflection_probe", "scatter_3d", "sprite3d", "terrain_3d", "wind" };

static Dictionary _dict(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value) : Dictionary();
}

static Array _array(const Variant &p_value) {
	return p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array();
}

static void _add(PackedStringArray &r_found, const String &p_name) {
	if (!r_found.has(p_name)) {
		r_found.push_back(p_name);
	}
}

static void _scan_material(const Variant &p_material, PackedStringArray &r_found) {
	if (_dict(_dict(p_material).get("foliage", Variant())).get("enabled", false).booleanize()) {
		_add(r_found, "foliage");
	}
}

static void _scan_parts(const Variant &p_parts, PackedStringArray &r_found) {
	for (const Variant &value : _array(p_parts)) {
		const Dictionary part = _dict(value);
		const String shape = part.get("shape", "");
		if (shape == "path") {
			_add(r_found, "path_shape");
		} else if (shape == "frame" || shape == "tube" || shape == "elbow" || shape == "arch" || shape == "stairs" || shape == "railing") {
			_add(r_found, "geometry_shapes");
		} else if (shape == "box" && !StudioPropShapes::normalize_params(shape, part.get("shape_params", Variant())).is_empty()) {
			_add(r_found, "geometry_shapes"); // A bevelled box.
		}
		_scan_material(part.get("material", Variant()), r_found);
	}
}

PackedStringArray get_known_features() {
	PackedStringArray names;
	for (const char *name : FEATURES) {
		names.push_back(name);
	}
	return names;
}

PackedStringArray compute_requires(const Dictionary &p_doc) {
	PackedStringArray found;
	_scan_parts(p_doc.get("parts", Variant()), found); // A prop.
	if (_dict(_dict(p_doc.get("environment", Variant())).get("wind", Variant())).get("enabled", false).booleanize()) {
		_add(found, "wind");
	}
	const Array sprite_keys = StudioScene3D::sprite_settings(Dictionary()).keys();
	for (const Variant &value : _array(p_doc.get("objects", Variant()))) {
		const Dictionary object = _dict(value);
		const String kind = object.get("kind", "");
		if (kind == "decal_3d" || kind == "scatter_3d" || kind == "terrain_3d" || kind == "reflection_probe") {
			_add(found, kind);
		} else if (kind == "sprite_2d" || kind == "npc" || kind == "player_spawn") {
			for (const Variant &key : sprite_keys) {
				if (object.has(key)) {
					_add(found, "sprite3d");
					break;
				}
			}
		}
		_scan_parts(_dict(object.get("prop", Variant())).get("parts", Variant()), found);
		_scan_material(object.get("material", Variant()), found);
	}
	found.sort();
	return found;
}

void stamp_requires(Dictionary &r_doc) {
	PackedStringArray names = compute_requires(r_doc);
	const PackedStringArray known = get_known_features();
	// A newer build's names survive a save here.
	for (const Variant &value : _array(r_doc.get(REQUIRES_KEY, Variant()))) {
		if (value.get_type() == Variant::STRING && !known.has(value)) {
			_add(names, value);
		}
	}
	names.sort();
	if (names.is_empty()) {
		r_doc.erase(REQUIRES_KEY);
		return;
	}
	Array stored;
	for (const String &name : names) {
		stored.push_back(name);
	}
	r_doc[REQUIRES_KEY] = stored;
}

bool is_absolute_path(const String &p_text) {
	if (p_text.length() >= 3 && is_ascii_alphabet_char(p_text[0]) && p_text[1] == ':' && (p_text[2] == '/' || p_text[2] == '\\')) {
		return true;
	}
	return p_text.begins_with("\\\\") || p_text.begins_with("file://") || p_text.begins_with("/home/") || p_text.begins_with("/Users/");
}

} // namespace StudioInterchange
