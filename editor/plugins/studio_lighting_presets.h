#pragma once

#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// Lighting & atmosphere presets for 3D scenes and maps (see STUDIO_SPEC.md, "Lighting presets").
// A preset is {id, name, environment {background_color, ambient_color, ambient_energy, fog, sky, glow},
// sun {rotation_deg, color, energy, shadow_enabled}, camera {dof}}; "sun" and "camera" may be missing. The
// optional settings (StudioScene3D::optional_environment(), the fog extras and camera.dof) change a scene only
// when the preset has them. The built-in presets live here
// and can't be changed; the project's own are in res://data/lighting_presets.json:
//   {"schema_version": 1, "presets": [<preset>, ...]}
// Applying one copies its values into the scene (a scene doesn't remember which preset it came from).
namespace StudioLightingPresets {

static constexpr const char *PRESETS_PATH = "res://data/lighting_presets.json";

// Built-ins first (with "builtin": true), then the file's presets. r_problem gets why the file couldn't be
// read, if it couldn't (its presets are left out then).
Array list(String *r_problem = nullptr);
Dictionary find(const String &p_id); // Empty if there's no such preset.
bool is_builtin(const String &p_id);

// A new preset from the scene's environment and its first directional light.
Dictionary capture(const Dictionary &p_scene, const String &p_id, const String &p_name);
// Copies the preset's environment over the scene's, and its sun onto the first directional light (adding a
// "Sun" if there's none). Other lights are left alone.
// p_reset_missing: also remove the optional settings the preset doesn't define.
void apply(Dictionary &r_scene, const Dictionary &p_preset, bool p_reset_missing = false);

// The project's own presets, and writing them back. write_user() returns the problem (empty on success).
Array load_user(String *r_problem = nullptr);
String write_user(const Array &p_presets);
// A free lowercase ID made from the name (never a built-in's or an existing preset's ID).
String make_id(const String &p_name, const Array &p_user_presets);

} // namespace StudioLightingPresets
