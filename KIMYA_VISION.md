# Kimya Studio: Vision

Status: **decisions locked, Phase 0 passed.** Nothing is built in the Studio yet. The rules live in `KIMYA_SPEC.md`; this page is the why.
Last updated: 2026-12-12

## One-liner

Kimya Studio is a personal 3D motion studio for cutscenes and music videos. It uses a Fusion-style node graph, works in the Shika look, and runs inside a variant of Shika Studio on Godot.

## Why it exists

- Shika games play prerendered cutscenes (`.ogv`, 1920x1080, 12 fps; see `STUDIO_SPEC.md`). Today those come from outside tools.
- The same characters, props and sets could also make AMVs and music videos.
- Godot renders 3D in real time, so a shot can be re-lit, re-framed or re-posed and played back at once, without waiting on a render.

## Who it's for

Just me. That means:
- No onboarding, no polish for strangers, and Windows only.
- FFmpeg (including x264) is allowed, because nothing is distributed.
- Features follow what my next video needs, not a full Resolve feature list.

## The look

- The current Shika style: sprite characters and puppets in 3D sets (parallax layers, tiles, props, lighting).
- Anime-style limited animation. Motion can step on twos or threes, and the camera can still move smoothly.
- 3D typography as a first-class element.

## How it works

The main workspace is a **positional node graph** like Fusion's 3D nodes. Nodes make a scene, and I move things by dragging them in the viewer. Dragging edits node values, and those values get keyframed.

- **Graph to scene:** each node drives real Godot nodes, so the viewer is always live.
- **Viewer:** drag handles (reusing the Studio 3D gizmo and camera director).
- **Keyframes and curves** per value, with stepped or smooth interpolation.
- **Modifiers** for motion without hand-keying: Shake, Follow / Look-at, Path, Follower (per-letter delay), Audio-reactive, Expression.
- **Timeline:** light. It orders shots (each shot is one graph), holds the music track and holds beat markers.

### Node families (first guess)

| Family | Examples |
|---|---|
| Assets | Prop, tile set, whole scene, character (from any Shika project) |
| Characters | Character sprite card (whole), Puppet (parts prepared beforehand as PNGs, with hierarchy and pivots set in-studio) |
| Sets | Build in-project with the prop builder and tiles; Merge / Group |
| Camera and light | Camera, camera rig, lighting presets |
| Transform | Position, rotation, scale, pivot |
| Text | **Text3D** (extruded or flat), per-letter animation, typewriter, text on a path, lyric import |
| On-screen text | Dialogue Box and Balloon (same look as the game), Subtitle (plain captions) |
| Audio | Volume, pan, mute, fades, and a **directional source** attached to an object, all keyframeable |
| 2D / post | Blur, glow, god rays, canvas FX, color tweaks |
| Output | Render, Output to shot |

## What it makes

- **Game cutscenes:** `.ogv`, 1080p, 12 fps, subtitles burned in, written straight into a chosen game project's `res://cutscenes` so the `cutscene` command can use them.
- **Music videos and AMVs:** MP4 (H.264 + AAC), 24 or 30 fps, beat-synced.
- Games keep playing `.ogv` only, because Godot can't play MP4 natively.

## Relationship to Shika Studio

Kimya is a **variant branch** of Shika Studio, not a separate app.

**Tabs:** Nodes | Timeline | Sets | Characters | Assets | Deliver.

**Keep, and keep editable:** characters and the NPC generator, prop builder and library, tiles, lighting presets, camera director, cutscenes, dialogue boxes and balloons, canvas FX, god rays, asset browser. Side Scroll becomes **Sets**; Raw Assets and Prop Library move under **Assets**; Cutscene Videos becomes part of **Deliver**.

**Hidden, not deleted:** Maps, Events, Dialogue, Database registries, Play (and its saves). Their code stays in the branch so merges from main stay clean and they can come back.

**Maybe reuse:** event-style commands as timeline actions; the problem checker as a missing-media check before export.

### Projects

- A Kimya project is **standalone**, like a game project.
- It can **read other Shika projects** (assets, scenes, characters).
- Default is **copy on use**: pulling an asset copies it, with its dependencies, into the video project. An optional "refresh from source" can update it later.
- Scenes may depend on `runtime/` scripts, so a video project may carry its own copy of `runtime/`.

## Design rules

1. **Keyframes are stored in seconds, not frames.** Frame rate is a project setting.
2. **Output fps** is a preset (12 for cutscenes, 24 or 30 for music videos).
3. **Animate on Ns** is a per-node setting, for the stepped anime look.
4. **C++ and GDScript twins stay alike**, as in Shika Studio (same defaults, formulas and output) wherever a builder is shared.
5. **Mixing happens outside.** The studio only places and levels audio; it is not a DAW.

## Non-goals

- Not a full editor like Resolve's Cut and Edit pages. The timeline stays simple.
- Not a color-grading suite, and not a DAW.
- Not for release to other creators (for now).
- Not a game-making tool anymore. Games are made in Shika Studio.

## Technical risks

