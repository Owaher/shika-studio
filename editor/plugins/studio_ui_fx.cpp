#include "studio_ui_fx.h"

#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/animation/tween.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/control.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/main/window.h"
#include "scene/resources/audio_stream_wav.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"

namespace StudioUiFx {

static constexpr const char *SETTING_ANIMATIONS = "studio/ui_fx/animations";
static constexpr const char *SETTING_SFX_ENABLED = "studio/ui_fx/sfx_enabled";
static constexpr const char *SETTING_SFX_VOLUME = "studio/ui_fx/sfx_volume_db";
static constexpr double POPUP_SECONDS = 0.10;
static constexpr double PANEL_SECONDS = 0.12;
static constexpr double TOAST_SECONDS = 2.2;
static constexpr int SFX_RATE = 22050;
static constexpr int PLAYER_COUNT = 3; // Overlapping sounds don't cut each other off.
static constexpr uint64_t SFX_REPEAT_MSEC = 40; // The same sound again within this is dropped.

static Ref<AudioStreamWAV> sounds[SFX_MAX];
static AudioStreamPlayer *players[PLAYER_COUNT] = {};
static int next_player = 0;
static uint64_t last_played[SFX_MAX] = {};
static bool ready = false; // Sounds play only after init(), so nothing plays while the Studio is built.

// ---------------------------------------------------------------------------------------------
// Sounds: short sine / square notes with a quick attack and an exponential decay.

struct Note {
	double start; // Seconds.
	double length;
	double from_hz;
	double to_hz; // A glide when it differs from from_hz.
	double gain;
	bool square;
};

static Ref<AudioStreamWAV> _synth(const Note *p_notes, int p_count) {
	double total = 0;
	for (int n = 0; n < p_count; n++) {
		total = MAX(total, p_notes[n].start + p_notes[n].length);
	}
	const int frames = int(total * SFX_RATE) + 1;
	Vector<float> mix;
	mix.resize(frames);
	mix.fill(0.0f);
	for (int n = 0; n < p_count; n++) {
		const Note &note = p_notes[n];
		const int first = int(note.start * SFX_RATE);
		const int count = int(note.length * SFX_RATE);
		double phase = 0;
		for (int i = 0; i < count && first + i < frames; i++) {
			const double t = double(i) / SFX_RATE;
			const double hz = Math::lerp(note.from_hz, note.to_hz, t / note.length);
			phase += Math::TAU * hz / SFX_RATE;
			const double wave = note.square ? (Math::sin(phase) >= 0 ? 0.6 : -0.6) : Math::sin(phase);
			const double attack = MIN(1.0, t / 0.004); // 4 ms: no click at the start.
			const double decay = Math::exp(-5.0 * t / note.length);
			mix.write[first + i] += float(wave * attack * decay * note.gain);
		}
	}
	Vector<uint8_t> data;
	data.resize(frames * 2);
	for (int i = 0; i < frames; i++) {
		const int16_t sample = int16_t(CLAMP(mix[i], -1.0f, 1.0f) * 32000.0f);
		data.write[i * 2] = uint8_t(sample & 0xff);
		data.write[i * 2 + 1] = uint8_t((sample >> 8) & 0xff);
	}
	Ref<AudioStreamWAV> stream;
	stream.instantiate();
	stream->set_format(AudioStreamWAV::FORMAT_16_BITS);
	stream->set_mix_rate(SFX_RATE);
	stream->set_stereo(false);
	stream->set_data(data);
	return stream;
}

static void _make_sounds() {
	const Note tab[] = { { 0.0, 0.045, 880, 1100, 0.30, false } };
	const Note click[] = { { 0.0, 0.03, 1500, 1500, 0.18, true } };
	const Note popup[] = { { 0.0, 0.05, 660, 660, 0.25, false }, { 0.035, 0.06, 990, 990, 0.22, false } };
	const Note save[] = { { 0.0, 0.18, 784, 784, 0.25, false }, { 0.05, 0.18, 988, 988, 0.22, false } };
	const Note play[] = { { 0.0, 0.08, 523, 523, 0.24, false }, { 0.06, 0.08, 659, 659, 0.24, false }, { 0.12, 0.10, 784, 784, 0.24, false } };
	const Note warning[] = { { 0.0, 0.06, 330, 330, 0.16, true }, { 0.09, 0.07, 330, 330, 0.16, true } };
	sounds[SFX_TAB_SWITCH] = _synth(tab, 1);
	sounds[SFX_BUTTON_CLICK] = _synth(click, 1);
	sounds[SFX_POPUP_OPEN] = _synth(popup, 2);
	sounds[SFX_SAVE_SUCCESS] = _synth(save, 2);
	sounds[SFX_PLAY_START] = _synth(play, 3);
	sounds[SFX_WARNING] = _synth(warning, 2);
}

// ---------------------------------------------------------------------------------------------
// Settings.

static Variant _setting(const char *p_name, const Variant &p_default) {
	EditorSettings *settings = EditorSettings::get_singleton();
	return settings && settings->has_setting(p_name) ? settings->get_setting(p_name) : p_default;
}

void init(Node *p_host) {
	if (EditorSettings::get_singleton()) {
		EDITOR_DEF(SETTING_ANIMATIONS, true);
		EDITOR_DEF(SETTING_SFX_ENABLED, true);
		EDITOR_DEF(SETTING_SFX_VOLUME, -12.0);
		EditorSettings::get_singleton()->add_property_hint(PropertyInfo(Variant::FLOAT, SETTING_SFX_VOLUME, PROPERTY_HINT_RANGE, "-40,0,0.5,suffix:dB"));
	}
	_make_sounds();
	for (int i = 0; i < PLAYER_COUNT; i++) {
		players[i] = memnew(AudioStreamPlayer);
		players[i]->set_name(vformat("StudioUiSfx%d", i));
		p_host->add_child(players[i]);
	}
	ready = true;
}

void shutdown() {
	ready = false;
	for (int i = 0; i < PLAYER_COUNT; i++) {
		players[i] = nullptr; // Freed with their host.
	}
	for (int i = 0; i < SFX_MAX; i++) {
		sounds[i].unref();
	}
}

bool animations_enabled() {
	return bool(_setting(SETTING_ANIMATIONS, true));
}

bool sfx_enabled() {
	return bool(_setting(SETTING_SFX_ENABLED, true));
}

void set_sfx_enabled(bool p_enabled) {
	if (EditorSettings::get_singleton()) {
		EditorSettings::get_singleton()->set_setting(SETTING_SFX_ENABLED, p_enabled);
		EditorSettings::get_singleton()->save();
	}
}

void play_sfx(StudioSfx p_sfx) {
	if (!ready || int(p_sfx) >= int(SFX_MAX) || sounds[p_sfx].is_null() || !sfx_enabled()) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (last_played[p_sfx] > 0 && now - last_played[p_sfx] < SFX_REPEAT_MSEC) {
		return;
	}
	last_played[p_sfx] = now;
	AudioStreamPlayer *player = players[next_player];
	next_player = (next_player + 1) % PLAYER_COUNT;
	if (!player || !player->is_inside_tree()) {
		return;
	}
	player->set_volume_db(float(double(_setting(SETTING_SFX_VOLUME, -12.0))));
	player->set_stream(sounds[p_sfx]);
	player->play();
}

// ---------------------------------------------------------------------------------------------
// Animations.

static bool _can_animate(Node *p_node) {
	return p_node && p_node->is_inside_tree() && animations_enabled();
}

void animate_popup(Control *p_popup) {
	if (!_can_animate(p_popup)) {
		return;
	}
	const Point2 rest = p_popup->get_position();
	Color faded = p_popup->get_modulate();
	faded.a = 0;
	p_popup->set_modulate(faded);
	p_popup->set_position(rest + Point2(0, 6 * EDSCALE));
	Ref<Tween> tween = p_popup->create_tween();
	tween->set_parallel(true);
	tween->set_ease(Tween::EASE_OUT);
	tween->set_trans(Tween::TRANS_QUAD);
	Color shown = faded;
	shown.a = 1;
	tween->tween_property(p_popup, NodePath("modulate"), shown, POPUP_SECONDS);
	tween->tween_property(p_popup, NodePath("position"), rest, POPUP_SECONDS);
}

void animate_popup(Window *p_popup) {
	if (!_can_animate(p_popup)) {
		return;
	}
	Ref<Tween> tween = p_popup->create_tween();
	tween->set_parallel(true);
	tween->set_ease(Tween::EASE_OUT);
	tween->set_trans(Tween::TRANS_QUAD);
	// The window rises 6 px (embedded or native).
	const Vector2i rest = p_popup->get_position();
	p_popup->set_position(rest + Vector2i(0, int(6 * EDSCALE)));
	tween->tween_property(p_popup, NodePath("position"), rest, POPUP_SECONDS);
	// Its contents fade in, internal ones included (a dialog's buttons, a menu's items) where Godot draws
	// them as Controls; anything drawn by the window itself just rises.
	for (int i = 0; i < p_popup->get_child_count(true); i++) {
		Control *content = Object::cast_to<Control>(p_popup->get_child(i, true));
		if (!content || !content->is_visible()) {
			continue;
		}
		Color faded = content->get_modulate();
		faded.a = 0;
		content->set_modulate(faded);
		Color shown = faded;
		shown.a = 1;
		tween->tween_property(content, NodePath("modulate"), shown, POPUP_SECONDS);
	}
}

static void _popup_visibility_changed(Window *p_popup) {
	if (p_popup && p_popup->is_visible()) {
		animate_popup(p_popup);
		play_sfx(SFX_POPUP_OPEN);
	}
}

void watch_popup(Window *p_popup) {
	if (p_popup) {
		p_popup->connect(SceneStringName(visibility_changed), callable_mp_static(&_popup_visibility_changed).bind(p_popup));
	}
}

void animate_panel_reveal(Control *p_panel, bool p_visible) {
	if (!p_panel) {
		return;
	}
	// A quick re-toggle replaces the running fade (so a pending hide can't hide a panel just shown).
	static const StringName REVEAL_META = "_studio_reveal_tween";
	if (p_panel->has_meta(REVEAL_META)) {
		Ref<Tween> running = p_panel->get_meta(REVEAL_META);
		if (running.is_valid()) {
			running->kill();
		}
	}
	Color color = p_panel->get_modulate();
	if (!_can_animate(p_panel) || p_panel->is_visible() == p_visible) {
		// Not in the tree (being built), animations off, or already shown / hidden.
		color.a = 1;
		p_panel->set_modulate(color);
		p_panel->set_visible(p_visible);
		return;
	}
	Ref<Tween> tween = p_panel->create_tween();
	p_panel->set_meta(REVEAL_META, tween);
	tween->set_ease(Tween::EASE_OUT);
	tween->set_trans(Tween::TRANS_QUAD);
	Color target = color;
	if (p_visible) {
		color.a = 0;
		p_panel->set_modulate(color);
		p_panel->show();
		target.a = 1;
		tween->tween_property(p_panel, NodePath("modulate"), target, PANEL_SECONDS);
	} else {
		target.a = 0;
		tween->tween_property(p_panel, NodePath("modulate"), target, PANEL_SECONDS);
		tween->tween_callback(callable_mp((CanvasItem *)p_panel, &CanvasItem::hide));
		target.a = 1;
		tween->tween_property(p_panel, NodePath("modulate"), target, 0.0); // Fully opaque for its next show.
	}
}

// ---------------------------------------------------------------------------------------------
// Toasts: a top-level layer over the host (so containers don't lay it out), with badges stacked from the
// bottom right.

static constexpr const char *TOAST_LAYER_NAME = "StudioToastLayer";

static void _restack(Control *p_layer, bool p_animate) {
	const real_t margin = 12 * EDSCALE;
	real_t bottom = p_layer->get_size().y - margin;
	for (int i = p_layer->get_child_count() - 1; i >= 0; i--) {
		Control *toast = Object::cast_to<Control>(p_layer->get_child(i));
		if (!toast || toast->is_queued_for_deletion()) {
			continue;
		}
		const Size2 size = toast->get_combined_minimum_size();
		toast->set_size(size);
		const Point2 target(p_layer->get_size().x - margin - size.x, bottom - size.y);
		bottom -= size.y + 6 * EDSCALE;
		if (p_animate && toast->has_meta(SNAME("placed"))) {
			Ref<Tween> tween = toast->create_tween();
			tween->set_ease(Tween::EASE_OUT);
			tween->set_trans(Tween::TRANS_QUAD);
			tween->tween_property(toast, NodePath("position"), target, 0.12);
		} else {
			toast->set_position(target);
		}
		toast->set_meta(SNAME("placed"), true);
	}
}

static void _fit_layer(Control *p_layer, Control *p_host) {
	p_layer->set_global_position(p_host->get_global_position());
	p_layer->set_size(p_host->get_size());
	_restack(p_layer, false);
}

static void _toast_done(Control *p_toast, Control *p_layer) {
	if (p_toast) {
		p_layer->remove_child(p_toast);
		p_toast->queue_free();
	}
	_restack(p_layer, true);
}

static Control *_toast_layer(Control *p_host) {
	Control *layer = Object::cast_to<Control>(p_host->get_node_or_null(NodePath(TOAST_LAYER_NAME)));
	if (layer) {
		return layer;
	}
	layer = memnew(Control);
	layer->set_name(TOAST_LAYER_NAME);
	layer->set_as_top_level(true); // Outside the host container's layout.
	layer->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	layer->set_z_index(100);
	p_host->add_child(layer, false, Node::INTERNAL_MODE_BACK);
	p_host->connect(SceneStringName(resized), callable_mp_static(&_fit_layer).bind(layer, p_host));
	return layer;
}

void show_toast(Control *p_host, const String &p_message, ToastKind p_kind) {
	if (!p_host || !p_host->is_inside_tree() || p_message.strip_edges().is_empty()) {
		return;
	}
	Control *layer = _toast_layer(p_host);
	_fit_layer(layer, p_host);

	static const Color KIND_COLORS[] = { Color(0.45, 0.7, 1.0), Color(0.45, 0.9, 0.55), Color(1.0, 0.75, 0.3) };
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_bg_color(Color(0.11, 0.12, 0.15, 0.96));
	style->set_border_color(KIND_COLORS[CLAMP(int(p_kind), 0, 2)]);
	style->set_border_width(SIDE_LEFT, int(3 * EDSCALE));
	style->set_corner_radius_all(int(4 * EDSCALE));
	style->set_content_margin_all(8 * EDSCALE);
	style->set_content_margin(SIDE_LEFT, 12 * EDSCALE);
	PanelContainer *toast = memnew(PanelContainer);
	toast->add_theme_style_override(SNAME("panel"), style);
	toast->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	Label *label = memnew(Label);
	label->set_text(p_message.get_slicec('\n', 0)); // The first line; the status line has the rest.
	label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	label->set_max_lines_visible(3);
	label->set_custom_minimum_size(Size2(300 * EDSCALE, 0));
	label->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	toast->add_child(label);
	layer->add_child(toast);
	_restack(layer, true);

	// Slide in from the right and fade in, stay, then fade out.
	const Point2 rest = toast->get_position();
	const bool animate = animations_enabled();
	if (animate) {
		toast->set_position(rest + Point2(24 * EDSCALE, 0));
		toast->set_modulate(Color(1, 1, 1, 0));
	}
	Ref<Tween> tween = toast->create_tween();
	tween->set_ease(Tween::EASE_OUT);
	tween->set_trans(Tween::TRANS_QUAD);
	if (animate) {
		tween->set_parallel(true);
		tween->tween_property(toast, NodePath("position"), rest, 0.15);
		tween->tween_property(toast, NodePath("modulate"), Color(1, 1, 1, 1), 0.15);
		tween->set_parallel(false);
	}
	tween->tween_interval(TOAST_SECONDS);
	if (animate) {
		tween->tween_property(toast, NodePath("modulate"), Color(1, 1, 1, 0), 0.25);
	}
	tween->tween_callback(callable_mp_static(&_toast_done).bind(toast, layer));
	if (p_kind == TOAST_WARNING) {
		play_sfx(SFX_WARNING);
	}
}

} // namespace StudioUiFx
