# Kimya Studio Spec v0.1

Date: 2026-12-12
Source: `KIMYA_VISION.md` (decisions approved 2026-12-12) and the Phase 0 spikes
Branch: `kimya-studio` of Shika Studio (see `STUDIO_SPEC.md` for every shared system)
Platform: Windows only, personal use
Engine: Godot 4.7.2, the Shika Studio editor build
Outputs: game cutscenes `.ogv` (Theora + Vorbis), 1920x1080, 12 fps; music videos `.mp4` (H.264 yuv420p + AAC), 1920x1080, 24 or 30 fps

## Principles

- Every frame is a pure function of its frame number: `t = frame / fps`. Nothing animated adds up deltas.
- Keyframes are stored in seconds. Frame rate belongs to the output, not the animation.
- The viewer is live: graph nodes build real Godot nodes through the shared Studio builders (`StudioScene3D`, `StudioPropBuilder`, `StudioDialogueBoxes`, `StudioBalloons`, ...). No second copy of node-building code.
- Shared Shika files change only where Kimya must hook in. Each hook is marked `// Kimya:` so merges from main are easy to read.
- Hidden, not deleted: game-only features stay in the code.

## Project

- A Kimya project is a normal Godot project, standalone like a game project.
- **Initialize Kimya Project** (project bar) does what Initialize Installment does (folders, `res://data/studio_project.json`, starter data; never overwrites) and then adds:
  - folders `res://shots`, `res://puppets`, `res://renders`;
  - `res://data/kimya_project.json` (below).
- `studio_project.json` keeps its format. Its `installment_id` is the project ID, the prefix the kept pages already use for new IDs.
- A project with `studio_project.json` but no `kimya_project.json` (a game project opened in Kimya) shows **Make Kimya Project**, which adds only the Kimya folders and file.
- Game folders (`res://dialogue`, `res://events`, `res://maps`) are still created by the shared initializer. They stay empty; nothing in Kimya uses them.

### `res://data/kimya_project.json`

```json
{
	"schema_version": 1,
	"output": { "preset": "cutscene", "format": "ogv", "fps": 12, "width": 1920, "height": 1080 }
}
```

- Output presets (built in, not user-editable):

  | `preset` | `format` | `fps` | Use |
  |---|---|---|---|
  | `cutscene` | `ogv` | 12 | Game cutscenes |
  | `mv_24` | `mp4` | 24 | Music videos, AMVs |
  | `mv_30` | `mp4` | 30 | Music videos, AMVs |

- Choosing a preset writes its `format` and `fps`. `width` and `height` default to 1920x1080 and can be changed. Both must be even (H.264 yuv420p) and 16 to 7680.
- The file stores the values, not just the preset name, so readers never need the preset table.
- The project bar writes the file at once when a value changes (it's not a tab, so it's not part of Save All).
- A missing value uses the `cutscene` default. An unreadable file shows its error on the bar and the defaults are used; the file is only rewritten when a value is changed.

## Tabs

**Nodes | Timeline | Sets | Characters | Assets | Deliver.** The Studio opens on Nodes.

| Tab | Page | Phase |
|---|---|---|
| Nodes | Graph + live viewer | Built in 2 |
| Timeline | Shots, music, beats | Placeholder in 1, built in 5 |
| Sets | The Side Scroll page renamed: the 3D editor on `res://scenes` | 1 |
| Characters | Cast, NPC Generator (unchanged) | 1 |
| Assets | Sub-tabs: Prop Maker, Raw Assets, Prop Library | 2 (Phase 1 leftover) |
| Deliver | Output and render | Placeholder in 1, built in 6 (takes over Cutscene Videos) |

- Hidden (built but not shown): Maps, Events, Dialogue, Database, Play.
- The tab index stays equal to the page enum. New pages are added to the enum (`PAGE_NODES`, `PAGE_TIMELINE` first, `PAGE_DELIVER` last) and the hidden pages use `TabBar::set_tab_hidden`. That keeps every existing `set_current_tab(PAGE_X)` call working.
- Known gap until later phases: a few links still switch to a hidden tab (Sets trigger "Edit Event", Problems entries for game files). The Sets one is still open after Phase 2; Phase 6 replaces Problems with the missing-media check.

## Render pipeline (verified in Phase 0)

