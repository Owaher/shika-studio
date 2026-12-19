# AI guide: authoring Shika scenes with the Studio's tools

For an AI (or a person) writing scenes, maps and props as JSON. The tools are editor-only and never change
project sources; you edit the JSON yourself and use them to check the result.

## Calling a tool

Command line (from any folder; needs a Studio editor build):

```powershell
& "<studio>\bin\godot.windows.editor.x86_64.console.exe" --headless --path "<game>" -s res://runtime/tools/ai/studio_cli.gd -- inspect_scene_3d area=my_scene
```

Arguments are `key=value`; a value that parses as JSON is used as JSON. For anything with quotes use
`args_file=res://.tmp/args.json` (a JSON object). Exit 0 done, 1 failed, 2 validation errors.

Through MCP (editor open, `addons/studio_ai` and Godot AI enabled): the same names and parameters.

## Tools

| Tool | Parameters |
| --- | --- |
| `get_engine_capabilities` | none |
| `get_scene_schema`, `get_map_schema`, `get_prop_schema` | none |
| `get_schema` | `name`: scene, map, prop, material, environment, event_commands |
| `write_schemas` | `folder` (default `res://data/ai`) |
| `get_asset_catalog`, `get_texture_catalog` | filters, `offset`, `limit` |
| `validate_scene`, `validate_map`, `validate_prop` | `target` |
| `import_assets` (`refresh_assets`) | `paths`, `force` |
| `inspect_scene_3d` | `area`, `ids`, `kinds`, `name`, `region`, `marker_id`, `visible_only`, `include`, `offset`, `limit`, `queries` |
| `render_camera_marker`, `render_all_camera_angles` | `area`, `marker_id` or `camera`, `resolution`, `output_dir` |
| `preview_event` | `area`, `event` or `commands`, `backend`, `seed`, `capture`, `choices`, `dialogue_frames`, `state`, `inspect_ids`, `max_frames`, `resolution`, `include_ui` |
| `get_job_status`, `cancel_job` | `job_id` |
| `reload_scene_live` | `path`, `mode`, `dry_run`, `open` |

## The loop

1. `get_schema` / catalogs: use only fields and assets that exist.
2. Write the JSON. `validate_scene` / `validate_map` until there are no errors.
3. `inspect_scene_3d` for spatial checks; `render_all_camera_angles` to look at it.
4. `preview_event` for each event of the area.
5. With the Studio open, `reload_scene_live` so it shows your file.

```text
inspect_scene_3d area=my_scene queries=[{"type":"support","id":"crate_1"},{"type":"sightline","from":[0,1,5],"to":[4,1,0]}]
preview_event    area=my_scene event=intro capture={"after_commands":[0,3],"at_end":true} inspect_ids=["player"]
reload_scene_live path=res://scenes/my_scene.json dry_run=true
```

## Authoring conventions

- A 3D area has `"world": "3d"`; scenes live in `res://scenes`, maps in `res://maps`, the file name is the ID.
- Every object, light and marker has a unique `id`. Keep IDs stable: events, reload and selection use them.
- Units are metres. +Y is up. The default camera looks towards -Z.
- Characters and sprites stand on their `position` (feet). A prop's `position` is its origin, usually its base.
- `tile_3d` `size` is `[width, height]`; `trigger_3d` and crowd boxes are invisible volumes.
- Give every tile and sprite a texture: an untextured one draws magenta.

## Materials

- List presets with `get_asset_catalog` `{"type": "material_preset"}`; read `get_schema` `{"name": "material"}` for every key.
- Link a part with `"material": {"preset": "warm_wood"}`. To keep one value different, set it and add the key to `preset_overrides`. Per face: `face_presets: {"top": "brushed_metal"}`.
- A new preset is `res://data/materials/<id>.json` (`{schema_version: 1, id, name, material}`), holding only the keys it decides. Call `reload_scene_live` with that path to refresh open views.
- `validate_prop` reports unknown presets and override keys, bad `transparency` / `cull_mode` values and missing maps.

## Lighting and atmosphere

