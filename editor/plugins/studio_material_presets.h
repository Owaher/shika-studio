#pragma once

#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// Linked material presets (see STUDIO_SPEC.md, "Material presets"). The GDScript twin is
// res://runtime/core/material_presets.gd; keep the two alike.
//
// A preset is {schema_version, id, name, material}. "material" is partial: it holds only the keys the preset
// decides, so a part keeps its own value for every other key. Built-ins are texture-free. A file
// res://data/materials/<id>.json adds a preset, or, under a built-in's ID, is merged over that built-in.
//
// A part material links a preset with "preset": id. Its flat keys stay a full snapshot, used when the preset
// is missing; "preset_overrides" lists the keys where the part's own value wins. "face_presets"
// {face: id} links a preset to one face of a box or wedge.
namespace StudioMaterialPresets {

static constexpr const char *PRESETS_DIR = "res://data/materials";

// The material keys a preset may hold (never face_textures, face_presets or the link keys).
PackedStringArray get_keys();
// Lowercase a-z, 0-9 and _, at least one character.
bool is_valid_id(const String &p_id);
bool is_builtin(const String &p_id);
String path_for_id(const String &p_id);

// {id, name, builtin, material, path?} or empty when there's no such preset. The file is reparsed only when
// its modified time or size changed. Never scans the folder.
Dictionary find(const String &p_id);
// Built-ins first (with their file overrides), then the project's own, sorted by ID. r_problem names the
// first unreadable file.
Array list(String *r_problem = nullptr);

// The snapshot with its linked preset applied: preset keys replace the snapshot's, except those named in
// "preset_overrides". With p_face, face_presets[p_face] is then applied on top. A missing preset changes
// nothing. The result is not normalized; the prop builder does that.
Dictionary resolve(const Dictionary &p_material, const String &p_face = String());
// A part material linked to p_id, its snapshot updated and its overrides cleared.
void assign(Dictionary &r_material, const String &p_id);
// Bakes the preset's values into the snapshot and removes the link.
void detach(Dictionary &r_material);
// Records that the part's own value of p_key wins over its preset. Does nothing without a preset.
void mark_override(Dictionary &r_material, const String &p_key);
// Takes p_key back from the preset (every key when p_key is empty).
void reset_override(Dictionary &r_material, const String &p_key = String());
// Copies the preset's current values into the snapshot's non-overridden keys, so an old build and a later
// missing preset still look right. Does nothing without a preset.
void refresh_snapshot(Dictionary &r_material);

// Writes res://data/materials/<id>.json with the preset-able keys of p_material. Returns an error message,
// or an empty string.
String save(const String &p_id, const String &p_name, const Dictionary &p_material);
// A free ID for a new preset called p_name.
String make_id(const String &p_name);
// Forgets parsed files.
void clear_cache();

} // namespace StudioMaterialPresets
