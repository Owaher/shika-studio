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

**Timeline | Nodes | Sets | Characters | Assets | Deliver.** The Studio opens on Timeline.

| Tab | Page | Phase |
|---|---|---|
| Nodes | Graph + live viewer | Built in 2 |
| Timeline | Shots, music, beats | Built in 5 |
| Sets | The Side Scroll page renamed: the 3D editor on `res://scenes` | 1 |
| Characters | Cast, NPC Generator (unchanged) | 1 |
| Assets | Sub-tabs: Prop Maker, Raw Assets, Prop Library | 2 (Phase 1 leftover) |
| Deliver | Output and render | Placeholder in 1, built in 7 (takes over Cutscene Videos) |

- Hidden (built but not shown): Maps, Events, Dialogue, Database, Play.
- The tab index stays equal to the page enum. New pages are added to the enum (`PAGE_NODES`, `PAGE_TIMELINE` first, `PAGE_DELIVER` last) and the hidden pages use `TabBar::set_tab_hidden`. That keeps every existing `set_current_tab(PAGE_X)` call working.
- Known gap until later phases: a few links still switch to a hidden tab (Sets trigger "Edit Event", Problems entries for game files). The Sets one is still open after Phase 2; Phase 6 replaces Problems with the missing-media check.

## Render pipeline (verified in Phase 0)

- **Bake:** a shot is baked to a plain `.tscn`. Its AnimationPlayer has one key per output frame for every animated value, with NEAREST interpolation and continuous update. Animate-on-Ns is applied while baking (on Ns = hold each value for N output frames).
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
			"keyframes": { "position": [ { "t": 0.0, "v": [0, 1.6, 6], "interp": "smooth" }, { "t": 2.5, "v": [2, 1.6, 4], "interp": "smooth" } ] }
		}
	],
	"connections": [ { "from": "camera_1", "to": "merge_1", "to_port": 0 } ]
}
```

- `position` (node level) is the node's place on the graph canvas in pixels; the 3D position is `params.position`.
- `hidden` (Phase 9): bool, default false; a hidden node is left out of the viewer and renders.
- `animate_on_n`: 1 to 12. Above 1 the node's time is held: `t_eval = floor(t * fps / N) * N / fps`, applied before its curves.
- Values stay in JSON form: numbers, bools, strings, and number arrays (`[x, y, z]`, colours `[r, g, b, a]`). Missing keys take the type's defaults; unknown keys are kept.
- **Keyframes** are in seconds: `keyframes.<param>` = `[{t, v, interp}]` sorted by `t`. `interp` is the segment leaving that key: `linear`, `smooth` (cubic Hermite, Catmull-Rom tangents from the neighbouring keys; the first and last keys ease) or `stepped` (held to the next key). Before the first key and after the last the value holds. Keys closer than 0.5 ms are the same key. Only number and vector / colour parameters are keyable (`tile_column`, `tile_row`, `pixel_size` rebuild instead).
- **Connections**: one output per node (port 0), inputs `to_port` 0..n-1; one connection per input; loops are refused.
- **Evaluation** is a pure function of the time (never summed deltas): quantize the time, sample the curve (or take the static value).

### Node types

| `type` | Inputs | Params | Builds |
|---|---|---|---|
| `asset` | 0 | `asset_kind` (`prop` / `scene` / `tile`), `source` (a `res://props` `.json` / `.glb`, or a 3D `res://scenes/*.json`), `tileset_id`, `tile_column`, `tile_row`, `tile_orientation`, `position`, `rotation_deg`, `scale` | `StudioPropBuilder::build` / `build_glb`, `StudioScene3D::build`, `StudioTiles::make_tile` |
| `character` | 0 | `character_id`, `animation`, `frame` (-1 plays by time, 0+ holds that cell; keyable), `facing`, `moving`, `rpg`, `billboard`, `pixel_size`, `position`, `rotation_deg`, `scale` | A `Sprite3D` card from `res://data/characters.json` (`StudioScene3D::character_frame`), feet at the origin |
| `transform` | 1 | `position`, `rotation_deg`, `scale`, `pivot` | Rotation and scale happen about `pivot`; `position` is where the pivot ends up |
| `merge` | 4 | | Groups its inputs |
| `light` | 0 | `light_type` (`directional` / `omni` / `spot`), `preset`, `color`, `energy`, `range`, `spot_angle`, `shadow`, `position`, `rotation_deg` | A `Light3D`. Picking a lighting preset copies its sun into the params; the preset's environment is used by the viewer |
| `camera` | 0 | `position`, `rotation_deg`, `fov`, `moves` | A `Camera3D`. `moves` = `[{start, duration, ease, position, rotation_deg, fov}]`: each started move blends from the shot so far (`StudioCameraDirector::interpolate` / `apply_ease`), evaluated statelessly |
| `video_plane` | 0 | see Phase 5, VideoPlane | A video on a quad |
| `image_plane` | 0 | see ImagePlane and ImageOverlay | A picture on a quad |
| `image_overlay` | 0 | see ImagePlane and ImageOverlay | A flat picture in the frame |
| `render` | 1 | | The output: its upstream tree is the shot's scene. The first Camera upstream is the render camera |

### Removed: modifiers and chroma key

Node modifiers (shake, follow, look-at, path, expression), the Text3D follower delay and VideoPlane chroma keying no longer exist. Older shots still load: `StudioKimyaGraph` drops a node's `modifiers` array and a video plane's `chroma_*` params and keys, so the next save removes them (no backup is written).

### Nodes page

**Layout** (viewport first):

