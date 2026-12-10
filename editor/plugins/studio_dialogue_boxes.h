/**************************************************************************/
/*  studio_dialogue_boxes.h                                               */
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
#include "scene/resources/style_box.h"

// Dialogue boxes (see STUDIO_SPEC.md, "Dialogue boxes"): the Database's Dialogue Boxes registry
// (res://data/dialogue_boxes.json) and the `& <BOX_ID>` dialogue script line, shared by the Database preview,
// the Dialogue tab preview, the Event Previewer and the Play tab. res://runtime/core/dialogue_boxes.gd is its
// runtime twin.
//
// Every surface keeps its own code-drawn StyleBoxFlat and passes it in as p_default: a box with no image (or
// an image that can't be loaded, or an ID that isn't registered) draws exactly that. A box with an image is a
// 9-slice StyleBoxTexture.
namespace StudioDialogueBoxes {

inline constexpr const char *DEFAULT_ID = "DEFAULT";
inline constexpr int DEFAULT_SLICE = 16; // Texture pixels.
inline constexpr int DEFAULT_MARGIN = 12; // Game pixels.

// Side-indexed keys (SIDE_LEFT, SIDE_TOP, SIDE_RIGHT, SIDE_BOTTOM).
extern const char *const SLICE_KEYS[4];
extern const char *const MARGIN_KEYS[4];

// The editor's code-drawn dialogue box, unchanged from the Dialogue tab and Play tab boxes: navy at 92%, a
// 2 px light border, 6 px corners and 12 px padding (all x EDSCALE). The Event Previewer keeps its own
// smaller box; the runtime's is in dialogue_box.gd.
Ref<StyleBox> make_editor_default_style();
// True for an `& <BOX_ID>` line; r_id gets the ID in uppercase.
bool parse_directive(const String &p_line, String &r_id);
// The built-in DEFAULT row: no image (the code-drawn box), the default slices and margins, a white tint.
Dictionary make_default_row();
// Upper-case letters, digits and _, not starting with a digit.
bool is_valid_id(const String &p_id);
// The registry row with this ID (case-insensitive), or an empty Dictionary.
Dictionary find(const String &p_id);
// DEFAULT, or a registered ID.
bool is_known(const String &p_id);
// DEFAULT first, then every other registered ID in file order.
PackedStringArray list_ids();
// p_default when p_box has no loadable image, else a 9-slice StyleBoxTexture. Slices are texture pixels;
// margins are game pixels, multiplied by p_scale (EDSCALE in the editor).
Ref<StyleBox> make_style(const Dictionary &p_box, const Ref<StyleBox> &p_default, real_t p_scale);
Ref<StyleBox> style_for(const String &p_id, const Ref<StyleBox> &p_default, real_t p_scale);

} // namespace StudioDialogueBoxes
