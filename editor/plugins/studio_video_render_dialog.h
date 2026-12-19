/**************************************************************************/
/*  studio_video_render_dialog.h                                          */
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

class Button;
class CheckBox;
class FileDialog;
class Label;
class LineEdit;
class ProgressBar;
class SpinBox;
class Timer;

// "Render Video..." for one saved event: settings, progress and cancel around the render_event_video tool.
// It reads the event file for its defaults and never writes it. Closing the window leaves a render running.
class StudioVideoRenderDialog : public AcceptDialog {
	GDCLASS(StudioVideoRenderDialog, AcceptDialog);

	String event_id;
	String job_id;

	Label *title_label = nullptr;
	LineEdit *area_edit = nullptr;
	SpinBox *fps_spin = nullptr;
	SpinBox *width_spin = nullptr;
	SpinBox *height_spin = nullptr;
	SpinBox *start_spin = nullptr;
	SpinBox *end_spin = nullptr;
	SpinBox *seconds_spin = nullptr;
	CheckBox *ui_check = nullptr;
	LineEdit *output_edit = nullptr;
	FileDialog *folder_dialog = nullptr;
	ProgressBar *progress = nullptr;
	Label *status_label = nullptr;
	Button *render_button = nullptr;
	Button *cancel_button = nullptr;
	Timer *poll_timer = nullptr;

	Dictionary _arguments() const;
	void _browse_pressed();
	void _folder_selected(const String &p_folder);
	void _estimate_pressed();
	void _render_pressed();
	void _cancel_pressed();
	void _poll();
	void _set_running(bool p_running);

public:
	void open_for(const String &p_event_id);

	StudioVideoRenderDialog();
};