| Risk | Note |
|---|---|
| Video decoding | Godot only reads Ogg Theora. Importing MP4 or other clips (later) goes through the `ffmpeg.exe` command line. |
| Export | **Resolved by Phase 0.** Movie Maker writes `.ogv` itself (engine's Theora writer) and PNG+WAV for `.mp4` via `ffmpeg.exe`. |
| Per-letter text | Each letter needs its own mesh to animate independently. Bevels are not available in `TextMesh`. |
| Sealed projects | `res://` only reaches inside the current project, so cross-project reuse needs the copy-on-use design. |
| Branch drift | A long-lived variant has to keep merging fixes from main. |
| 8-bit 2D path | The 2D pipeline is mostly 8-bit sRGB, which limits serious color work. |

## Decisions (were open questions; approved 2026-12-12)

1. **FFmpeg:** neither module nor extension. Kimya calls `ffmpeg.exe` on the command line (path in Editor Settings), only for `.mp4`. `.ogv` uses the engine's own Theora writer.
2. **Puppet parts:** one folder per puppet, `res://puppets/<puppet>/<part>.png`, every part exported at the full canvas size (Krita / Photoshop "export layers"). Import crops the transparent edges and records each part's offset. Hierarchy and pivots are set in-studio and saved in `<puppet>/puppet.json`. No file-name grammar.
3. **Games play `.ogv` only.**
4. **One graph per shot.** The timeline lists shots with in/out points; each shot renders on its own.
5. **Sync with main for as long as the builders are shared.** Merge main into `kimya-studio` (no rebase). Kimya code lives in new `studio_kimya_*` files; shared files change only in a few marked places. Builder fixes land on main first.
6. **Dropped game features are hidden, not deleted** (see Tabs above), so they can come back.

**Render pipeline (approved):** each shot is **baked** to a plain `.tscn` whose AnimationPlayer has one NEAREST key per output frame for every animated value (modifiers and animate-on-Ns are baked in). A root script seeks the animation to `frame / fps`, never by summing deltas. Movie Maker renders it in a child Godot process. Subtitles, dialogue boxes and balloons are drawn in the frame, so they're burned in.

## Phase 0 results (2026-12-12, Radeon, Vulkan Forward+)

All steps passed.
- `.ogv` 1920x1080 @ 12 fps from Movie Maker; plays through `VideoStreamPlayer` (10.000 s stream played in 9.92 s). Encoding ran at about 2x real time.
- PNG+WAV at 12, 24 and 30 fps: every flash on its frame; every click 1.4 ms after its flash (well under half a frame).
- Baked shot at 12, 24 and 30 fps: two Movie Maker runs identical (0/255), and the editor-style SubViewport preview identical to Movie Maker (0/255), about 11 ms per frame for render and readback. Every image showed its own frame number.
- Not run yet: the `.mp4` encode (`run_phase0.ps1 -Ffmpeg <path> -Mp4Only` once `ffmpeg.exe` is in place).

## Implementation Map

| Phase | What | Done when |
|---|---|---|
| 0 | Spikes: encoding, frame-exact render | Done 2026-12-12 (`.mp4` encode still to run) |
| 1 | Shell: tab bar, hidden game tabs, Kimya project bar, output presets, empty Nodes / Timeline / Deliver pages | The Studio opens on Nodes with six tabs, and a new project initializes |
| 2 | Nodes: graph + live viewer (gizmo, camera director), nodes building real Godot nodes through the shared builders, keyframes in seconds, curves, animate on Ns | A shot with a set, a character and a camera move plays live |
| 3 | Content nodes: Puppet, Text3D (per-letter), Dialogue Box, Balloon, Subtitle | Lines and lyrics show in the viewer |
| 4 | Modifiers: Shake, Follow / Look-at, Path, Follower, Audio-reactive, Expression | They bake to keys like hand-made animation |
| 5 | Timeline: shots, music WAV, beat markers | A 3-minute AMV can be cut |
| 6 | Deliver: bake + Movie Maker render; `.ogv` with WAV audio and burned-in subtitles into a game's `res://cutscenes` + `cutscenes.json`; `.mp4` via PNG+WAV and `ffmpeg.exe` (AAC); missing-media check | Both formats export from the Studio |
| 7 | Audio nodes: volume, pan, fades, directional source | Keyed audio is heard in the render |
| Later | Importing MP4 clips (via `ffmpeg.exe`) | |

## Reference board (mark each "like this" or "not this")

- **DaVinci Resolve, Fusion page:** node graph, viewer, spline editor, modifiers. _Like: the 3D node workflow. Not: its unfriendliness._
- **Natron:** an open Fusion-style compositor. _To study._
- **Blender (compositor and sequencer):** 3D and a timeline in one app. _To study._
- **Unreal Sequencer:** shots on a timeline over a live scene. _To study._
- **After Effects:** kinetic typography and per-letter animators. _To study._

## Next steps (when I say so)

1. Phase 1 (the shell), per `KIMYA_SPEC.md`.
2. Mockup of the main workspace (graph, viewer, curves) before Phase 2.
3. List the user stories, for example "cut a 3-minute AMV" and "render a game cutscene".
