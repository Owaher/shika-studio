/**************************************************************************/
/*  studio_video_render_dialog.cpp                                        */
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

#include "studio_video_render_dialog.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_ai.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/file_dialog.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/spin_box.h"
#include "scene/main/timer.h"

namespace {

SpinBox *_spin(GridContainer *p_grid, const String &p_name, double p_min, double p_max, double p_step, const String &p_tooltip) {
	Label *label = memnew(Label);
	label->set_text(p_name);
	p_grid->add_child(label);
	SpinBox *spin = memnew(SpinBox);
	spin->set_min(p_min);
	spin->set_max(p_max);
	spin->set_step(p_step);
	spin->set_tooltip_text(p_tooltip);
	spin->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(spin);
	return spin;
}

LineEdit *_line(GridContainer *p_grid, const String &p_name, const String &p_placeholder) {
	Label *label = memnew(Label);
	label->set_text(p_name);
	p_grid->add_child(label);
	LineEdit *edit = memnew(LineEdit);
	edit->set_placeholder(p_placeholder);
	edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(edit);
	return edit;
}

} // namespace

Dictionary StudioVideoRenderDialog::_arguments() const {
	Dictionary args;
	args["event"] = event_id;
	if (!area_edit->get_text().strip_edges().is_empty()) {
		args["area"] = area_edit->get_text().strip_edges();
	}
	args["fps"] = int(fps_spin->get_value());
	Array resolution;
	resolution.push_back(int(width_spin->get_value()));
	resolution.push_back(int(height_spin->get_value()));
	args["resolution"] = resolution;
	args["start_command"] = int(start_spin->get_value());
	args["end_command"] = int(end_spin->get_value());
	args["max_seconds"] = seconds_spin->get_value();
	args["include_ui"] = ui_check->is_pressed();
	if (!output_edit->get_text().strip_edges().is_empty()) {
		args["output_dir"] = output_edit->get_text().strip_edges();
	}
	return args;
}

void StudioVideoRenderDialog::open_for(const String &p_event_id) {
	if (!job_id.is_empty()) {
		popup_centered(); // A render is running: show it.
		return;
	}
	event_id = p_event_id;
	const String path = String("res://events").path_join(event_id + ".json");
	const bool saved = FileAccess::exists(path);
	Dictionary event;
	if (saved) {
		const Variant data = JSON::parse_string(FileAccess::get_file_as_string(path));
		if (data.get_type() == Variant::DICTIONARY) {
			event = data;
		}
	}
	const Variant block = event.get("render", Dictionary());
	const Dictionary render = block.get_type() == Variant::DICTIONARY ? Dictionary(block) : Dictionary();
	const Variant size = render.get("resolution", Variant());
	const Array resolution = size.get_type() == Variant::ARRAY && Array(size).size() == 2 ? Array(size) : Array();

	title_label->set_text(saved ? vformat(TTR("Renders the saved file %s. Press Save All first if you edited the event."), path) : TTR("Save the event first: the render reads its file."));
	area_edit->set_text(render.get("area", String()));
	area_edit->set_placeholder(vformat(TTR("Preview Scene (%s)"), String(event.get("preview_scene", TTR("none")))));
	fps_spin->set_value(render.get("fps", 12));
	width_spin->set_value(resolution.is_empty() ? Variant(1920) : resolution[0]);
	height_spin->set_value(resolution.is_empty() ? Variant(1080) : resolution[1]);
	start_spin->set_value(render.get("start_command", 0));
	end_spin->set_value(render.get("end_command", -1));
	seconds_spin->set_value(render.get("max_seconds", 120));
	ui_check->set_pressed(render.get("include_ui", true));
	output_edit->set_placeholder(String("res://.tmp/video").path_join(event_id));
	progress->set_value(0);
	status_label->set_text(String());
	render_button->set_disabled(!saved);
	popup_centered(Size2(520, 0) * EDSCALE);
}

void StudioVideoRenderDialog::_browse_pressed() {
	folder_dialog->popup_file_dialog();
}

void StudioVideoRenderDialog::_folder_selected(const String &p_folder) {
	// A subfolder per event, so renders don't replace each other.
	output_edit->set_text(p_folder.path_join(event_id));
}

void StudioVideoRenderDialog::_estimate_pressed() {
	Dictionary args = _arguments();
	args["dry_run"] = true;
	const Dictionary result = StudioAI::run_tool("render_event_video", args);
	if (!bool(result.get("ok", false))) {
		status_label->set_text(result.get("error", String()));
		return;
	}
	status_label->set_text(vformat(TTR("Up to %d frames, about %s of PNGs; %s free."), int(result["max_frames"]),
			String::humanize_size(int64_t(result["estimate_bytes"])), String::humanize_size(int64_t(result["free_bytes"]))));
}

void StudioVideoRenderDialog::_render_pressed() {
	const Dictionary result = StudioAI::run_tool("render_event_video", _arguments());
	if (!bool(result.get("ok", false))) {
		status_label->set_text(result.get("error", String()));
		return;
	}
	job_id = result["job_id"];
	progress->set_value(0);
	status_label->set_text(TTR("Starting..."));
	_set_running(true);
	poll_timer->start();
}

