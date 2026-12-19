/**************************************************************************/
/*  studio_theme.h                                                        */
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

#include "scene/main/node.h"

class Control;
class Label;

// The Studio's one Theme, set on its root control so every page, rebuilt inspector and child dialog inherits it:
// no blue focus outlines, and four text tiers.
//   1 Section header  13.5 bold   #F2F4F8   type variation "StudioHeader"
//   2 Row label, tab  12          #B4BAC6   the default
//   3 Value, timecode 12 mono     #E6EAF0   "StudioValue"
//   4 Metadata, hint  10.5        #788091   "StudioMeta"
namespace StudioTheme {
void apply(Control *p_root);

int header_font_size();
int value_font_size();
int meta_font_size();
Color header_color();
Color label_color();
Color value_color();
Color meta_color();

void make_header(Label *p_label);
void make_value(Label *p_label);
void make_meta(Label *p_label);
} // namespace StudioTheme

// Gives the keyboard back after Enter or Esc in any text field under p_root, so Left / Right keep stepping frames.
// In a multi-line field only Esc does: Enter adds a line.
class StudioFocusRelease : public Node {
	GDCLASS(StudioFocusRelease, Node);

	ObjectID root_id;

public:
	virtual void input(const Ref<InputEvent> &p_event) override;

	void set_root(const Control *p_root);
	StudioFocusRelease();
};