- `get_schema` `{"name": "environment"}` lists every key, including the optional ones (SSR, SDFGI, volumetric fog, adjustments, fog extras); `scene` also has `camera.dof`, light shadow bias and the `reflection_probe` object. Leave a key out to keep it off.
- Presets: `get_asset_catalog` `{"type": "lighting_preset"}`. `inspect_scene_3d` with `apply_preset` (and `reset_missing`) previews one without writing; `capture_preset: true` shows what saving the area's look would store.
- `inspect_scene_3d` `effective_environment: true` reports the values the builder really set, after clamping.
- Put one `reflection_probe` per room, sized to it, `update_mode` `once`. Keep SSR, SDFGI, volumetric fog and depth of field for scenes that need them.
- A capture with `include_post_processing: false` leaves out glow, SSAO, SSIL, SSR, adjustments, tonemapping and depth of field. The game's screen overlay is never captured.

## Spatial rules

- `support`: the highest surface under an object's box; `gap` > 0 means floating, < 0 sunken.
- `walkable`: in bounds, not blocked for a 0.25 m radius, 1.6 m tall body, and on ground. Steps up to 0.45 m.
- `visible`, `sightline`, `visible_only` test object boxes, not meshes: a window frame blocks like a wall.
- Frustums assume 16:9.

## Camera and renderer

- `camera.rotation_deg` is pitch, yaw, roll; negative pitch looks down. `fov` is vertical.
- Camera Angle Markers are in `camera.markers`; `camera_move` takes a `marker_id` or its own position.
- Captures need a real window and use the project's renderer. A D3D12 project built with `d3d12=no` draws with
  Vulkan; `diagnostics.json` reports the difference.
- Run one render or preview at a time.

## Events in preview

- `backend: "game"` (default) plays the real game runner and can capture. Time is fixed at 60 frames a second;
  the same `seed` gives the same trace. Images aren't promised to be byte-identical.
- It starts as a loaded save does: no autorun, on-enter or touch triggers. `state` overrides the new game's state.
- Dialogue advances every `dialogue_frames`; `choices` picks options in order.
- It runs in a temporary `user://`: no save is read or written.
- `backend: "studio"` (open editor) traces the Studio's Event Previewer. `parity_gaps` lists commands it skips
  or simplifies; trust the game backend for those.

## Known limits

- 3D areas only, for inspection, capture and preview.
- Cutscenes, save screens and minigames may wait for a player: the preview reports `stalled_on`.
- The `capture.after_commands` index counts the event's own commands, and capture happens on the first frame
  after it finishes waiting.
- `reload_scene_live` reloads scenes and maps. For props and assets it refreshes caches and the 3D views; a prop
  open in the Prop Maker isn't reloaded.
- No path finding check.

## Procedural part shapes

Prop parts can be `frame`, `tube`, `elbow`, `arch`, `stairs` and `railing` besides the six basic shapes, and a `box` can be beveled, through the part's optional `shape_params`. `get_prop_schema` lists every parameter with its default and limits. `scale` is always the part's outer box. Leave `shape_params` out, or write only the values you change. `validate_prop` warns about unknown or out-of-range parameters and stairs that can't be climbed (`STAIRS_STEEP_RAMP`, `STAIRS_STEP_TOO_HIGH`). `inspect_scene_3d` with `include: ["geometry"]` returns each part's mesh and collision numbers (large: ask for one object).

## Paths and decals

A prop part `"shape": "path"` extrudes a profile (circle, rect, l_molding, custom) along `shape_params.points` (`{"p","in","out"}`): use it for rails, pipes, cables, moldings and curbs. Points are metres, `scale` multiplies them, `profile_size` is in metres. `validate_prop` warns `PATH_TIGHT_BEND`, `PATH_PROFILE_INVALID`, `PATH_NOT_CLOSED` and `INVALID_PATH`.

A scene object `"kind": "decal_3d"` projects textures along its -Y inside its `size` box: stains, signs, cracks, markings. Always give `albedo_path`. Decals skip sprites and characters unless `"affect_sprites": true`. `validate_scene` reports `DECAL_NEEDS_ALBEDO`, `DECAL_EMPTY`, `DECAL_VALUE_CLAMPED`, `DECAL_CULL_MASK_EMPTY`, `INVALID_DECAL` and `TOO_MANY_DECALS`.

## Sprites in 3D