void StudioVideoRenderDialog::_cancel_pressed() {
	Dictionary args;
	args["job_id"] = job_id;
	StudioAI::run_tool("cancel_job", args);
	status_label->set_text(TTR("Cancelling..."));
}

void StudioVideoRenderDialog::_set_running(bool p_running) {
	render_button->set_disabled(p_running);
	cancel_button->set_disabled(!p_running);
}

void StudioVideoRenderDialog::_poll() {
	Dictionary args;
	args["job_id"] = job_id;
	const Dictionary status = StudioAI::run_tool("get_job_status", args);
	const String state = status.get("state", String());
	const Dictionary done = status.get("progress", Dictionary());
	const int total = done.get("total", 0);
	if (total > 0) {
		progress->set_value(100.0 * int(done.get("done", 0)) / total);
		status_label->set_text(vformat(TTR("%s: %d frames"), String(done.get("stage", state)), int(done.get("done", 0))));
	}
	if (bool(status.get("ok", false)) && state != "done" && state != "failed" && state != "cancelled") {
		return;
	}
	poll_timer->stop();
	job_id = String();
	_set_running(false);
	const Dictionary result = status.get("result", Dictionary());
	if (state == "done") {
		progress->set_value(100);
		const String video = result.get("video", String());
		status_label->set_text(video.is_empty()
						? vformat(TTR("Frames are in %s. ffmpeg wasn't found: run the command in encode_command.txt."), String(result.get("output_dir", String())))
						: vformat(TTR("Video: %s"), video));
	} else if (state == "cancelled") {
		status_label->set_text(TTR("Cancelled. The frames so far are kept."));
	} else {
		const Dictionary error = status.get("error", Dictionary());
		status_label->set_text(String(error.get("message", status.get("error", TTR("The render failed.")))));
	}
}

StudioVideoRenderDialog::StudioVideoRenderDialog() {
	set_title(TTR("Render Video"));
	set_ok_button_text(TTR("Close"));

	VBoxContainer *box = memnew(VBoxContainer);
	add_child(box);
	title_label = memnew(Label);
	title_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	title_label->set_custom_minimum_size(Size2(480, 0) * EDSCALE);
	box->add_child(title_label);

	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	box->add_child(grid);
	area_edit = _line(grid, TTR("Area"), String());
	fps_spin = _spin(grid, TTR("Frames per second"), 10, 60, 1, String());
	width_spin = _spin(grid, TTR("Width"), 320, 1920, 2, String());
	height_spin = _spin(grid, TTR("Height"), 180, 1080, 2, String());
	start_spin = _spin(grid, TTR("First command"), 0, 100000, 1, TTR("Frames are kept from this command on. The event always runs from its start."));
	end_spin = _spin(grid, TTR("Last command"), -1, 100000, 1, TTR("-1: to the end of the event."));
	seconds_spin = _spin(grid, TTR("Longest (seconds)"), 1, 300, 1, String());
	grid->add_child(memnew(Control));
	ui_check = memnew(CheckBox);
	ui_check->set_text(TTR("Include HUD and dialogue"));
	grid->add_child(ui_check);
	output_edit = _line(grid, TTR("Output folder"), String());
	grid->add_child(memnew(Control));
	Button *browse = memnew(Button);
	browse->set_text(TTR("Browse..."));
	browse->connect(SceneStringName(pressed), callable_mp(this, &StudioVideoRenderDialog::_browse_pressed));
	grid->add_child(browse);

	progress = memnew(ProgressBar);
	box->add_child(progress);
	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	status_label->set_custom_minimum_size(Size2(480, 40) * EDSCALE);
	box->add_child(status_label);

	HBoxContainer *buttons = memnew(HBoxContainer);
	box->add_child(buttons);
	Button *estimate = memnew(Button);
	estimate->set_text(TTR("Check Size"));
	estimate->connect(SceneStringName(pressed), callable_mp(this, &StudioVideoRenderDialog::_estimate_pressed));
	buttons->add_child(estimate);
	render_button = memnew(Button);
	render_button->set_text(TTR("Render"));
	render_button->connect(SceneStringName(pressed), callable_mp(this, &StudioVideoRenderDialog::_render_pressed));
	buttons->add_child(render_button);
	cancel_button = memnew(Button);
	cancel_button->set_text(TTR("Cancel Render"));
	cancel_button->set_disabled(true);
	cancel_button->connect(SceneStringName(pressed), callable_mp(this, &StudioVideoRenderDialog::_cancel_pressed));
	buttons->add_child(cancel_button);

	folder_dialog = memnew(FileDialog);
	folder_dialog->set_access(FileDialog::ACCESS_FILESYSTEM);
	folder_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_DIR);
	folder_dialog->connect("dir_selected", callable_mp(this, &StudioVideoRenderDialog::_folder_selected));
	add_child(folder_dialog);

	poll_timer = memnew(Timer);
	poll_timer->set_wait_time(0.5);
	poll_timer->connect("timeout", callable_mp(this, &StudioVideoRenderDialog::_poll));
	add_child(poll_timer);
}