- Toolbar: Shot (res://shots), **+ New Shot** (a Camera and a Sun into a Merge into a Render), **Duration (s)**, **+ Add Node** (a new source joins the first free Merge input; **Lights** has Directional, Omni and Spot), **Import...**, **Auto Key**. Save with Save All / Ctrl+S (the tab shows `*`); gizmo modes are the V / M / R / E keys. Switching shots with unsaved edits asks for Save All first.
- The panels are sub-windows (see "Panels and layout"). Default: left 72% holds the Viewer (54% of the height) over the Node Graph (28% wide) beside **Keyframes** (44% wide); right 28% holds the Stage Outliner (28%) over the Node Inspector.
- The Viewer shows the output's aspect, edge to edge (**Tab**, or **Cam** in the margin, switches Camera View and Free Roam). Node title bars are coloured by type.

**Camera preview**

- **Tab** switches Camera View and Free Roam (held Tab repeats are swallowed), unless a text or numeric field has the focus.
- Camera View looks through the render camera's position, rotation, FOV and moves, including upstream Transforms. With no camera wired to Render it uses the selected camera, else the first one in the shot.
- Free Roam is the orbit / fly view (hold the right button: look and W A S D, Q / E). Every Camera node is drawn as a camera body and a 2 m view frustum (the selected one yellow) and can be moved with the gizmo, wired or not. The gizmo is hidden on the camera being looked through.
- A new Camera node is at (0, 1.5, 6), pitched down to aim at (0, 0, 0).
- A selected node with 2 or more position keys shows its motion path as a dotted line, with a cross at each key. The path is the curve, in the parent's current space.

**Keyframes panel**

One window (`studio_kimya_keyframes.{h,cpp}`, `StudioKimyaKeyframes`) holds the dope sheet and the curve editor. They share one time ruler, one playhead, one horizontal view (start time and pixels per second) and one key selection, so switching modes loses nothing.

- Toolbar (drawn symbols; tooltips name them): **Dope Sheet** / **Curves**, Play, Stop, Key Position / Rotation / Scale / all three, Previous / Next Keyframe, Auto Key, show all animated nodes (off: the selected one), show / hide the node graph; in Curves also the parameter, component, key time, interpolation and Align Handles; then Delete Selected Keys and the timecode (current frame and seconds bright, the shot's totals dimmed).
- **Dope Sheet:** a summary row per node with keys or camera moves (camera moves are bars), and one row per keyed parameter under it (the triangle folds them). A summary diamond stands for every key of that node at that time. Clicking a diamond selects it, selects its node and moves the playhead there.
- **Curves:** one parameter of the selected node, one line per component. The primary selected key shows its handles. Selected keys that aren't shown stay selected ("N selected (M not shown)"), and Delete, drag and copy act on them too.
- **Selection:** drag on empty space for a box (Shift adds); Shift+click toggles a key. A click on empty space moves the playhead and clears the selection.
- **Retiming:** dragging a selected key moves the whole selection in whole frames; the move is refused if any key would leave the shot or land on a key that stays. In Curves the pointer's height also changes the value of the shown curve's selected keys.
- **Navigation:** right, middle or Space+left drag pans in two directions. The wheel (with or without Ctrl) zooms time at the cursor; Shift+wheel zooms values in Curves and scrolls rows in the dope sheet. **Home** fits every key in the shot. Until you zoom or pan, the shot fills the width. Space over the panel plays when released, unless it was used to pan.
- **Key clipboard:** Ctrl+C / Ctrl+X / Ctrl+V / Ctrl+D with the panel focused act on keys. Paste puts the earliest key at the playhead, replacing keys already at those times, and is refused if a key would land past the end; keys copied from one node paste onto the selected node's matching parameters. Duplicate puts the copy one frame after the selection.

**Editing keys and menu**

| Keys | Action |
|---|---|
| Tab | Camera View / Free Roam |
| F | Fullscreen Scene Preview (also on Timeline); F or Esc leaves |
| G | Frame the selection |
| Delete, Backspace | Delete the selected nodes and their wires (with the Keyframes panel focused: the selected keys) |
| Ctrl+D | Duplicate (nodes, or keys when the Keyframes panel is focused) |
| Ctrl+C / Ctrl+X / Ctrl+V | Copy / Cut / Paste |
| Ctrl+Z / Ctrl+Shift+Z or Ctrl+Y | Undo / Redo |

- They are ignored while a text or numeric field has the focus; all but Tab are also left to other editor docks while one of those has the focus.
- Copy, paste and duplicate work on one or several nodes selected in the graph or the Stage Outliner (Ctrl / Shift click). Copies keep parameters, keys, curves, the hidden flag and the wires between the copied nodes; they get new IDs, sit (40, 40) down and right and end up selected, and balloon targets that were copied too point at the copies. External wires are not copied. The unique Render node is skipped while the shot has one. One undo step. The clipboard survives switching shots.
- Right-clicking a node, empty graph space or an outliner entry: Add Node, Duplicate, Cut, Copy, Paste, Disconnect Wires, Delete.
- Undo is the page's own: up to 100 whole-shot snapshots, one per edit (a drag is one step). Loading or creating a shot clears it.

**Editing values**

- Editing a keyable value keys it at the current time when Auto Key is on or the value already has keys; otherwise it sets the static value. The gizmo writes the selected node's `position` / `rotation_deg` / `scale` the same way (position converted into its parent's space).
- Curve editing: see "Keyframes panel" above. The time field moves the primary key alone; interpolation applies to every selected key.
- In debug builds the Studio runs `StudioKimyaGraph::self_test()` at start and prints any failure.

## Phase 5

### Godot UI toggle

- **Godot UI** (in the **Studio** menu, top right) replaces Godot Advanced. Off (the default) while the Studio is shown: the scene tab strip, the 2D / 3D / Script / Game / Asset Store / Studio switcher, the run / play / movie buttons and the bottom dock (Output, Debugger, Audio, Animation, Shader Editor) are hidden, and so are the side docks (distraction-free mode). On: all of them show.
- Saved in EditorSettings project metadata, `kimya_studio` / `godot_ui`.
- Leaving the Studio always shows the bars again. Hidden buttons don't take their shortcuts (F5, Ctrl+F1..), so use the toggle first.
- The bars are found by class in the editor's node tree (`EditorSceneTabs`, `EditorRunBar`, `EditorBottomPanel`, and the main screen buttons' parent in `EditorTitleBar`); no editor file is changed.

