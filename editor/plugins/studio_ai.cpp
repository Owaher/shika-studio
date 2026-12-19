/**************************************************************************/
/*  studio_ai.cpp                                                         */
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

#include "core/object/class_db.h"

namespace {

struct ToolInfo {
	const char *name;
	const char *description;
	const char *params; // "name:type" pairs, comma-separated.
};

const ToolInfo TOOLS[] = {
	{ "get_engine_capabilities", "Engine and Studio versions, renderer, supported features and tools.", "" },
	{ "get_scene_schema", "Fields of a 3D Side Scroll scene (res://scenes).", "" },
	{ "get_map_schema", "Fields of a 3D map (res://maps).", "" },
	{ "get_prop_schema", "Fields of a prop file (res://props).", "" },
	{ "get_schema", "One schema by name: scene, map, prop, material, environment, event_commands.", "name:string" },
	{ "write_schemas", "Writes every schema to a folder (default res://data/ai).", "folder:string" },
	{ "get_asset_catalog", "Props, models and GLB nodes, filtered and paged.", "name:string,tag:string,type:string,source:string,min_size:array,max_size:array,include_nodes:boolean,offset:integer,limit:integer,verify_checksums:boolean" },
	{ "get_texture_catalog", "Textures with resolution, type, PBR set and import status.", "name:string,type:string,set:string,offset:integer,limit:integer,write:boolean" },
	{ "validate_scene", "Read-only diagnostics for a scene.", "target:string" },
	{ "validate_map", "Read-only diagnostics for a map.", "target:string" },
	{ "validate_prop", "Read-only diagnostics for a prop.", "target:string" },
	{ "import_assets", "Imports the listed new or changed files only. Returns a job.", "paths:array,force:boolean" },
	{ "refresh_assets", "Alias of import_assets.", "paths:array,force:boolean" },
	{ "render_camera_marker", "Captures a scene or map from its camera, a marker or a temporary camera. Returns a job.", "area:string,marker_id:string,camera:object,resolution:array,output_dir:string,settle_frames:integer,include_post_processing:boolean,include_player:boolean,include_ui:boolean,include_weather:boolean,rendering_method:string,rendering_driver:string,allow_uniform:boolean,timeout_sec:integer,wind_time:number" },
	{ "render_all_camera_angles", "Captures main, top, front, side, marker and contact sheet images. Returns a job.", "area:string,marker_id:string,camera:object,resolution:array,output_dir:string,settle_frames:integer,include_post_processing:boolean,include_player:boolean,include_ui:boolean,include_weather:boolean,rendering_method:string,rendering_driver:string,allow_uniform:boolean,timeout_sec:integer,views:array,bounds_mode:string,bounds:object,wind_time:number" },
	{ "get_job_status", "State, progress and result of an import or render job.", "job_id:string" },
	{ "cancel_job", "Stops an import, render or preview job.", "job_id:string" },
	{ "inspect_scene_3d", "Objects, boxes, materials, lights and spatial queries of a 3D scene or map.", "area:string,ids:array,kinds:array,name:string,region:object,marker_id:string,visible_only:boolean,include:array,offset:integer,limit:integer,queries:array" },
	{ "preview_event", "Plays an event in a 3D area and returns a trace and captures. Returns a job.", "area:string,event:string,commands:array,backend:string,seed:integer,max_frames:integer,capture:object,choices:array,dialogue_frames:integer,state:object,inspect_ids:array,resolution:array,include_ui:boolean,output_dir:string" },
	{ "render_event_video", "Renders an event to PNG frames and an .ogv video. Returns a job.", "event:string,area:string,fps:integer,resolution:array,start_command:integer,end_command:integer,max_seconds:number,include_ui:boolean,seed:integer,dialogue_seconds:number,choices:array,output_dir:string,dry_run:boolean" },
	{ "reload_scene_live", "Takes a file changed on disk into the open Studio without losing unsaved edits.", "path:string,mode:string,dry_run:boolean,open:boolean" },
};

Dictionary _fail(const String &p_error) {
	Dictionary result;
	result["ok"] = false;
	result["error"] = p_error;
	return result;
}

} // namespace

Array StudioAI::list_tools() {
	Array result;
	for (const ToolInfo &tool : TOOLS) {
		Dictionary entry;
		entry["name"] = tool.name;
		entry["description"] = tool.description;
		Dictionary params;
		for (const String &pair : String(tool.params).split(",", false)) {
			params[pair.get_slice(":", 0)] = pair.get_slice(":", 1);
		}
		entry["params"] = params;
		result.push_back(entry);
	}
	return result;
}

Dictionary StudioAI::run_tool(const String &p_tool, const Dictionary &p_args) {
	if (p_tool == "get_engine_capabilities") {
		return get_engine_capabilities();
	}
	if (p_tool == "get_scene_schema") {
		return get_schema("scene");
	}
	if (p_tool == "get_map_schema") {
		return get_schema("map");
	}
	if (p_tool == "get_prop_schema") {
		return get_schema("prop");
	}
	if (p_tool == "get_schema") {
		return get_schema(p_args.get("name", String()));
	}
	if (p_tool == "write_schemas") {
		return write_schemas(p_args.get("folder", "res://data/ai"));
	}
	if (p_tool == "get_asset_catalog") {
		return get_asset_catalog(p_args);
	}
	if (p_tool == "get_texture_catalog") {
		return get_texture_catalog(p_args);
	}
	if (p_tool == "validate_scene") {
		return validate_area(p_args, "res://scenes");
	}
	if (p_tool == "validate_map") {
		return validate_area(p_args, "res://maps");
	}
	if (p_tool == "validate_prop") {
		return validate_prop(p_args);
	}
	if (p_tool == "import_assets" || p_tool == "refresh_assets") {
		return import_assets(p_args);
	}
	if (p_tool == "render_camera_marker") {
		return render(p_args, true);
	}
	if (p_tool == "render_all_camera_angles") {
		return render(p_args, false);
	}
	if (p_tool == "get_job_status") {
		return get_job_status(p_args);
	}
	if (p_tool == "cancel_job") {
		return cancel_job(p_args);
	}
	if (p_tool == "inspect_scene_3d") {
		return inspect_scene_3d(p_args);
	}
	if (p_tool == "preview_event") {
		return preview_event(p_args);
	}
	if (p_tool == "render_event_video") {
		return render_event_video(p_args);
	}
	if (p_tool == "reload_scene_live") {
		return reload_scene_live(p_args);
	}
	return _fail(vformat("Unknown tool \"%s\".", p_tool));
}

void StudioAI::_bind_methods() {
	ClassDB::bind_static_method("StudioAI", D_METHOD("list_tools"), &StudioAI::list_tools);
	ClassDB::bind_static_method("StudioAI", D_METHOD("run_tool", "tool", "args"), &StudioAI::run_tool);
}