- **Bake:** a shot is baked to a plain `.tscn`. Its AnimationPlayer has one key per output frame for every animated value, with NEAREST interpolation and continuous update. Modifiers and animate-on-Ns are applied while baking (on Ns = hold each value for N output frames).
- **Driver:** the baked scene's root script pauses the animation and seeks it to `frame / fps` each frame.
- **Render:** a child Godot process runs Movie Maker on the baked scene with `--fixed-fps <fps> --quit-after <frames>`, at the output size.
  - `.ogv`: written directly by the engine's Theora writer.
  - `.mp4`: Movie Maker writes PNG + WAV, then `ffmpeg.exe -framerate <fps> -i f%08d.png -i f.wav -c:v libx264 -pix_fmt yuv420p -crf 16 -preset slow -r <fps> -c:a aac -b:a 192k -shortest -movflags +faststart`.
- **Text on screen:** subtitles, dialogue boxes and balloons are nodes in the frame, so they're burned in.
- **Audio:** the music WAV and keyed sounds play in the baked scene and Movie Maker records the mix (48 kHz). Phase 0 measured clicks 1.4 ms after their frame at 12, 24 and 30 fps.
- **Preview:** the viewer can render any frame through a SubViewport (seek, draw once). Phase 0 found it identical to Movie Maker, about 11 ms per 1080p frame.
- **FFmpeg path:** Editor Settings > Kimya > FFmpeg Path (Phase 6).

## Puppets (Phase 3)

- `res://puppets/<puppet>/<part>.png`, one PNG per part, all at the full canvas size.
- Import crops transparent edges and records each part's offset.
- `res://puppets/<puppet>/puppet.json` holds the hierarchy and pivots, set in-studio.

## Shots and graph (Phase 2)

- One graph per shot: `res://shots/<shot_id>.json`. New shot IDs are `<project_id>_shot_NN`. The timeline (Phase 5) orders shots with in/out points.
- Code: `editor/plugins/studio_kimya_graph.{h,cpp}` (`StudioKimyaGraph`: data, connections, keys, evaluator, builder) and `studio_kimya_nodes_page.{h,cpp}` (the Nodes page).

### `res://shots/<shot_id>.json`

```json
{
	"schema_version": 1,
	"id": "kv_shot_01",
	"title": "Shot 01",
	"duration": 5.0,
	"nodes": [
		{
			"id": "camera_1", "type": "camera", "name": "Camera",
			"position": [40, 40],
			"animate_on_n": 1,
			"params": { "position": [0, 1.6, 6], "rotation_deg": [0, 0, 0], "fov": 40.0, "moves": [] },
			"keyframes": { "position": [ { "t": 0.0, "v": [0, 1.6, 6], "interp": "smooth" }, { "t": 2.5, "v": [2, 1.6, 4], "interp": "smooth" } ] },
			"modifiers": [ { "type": "shake", "param": "rotation_deg", "enabled": true, "amplitude": 0.4, "frequency": 8.0, "seed": 1 } ]
		}
	],
	"connections": [ { "from": "camera_1", "to": "merge_1", "to_port": 0 } ]
}
```

- `position` (node level) is the node's place on the graph canvas in pixels; the 3D position is `params.position`.
- `animate_on_n`: 1 to 12. Above 1 the node's time is held: `t_eval = floor(t * fps / N) * N / fps`, applied before its curves and modifiers.
- Values stay in JSON form: numbers, bools, strings, and number arrays (`[x, y, z]`, colours `[r, g, b, a]`). Missing keys take the type's defaults; unknown keys are kept.
- **Keyframes** are in seconds: `keyframes.<param>` = `[{t, v, interp}]` sorted by `t`. `interp` is the segment leaving that key: `linear`, `smooth` (cubic Hermite, Catmull-Rom tangents from the neighbouring keys; the first and last keys ease) or `stepped` (held to the next key). Before the first key and after the last the value holds. Keys closer than 0.5 ms are the same key. Only number and vector / colour parameters are keyable (`tile_column`, `tile_row`, `pixel_size` rebuild instead).
- **Connections**: one output per node (port 0), inputs `to_port` 0..n-1; one connection per input; loops are refused.
- **Evaluation** is a pure function of the time (never summed deltas): quantize the time, sample the curve (or take the static value), then apply the modifiers that name that `param`, in order.

### Node types

