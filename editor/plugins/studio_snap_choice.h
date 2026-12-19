/**************************************************************************/
/*  studio_snap_choice.h                                                  */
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

#include "core/templates/vector.h"
#include "scene/gui/box_container.h"

class OptionButton;
class StudioDragNumber;

// A snap dropdown: preset steps, then "Custom..." which shows a number box for any step in range. The
// choice and the custom number are remembered in the project's editor settings under p_key.
class StudioSnapChoice : public HBoxContainer {
	GDCLASS(StudioSnapChoice, HBoxContainer);

	Vector<double> presets;
	String key;
	OptionButton *option = nullptr;
	StudioDragNumber *custom = nullptr;

	void _option_selected(int p_index);
	void _custom_changed(double p_value);
	void _remember();

public:
	// Call once. p_suffix follows each preset's number; p_custom_default fills the number box at first.
	void setup(const double *p_presets, int p_count, double p_min, double p_max, double p_step, const String &p_suffix, double p_custom_default, const String &p_tooltip);
	// Switches to the remembered choice of p_key, else the preset p_default_index.
	void load(const String &p_key, int p_default_index);
	double get_value() const;

	StudioSnapChoice();
};