`sprite_2d`, `npc` and `player_spawn` take optional `shaded`, `cast_shadow`, `double_sided`, `mipmaps`, `alpha_cut`, `alpha_threshold`, `render_priority`, `sorting_offset`, `ground_offset_px` (texture pixels, positive moves the art down), `billboard_pivot` (`center`/`feet`) and `highlight` (`none`/`hover`/`interact`/`always`) with `highlight_color`. Shared per character: a `sprite3d` block in `characters.json`. An interactable object is an `npc` with a `texture_path` and an `event_id`. Import sprite textures Lossless.

## Vegetation, wind and scatter

- Greenery: add `"kind": "scatter_3d"` objects rather than many props. Set `size` to cover the ground (the box's height must reach it) and keep `count` under 1000 (hard cap 5000; under 10000 per area).
- Sources: `grass_clump`, `shrub_cluster`, `vine_drape` (hangs from the box's top; place it at a wall or ledge), or `prop` with `prop_id`. `get_asset_catalog` with `type: "foliage_source"` lists the built-ins.
- Motion needs `environment.wind.enabled`; without it foliage is still. Backlight (`material.foliage.backlight_strength`, 0.5..1.2) shows with a low sun behind the leaves.
- `inspect_scene_3d` reports `effective_wind` and each scatter's instance count, bounds and first transforms. `render_camera_marker` and `render_all_camera_angles` take `wind_time` to freeze the sway.
- `validate_scene` reports `INVALID_SCATTER`, `INVALID_ENUM`, `SCATTER_VALUE_CLAMPED`, `SCATTER_DENSE`, `SCATTER_SHADOWS`, `SCATTER_SCENE_BUDGET`, `SCATTER_MISSING_PROP`, `SCATTER_UNSUPPORTED_PROP`, `SCATTER_MATERIAL_IGNORED`, `SCATTER_COMPATIBILITY`, `FOLIAGE_VALUE_CLAMPED` and `FOLIAGE_MODE_MISMATCH`.

## Traversal (Phase 6A)

- Optional keys: area `ground_snap`, `walk_slide`, `camera_bounds` `{"min": [x, z], "max": [x, z]}`; `npc` / `crowd_zone_3d` `ground_snap`; `player_spawn.facing`; exit `arrival_facing` (`down|up|left|right`). Don't add them to an existing area unless asked.
- After placing doors, exits or NPCs, run `validate` and read the `DOOR_*`, `*_UNREACHABLE`, `SPAWN_ENCLOSED` and `NPC_OFF_GROUND` diagnostics. Reachability results are heuristics.
- `inspect_scene_3d` answers `walk_path` `{"from": [x, y, z], "moves": [[x, z], ...]}` with where the player ends each move.

## Terrain (Phase 6B)

- `terrain_3d`: `position` (centre), `size` [X,Z], `cells` [X,Z] up to 128, `heights` with `(X+1)*(Z+1)` metres, rows along +Z. Write every height; missing ones are 0.
- Keep slopes under 50 degrees where the player should walk (rise per cell < 1.19 x cell width).
- Don't rotate or scale it, and avoid overlapping patches.
- Check a point with `inspect_scene_3d` query `{"type": "terrain_height", "position": [x, 0, z]}`; try a brush with `{"type": "terrain_brush", "id": "...", "mode": "raise", "at": [x, z], "radius": 2, "amount": 0.5}` (changes nothing).

## Interchange (Phase 7A)

- Never write `studio_requires` yourself: the Studio sets it on save. Keep any names already there.
- Use `res://` paths only; `ABSOLUTE_PATH` means a path works on one computer.
- `UNSUPPORTED_FEATURE`: a newer build made the file. Don't rewrite what you don't understand.
- To move content between projects, use `runtime/tools/interchange.gd` (preview the import before `--apply`). See STUDIO_SPEC.md, "Interchange".

## Video renders (Phase 7B)

- Call `render_event_video` with `dry_run: true` first: it checks the settings, unsupported commands and disk space.
- Then start it and poll `get_job_status`; `cancel_job` stops it. It reads the saved event file.
- Test with a small size (`resolution: [320, 180]`, a few `max_seconds`). Use `output_dir` on another drive for long 1080p renders.
- Schema: `get_schema` `event_render`. See STUDIO_SPEC.md, "Prerendered video".