### Layout

- Nodes and Timeline use sub-windows instead of splits (see "Panels and layout").
- Every split on every other Studio page keeps its dragged offset in EditorSettings project metadata, section `kimya_layout`, key `<page>_split_<n>` (`nodes`, `timeline`, `sets`, `characters`, `assets`, ...; `n` is the split's order on the page), restored when the project opens. Adding a split to a page renumbers the ones after it.
- Splits' panels are clipped, with size floors capped at 140 x 80; each page scrolls when the window is smaller than its content; the Nodes and Timeline toolbars wrap. Deliver's settings / history split is kept the same way (Phase 7).

### VideoPlane

Node type `video_plane` (0 inputs, one output): a video on a quad, wired into Merge or Transform.

| Param | Default | Meaning |
|---|---|---|
| `video_path` | `""` | `.ogv`, or `.mp4` / `.mov` / `.webm` |
| `start_time_sec` | 0 | Shot time the clip appears; hidden before it |
| `in_offset_sec` | 0 | Video time shown at that moment |
| `speed` | 1 | Video seconds per shot second |
| `loop` | false | Loops from `in_offset_sec` to the end; off holds the last frame |
| `width_m` | 4 | Quad width; the height follows the video |
| `opacity` | 1 | |
| `billboard` | `disabled` | `disabled`, `enabled`, `fixed_y` |
| `shaded` | true | **Affected by Lights & Shadows**: on, scene lights fall on the plane and it casts and receives shadows; off, the video shows its own colours and casts none. Shots saved before this keep their stored `false` |
| `position`, `rotation_deg`, `scale` | (0, 1.5, 0), 0, 1 | As other objects |

- Video time = `in_offset_sec + (t - start_time_sec) * speed`, a function of the shot time alone (nothing plays on its own; the frame is decoded or seeked). The video's sound is not played.
- Conversion: FFmpeg (PATH, or Editor Settings > Kimya > FFmpeg Path) writes `res://renders/video_cache/<name>_<hash of path and modified time>.ogv` in the background (Theora q 7, a keyframe every 12 frames, no audio). It writes `.part.ogv` and renames it when finished. The viewer rebuilds when it's done.
- Code: `studio_kimya_video.{h,cpp}`.

### Bezier handles

- A key may hold `in_handle` and `out_handle`, offsets `[dt, dv]` from the key, and `broken` (bool). A vector key's handle is an array with one pair or `null` per component. All optional: old files are unchanged.
- Handles apply to `smooth` segments. With neither handle the segment is the Catmull-Rom Hermite as before; a missing side is that tangent as a handle (a third of the segment long), so the first drag doesn't jump. `dt` is clamped inside the segment, so time never runs backwards.
- Curves mode: the primary selected key shows both handles. Dragging a tip shapes the curve and turns the segment smooth; the other side keeps the same slope. **Shift** drag moves one side alone and marks the key broken until **Align Handles**.
- Changing a key's value (inspector, gizmo, Auto Key) keeps its handles.

## Timeline page (Phase 5)

Schema 1 and the single clip row described here were replaced in Phase 8B (see "Phase 8B, multi-track Timeline").

### `res://data/kimya_timeline.json`

```json
{
	"schema_version": 1,
	"audio_path": "res://music/song.wav",
	"audio_offset_sec": 0.0,
	"bpm": 120.0,
	"snap_to_beats": true,
	"beat_markers": [0.0, 0.5, 1.0],
	"clips": [ { "id": "clip_1", "shot_path": "res://shots/kv_shot_01.json", "in_sec": 0.0, "out_sec": 5.0 } ]
}
```

- Clips play one after another in array order; `in_sec` / `out_sec` are shot times. `audio_offset_sec` is where the music file starts on the timeline (negative skips into it). `beat_markers` are timeline seconds.
- Code: `studio_kimya_timeline.{h,cpp}` (`StudioKimyaSequence`: data), `studio_kimya_timeline_page.{h,cpp}`. Saved by Save All / Ctrl+S; the tab shows `*`.

### Page

- Preview (viewer at the output's aspect) of the active clip's shot at its local time, through its render camera; settings column on the right; tracks below.
- **Video / Shot track:** drag a clip to reorder; drag an edge to trim (later clips follow; with Snap to Beats the clip's end lands on a marker within 10 px, else on a whole frame); double-click opens the shot in Nodes.
- **Audio track:** waveform for `.wav`, placeholder bars for `.ogg` / `.mp3`; beat markers can be dragged. **Make Beat Grid** replaces them with one every 60 / BPM seconds from the music's start.
- Keys: Space play / pause, **M** marker at the playhead, Delete the selected clip or marker. Wheel zooms, Shift+wheel or middle-drag pans.
- The preview reads shots from disk (save on Nodes first); it re-reads them each time the tab is shown. The page has no undo.

## Phase 6

### Video conversion progress

- FFmpeg runs through non-blocking pipes (`-progress` on stdout, the video's `Duration:` on stderr). Both are drained every frame until no job is left, so a conversion finishes with its page closed.
- The VideoPlane inspector and the trim dialog show "Converting video..." with a progress bar (indeterminate until FFmpeg reports a length). The viewer rebuilds when it's done.

### VideoPlane inspector and trim dialog

- Inspector: **Choose Video...**, **Trim and Configure Video...**, a start / end / length summary, then **Timing and Playback** (speed, loop), **3D Plane and Framing** (width, billboard, position, rotation, scale) and **Appearance** (opacity, Affected by Lights & Shadows).
- Dialog: preview with Play / Pause and a scrubber; a bar of the whole video with a draggable **Start Marker** (`in_offset_sec`) and the shaded **Shot Span**, `(duration - start_time_sec) * speed`; then every setting in the same groups (billboard: Off, Y-Axis, Full). Edits apply at once and undo like inspector edits.

### Picking and tool keys (Nodes)

- A click without a drag, off the gizmo, selects the nearest object by its bounds: asset, character, puppet, Text3D, VideoPlane, light, and in Free Roam camera. Overlays and Transform / Merge aren't pickable.
- **Select** (V or Esc, no gizmo), **Move** (M), **Rotate** (R), **Scale** (E), **G** frames the selection in Free Roam; **F** is the fullscreen preview. Ignored while typing and while the right button flies.

### Nodes layout

- The viewer fills its panel. Camera View darkens what lies outside the output's frame and widens the view's FOV so the frame matches the render; Free Roam only outlines it. Overlays lay out inside the frame (the SubViewport's `kimya_frame` meta; absent in a render).
- Stage Outliner and Node Inspector are framed, titled panels. Opening or switching shots centres the graph on its nodes.
- The Studio bar's Save All status label is gone (the toast says the same).

### Timeline audio

- Audio comes from the imported resource, else it is read straight from the `.wav` / `.ogg` / `.mp3` file.
- Dragging the playhead while stopped plays 0.1 s of the music there.

## Phase 7

### Deliver page

- **Source:** Full Timeline Sequence (every clip in order, with the Timeline's music) or Single Shot (silent). Deliver renders the saved files and says so when Nodes or Timeline has unsaved edits.
- **Format:** Shika Studio Cutscene (`.ogv`, Theora + Vorbis), Music Video Master (`.mp4`, H.264 + AAC), PNG Frame Sequence. The size is the project bar's Output; the format and frame rate start at the project's each time the tab opens. Encoding settings: see "Phase 8A, Deliver controls".
- **Rendering:** a hidden SubViewport (its own 3D world) at the output size. One frame per editor frame: apply the shot at `frame / fps`, draw once, read the image on the next frame, save `res://renders/.tmp_frames/f%08d.png` (the folder has `.gdignore`). The view is the render camera holder's pose and FOV, as in the Timeline preview. With no Light node a default sun lights the shot; with no environment a default grey one is used, which may differ slightly from the viewer's. A shot without a Render node or a wired camera stops the render. A video still converting refuses to start.
- **Encoding:** FFmpeg through `StudioKimyaFFmpeg` (the shared non-blocking pipe helper in `studio_kimya_video.{h,cpp}`), with progress from `-progress`. The music is delayed (`adelay`) by a positive `audio_offset_sec` or trimmed (`-ss`) by a negative one, padded, and cut to the video's length. It writes `<name>.part.<ext>` and renames it when done; the frames are then deleted. PNG output moves the frames to `res://renders/<name>_frames/`.
- Names are `timeline_<date>_<time>` or `<shot>_<date>_<time>`. Progress shows the frame, elapsed and remaining time; **Cancel** stops either stage and deletes the temporary files. A render keeps going with the tab hidden; the editor window must not be minimised.
- **Render History:** the `.ogv`, `.mp4` and `_frames` folders in `res://renders`, with format, length and fps (from `res://renders/kimya_renders.json`, written per render) and size. **Open Renders Folder**; **Delete Render** moves it to the system Trash after a confirmation.
- Code: `studio_kimya_deliver_page.{h,cpp}`.

### Import from Project

- **Import from Project...** in the Studio menu (every tab) and **Import...** on the Nodes toolbar. Pick another project's folder (it must hold `project.godot` and not be this project).
- The list shows its Characters (`data/characters.json`), 3D Props (`props/*.json` that are props, `props/**/*.glb`) and 3D Sets (`scenes/*.json`), with a filter. Ticking a set ticks the props and characters it names (`prop_id`, `character_id`); ones missing from that project are listed.
- Import: props go to `res://props/<id>.json` (a `.glb` keeps its path under `props/`, with the files beside it of the same name), sets to `res://scenes/<id>.json`, characters are merged into `res://data/characters.json`. Every `res://` string in them that is a file of the other project is copied to `res://assets/imported/<project folder>/<its path>` and rewritten. `uid://` references are counted and left. IDs this project already has are skipped unless **Replace existing** is ticked. A report lists what happened; the file system is rescanned.
- Code: `StudioKimyaProject::scan_project` / `import_items` (`studio_kimya_project.{h,cpp}`), `studio_kimya_import_dialog.{h,cpp}`.

### Timeline undo and split

- Every edit (clips added, deleted, moved, trimmed, split, markers, audio file, offset, BPM, snap) is an undo step; a whole drag is one. Ctrl+Z, Ctrl+Y or Ctrl+Shift+Z; 100 steps. The history survives a reload that changes nothing (Save All, then back to the tab).
- **Split at Playhead** (S or Ctrl+B): the clip under the playhead becomes two (the second gets a new ID, same shot), refused within `MIN_CLIP` of a cut. The shot file is untouched.

## Phase 8A

### Spacebar

- **Space** plays / pauses on Nodes and Timeline (`StudioUI::space_plays`, `studio_editor_plugin.{h,cpp}`). It does nothing while a text or numeric field (`LineEdit`, `TextEdit`, `SpinBox`, `CodeEdit`) has the keyboard, while a dialog is open over the editor, or while another editor dock has the focus. While the right button flies the Nodes camera it is swallowed without playing. The key is consumed, so a focused button isn't clicked too.

### Animation keyframes

A Character node's `animation` can change over a shot. `params.animation` stays as the animation before the first key, so older shots are unchanged.

```json
"keyframes": { "animation": [
	{ "t": 2.0, "v": "walk", "interp": "stepped", "restart_frame": true },
	{ "t": 4.5, "v": "attack", "interp": "stepped", "restart_frame": true }
] }
```

- It is the only keyed value that is a string. `interp` is always `stepped`. `restart_frame` (default true) starts the frames over at that key; off, they run on from the last key that restarted them (or the shot's start).
- `StudioKimyaGraph::animation_at()` is the one place that reads it: the last key at or before the node's quantized time (Animate on Ns), and the seconds since the restart, which drive `StudioScene3D::character_frame`. A held `frame` (0+) uses the keyed animation's cells.
- Inspector: the diamond beside **Animation**; choosing an animation keys it when Auto Key is on or keys exist. At a key, **Restart frames at this key**.
- The keys show in the dope sheet (with their names) and in the Keyframes panel as **Animation**, where they move in time and can be deleted.

### Deliver controls

- **Frame Rate:** any whole number from 1 to 120, for all three formats. Animate on Ns counts frames at the render's rate, not the project's.
- **Quality:** High / Medium / Draft fill **CRF** (16 / 20 / 26) for `.mp4` or **Theora Quality** (9 / 7 / 5) for `.ogv`, which can then be changed. The preset also picks the x264 speed (slow / medium / veryfast).
- **Target Bitrate** (kbps, 0 = off) replaces the quality value (`-b:v`; `.mp4` also `-maxrate` / `-bufsize`).
- **Audio Bitrate:** 128k / 192k (default) / 320k for both formats, resampled to 48 kHz stereo.
- **YUV420p** (`.mp4` only, on by default); off writes `yuv444p`. `.ogv` is always 4:2:0.
- **Estimates:** render time and file size update when the source, shot, format, frame rate, quality or Output size change. They are guesses (rough defaults), corrected by up to five past renders of the same format through `res://renders/kimya_renders.json`, which now also stores `render_sec`, `megapixels`, `bytes` and `estimate_bytes`. With a target bitrate the size follows from the bitrate.

## Phase 8B

### Playback FPS
The project bar's "Output:" label is now **Playback FPS:**, with a 1 to 120 box before the preset menu. It and the size save to `res://data/kimya_project.json` at once, keeping the preset and format; choosing a preset sets its own fps. Nodes and Timeline update immediately. Keyframes are in seconds, so fps changes smoothness and frame numbers, not speed.

### Multi-track Timeline
`res://data/kimya_timeline.json`, schema 3:

```json
{
	"schema_version": 3, "snapping": true, "snap_to_beats": true, "bpm": 120.0, "beat_markers": [0.0, 0.5],
	"tracks": [ { "id": "v1", "type": "video", "name": "V1", "mute": false, "solo": false, "lock": false } ],
	"clips": [
		{ "id": "clip_1", "track": "v1", "kind": "video", "path": "res://assets/imported/media/a.mp4",
			"start_sec": 0.0, "in_sec": 0.0, "out_sec": 8.0, "source_sec": 8.0, "link_id": "link_1",
			"transform": { "on": true, "zoom_x": 1, "zoom_y": 1, "zoom_link": true, "pos_x": 0, "pos_y": 0, "rotation": 0,
				"anchor_x": 0, "anchor_y": 0, "pitch": 0, "yaw": 0, "flip_h": false, "flip_v": false },
			"crop": { "on": true, "left": 0, "right": 0, "top": 0, "bottom": 0, "softness": 0, "retain": false },
			"keys": { "zoom_x": [ { "t": 0.0, "v": 1.0, "interp": "linear" } ] } },
		{ "id": "clip_2", "track": "a1", "kind": "audio", "path": "res://assets/audio/a_x.wav", "start_sec": 0.0,
			"in_sec": 0.0, "out_sec": 8.0, "link_id": "link_1", "volume_on": true, "volume_db": 0.0, "pan_on": true, "pan": 0.0 }
	]
}
```

- `kind` is `shot`, `video`, `image` (video tracks) or `audio` (audio tracks). `source_sec` is a media file's length. Clips on a track never overlap.
- Keyframe times are the clip's **source time**, so trims and splits don't move them.
- Migration: schema 1 goes onto V1 and a "Music" track; a schema 2 linear `volume` becomes `20*log10(v)` dB (0 becomes -100); Transform and Cropping default to identity. The first save keeps the old file as `kimya_timeline.v1.bak.json` or `.v2.bak.json`.

**Editing**

- Track headers: name (double-click renames), **M**ute, **S**olo, **L**ock. A locked track's clips ignore clicks and edits.
- **A** selection tool, **B** blade, **Ctrl+B** split at the playhead, **S** snapping, **M** marker. Space, Delete, Ctrl+C / X / V / D, undo and redo.
- Shift+click adds or removes; drag on empty space draws a box. Move, delete, copy and duplicate act on the whole selection. Drag either edge to trim; a drop or paste over a clip overwrites it.
- **Linked clips** (`link_id`, chain badge): with the toolbar Link on, they select, move, trim, split and delete together. A partner whose edge differs (J / L cut) isn't trimmed with it. Right-click **Link** / **Unlink**. An edit that reaches a locked track is refused.
- **Import** (OS drop or **+ Add Media...**): video and audio are copied to `res://assets/imported/media/`, images to `res://assets/imported/`. A video with sound also places its extracted WAV on a free audio track, linked (the editor waits for FFmpeg). Images start at 5 s and trim freely.
- **Beats** (the ruler's left label) opens BPM, Make Beat Grid, Clear Markers and Snap to Beats.
- Right-click a video or image clip: **Send to Nodes Shot...** makes a shot with a VideoPlane or ImagePlane showing it. Double-click a shot clip opens it in Nodes at the playhead's frame.

**Clip inspector** (`studio_kimya_clip_inspector.{h,cpp}`): collapsible sections with an on/off box; each animatable row has a keyframe diamond and reset.

- Picture clips (shot, video, image): **Transform** (Zoom X/Y with link, Position, Rotation, Anchor, Pitch, Yaw, Flip H/V) and **Cropping** (Left, Right, Top, Bottom, Softness, Retain Image Position).
- Audio clips: **Volume** (-100 to +30 dB) and **Pan** (-1 left to +1 right).

**Picture** (`studio_kimya_compositor.{h,cpp}`): the Timeline preview and Deliver use the same compositor. Video tracks are drawn bottom up (the top listed is in front); black shows where nothing covers. Each source is fitted to the output; Position and Anchor are output pixels with y up, Rotation is degrees counter-clockwise, Pitch and Yaw are radians (-1.5 to 1.5) with perspective, Cropping and Softness are source pixels (a shot's source is the output size). **Retain Image Position** keeps the crop window fixed in the frame while the picture moves behind it. Mute wins over Solo.

### Shots from the Timeline
- **+ New Shot Clip** writes `res://shots/<id>.json` (Camera, Sun, Merge, Render) and places it on the selected video track.
- Trimming a shot clip sets the shot's duration to the longest out point of that shot's clips (saved at once unless the shot already has unsaved edits). Overwrite, split and delete leave it; keyframes are never removed. Undo restores it.
- Double-clicking a shot clip opens it in Nodes. There, playback plays the audible audio tracks over that clip's window, in step with the playhead (the opened clip, else the shot's first).

### Drag-and-drop and audio extraction
- While Studio is shown, OS files dropped on the Timeline become clips at that track and time (video, audio); on Nodes they become a VideoPlane (video), ImagePlane (image) or Asset (`.glb`) node. Files from outside are copied to `res://assets/imported/media/`. Drops elsewhere reach the editor's usual import.
- An Asset node's `source` may now be a `.png`, `.jpg` or `.webp`: a Sprite3D 2 m tall.
- **Extract Audio** (video clip) and **Add Audio to Timeline** (VideoPlane inspector) write `res://assets/audio/<name>_<hash>.wav` with FFmpeg (the editor waits) and put it on an audio track with room.

### Deliver
The full timeline renders up to the last video-track clip: gaps black, video clips from their converted `.ogv` (converted before the render can start). Audible audio clips are each delayed to their start and mixed (`amix`, not normalised), with their dB volume and pan; keyed values become FFmpeg expressions of time. Picture frames come from the compositor, so Transform and Cropping match the preview. Single Shot stays silent.

## Phase 8C

### Panels and layout
`studio_kimya_dock.{h,cpp}` (`StudioKimyaDock`, a canvas of `StudioKimyaWindow`s). Nodes windows: `viewport`, `graph`, `keyframes`, `outliner`, `inspector`. Timeline windows: `preview`, `inspector`, `tracks`. The toolbars stay fixed above.

- Each window has an 8 px grip bar (drag to move, double-click to maximize; the panel's name is its tooltip) and 8 resize handles. The shade and maximize buttons appear only while the pointer is over the top of the window. Clicking raises it; there is one flat neutral border, focused or not. The Viewer window is flush: its content runs to the 1 px frame and a transparent edge overlay keeps the resize handles.
- A dragged or resized edge within 12 px of another window's edge (side by side or about to be) or of the workspace edge snaps to it, with a guide line. Windows may still overlap when moved past that range; resizing one never moves another.
- The Keyframes panel's graph button hides or shows the Node Graph window. **Reset Layout** (Studio menu) restores both pages.

`res://data/kimya_layout.json`, written when a drag ends and on every toggle. `rect` is `[x, y, width, height]` as fractions of the workspace; windows are listed bottom to top. Schema 1 (the split-and-tab dock) is ignored. Schema 3 merged the Nodes timeline and curves windows: a page saved with a window that no longer exists falls back to its defaults, and other pages keep their arrangement.

```json
{
	"schema_version": 3,
	"pages": {
		"nodes": {
			"windows": [ { "id": "viewport", "rect": [0, 0, 0.72, 0.54], "collapsed": false, "maximized": false, "hidden": false } ]
		}
	}
}
```

### Studio menu and fullscreen
- Top bar: tabs, Search, **Save All**, and the **Studio** menu (Import from Project..., Problems with its count, SFX, Godot UI, Reset Layout).
- **F** on Nodes or Timeline shows only the preview, hiding both Studio bars, every panel, the grid, gizmo and overlays; **F** or **Esc** restores. Ignored while typing, while the right button flies and in a dialog. Space and Tab still work; nothing can be edited.
- Releasing the right button after looking around puts the cursor back where the look started.

### Viewer margin HUD (Nodes)
In the margins beside the output frame: left Cam / Free Roam, Frame (G), Full (F), Grid, Snap (gizmo steps of 0.25 m and 15 degrees instead of 0.05 m and 5); right the selection's name, gizmo mode, position, rotation and scale. A side hides when its margin is narrower than its contents. Subtitles and balloons stay inside the frame.

### Lights
- A `light` node's `light_type` is `directional`, `omni` or `spot`; + Add Node > Lights presets it.
- `god_ray` (false) and `ray_opacity` (0.25, keyable) apply to omni and spot: the shared volumetric rays of `StudioGodRays`, which turn shadows on. Omni and spot lights are built by `StudioPropBuilder::make_light`. Rays are not clipped by the floor or solids on the CPU; the shader fades them where they meet geometry.
- The viewport draws every light in Free Roam (only the selected one in Camera View): parallel arrows for directional, a cone for spot (`spot_angle` is half the cone), three range circles for omni. They follow animation.

### Autosave
Editor Settings > Kimya > Autosave Interval (`kimya/autosave_interval_sec`, default 60, 0 off). Unsaved shot and timeline edits are copied into `res://data/.autosave/` (skipped while the left mouse button is down). Save All clears it.

`res://data/.autosave/manifest.json`:

```json
{
	"schema_version": 1,
	"saved_at_unix": 1797300000,
	"entries": [ { "kind": "shot", "source": "res://shots/kv_shot_01.json", "snapshot": "res://data/.autosave/shots__kv_shot_01.json", "saved_at_unix": 1797300000, "source_modified_unix": 1797299000 } ]
}
```

The first time Studio is shown, snapshots newer than their source files bring up **Restore Autosave** / **Discard** / **Ask Later**; autosave waits for the answer. Restoring keeps each replaced file as `<snapshot>.before_restore`.

### VideoPlane sizing and framing
- **Match Video Resolution** (inspector, trim dialog): width = video pixels / 1000 (1920 px = 1.92 m) and an uneven scale is made even. The height always follows the video's shape.
- **Frame Camera in Front of Video** (outliner, graph and viewer right-click on a selected VideoPlane): the shot's camera is put square to the plane, at the distance where the video fills the frame (another aspect is cropped). Position and rotation are written under the Auto Key rules; camera moves can override them.

## ImagePlane and ImageOverlay

### ImagePlane

Node type `image_plane` (0 inputs, one output): a picture on a quad in the 3D scene, wired into Merge or Transform like a VideoPlane. In `+ Add Node > Media`.

| Param | Default | Meaning |
|---|---|---|
| `texture_path` | `""` | A `res://` `.png`, `.jpg`, `.jpeg` or `.webp`. **Browse...** copies a file from outside the project into `res://assets/imported/` |
| `width_m`, `height_m` | 4, 2.25 | Quad size in metres (keyable). **Match Image Resolution** sets them to pixels / 1000 (1920 x 1080 = 1.92 x 1.08 m), keeping the image's shape, and evens an uneven scale |
| `pivot` | `center` | `center`, or `bottom_center` (the plane stands on its origin) |
| `billboard_mode` | `disabled` | `disabled`, `fixed_y`, `enabled` |
| `double_sided` | true | Off culls the back |
| `shaded` | true | **Affected by Lights & Shadows**: on, lights fall on it; off, unshaded and no shadow |
| `alpha_cut` | `blend` | `blend`, or `discard` (alpha scissor at 0.5: a lit cut-out casts and receives shadows; a blended plane casts none) |
| `filter_nearest` | false | Nearest-neighbour sampling |
| `flip_h`, `flip_v` | false | Mirror the picture |
| `opacity` | 1 | 0..1, keyable |
| `tint` | `[1,1,1,1]` | Colour multiplied into the picture, keyable |
| `emission_color` | `[1,1,1,1]` | Keyable; the picture's own colours are multiplied by it |
| `emission_energy` | 0 | 0..8, keyable; 0 turns emission off |
| `position`, `rotation_deg`, `scale` | (0, 1.5, 0), 0, 1 | As other objects |

- Keyable parameters have a diamond toggle and Curves support, and follow the usual Auto Key rules. Texture, pivot, billboard, double-sided, shaded, alpha cut, nearest filter and flips rebuild the plane.
- The viewport picks it by its bounds and the Move / Rotate / Scale gizmos work on it. **Frame Camera in Front of Image** (outliner, graph and viewer right-click on a selected ImagePlane) puts the shot's camera square to the plane, at the distance where the image fills the frame (another aspect is cropped), under the same Auto Key rules as the VideoPlane's.
- Code: `studio_kimya_graph.cpp` (`_build_image_plane`, `_apply_image_plane`), `studio_kimya_nodes_page.cpp` (`_build_image_inspector`, `_match_image_resolution`, `_frame_camera_on_plane`).

### ImageOverlay

Node type `image_overlay` (0 inputs, one output): a flat picture drawn inside the 16:9 frame, over the 3D scene. It ignores the 3D camera and the scene's lights, and is drawn the same in the Nodes viewer (inside the output frame) and in Deliver's offscreen render. In `+ Add Node > Overlays`. It is an overlay type: no `position`, no gizmo, not pickable.

| Param | Default | Meaning |
|---|---|---|
| `texture_path` | `""` | As ImagePlane |
| `fit_mode` | `contain` | `contain` (whole picture, bars), `cover` (fills, crops), `stretch` (fills the frame, ignoring shape), `pixel_size` (1 image pixel = 1 pixel of a 1080-line frame, scaled with the output) |
| `offset_px` | `[0, 0]` | Shift from the frame's centre, in pixels of a 1080-line frame |
| `scale` | `[1, 1]` | Per-axis, about the picture's centre (negative flips) |
| `rotation_deg` | 0 | About the picture's centre |
| `filter_nearest` | false | Nearest-neighbour sampling |
| `z_order` | 0 | The CanvasLayer's layer; text overlays use layers 1 to 3, so 0 sits under them |
| `opacity` | 1 | 0..1, keyable |
| `tint` | `[1,1,1,1]` | Keyable |

- Numeric parameters (offset, scale, rotation, z order) are keyable too; `texture_path`, `fit_mode` and `filter_nearest` rebuild.
- Code: `studio_kimya_graph.cpp` (`_build_image_overlay`, `_apply_image_overlay`). Deliver needed no change: it builds the shot through the same graph, and with no `kimya_frame` meta the frame is the render's viewport.

### Dropping images on Nodes

- `.png`, `.jpg`, `.jpeg` or `.webp` dropped on the Nodes viewport or graph are copied to `res://assets/imported/` (a file already in the project is used in place, an identical copy is reused), become an ImagePlane sized to the picture's shape (longest side 4 m), and join the first open Merge input. Videos still make a VideoPlane (`res://assets/imported/media/`) and `.glb` an Asset node. An Asset node's `source` may still be an image.
- Code: `StudioKimyaNodesPage::drop_files`, `StudioKimyaProject::import_media` (new `p_subfolder` argument) and `is_image_file`.

## Phase 9

### Audio clip volume and pan

- Audio clips in `res://data/kimya_timeline.json` (schema stays 2) gain two keys: `volume` (0.0 to 2.0, default 1.0, 1 = as recorded) and `pan` (-1.0 left to +1.0 right, default 0.0). Older files read as the defaults; unknown keys are kept; split and duplicate copy them. Other clip kinds don't store them.

```json
{ "id": "clip_3", "track": "a1", "kind": "audio", "path": "res://music/song.wav", "start_sec": 0.0, "in_sec": 0.0, "out_sec": 30.0, "volume": 0.8, "pan": -0.25 }
```

- **Timeline inspector** (Clip / Track Inspector): with an audio clip selected, **Volume** and **Pan** show as a slider and a number box each, and **Reset Volume and Pan**. Each edit is an undo step like any other timeline edit.
- **Preview** (Timeline, and the Nodes shot preview, which share `StudioKimyaMixer`): the player's volume is `linear_to_db(volume)`; a panned clip gets its own runtime audio bus with an `AudioEffectPanner`, removed by `forget()` and when the mixer leaves the tree. Changes are heard while playing.
- **Deliver:** each clip's filter chain is `aresample, aformat, [volume=V,] [pan=stereo|c0=L*c0|c1=R*c1,] adelay`, the volume and pan parts only when they aren't the defaults (so older renders are unchanged). The pan law in the render is a linear balance (L = min(1, 1 - pan), R = min(1, 1 + pan)); the preview uses Godot's own panner, so the two can differ slightly.

### Left / Right: one frame

- **Left Arrow** and **Right Arrow** step the playhead exactly one frame at the playback FPS (`round(t * fps) +- 1`), inside the shot (Nodes) or the timeline (Timeline). Held keys repeat; they also step while playing.
- They do nothing (and aren't consumed) while a `LineEdit`, `TextEdit`, `SpinBox`, `CodeEdit` or inline rename box has the keyboard, while focus is in a list, tree, slider, drop-down, tab bar or scroll bar, while a dialog is open or the page isn't shown, while the Nodes camera is flying, or with Ctrl, Shift, Alt or Meta held. `StudioUI::arrow_steps()` (`studio_editor_plugin.{h,cpp}`) is the guard.

### Hide a node

- Shot nodes get a node-level `"hidden"` (bool, default false; next to `animate_on_n`, not in `params`). The Render node can't be hidden.

```json
{ "id": "light_2", "type": "light", "name": "Rim", "hidden": true, "animate_on_n": 1, "params": { } }
```

- **Double-click a node's card body** in the Node Graph to hide it; double-click again to show it. It is an undo step. The Inspector's **Hidden** box does the same.
- A hidden node, and everything wired into it, is left out of the Nodes viewer, the Timeline preview and Deliver renders (`StudioKimyaGraph::apply` hides the holder and any overlay layer). A hidden Camera is not chosen as the render camera, so the next Camera is used. Hidden nodes can't be clicked, box-selected or moved with the gizmo, and their wireframes aren't drawn.
- The card is dimmed with a "[hidden]" mark in its title, and the Stage Outliner row is greyed with "[hidden]".
- Nodes have no sound of their own (a VideoPlane is silent), so hiding is visual.

### Marquee and multi-select (Nodes viewer)

- **Left-drag across the viewer** (starting off the gizmo, 4 px or more) draws a box and selects every visible object whose bounds' centre falls inside it on screen (a Camera or Light by its drawn body; overlays, Merge, Render and hidden nodes are skipped). Without Shift it replaces the selection (an empty box clears it); with **Shift** it adds. **Shift+click** toggles one object. A plain click still selects one.
- The selection is the Node Graph's own, so Ctrl+D, copy, cut, delete and the outliner highlight act on all of it. The gizmo sits on the last selected object; **Move, Rotate and Scale** apply the same change to the others through the usual value rules (Auto Key, keys, undo): the same world offset, the same Euler step in place (not about a shared centre), the same scale ratio. Nodes without `scale` (lights, cameras) skip scaling.
- Code: `StudioKimyaNodesPage::_viewport_input`, `_marquee_select`, `_toggle_selected`, `gizmo_set_state`; `StudioPropViewport::project_point`.

### Rename

- Any node: right-click > **Rename...**, double-click its Stage Outliner row, double-click its Node Graph **title bar**, or edit **Name** in the Node Inspector. The name (trimmed, not empty) changes at once in the outliner, the inspector and the graph card; IDs, wires and balloon targets don't change. One undo step. Code: `StudioKimyaGraph::rename_node`.
- The card body double-click is Hide; the title bar double-click is Rename.

### Studio theme, focus and fonts

- `studio_theme.{h,cpp}`: `StudioTheme::apply` gives the Studio root one Theme with an empty `focus` style for buttons, toggles, drop-downs, lists, trees, tab bars, sliders, pickers, the graph and its nodes, so no blue focus border shows. Text fields keep a neutral grey focus edge. `StudioUI::strip_focus_rings` keeps buttons and sliders from taking keyboard focus.
- `StudioFocusRelease`: Enter or Esc releases a `LineEdit`; Esc releases a `TextEdit`. Left / Right then step frames again.
- Font tiers (times EDSCALE): section headers 13.5 px bold #F2F4F8; row labels and tabs 12 px #B4BAC6; values, timecodes and ruler ticks 12 px monospace #E6EAF0; metadata, IDs and hints 10.5 px #788091. Helpers: `make_header`, `make_value`, `make_meta`.

### Number boxes

`studio_drag_number.{h,cpp}` (`StudioDragNumber`, a `Range`) replaces `SpinBox` on every visible Studio tab: a flat dark box with no arrows. Drag sideways to scrub (Shift 0.1x, Ctrl 10x), click to type (simple expressions work), Enter commits and Esc cancels (both release the keyboard), double-click restores the default where the field has one. `make_slider_row` adds a linked slider. The hidden tabs keep `SpinBox`.

## Branch rules

- Merge main into `kimya-studio`; never rebase.
- Kimya code goes in new `editor/plugins/studio_kimya_*` files (the `*.cpp` glob in `editor/plugins/SCsub` picks them up).
- Fixes to shared builders land on main first.
- C++ and GDScript twins stay alike, as in Shika Studio.

## Phases

See the Implementation Map in `KIMYA_VISION.md`.

## Open

- A mockup of the Nodes workspace (graph, viewer, curves), before Phase 2.
- Delivering into a game: how Deliver picks the target game project (Deliver writes to res://renders only).
