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
#include "core/variant/dictionary.h"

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
} // namespace StudioKimyaProject
