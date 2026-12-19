/**************************************************************************/
/*  studio_ai.h                                                           */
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

#include "core/object/ref_counted.h"

// Editor-only tools for AI authoring (see STUDIO_SPEC.md, "AI tools"). Every tool takes a Dictionary of
// arguments and returns a Dictionary; "ok" is false with "error" when the call itself failed. None of them
// changes authored project sources: the writes are caches under res://.godot (imports included), jobs and
// captures under res://.tmp/review, and the generated files a caller asks for (write_schemas,
// get_texture_catalog with "write").
//
// The MCP adapter and the command line both go through run_tool(), so they behave the same.
class StudioAI : public RefCounted {
	GDCLASS(StudioAI, RefCounted);

protected:
	static void _bind_methods();

public:
	static constexpr int SCHEMA_VERSION = 1;

	static Array list_tools(); // [{name, description, params}]
	static Dictionary run_tool(const String &p_tool, const Dictionary &p_args);
	// Drops every cached parse. Called when the editor types unregister, also in command-line runs.
	static void clear_caches();

	// studio_ai_schema.cpp
	static Dictionary get_engine_capabilities();
	static Dictionary get_schema(const String &p_name); // See get_schema_names().
	static PackedStringArray get_schema_names();
	static Dictionary write_schemas(const String &p_folder);

	// studio_ai_catalog.cpp
	static Dictionary get_asset_catalog(const Dictionary &p_args);
	static Dictionary get_texture_catalog(const Dictionary &p_args);
	// "ok", "missing", "unimported", "stale" or "error" for a source file. p_verify always compares the source's
	// checksum with the one the importer recorded, instead of trusting an import newer than its source.
	static String import_status(const String &p_path, bool p_verify = false);
	// The files a .glb / .gltf points to (textures, buffers), as res:// paths that exist.
	static PackedStringArray gltf_dependencies(const String &p_path);
	// Drops what is cached about these source files only.
	static void invalidate_paths(const PackedStringArray &p_paths);

	// studio_ai_import.cpp. In the editor the job runs one file per tick; elsewhere it is done on return.
	static Dictionary import_assets(const Dictionary &p_args);
	static Dictionary get_import_job(const String &p_job_id);
	static Dictionary cancel_import_job(const String &p_job_id);
	static void clear_import_jobs();

	// studio_ai_render.cpp. The render runs in a separate windowed process (runtime/tools/ai/render_area.gd).
	static Dictionary render(const Dictionary &p_args, bool p_single);
	static Dictionary get_job_status(const Dictionary &p_args); // Import and render jobs.
	static Dictionary cancel_job(const Dictionary &p_args);
	static String resolve_area(const String &p_area); // A scene or map ID or res:// path; "" when there is none.
	static Dictionary fail(const String &p_code, const String &p_message); // {ok: false, code, error}.
	// Writes the request and starts p_script in a windowed off-screen process; one such job at a time.
	static Dictionary start_job(const String &p_prefix, const String &p_script, const Dictionary &p_request, const Vector<String> &p_engine_args);

	// studio_ai_inspect.cpp
	static Dictionary inspect_scene_3d(const Dictionary &p_args);

	// studio_ai_preview.cpp
	static Dictionary preview_event(const Dictionary &p_args);
	static void remove_sandbox(const String &p_path); // A preview's temporary user:// folder.

	// studio_ai_video.cpp. runtime/tools/ai/video_run.gd renders an event to PNG frames and an .ogv.
	static Dictionary render_event_video(const Dictionary &p_args);
	static Dictionary get_video_schema(); // The event "render" block.

	// studio_ai_reload.cpp
	static Dictionary reload_scene_live(const Dictionary &p_args);

	// studio_ai_validate.cpp
	static Dictionary validate_area(const Dictionary &p_args, const String &p_folder); // p_folder "" accepts scenes and maps.
	static Dictionary validate_prop(const Dictionary &p_args);
};
