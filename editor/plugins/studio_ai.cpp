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
	{ "get_asset_catalog", "Props, models and GLB nodes, filtered and paged.", "name:string,tag:string,type:string,source:string,min_size:array,max_size:array,include_nodes:boolean,offset:integer,limit:integer" },
	{ "get_texture_catalog", "Textures with resolution, type, PBR set and import status.", "name:string,type:string,set:string,offset:integer,limit:integer,write:boolean" },
	{ "validate_scene", "Read-only diagnostics for a scene.", "target:string" },
	{ "validate_map", "Read-only diagnostics for a map.", "target:string" },
	{ "validate_prop", "Read-only diagnostics for a prop.", "target:string" },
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
	return _fail(vformat("Unknown tool \"%s\".", p_tool));
}

void StudioAI::_bind_methods() {
	ClassDB::bind_static_method("StudioAI", D_METHOD("list_tools"), &StudioAI::list_tools);
	ClassDB::bind_static_method("StudioAI", D_METHOD("run_tool", "tool", "args"), &StudioAI::run_tool);
}
