/**************************************************************************/
/*  studio_problem_checker.h                                              */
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

#include "scene/gui/dialogs.h"

class Label;
class TabContainer;
class Tree;

// Studio > Problems: scans the installment's files for broken links, missing files and malformed
// data (see STUDIO_SPEC.md, "Problem Checker decisions") and lists them. Double-clicking a problem
// asks the Studio plugin to show it on its tab.
class StudioProblemChecker : public AcceptDialog {
	GDCLASS(StudioProblemChecker, AcceptDialog);

	Array problems; // The last scan().
	Callable reveal_callback; // (problem Dictionary): show the problem's tab and item.
	Tree *problem_tree = nullptr;
	Label *summary_label = nullptr;
	// Stage 4D Part 2: the Chapter Manifest & Notes Index tab.
	TabContainer *tabs = nullptr;
	Tree *manifest_tree = nullptr;
	Label *manifest_label = nullptr;
	Array manifest_targets; // Reveal targets, by the manifest items' metadata.

	void _rebuild_tree();
	void _rebuild_manifest();
	void _manifest_activated();
	void _reveal_target(const Dictionary &p_target);
	void _item_activated();
	void _reveal_index(int p_index); // Deferred from _item_activated(), outside the Tree's input.
	void _custom_action(const StringName &p_action);

protected:
	void _notification(int p_what);

public:
	// Every problem: {severity: "error" or "warning", message, tab ("story", "maps", "events",
	// "dialogue", "characters", "database" or "cutscenes"), path, and where there is one: kind_key +
	// entity_id (Story / Maps), command (Events), line (Dialogue, 0-based), character_id (Characters)}.
	static Array scan();
	// The problems of one res://scenes or res://maps file, without scanning events, dialogue or data.
	static Array scan_area(const String &p_path);
	// Stage 4D Part 2: per chapter, every scene, map, event and dialogue, plus a notes index (dialogue
	// "# Note:" lines, event notes and comments, Database notes). Rows: {chapter, kind, text, detail,
	// target}, where target is a reveal Dictionary like a problem's. Chapter -1: no chapter found.
	static Array build_manifest();

	// Scans again and refreshes the list. Returns the number of errors and warnings found.
	int rescan();
	int get_error_count() const;
	void set_reveal_callback(const Callable &p_callback);

	StudioProblemChecker();
};
