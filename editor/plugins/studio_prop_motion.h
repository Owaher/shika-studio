#pragma once

#include "core/math/transform_3d.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// Transform Prop (the "transform_prop" event command; see STUDIO_SPEC.md, "Transform Prop"): moves, turns
// and scales a placed prop, tile or sprite over time. Shared by the Event Previewer and the Play tab;
// runtime/core/prop_motion.gd is the runtime's copy.
//
// A motion works on the area's in-memory copy of the object (its position, rotation_deg and scale), so
// whatever reads the object (nameplates, interaction, walk solids) follows it. Nothing is saved: the change
// lasts until the area is built again.
namespace StudioPropMotion {

struct Motion {
	String object_id;
	Vector3 from_position;
	Vector3 to_position;
	Vector3 from_rotation; // Degrees, blended per axis (so +360 turns a full circle).
	Vector3 to_rotation;
	Vector3 from_scale = Vector3(1, 1, 1);
	Vector3 to_scale = Vector3(1, 1, 1);
	Vector3 hinge; // Local metres from the prop's pivot that stay put while it turns and scales.
	real_t duration = 0;
	real_t time = 0;
	int ease = 0; // StudioCameraDirector::Ease.
	String collision = "keep"; // "keep", "disable" or "enable", applied when the motion ends.
	bool finished() const { return time >= duration; }
};

// The kinds Transform Prop can move: prop_3d, tile_3d and sprite_2d.
bool is_movable_kind(const String &p_kind);
// The object with this ID in p_objects (the same Dictionary, so edits reach the area), or empty.
Dictionary find_object(const Array &p_objects, const String &p_object_id);
// A motion from the object's current pose to the command's target.
Motion start(const Dictionary &p_object, const Dictionary &p_command);
// Writes the pose at the motion's current time into r_object (position, rotation_deg, scale).
void apply(const Motion &p_motion, Dictionary &r_object);
// Advances by p_delta and applies; true when it has just reached the end (the collision option is set then).
bool step(Motion &r_motion, real_t p_delta, Dictionary &r_object);
// Jumps to the end: the final pose and the collision option.
void finish(Motion &r_motion, Dictionary &r_object);
// The command's summary line in the event editor ("obj_3 rotate Y+90, 0.5 s in_out, wait").
String describe(const Dictionary &p_command);

} // namespace StudioPropMotion
