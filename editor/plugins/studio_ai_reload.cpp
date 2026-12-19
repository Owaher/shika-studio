/**************************************************************************/
/*  studio_ai_reload.cpp                                                */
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

#include "studio_ai.h"

#include "editor/plugins/studio_editor_plugin.h"

// reload_scene_live: asks the open Studio to take a changed file from disk. The editor that has it open does
// the work (StudioScene3DEditor::reload_live), and never drops unsaved edits without being told to.

Dictionary StudioAI::reload_scene_live(const Dictionary &p_args) {
	StudioEditorPlugin *studio = StudioEditorPlugin::get_singleton();
	if (!studio) {
		return fail("EDITOR_REQUIRED", "reload_scene_live works on the open Studio editor, not from the command line.");
	}
	const String mode = p_args.get("mode", "safe");
	if (mode != "safe" && mode != "take_disk" && mode != "keep_mine") {
		return fail("BAD_ARGUMENTS", "mode is \"safe\", \"take_disk\" or \"keep_mine\".");
	}
	return studio->ai_reload(p_args);
}
