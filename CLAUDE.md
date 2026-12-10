## Shika Studio

- Studio code: `editor/plugins/studio_*` (C++, Godot 4.7.2 editor build). The game runtime is a separate project, `C:\Users\USER\Documents\RM THE REAL GAME\runtime\` (`res://runtime/`, GDScript). STUDIO_SPEC.md documents every system; STEP_LOG.md records each batch of work.
- The Studio's builders and helpers have GDScript twins that must stay alike (same defaults, formulas and output): StudioScene3D / `core/scene3d_builder.gd`, StudioPropBuilder / `core/prop_builder.gd`, StudioTiles (tile mesh, `build_tile`, `batch_key`) / `scene3d_builder.gd`, StudioPropMotion / `core/prop_motion.gd`, StudioDialogueBoxes / `core/dialogue_boxes.gd`, StudioBalloons / `core/balloons.gd`, StudioScreenLayer / `core/screen_layer.gd`.
- Runtime scripts reach autoloads through `runtime/core/autoloads.gd` (`AL.settings()`, `AL.state()`, `AL.saves()`, `AL.node()`), never by global name; game-specific add-ons (`rm_systems/`, `/root/RMSurvival`) are looked up at run time so `runtime/` stays game-agnostic.
- Code that moves, hides or fades one placed object's node gets it with `editable_object_node()` (C++ and GDScript), not `find_object_node()`, so batched tiles are taken out of their `TileBatch` first.
- Runtime check: `godot --headless --path "<RM project>" -s res://runtime/tests/smoke_cli.gd` (exit 0 = all passed). Run it on a scratch copy of the project. The user compiles the C++ (scons) themselves.

## graphify

This project has a knowledge graph at graphify-out/ with god nodes, community structure, and cross-file relationships.

Rules:
- When graphify-out/graph.json exists, run `graphify query "<question>"` before your first grep, search or source-file read for a codebase question, and put this rule in every subagent prompt that explores code. Read raw files only for lines the graph or an earlier read already located. Use `graphify path "<A>" "<B>"` for relationships and `graphify explain "<concept>"` for focused concepts. These return a scoped subgraph, usually much smaller than GRAPH_REPORT.md or raw grep output.
- If graphify-out/wiki/index.md exists, use it for broad navigation instead of raw source browsing.
- Read graphify-out/GRAPH_REPORT.md only for broad architecture review or when query/path/explain do not surface enough context.
- After modifying code, run `graphify update .` to keep the graph current (AST-only, no API cost).
- A committed graphify-out/graph.json is rewritten whole on every build, so a large diff to it in a pull request is expected. Do not flag it as churn or suggest skipping the graph rebuild or its hooks.