| `type` | Inputs | Params | Builds |
|---|---|---|---|
| `asset` | 0 | `asset_kind` (`prop` / `scene` / `tile`), `source` (a `res://props` `.json` / `.glb`, or a 3D `res://scenes/*.json`), `tileset_id`, `tile_column`, `tile_row`, `tile_orientation`, `position`, `rotation_deg`, `scale` | `StudioPropBuilder::build` / `build_glb`, `StudioScene3D::build`, `StudioTiles::make_tile` |
| `character` | 0 | `character_id`, `animation`, `frame` (-1 plays by time, 0+ holds that cell; keyable), `facing`, `moving`, `rpg`, `billboard`, `pixel_size`, `position`, `rotation_deg`, `scale` | A `Sprite3D` card from `res://data/characters.json` (`StudioScene3D::character_frame`), feet at the origin |
| `transform` | 1 | `position`, `rotation_deg`, `scale`, `pivot` | Rotation and scale happen about `pivot`; `position` is where the pivot ends up |
| `merge` | 4 | | Groups its inputs |
| `light` | 0 | `light_type` (`directional` / `omni` / `spot`), `preset`, `color`, `energy`, `range`, `spot_angle`, `shadow`, `position`, `rotation_deg` | A `Light3D`. Picking a lighting preset copies its sun into the params; the preset's environment is used by the viewer |
| `camera` | 0 | `position`, `rotation_deg`, `fov`, `moves` | A `Camera3D`. `moves` = `[{start, duration, ease, position, rotation_deg, fov}]`: each started move blends from the shot so far (`StudioCameraDirector::interpolate` / `apply_ease`), evaluated statelessly |
| `render` | 1 | | The output: its upstream tree is the shot's scene. The first Camera upstream is the render camera |

### Modifiers (`modifiers`, applied in order)

| `type` | Fields | Does |
|---|---|---|
| `shake` | `amplitude`, `frequency` (noise cells per second), `seed` | Adds seeded value noise (-1..1 per component) |
| `follow` | `target`, `offset` | `param` = the target's `position` + `offset` |
| `look_at` | `target` | `param` (usually `rotation_deg`) turns -Z toward the target |
| `path` | `points` (`[[x, y, z], ...]`), `start`, `duration`, `smooth`, `loop`, `relative` | Moves along the points (Catmull-Rom when `smooth`); `relative` adds to the value |
| `expression` | `expression`, `component` (-1 all) | A safe math expression (numbers, `+ - * / % ^`, `t frame fps duration value i pi tau`, `sin cos tan asin acos atan abs floor ceil round sqrt exp log sign frac atan2 pow min max fmod step clamp lerp smoothstep noise`). No objects, files or engine calls; an error or a non-finite result leaves the value alone |

- Every modifier also has `param` and `enabled`. Follow / Look-at read the target's own `position` parameter (not its world position under Transforms) and stop after 8 nested targets.

### Nodes page

- Toolbar: Shot (res://shots), **+ New Shot** (a Camera and a Sun into a Merge into a Render), **Save Shot** (also Save All / Ctrl+S; the tab shows `*`), **Duration (s)**, **+ Add Node** (also the graph's right-click menu; a new source joins the first free Merge input), Move / Rotate / Scale, **Auto Key**, **Render Camera**. Switching shots with unsaved edits asks for Save All first.
- Playback: Play / Pause (loops), Stop, a scrubber, the frame / seconds / fps readout, and **Curves**. The shown time is always a whole frame at the project fps.
- Workspace: the graph (with the curve drawer under it), the inspector (name, Animate on Ns, parameters with a key button each, Camera Moves, the modifier stack), and the live viewer at the output's aspect ratio.
- Editing a keyable value keys it at the current time when Auto Key is on or the value already has keys; otherwise it sets the static value. The gizmo writes the selected node's `position` / `rotation_deg` / `scale` the same way (position converted into its parent's space).
- Curves: pick a parameter and component; click a key to select it and jump there, drag it (snapped to frames; it can't land on another key), set its time and interpolation, or delete it. Click elsewhere to move the playhead.
- In debug builds the Studio runs `StudioKimyaGraph::self_test()` at start and prints any failure.

## Branch rules

- Merge main into `kimya-studio`; never rebase.
- Kimya code goes in new `editor/plugins/studio_kimya_*` files (the `*.cpp` glob in `editor/plugins/SCsub` picks them up).
- Fixes to shared builders land on main first.
- C++ and GDScript twins stay alike, as in Shika Studio.

## Phases

See the Implementation Map in `KIMYA_VISION.md`.

## Open

- A mockup of the Nodes workspace (graph, viewer, curves), before Phase 2.
- Delivering into a game: how Deliver picks the target game project (Phase 6).
- Whether Deliver also offers PNG-sequence output for outside editing (not planned).
