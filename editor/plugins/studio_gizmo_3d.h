
#pragma once

#include "core/input/input_event.h"
#include "core/math/basis.h"
#include "core/math/vector3.h"
#include "core/templates/vector.h"
#include "scene/resources/material.h"

class Node3D;
class Viewport;
class StudioPropViewport;

// The Move / Scale / Rotate gizmo shared by the Prop Maker (Assets) and the Side Scroll 3D editor
// (Milestone 2). The owner implements Host: the gizmo reads the selected item's state, writes edited
// states back, and keeps itself a constant size on screen through update().
class StudioGizmo3D {
public:
	enum Mode {
		MODE_MOVE,
		MODE_SCALE,
		MODE_ROTATE,
		MODE_SELECT, // No handles: clicks only select.
		MODE_FACE, // Six face handles: one face moves (snapped to the grid), the opposite face stays put.
	};

	struct State {
		bool valid = false; // False: nothing selected, no handles.
		Vector3 position;
		Vector3 rotation_deg;
		Vector3 extent = Vector3(1, 1, 1); // Size in metres of the box the Scale handles sit on.
		Vector3 size = Vector3(1, 1, 1); // What the Scale handles edit.
		bool scalable = true; // False: Scale mode shows no handles (lights, cameras).
		bool relative = false; // size is a multiplier of extent (props, sprites); otherwise it is the extent itself.
		// From the origin to the centre of the extent box, in the item's own (unrotated) axes, in metres. Zero
		// for parts and volumes; props, sprites and wall tiles stand on their origin.
		Vector3 center_offset;
		bool lock_xz = false; // Round shapes: x and z always match.
	};

	class Host {
	public:
		virtual State gizmo_get_state() const = 0;
		virtual void gizmo_set_state(const State &p_state) = 0;
		virtual void gizmo_drag_begin() = 0; // Record an undo step.
		virtual void gizmo_drag_end() {} // The button came up (or was lost), or the mode changed mid-drag.
		virtual ~Host() {}
	};

private:
	struct Handle {
		int axis = 0;
		int sign = 1;
		Node3D *node = nullptr;
		Ref<StandardMaterial3D> material;
	};

	StudioPropViewport *viewport = nullptr;
	Host *host = nullptr;
	Node3D *root = nullptr;
	Mode mode = MODE_MOVE;
	Vector<Handle> handles;
	int hover_handle = -1;
	int drag_handle = -1;
	real_t drag_t0 = 0.0;
	Vector3 drag_vector0;
	State drag_start;
	bool drag_symmetric = false; // Alt held: a Scale handle grows both ends about the centre.
	real_t grid_snap = 0.1;
	real_t rotation_snap = 15.0;

	void _rebuild();
	void _end_drag();
	void _refresh_colors();
	real_t _scale_for(const Vector3 &p_center) const;
	void _geometry(int p_handle, const State &p_state, real_t p_scale, Vector3 &r_origin, Vector3 &r_dir) const;
	int _pick(const Point2 &p_pos, const State &p_state) const;
	void _begin(int p_handle, const Point2 &p_pos, const State &p_state);
	void _drag(const Point2 &p_pos, bool p_symmetric, bool p_uniform = false); // p_uniform (Shift): Scale grows X, Y and Z together.

public:
	void setup(StudioPropViewport *p_viewport, Host *p_host);
	void set_mode(Mode p_mode);
	Mode get_mode() const { return mode; }
	void set_snaps(real_t p_grid, real_t p_rotation_degrees) {
		grid_snap = p_grid;
		rotation_snap = p_rotation_degrees;
	}
	bool is_dragging() const { return drag_handle >= 0; }
	// Where an item's origin goes while a Scale handle drag multiplies its box (p_start's rotation, extent
	// and center_offset) by p_ratio: the end opposite the dragged handle stays put, or the centre while Alt is
	// held. Axes the handle doesn't point along (a round shape's other diameter) grow about the centre.
	Vector3 resize_position(const State &p_start, const Vector3 &p_ratio) const;
	// True when the event started, continued or ended a gizmo drag, so the owner shouldn't also use it.
	bool handle_button(const Ref<InputEventMouseButton> &p_event);
	bool handle_motion(const Ref<InputEventMouseMotion> &p_event);
	// Places the handles; call every frame while the owner is visible.
	void update();

	// Studio hotkeys stay quiet while a text field (LineEdit, TextEdit, a SpinBox's field) has focus.
	static bool text_field_has_focus(const Viewport *p_viewport);
};
