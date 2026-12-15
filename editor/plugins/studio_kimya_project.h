/**************************************************************************/
/*  studio_kimya_project.h                                                */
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

#include "core/string/ustring.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// The Kimya project file, res://data/kimya_project.json (see KIMYA_SPEC.md, "Project").
// The output is a Dictionary {preset, format, fps, width, height}; the file stores the values, not just the preset.
namespace StudioKimyaProject {
inline constexpr const char *PATH = "res://data/kimya_project.json";

// The built-in output presets, in menu order: cutscene (ogv, 12 fps), mv_24 (mp4, 24), mv_30 (mp4, 30).
int get_preset_count();
String get_preset_id(int p_index);
String get_preset_label(int p_index); // Translated, for the preset menu.
int find_preset(const String &p_id); // -1 when unknown.

// Every value at its cutscene default (1920x1080).
Dictionary get_default_output();
// Even, and 16 to 7680 (H.264 yuv420p).
bool is_valid_size(int p_size);
// p_output with p_preset's format and fps; width and height are kept.
Dictionary apply_preset(const Dictionary &p_output, const String &p_preset);

bool exists();
// The file's output. Missing or invalid values use the cutscene default. An unreadable file gives the
// defaults and sets r_error (the file is left alone); a missing file is not an error.
Dictionary read_output(String &r_error);
// Writes p_output (every value validated) into the file, keeping its other keys when it can be read.
// Returns an error message, or "".
String write_output(const Dictionary &p_output);
// Creates res://shots, res://puppets, res://renders and the file with the defaults. Never overwrites.
// Returns an error message, or "".
String initialize();

// Import from Project (Phase 7, see KIMYA_SPEC.md "Import from Project"): characters, props and sets copied from
// another Shika or Kimya project, with every file they name, so this project stays self-contained.
inline constexpr const char *IMPORTED_DIR = "res://assets/imported";
bool is_project_folder(const String &p_dir); // Holds project.godot.
// The other project's characters (data/characters.json), props (props/*.json, props/**/*.glb) and sets
// (scenes/*.json): [{kind: "character" | "prop" | "set", id, name, file (absolute), needs: ["prop:<id>",
// "character:<id>"], exists (the ID is already here)}].
Array scan_project(const String &p_dir, String &r_error);
// Copies p_items (entries of scan_project) in. Definitions keep their IDs (res://props, res://scenes, merged
// into res://data/characters.json); every res:// file they name is copied to
// res://assets/imported/<project>/<its path> and the text rewritten. IDs already here are skipped unless
// p_replace. One line per item (and per problem) goes into r_report. Returns how many were imported.
int import_items(const String &p_dir, const Array &p_items, bool p_replace, PackedStringArray &r_report);
// A file dropped from the OS, as a res:// path: files already in the project are used in place, others are copied
// to res://assets/imported/<p_subfolder> (an identical copy is reused). "" with r_error when it can't be copied.
// Videos and audio use "media"; images (ImagePlane, ImageOverlay) pass "" for res://assets/imported itself.
String import_media(const String &p_file, String &r_error, const String &p_subfolder = "media");
// Whether the file is a picture Nodes takes for ImagePlane / ImageOverlay: png, jpg, jpeg or webp.
bool is_image_file(const String &p_file);

// Autosave (see KIMYA_SPEC.md, "Autosave"): copies of unsaved files with a manifest.json, in a folder the editor
// doesn't scan.
inline constexpr const char *AUTOSAVE_DIR = "res://data/.autosave";
// Replaces the snapshots with p_entries [{kind: "shot" | "timeline", source, data}]; an empty list clears them.
String write_autosave(const Array &p_entries);
// The manifest's entries whose snapshot is newer than the file it copies.
Array read_autosave();
// Copies each entry's snapshot over its source, keeping what was there as <snapshot>.before_restore.
String restore_autosave(const Array &p_entries);
void clear_autosave(); // Removes the snapshots and the manifest; the .before_restore copies stay.
} // namespace StudioKimyaProject
