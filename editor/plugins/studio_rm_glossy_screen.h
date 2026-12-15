/**************************************************************************/
/*  studio_rm_glossy_screen.h                                             */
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

// rm-studio branch only (Reality's Mirage). Never port this file to main, which stays game-agnostic.

#include "scene/gui/control.h"

class ColorRect;
class NinePatchRect;
class PanelContainer;
class ShaderMaterial;

// The RM glossy screen in the Studio's dialogue boxes: the native twin of the game's
// res://runtime/ui/glossy_screen_panel.gd (GlossyScreenPanel), same layers, defaults and formulas.
//   Back   the box's 9-slice `image` (tiled); with no image, a flat dark navy fill
//   Light  res://runtime/ui/glossy_screen_glow.gdshader (the project's own), inset by slice_*
//   Front  a code-drawn double-line grid inside the slice_* insets, or the box's 9-slice `front_image`
// A box is glossy when its `glossy_screen` key says so, else when it has front_image / glow / grid or is
// RM_SCREEN. The Dialogue tab preview, the Event Previewer and the Play tab call apply() right after
// styling their box (lines marked "rm-studio only").
class StudioRmGlossyScreen : public Control {
	GDCLASS(StudioRmGlossyScreen, Control);

	NinePatchRect *back = nullptr;
	ColorRect *light = nullptr;
	Control *front = nullptr;
	NinePatchRect *front_image = nullptr;
	Ref<ShaderMaterial> material;
	Dictionary box;
	int slices[4] = { 0, 0, 0, 0 };
	real_t scale = 1.0;
	PanelContainer *host = nullptr;

	void _fit_to_host();
	void _set_patch_margins(NinePatchRect *p_patch);
	void _on_light_resized();
	void _draw_grid();

protected:
	void _notification(int p_what);

public:
	static constexpr const char *SCREEN_ID = "RM_SCREEN";

	static bool is_glossy(const Dictionary &p_record, const String &p_id);
	// The box with every glossy setting filled in (glossy_screen, glow and grid over the defaults).
	static Dictionary load_screen_box(const String &p_box_id);
	// Shows the glossy screen behind p_host's children when box p_box_id is glossy (and gives p_host an
	// empty panel style keeping the box's margin_* x p_scale as padding), else hides it. Call it after
	// setting p_host's own panel style for the box.
	static void apply(PanelContainer *p_host, const String &p_box_id, real_t p_scale);

	void show_box(const Dictionary &p_box, real_t p_scale);

	StudioRmGlossyScreen();
};
