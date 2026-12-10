#include "studio_prop_motion.h"

#include "editor/plugins/studio_camera_director.h"
#include "editor/plugins/studio_scene3d_builder.h"

namespace StudioPropMotion {

static Vector3 _vec(const Dictionary &p_dict, const char *p_key, const Vector3 &p_default) {
	return StudioScene3D::get_vec3(p_dict, p_key, p_default);
}

static Basis _rotation_basis(const Vector3 &p_degrees) {
	Dictionary item;
	StudioScene3D::set_vec3(item, "rotation_deg", p_degrees);
	return StudioScene3D::item_transform(item).basis; // The same Euler order as every built object.
}

bool is_movable_kind(const String &p_kind) {
	return p_kind == "prop_3d" || p_kind == "tile_3d" || p_kind == "sprite_2d";
}

Dictionary find_object(const Array &p_objects, const String &p_object_id) {
	if (p_object_id.is_empty()) {
		return Dictionary();
	}
	for (int i = 0; i < p_objects.size(); i++) {
		if (p_objects[i].get_type() == Variant::DICTIONARY && String(Dictionary(p_objects[i]).get("id", "")) == p_object_id) {
			return p_objects[i];
		}
	}
	return Dictionary();
}

Motion start(const Dictionary &p_object, const Dictionary &p_command) {
	Motion motion;
	motion.object_id = String(p_object.get("id", ""));
	motion.from_position = _vec(p_object, "position", Vector3());
	motion.from_rotation = _vec(p_object, "rotation_deg", Vector3());
	motion.from_scale = _vec(p_object, "scale", Vector3(1, 1, 1));
	motion.to_position = motion.from_position;
	motion.to_rotation = motion.from_rotation;
	motion.to_scale = motion.from_scale;
	const bool relative = String(p_command.get("mode", "absolute")) == "relative";
	if (bool(p_command.get("change_position", p_command.has("position")))) {
		const Vector3 value = _vec(p_command, "position", Vector3());
		motion.to_position = relative ? motion.from_position + value : value;
	}
	if (bool(p_command.get("change_rotation", p_command.has("rotation_deg")))) {
		const Vector3 value = _vec(p_command, "rotation_deg", Vector3());
		motion.to_rotation = relative ? motion.from_rotation + value : value;
	}
	if (bool(p_command.get("change_scale", p_command.has("scale")))) {
		const Vector3 value = _vec(p_command, "scale", Vector3(1, 1, 1));
		motion.to_scale = relative ? motion.from_scale * value : value; // Relative scale multiplies.
	}
	motion.hinge = _vec(p_command, "hinge", Vector3());
	const Variant duration = p_command.get("duration", 0.5);
	motion.duration = (duration.get_type() == Variant::INT || duration.get_type() == Variant::FLOAT) ? CLAMP(real_t(double(duration)), real_t(0), real_t(600)) : real_t(0.5);
	motion.ease = int(StudioCameraDirector::ease_from_string(String(p_command.get("ease", "in_out"))));
	const String collision = String(p_command.get("collision", "keep"));
	motion.collision = (collision == "disable" || collision == "enable") ? collision : String("keep");
	return motion;
}

void apply(const Motion &p_motion, Dictionary &r_object) {
	const real_t t = p_motion.duration > 0 ? CLAMP(p_motion.time / p_motion.duration, real_t(0), real_t(1)) : real_t(1);
	const real_t e = StudioCameraDirector::apply_ease(StudioCameraDirector::Ease(p_motion.ease), t);
	const Vector3 rotation = p_motion.from_rotation.lerp(p_motion.to_rotation, e);
	const Vector3 scale = p_motion.from_scale.lerp(p_motion.to_scale, e);
	Vector3 position = p_motion.from_position.lerp(p_motion.to_position, e);
	if (!p_motion.hinge.is_zero_approx()) {
		// The hinge point keeps its place in the world while the prop turns and scales around it.
		const Basis from_basis = _rotation_basis(p_motion.from_rotation) * Basis::from_scale(p_motion.from_scale);
		const Basis now_basis = _rotation_basis(rotation) * Basis::from_scale(scale);
		position += from_basis.xform(p_motion.hinge) - now_basis.xform(p_motion.hinge);
	}
	StudioScene3D::set_vec3(r_object, "position", position);
	StudioScene3D::set_vec3(r_object, "rotation_deg", rotation);
	if (!StudioScene3D::is_box_kind(String(r_object.get("kind", "")))) {
		StudioScene3D::set_vec3(r_object, "scale", scale);
	}
}

static void _apply_collision(const Motion &p_motion, Dictionary &r_object) {
	if (p_motion.collision == "disable") {
		r_object["collision_override"] = false;
	} else if (p_motion.collision == "enable") {
		r_object["collision_override"] = true;
	}
}

bool step(Motion &r_motion, real_t p_delta, Dictionary &r_object) {
	if (r_motion.finished()) {
		return false;
	}
	r_motion.time = MIN(r_motion.time + p_delta, r_motion.duration);
	apply(r_motion, r_object);
	if (r_motion.finished()) {
		_apply_collision(r_motion, r_object);
		return true;
	}
	return false;
}

void finish(Motion &r_motion, Dictionary &r_object) {
	r_motion.time = r_motion.duration;
	apply(r_motion, r_object);
	_apply_collision(r_motion, r_object);
}

static String _axes(const Vector3 &p_value, bool p_relative, const String &p_unit) {
	PackedStringArray parts;
	static const char *AXES[] = { "X", "Y", "Z" };
	for (int axis = 0; axis < 3; axis++) {
		if (p_relative && Math::is_zero_approx(p_value[axis])) {
			continue;
		}
		const String number = String::num(p_value[axis], 2);
		parts.push_back(vformat("%s%s%s%s", AXES[axis], p_relative && p_value[axis] > 0 ? "+" : (p_relative ? "" : "="), number, p_unit));
	}
	return String(" ").join(parts);
}

String describe(const Dictionary &p_command) {
	const bool relative = String(p_command.get("mode", "absolute")) == "relative";
	PackedStringArray parts;
	const String target = String(p_command.get("target", ""));
	parts.push_back(target.is_empty() ? String("(no prop)") : target);
	if (bool(p_command.get("change_position", p_command.has("position")))) {
		const String axes = _axes(_vec(p_command, "position", Vector3()), relative, "m");
		if (!axes.is_empty()) {
			parts.push_back((relative ? "move " : "to ") + axes);
		}
	}
	if (bool(p_command.get("change_rotation", p_command.has("rotation_deg")))) {
		const String axes = _axes(_vec(p_command, "rotation_deg", Vector3()), relative, String::utf8("°"));
		if (!axes.is_empty()) {
			parts.push_back((relative ? "rotate " : "rotation ") + axes);
		}
	}
	if (bool(p_command.get("change_scale", p_command.has("scale")))) {
		const Vector3 scale = _vec(p_command, "scale", Vector3(1, 1, 1));
		parts.push_back(vformat(relative ? "scale x%s,%s,%s" : "scale %s,%s,%s", String::num(scale.x, 2), String::num(scale.y, 2), String::num(scale.z, 2)));
	}
	if (!_vec(p_command, "hinge", Vector3()).is_zero_approx()) {
		parts.push_back("hinged");
	}
	const double duration = double(p_command.get("duration", 0.5));
	parts.push_back(duration <= 0 ? String("instant") : vformat("%s s %s", String::num(duration, 2), String(p_command.get("ease", "in_out"))));
	if (bool(p_command.get("wait", true))) {
		parts.push_back("wait");
	}
	const String collision = String(p_command.get("collision", "keep"));
	if (collision == "disable") {
		parts.push_back("then no collision");
	} else if (collision == "enable") {
		parts.push_back("then collision on");
	}
	return String(", ").join(parts);
}

} // namespace StudioPropMotion
