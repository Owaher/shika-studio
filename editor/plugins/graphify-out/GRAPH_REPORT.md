# Graph Report - plugins  (2026-12-03)

## Corpus Check
- 64 files · ~195,231 words
- Verdict: corpus is large enough that graph structure adds value.

## Summary
- 4826 nodes · 10925 edges · 219 communities (147 shown, 72 thin omitted)
- Extraction: 86% EXTRACTED · 14% INFERRED · 0% AMBIGUOUS · INFERRED: 1501 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `4e9459e4`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- StudioPlayPage
- StudioStoryPage
- StudioMapsPage
- StudioDialogueEditor
- StudioEventsPage
- StudioDatabasePage
- studio_story_page.cpp
- PlayMoodPreset
- StudioCharactersPage
- studio_prop_pages.cpp
- studio_search.cpp
- StudioNpcGenerator
- studio_prop_viewport.cpp
- studio_problem_checker.cpp
- editor_plugin.cpp
- StudioEditorPlugin
- StudioFolderTree
- String
- String
- studio_prop_library.cpp
- SheetEditor
- ._next_free_id
- studio_dialogue_editor.cpp
- Actor
- SheetEditor
- ._get_layers
- String
- PluginConfigDialog
- EditorPlugin
- _cmd_of
- StudioEventPreviewer
- editor_plugin.h
- Ref
- studio_maps_page.cpp
- _get_int
- ._part
- StudioEventPicker
- ParamType
- StudioUI::frame
- _db_string
- studio_editor_plugin.cpp
- editor_plugin_settings.cpp
- CustomControlContainer
- InputEvent
- ._batch_confirmed
- StudioDoorPicker
- Walker
- StudioCutscenesPage
- Dictionary
- Walker3D
- StudioAreaActions
- MapFieldType
- StoryFieldType
- StudioEventPreviewer::_viewport_input
- TextEventType
- StudioScene3DEditor
- String
- StudioAssetsPage
- DbFieldSpec
- StudioPropViewport
- String
- editor_resource_conversion_plugin.cpp
- studio_prop_builder.cpp
- StudioGizmo3D
- Category
- studio_event_previewer.cpp
- DockSlot
- Dictionary
- ._select_character
- Page
- DataFile
- ._get_entry_folder
- MenuId
- StudioMapsPage::StudioMapsPage
- studio_scene3d_builder.cpp
- EventWait
- StudioRawAssetsPage
- StudioPropLibrary
- EntityKind
- StudioStoryPage::StudioStoryPage
- EntityKind
- StudioCharactersPage::StudioCharactersPage
- studio_characters_page.cpp
- ._selected
- CommandCategory
- ._normalize_commands
- ExtraItem
- String
- studio_maps_page.cpp
- .find_dialogue_path
- studio_database_page.cpp
- LogKind
- .get_ray_direction
- ._surface_point_at
- ContextAction
- String
- LightBlend
- BrowseTarget
- MenuId
- PendingAction
- PendingAction
- TextEventType
- RpgSprite
- studio_npc_generator.cpp
- MenuId
- HoverKind
- CenterTab
- DeleteTarget
- Sheet
- studio_folder_tree.cpp
- BrowseTarget
- DeleteTarget
- MapMenu
- CenterTab
- Sheet
- FadeState
- Mode
- WalkerBehavior
- ._canvas_gui_input
- CanvasAction
- DeleteTarget
- StudioInlinePropDialog
- SceneMenu
- State
- DeleteTarget
- FileAction
- RowKind
- SortMode
- ClickTarget
- StudioEditorPlugin::_main_gui_input
- StudioGizmo3D
- studio_play_page.cpp
- LightBlend3D
- studio_raw_assets_page.cpp
- Mover
- Registry
- ItemClass
- StudioScene3DFieldRow
- FieldType
- ._item
- .shortcut_input
- ._refresh_all
- Group
- WaitKind
- Dictionary
- StudioCameraDirector
- studio_events_page.cpp
- PlayState
- HoverTarget
- .set_dirty_callback
- DbBuiltinPreset
- EditorExport
- _npc_row
- FieldWidget
- FaceRow
- CharacterVisual
- StudioDatabasePage::_entry_list_gui_input
- BrowseTarget
- Tool
- line_edit
- DialogueSnippet
- DragMode
- Lighting

## God Nodes (most connected - your core abstractions)
1. `StudioPlayPage` - 475 edges
2. `StudioStoryPage` - 297 edges
3. `StudioMapsPage` - 274 edges
4. `StudioScene3DEditor` - 246 edges
5. `StudioEventsPage` - 194 edges
6. `StudioAssetsPage` - 185 edges
7. `StudioDialogueEditor` - 158 edges
8. `StudioCharactersPage` - 156 edges
9. `StudioNpcGenerator` - 145 edges
10. `StudioDatabasePage` - 144 edges

## Surprising Connections (you probably didn't know these)
- `StudioAssetsPage` --inherits--> `Host`  [EXTRACTED]
  studio_assets_page.h → studio_gizmo_3d.h
- `StudioAssetsPage` --references--> `State`  [EXTRACTED]
  studio_assets_page.h → studio_gizmo_3d.h
- `StudioAssetsPage` --references--> `StudioGizmo3D`  [EXTRACTED]
  studio_assets_page.h → studio_gizmo_3d.h
- `StudioEventPreviewer` --references--> `StudioCameraDirector`  [EXTRACTED]
  studio_event_previewer.h → studio_camera_director.h
- `StudioPlayPage` --references--> `StudioCameraDirector`  [EXTRACTED]
  studio_play_page.h → studio_camera_director.h

## Import Cycles
- None detected.

## Communities (219 total, 72 thin omitted)

### Community 0 - "StudioPlayPage"
Cohesion: 0.01
Nodes (244): AcceptDialog, AudioStreamPlayer, Button, CheckBox, ConfirmationDialog, ItemList, Label, LineEdit (+236 more)

### Community 1 - "StudioStoryPage"
Cohesion: 0.01
Nodes (149): AcceptDialog, AspectRatioContainer, Button, CheckBox, ConfirmationDialog, EditorFileDialog, GridContainer, HSlider (+141 more)

### Community 2 - "StudioMapsPage"
Cohesion: 0.02
Nodes (134): AcceptDialog, Button, CheckBox, ConfirmationDialog, EditorFileDialog, ItemList, Label, LineEdit (+126 more)

### Community 3 - "StudioDialogueEditor"
Cohesion: 0.02
Nodes (82): AcceptDialog, AudioStreamPlayer, Button, CheckBox, ConfirmationDialog, EditorFileDialog, ItemList, Label (+74 more)

### Community 4 - "StudioEventsPage"
Cohesion: 0.02
Nodes (84): AcceptDialog, Button, CheckBox, ConfirmationDialog, EditorFileDialog, GridContainer, ItemList, Label (+76 more)

### Community 5 - "StudioDatabasePage"
Cohesion: 0.03
Nodes (69): AudioStreamPlayer, Button, CheckBox, ConfirmationDialog, EditorFileDialog, ItemList, Label, LineEdit (+61 more)

### Community 6 - "studio_story_page.cpp"
Cohesion: 0.04
Nodes (5): _layer_label(), MoodPreset, amounts, key, label

### Community 7 - "PlayMoodPreset"
Cohesion: 0.50
Nodes (4): PlayMoodPreset, amounts, key, tint

### Community 8 - "StudioCharactersPage"
Cohesion: 0.03
Nodes (56): StudioCharactersPage, active_sheet, browse_target, center, character_tree, characters, current_character, current_portrait_cell (+48 more)

### Community 9 - "studio_prop_pages.cpp"
Cohesion: 0.06
Nodes (36): Button, CheckBox, ItemList, Label, LineEdit, _on_off_option(), OptionButton, _page_bool() (+28 more)

### Community 10 - "studio_search.cpp"
Cohesion: 0.08
Nodes (19): Label, LineEdit, PanelContainer, _search_array(), _search_json_files(), _search_read(), _search_string(), StudioSearch (+11 more)

### Community 11 - "StudioNpcGenerator"
Cohesion: 0.03
Nodes (51): StudioNpcGenerator, active_sheet, batch_button, batch_dialog, batch_file_dialog, batch_files, batch_files_label, batch_mode_option (+43 more)

### Community 13 - "studio_problem_checker.cpp"
Cohesion: 0.10
Nodes (47): Label, _pc_add(), _pc_area_exists(), _pc_array(), _pc_at(), _pc_chapter_of(), _pc_collect_3d(), _pc_dict() (+39 more)

### Community 15 - "editor_plugin.cpp"
Cohesion: 0.06
Nodes (4): EditorPlugin::remove_control_from_bottom_panel(), EditorPlugin::remove_control_from_docks(), EditorPlugin::set_dock_tab_icon(), find()

### Community 16 - "StudioEditorPlugin"
Cohesion: 0.05
Nodes (42): Control, HSplitContainer, PanelContainer, StudioAssetsPage, StudioCharactersPage, StudioDatabasePage, StudioDialogueEditor, StudioEditorPlugin (+34 more)

### Community 17 - "StudioFolderTree"
Cohesion: 0.05
Nodes (38): Button, ConfirmationDialog, Label, LineEdit, PopupMenu, StudioFolderTree, clipboard_keys, collapsed (+30 more)

### Community 18 - "String"
Cohesion: 0.14
Nodes (3): _character_label(), _load_texture(), _voice_label()

### Community 19 - "String"
Cohesion: 0.12
Nodes (6): _choice_label(), _get_string(), _structural(), _vec3_of(), _vec3_text(), _write_event_json()

### Community 20 - "studio_prop_library.cpp"
Cohesion: 0.11
Nodes (7): StudioEventPreviewer::_pause_pressed(), StudioEventPreviewer::_run_until_wait(), StudioEventPreviewer::_start(), StudioEventPreviewer::_step_pressed(), StudioEventPreviewer::stop(), StudioEventPreviewer::StudioEventPreviewer(), StudioPropLibrary::StudioPropLibrary()

### Community 21 - "SheetEditor"
Cohesion: 0.07
Nodes (32): Button, CheckBox, ConfirmationDialog, EditorFileDialog, ItemList, Label, LineEdit, OptionButton (+24 more)

### Community 22 - "._next_free_id"
Cohesion: 0.29
Nodes (5): _db_add_row(), _db_is_generic(), _db_with_slider(), StudioDatabasePage::_next_free_id(), StudioDatabasePage::StudioDatabasePage()

### Community 23 - "studio_dialogue_editor.cpp"
Cohesion: 0.08
Nodes (7): _capitalize_first(), _is_section_header(), _note_text(), _parse_bool(), _parse_choice(), _parse_flag_assignment(), StudioDialogueEditor::StudioDialogueEditor()

### Community 24 - "Actor"
Cohesion: 0.09
Nodes (22): Actor, anim_until, animation, condition_on, condition_switch, facing, feet, feet_3d (+14 more)

### Community 26 - "SheetEditor"
Cohesion: 0.06
Nodes (35): AudioStreamPlayer, Button, CheckBox, ConfirmationDialog, EditorFileDialog, GridContainer, ItemList, Label (+27 more)

### Community 28 - "String"
Cohesion: 0.18
Nodes (12): _entity_base_label(), _get_bool(), _get_float(), _get_int(), _get_string(), _make_mood(), _normalize_entity(), _normalize_layer() (+4 more)

### Community 29 - "PluginConfigDialog"
Cohesion: 0.08
Nodes (11): PluginConfigDialog, author_edit, desc_edit, _edit_mode, name_edit, plugin_edit_hidden_controls, script_edit, script_option_edit (+3 more)

### Community 30 - "EditorPlugin"
Cohesion: 0.05
Nodes (5): EditorPlugin, force_draw_over_forwarding_enabled, input_event_forwarding_always_enabled, last_main_screen_name, plugin_version

### Community 31 - "_cmd_of"
Cohesion: 0.12
Nodes (7): _cmd_of(), _is_block_head(), _is_branch(), Row, depth, index, kind

### Community 32 - "StudioEventPreviewer"
Cohesion: 0.03
Nodes (53): Button, ColorRect, InputEvent, Label, PanelContainer, StudioEventPreviewer, camera_view, camera_view_button (+45 more)

### Community 33 - "editor_plugin.h"
Cohesion: 0.08
Nodes (15): add_by_type(), Button, creator(), EditorDock, EditorInterface, EditorPluginCreateFunc, EditorPlugins, creation_func_count (+7 more)

### Community 34 - "Ref"
Cohesion: 0.07
Nodes (8): EditorDebuggerPlugin, EditorImportPlugin, EditorInspectorPlugin, EditorNode3DGizmoPlugin, EditorSceneFormatImporter, EditorScenePostImportPlugin, EditorTranslationParserPlugin, ConfigFile

### Community 35 - "studio_maps_page.cpp"
Cohesion: 0.09
Nodes (17): _condition_suffix(), _entity_base_label(), _entity_label(), _get_bool(), _get_float(), _get_int(), _get_string(), _grid_to_json() (+9 more)

### Community 36 - "_get_int"
Cohesion: 0.09
Nodes (4): _get_animation_cells(), _get_int(), _grid_value(), _walker_box()

### Community 37 - "._part"
Cohesion: 0.24
Nodes (6): _basis_degrees(), _degrees_basis(), _get_vec3(), _is_round_shape(), _mirrored_part(), _set_vec3()

### Community 38 - "StudioEventPicker"
Cohesion: 0.05
Nodes (36): _draw_overlay_rect(), _fx_bool(), _fx_float(), _quad(), StudioFx::add_atmosphere_overlay(), StudioFx::add_light_layer(), StudioFx::draw_god_ray(), StudioFx::draw_light() (+28 more)

### Community 39 - "ParamType"
Cohesion: 0.06
Nodes (35): ParamSpec, choices, cmd, def_text, key, label, max, min (+27 more)

### Community 41 - "_db_string"
Cohesion: 0.13
Nodes (16): _db_has_id(), _db_string(), StudioDatabasePage::_delete_entries(), StudioDatabasePage::_delete_pressed(), StudioDatabasePage::_duplicate_entries(), StudioDatabasePage::list_entries(), StudioDatabasePage::list_ids(), StudioDatabasePage::list_quest_steps() (+8 more)

### Community 42 - "studio_editor_plugin.cpp"
Cohesion: 0.07
Nodes (46): _area_entry_id(), _area_list(), _is_lower_identifier(), _is_valid_installment_id(), _list_area_paths(), _make_area_entry(), _read_area_file(), StudioAreaActions::_check_new_id() (+38 more)

### Community 43 - "editor_plugin_settings.cpp"
Cohesion: 0.11
Nodes (8): EditorPluginSettings, plugin_config_dialog, plugin_list, recovery_mode_icon, updating, TextureRect, Tree, VBoxContainer

### Community 44 - "CustomControlContainer"
Cohesion: 0.13
Nodes (13): CustomControlContainer, CONTAINER_CANVAS_EDITOR_BOTTOM, CONTAINER_CANVAS_EDITOR_MENU, CONTAINER_CANVAS_EDITOR_SIDE_LEFT, CONTAINER_CANVAS_EDITOR_SIDE_RIGHT, CONTAINER_INSPECTOR_BOTTOM, CONTAINER_PROJECT_SETTING_TAB_LEFT, CONTAINER_PROJECT_SETTING_TAB_RIGHT (+5 more)

### Community 45 - "InputEvent"
Cohesion: 0.13
Nodes (8): AfterGUIInput, AFTER_GUI_INPUT_CUSTOM, AFTER_GUI_INPUT_PASS, AFTER_GUI_INPUT_STOP, Control, EditorPluginList, plugins_list, InputEvent

### Community 46 - "._batch_confirmed"
Cohesion: 0.13
Nodes (9): BatchMode, BATCH_AUTO, BATCH_RPG, BATCH_STORY, _is_valid_tag(), _npc_string(), _sanitize(), StudioNpc::list_ids() (+1 more)

### Community 47 - "StudioDoorPicker"
Cohesion: 0.09
Nodes (20): Button, OptionButton, StudioAreaActions::setup(), StudioDoorPicker, area_option, StudioDoorPicker::_area_selected(), areas, create_return_callback (+12 more)

### Community 48 - "Walker"
Cohesion: 0.09
Nodes (21): Walker, alpha, behavior, exit_dir, facing, fade_at_end, fade_rate, feet (+13 more)

### Community 49 - "StudioCutscenesPage"
Cohesion: 0.05
Nodes (31): Button, CheckBox, _format_time(), HSlider, ItemList, Label, LineEdit, _normalize_cutscene() (+23 more)

### Community 50 - "Dictionary"
Cohesion: 0.12
Nodes (18): _cell_index_rect(), _make_animation(), _normalize_animations(), _npc_float(), _npc_int(), StudioNpc::find_animation(), StudioNpc::find_preset(), StudioNpc::get_animation_cells() (+10 more)

### Community 51 - "Walker3D"
Cohesion: 0.10
Nodes (19): Sprite3D, Walker3D, alpha, character_id, facing, feet, leaving, path (+11 more)

### Community 52 - "StudioAreaActions"
Cohesion: 0.10
Nodes (16): ConfirmationDialog, Label, LineEdit, StudioAreaActions, StudioAreaActions::_delete_confirmed(), delete_dialog, delete_paths, done_callback (+8 more)

### Community 53 - "MapFieldType"
Cohesion: 0.10
Nodes (20): MapFieldSpec, default_value, key, label, max_value, min_value, options, type (+12 more)

### Community 54 - "StoryFieldType"
Cohesion: 0.10
Nodes (20): StoryFieldSpec, default_value, key, label, max_value, min_value, options, type (+12 more)

### Community 57 - "TextEventType"
Cohesion: 0.11
Nodes (17): TextEvent, at, type, value, TextEventType, EVENT_AUTO, EVENT_CAMERA, EVENT_EXPRESSION (+9 more)

### Community 60 - "StudioScene3DEditor"
Cohesion: 0.02
Nodes (112): AspectRatioContainer, Button, ConfirmationDialog, EditorFileDialog, GridContainer, HBoxContainer, ItemList, LineEdit (+104 more)

### Community 61 - "String"
Cohesion: 0.14
Nodes (12): EventFrame, commands, event_id, pc, Npc3D, handle, index, object_id (+4 more)

### Community 62 - "StudioAssetsPage"
Cohesion: 0.03
Nodes (85): CheckBox, ColorPickerButton, ConfirmationDialog, EditorFileDialog, GridContainer, HFlowContainer, Label, MenuButton (+77 more)

### Community 63 - "DbFieldSpec"
Cohesion: 0.10
Nodes (20): _db_field_default(), DbFieldSpec, def, folder, hint, key, label, max (+12 more)

### Community 64 - "StudioPropViewport"
Cohesion: 0.05
Nodes (34): Camera3D, DirectionalLight3D, MeshInstance3D, Node3D, StudioPropViewport, camera, camera_overridden, context_menu_callback (+26 more)

### Community 65 - "String"
Cohesion: 0.11
Nodes (13): _balloon_symbol(), _get_array(), _get_bool(), _get_dict(), _get_float(), _get_string(), _load_audio(), _load_texture() (+5 more)

### Community 67 - "studio_prop_builder.cpp"
Cohesion: 0.07
Nodes (42): _add_face(), _color_text(), _gather_bounds(), _is_round(), _list_props_in(), _make_debug_material(), _make_faceted_mesh(), _make_material() (+34 more)

### Community 68 - "StudioGizmo3D"
Cohesion: 0.11
Nodes (5): _gizmo_axis_basis(), _gizmo_line_param(), _gizmo_material(), Host, _state_basis()

### Community 70 - "Category"
Cohesion: 0.15
Nodes (13): Category, CATEGORY_AUDIO, CATEGORY_CAMERA, CATEGORY_CHARACTERS, CATEGORY_DIALOGUE, CATEGORY_FLOW, CATEGORY_MAX, CATEGORY_PROGRESSION (+5 more)

### Community 71 - "studio_event_previewer.cpp"
Cohesion: 0.07
Nodes (31): _ep_cmd(), _ep_is_head(), _ep_number(), _ep_read_json(), _ep_string(), _ep_strip_tags(), StudioEventPreviewer::_advance_dialogue(), StudioEventPreviewer::_apply_camera() (+23 more)

### Community 72 - "DockSlot"
Cohesion: 0.12
Nodes (14): DockSlot, DOCK_SLOT_BOTTOM, DOCK_SLOT_LEFT_BL, DOCK_SLOT_LEFT_BR, DOCK_SLOT_LEFT_UL, DOCK_SLOT_LEFT_UR, DOCK_SLOT_MAX, DOCK_SLOT_NONE (+6 more)

### Community 73 - "Dictionary"
Cohesion: 0.24
Nodes (5): _get_int(), _get_string(), _make_animation(), _normalize_animations(), _normalize_character()

### Community 75 - "Page"
Cohesion: 0.20
Nodes (10): Page, PAGE_ASSETS, PAGE_CHARACTERS, PAGE_DATABASE, PAGE_DIALOGUE, PAGE_EVENTS, PAGE_MAPS, PAGE_MAX (+2 more)

### Community 76 - "DataFile"
Cohesion: 0.18
Nodes (11): DataFile, FILE_FLAGS, FILE_ITEMS, FILE_MAX, FILE_MOODS, FILE_MUSIC, FILE_PROPS, FILE_QUESTS (+3 more)

### Community 78 - "MenuId"
Cohesion: 0.20
Nodes (10): MenuId, MENU_CUT, MENU_DELETE, MENU_DELETE_FOLDER, MENU_DUPLICATE, MENU_MOVE_NEW, MENU_MOVE_ROOT, MENU_NEW_FOLDER (+2 more)

### Community 79 - "StudioMapsPage::StudioMapsPage"
Cohesion: 0.27
Nodes (6): _add_field_row(), _make_grid(), _make_section(), _make_spin(), StudioMapsPage::StudioMapsPage(), _with_slider()

### Community 80 - "studio_scene3d_builder.cpp"
Cohesion: 0.06
Nodes (52): Texture2D, Node3D, _build_object(), BuildOptions, editor, show_camera, _camera_lines(), _default_camera() (+44 more)

### Community 81 - "EventWait"
Cohesion: 0.18
Nodes (11): EventWait, WAIT_CAMERA, WAIT_CHOICE, WAIT_CUTSCENE, WAIT_DIALOGUE, WAIT_FADE, WAIT_MOVE, WAIT_NONE (+3 more)

### Community 82 - "StudioRawAssetsPage"
Cohesion: 0.14
Nodes (16): Button, CheckBox, EditorFileDialog, Label, OptionButton, StudioRawAssetsPage, folder_status_labels, import_button (+8 more)

### Community 83 - "StudioPropLibrary"
Cohesion: 0.07
Nodes (31): Button, ConfirmationDialog, Entry, glb, name, path, tags, HFlowContainer (+23 more)

### Community 85 - "EntityKind"
Cohesion: 0.22
Nodes (9): EntityKind, KIND_CHARACTER, KIND_EXIT, KIND_LIGHT, KIND_MAX, KIND_PROP, KIND_RAY, KIND_SPAWN (+1 more)

### Community 86 - "StudioStoryPage::StudioStoryPage"
Cohesion: 0.14
Nodes (10): _add_field_row(), _get_fields(), _make_grid(), _make_section(), _make_spin(), StoryFieldList, count, fields (+2 more)

### Community 87 - "EntityKind"
Cohesion: 0.22
Nodes (9): EntityKind, KIND_CHARACTER, KIND_EXIT, KIND_LIGHT, KIND_MAX, KIND_PROP, KIND_RAY, KIND_SPAWN (+1 more)

### Community 88 - "StudioCharactersPage::StudioCharactersPage"
Cohesion: 0.39
Nodes (5): _add_field_row(), _make_grid(), _make_spin(), StudioCharactersPage::StudioCharactersPage(), _with_slider()

### Community 89 - "studio_characters_page.cpp"
Cohesion: 0.08
Nodes (3): _animation_label(), _get_animation_cells(), _is_valid_character_id()

### Community 90 - "._selected"
Cohesion: 0.16
Nodes (6): StudioDatabasePage::_select_entry(), Target, T_ENV, T_FOG, T_ITEM, T_SCENE

### Community 91 - "CommandCategory"
Cohesion: 0.25
Nodes (8): CommandCategory, CATEGORY_EXPRESSION, CATEGORY_FLAG, CATEGORY_MAX, CATEGORY_SPEAKER, CATEGORY_STRUCTURE, CATEGORY_TIMING, CATEGORY_VOICE

### Community 93 - "ExtraItem"
Cohesion: 0.25
Nodes (6): ExtraItem, destructive, icon, id, single_only, text

### Community 94 - "String"
Cohesion: 0.11
Nodes (6): _check_scene_structure(), _condition_suffix(), _entity_label(), _is_valid_id(), _matches_scene_pattern(), _mood_preset_label()

### Community 95 - "studio_maps_page.cpp"
Cohesion: 0.04
Nodes (5): _check_map_structure(), _get_fields(), MapFieldList, count, fields

### Community 96 - ".find_dialogue_path"
Cohesion: 0.13
Nodes (10): _dlg_export(), _dlg_is_protected(), _dlg_line_id(), _dlg_parse_line(), _dlg_reimport(), _get_string(), _read_json_object(), _split_dialogue_line() (+2 more)

### Community 97 - "studio_database_page.cpp"
Cohesion: 0.07
Nodes (38): _db_is_builtin(), _db_is_valid_id(), _db_make_preset(), StudioDatabasePage::_add_step(), StudioDatabasePage::_browse_icon(), StudioDatabasePage::_delete_confirmed(), StudioDatabasePage::_entry_selected(), StudioDatabasePage::_generic_browse() (+30 more)

### Community 98 - "LogKind"
Cohesion: 0.29
Nodes (7): LogKind, LOG_DIALOGUE, LOG_ERROR, LOG_FX, LOG_INFO, LOG_STATE, LOG_WORLD

### Community 101 - "ContextAction"
Cohesion: 0.33
Nodes (6): ContextAction, CONTEXT_COPY, CONTEXT_CUT, CONTEXT_DELETE, CONTEXT_DUPLICATE, CONTEXT_PASTE

### Community 102 - "String"
Cohesion: 0.14
Nodes (6): FolderTreeRow, created, index, recent, sort_key, StudioFolders::set_file_folder()

### Community 103 - "LightBlend"
Cohesion: 0.14
Nodes (13): LightBlend, duration, from, from_intensity, index, list, time, to (+5 more)

### Community 105 - "BrowseTarget"
Cohesion: 0.40
Nodes (5): BrowseTarget, BROWSE_PORTRAIT_SHEET, BROWSE_RPG_SHEET, BROWSE_STORY_SHEET, BROWSE_VOICE_FILE

### Community 106 - "MenuId"
Cohesion: 0.11
Nodes (19): MenuId, MENU_ADD_CROWD, MENU_ADD_INLINE_PROP, MENU_ADD_MARKER, MENU_ADD_NPC, MENU_ADD_PROP, MENU_ADD_SPAWN, MENU_ADD_SPRITE (+11 more)

### Community 107 - "PendingAction"
Cohesion: 0.40
Nodes (5): PendingAction, PENDING_NEW, PENDING_NONE, PENDING_OPEN, PENDING_PREPARE

### Community 108 - "PendingAction"
Cohesion: 0.40
Nodes (5): PendingAction, PENDING_NEW, PENDING_NONE, PENDING_OPEN, PENDING_PREPARE

### Community 109 - "TextEventType"
Cohesion: 0.15
Nodes (13): TextEventType, EVENT_AUTO, EVENT_CAMERA, EVENT_EXPRESSION, EVENT_FADE_IN, EVENT_FADE_OUT, EVENT_MUSIC, EVENT_SFX (+5 more)

### Community 110 - "RpgSprite"
Cohesion: 0.40
Nodes (4): RpgSprite, columns, rows, texture

### Community 112 - "MenuId"
Cohesion: 0.12
Nodes (16): MenuId, MENU_ADD_BOX, MENU_ADD_CONE, MENU_ADD_CYLINDER, MENU_ADD_QUAD, MENU_ADD_SPHERE, MENU_ADD_WEDGE, MENU_COPY (+8 more)

### Community 113 - "HoverKind"
Cohesion: 0.29
Nodes (7): HoverKind, HOVER_CAST, HOVER_EXIT, HOVER_NPC_3D, HOVER_PROP, HOVER_TRIGGER, HOVER_TRIGGER_3D

### Community 114 - "CenterTab"
Cohesion: 0.50
Nodes (4): CenterTab, TAB_PORTRAITS, TAB_RPG, TAB_STORY

### Community 115 - "DeleteTarget"
Cohesion: 0.50
Nodes (4): DeleteTarget, DELETE_ANIMATION, DELETE_CHARACTER, DELETE_VOICE

### Community 116 - "Sheet"
Cohesion: 0.50
Nodes (4): Sheet, SHEET_MAX, SHEET_RPG, SHEET_STORY

### Community 117 - "studio_folder_tree.cpp"
Cohesion: 0.16
Nodes (5): _read_folders_file(), StudioFolders::get_created(), StudioFolders::load_folders(), StudioFolders::save_folders(), StudioFolderTree::StudioFolderTree()

### Community 118 - "BrowseTarget"
Cohesion: 0.50
Nodes (4): BrowseTarget, BROWSE_MUSIC, BROWSE_PROP_TEXTURE, BROWSE_TILESET

### Community 119 - "DeleteTarget"
Cohesion: 0.50
Nodes (4): DeleteTarget, DELETE_ENTITY, DELETE_LAYER, DELETE_NONE

### Community 120 - "MapMenu"
Cohesion: 0.50
Nodes (4): MapMenu, MAP_MENU_DELETE, MAP_MENU_DUPLICATE, MAP_MENU_RENAME

### Community 121 - "CenterTab"
Cohesion: 0.50
Nodes (4): CenterTab, TAB_RPG, TAB_STORY, TAB_VARIETY

### Community 122 - "Sheet"
Cohesion: 0.50
Nodes (4): Sheet, SHEET_MAX, SHEET_RPG, SHEET_STORY

### Community 123 - "FadeState"
Cohesion: 0.50
Nodes (4): FadeState, FADE_IN, FADE_NONE, FADE_OUT

### Community 124 - "Mode"
Cohesion: 0.40
Nodes (5): Mode, MODE_MAP, MODE_NONE, MODE_SCENE, MODE_SCENE_3D

### Community 125 - "WalkerBehavior"
Cohesion: 0.50
Nodes (4): WalkerBehavior, WALK_DOOR_TO_DOOR, WALK_PASS_THROUGH, WALK_STROLL_PAUSE

### Community 127 - "CanvasAction"
Cohesion: 0.50
Nodes (4): CanvasAction, CANVAS_COPY, CANVAS_DELETE, CANVAS_PASTE

### Community 128 - "DeleteTarget"
Cohesion: 0.50
Nodes (4): DeleteTarget, DELETE_ENTITY, DELETE_LAYER, DELETE_NONE

### Community 129 - "StudioInlinePropDialog"
Cohesion: 0.17
Nodes (3): StudioInlinePropDialog, done_callback, page

### Community 130 - "SceneMenu"
Cohesion: 0.50
Nodes (4): SceneMenu, SCENE_MENU_DELETE, SCENE_MENU_DUPLICATE, SCENE_MENU_RENAME

### Community 131 - "State"
Cohesion: 0.18
Nodes (10): State, centered, extent, lock_xz, position, relative, rotation_deg, scalable (+2 more)

### Community 132 - "DeleteTarget"
Cohesion: 0.67
Nodes (3): DeleteTarget, DELETE_ENTRY, DELETE_STEP

### Community 133 - "FileAction"
Cohesion: 0.67
Nodes (3): FileAction, FILE_EXPORT_TXT, FILE_IMPORT_TXT

### Community 135 - "RowKind"
Cohesion: 0.67
Nodes (3): RowKind, ROW_COMMAND, ROW_INSERT

### Community 136 - "SortMode"
Cohesion: 0.67
Nodes (3): SortMode, SORT_ALPHABETICAL, SORT_RECENT

### Community 137 - "ClickTarget"
Cohesion: 0.67
Nodes (3): ClickTarget, CLICK_ENTITY, CLICK_LAYER

### Community 139 - "StudioEditorPlugin::_main_gui_input"
Cohesion: 0.40
Nodes (3): StudioEditorPlugin::_main_gui_input(), StudioUI::make_frame_style(), StyleBoxFlat

### Community 140 - "StudioGizmo3D"
Cohesion: 0.06
Nodes (25): Handle, axis, material, node, sign, Mode, MODE_MOVE, MODE_ROTATE (+17 more)

### Community 141 - "studio_play_page.cpp"
Cohesion: 0.05
Nodes (11): _event_block_end(), _event_cmd(), _event_find_branch(), _event_find_head(), _get_map_layers(), _is_event_block_head(), _is_section_header(), _parse_choice() (+3 more)

### Community 142 - "LightBlend3D"
Cohesion: 0.20
Nodes (9): Light3D, LightBlend3D, duration, from, from_energy, light, time, to (+1 more)

### Community 143 - "studio_raw_assets_page.cpp"
Cohesion: 0.21
Nodes (3): _asset_collect(), _asset_has_extension(), _asset_size_text()

### Community 144 - "Mover"
Cohesion: 0.22
Nodes (7): Mover, duration, from, node, time, to, Node3D

### Community 145 - "Registry"
Cohesion: 0.17
Nodes (12): Registry, REG_COUNTERS, REG_FLAGS, REG_ITEMS, REG_MAX, REG_MOODS, REG_MUSIC, REG_PROPS (+4 more)

### Community 146 - "ItemClass"
Cohesion: 0.17
Nodes (12): ItemClass, CLS_CAMERA, CLS_CROWD, CLS_LIGHT_DIR, CLS_LIGHT_OMNI, CLS_LIGHT_SPOT, CLS_MARKER, CLS_NPC (+4 more)

### Community 147 - "StudioScene3DFieldRow"
Cohesion: 0.20
Nodes (10): StudioScene3DFieldRow, classes, key, label, max, min, options, step (+2 more)

### Community 149 - "FieldType"
Cohesion: 0.18
Nodes (11): FieldType, F_BOOL, F_CHOICE, F_COLOR, F_EVENT, F_INT, F_NUMBER, F_OPTION (+3 more)

### Community 150 - "._item"
Cohesion: 0.10
Nodes (6): SelectionType, SEL_CAMERA, SEL_LIGHT, SEL_MARKER, SEL_NONE, SEL_OBJECT

### Community 152 - ".shortcut_input"
Cohesion: 0.12
Nodes (4): Viewport, _selection_material(), StudioScene3DEditor::StudioScene3DEditor(), _tool_button()

### Community 154 - "Group"
Cohesion: 0.50
Nodes (4): Group, GROUP_POSITION, GROUP_ROTATION, GROUP_SCALE

### Community 155 - "WaitKind"
Cohesion: 0.29
Nodes (7): WaitKind, WAIT_CAMERA, WAIT_DIALOGUE, WAIT_FADE, WAIT_MOVE, WAIT_NONE, WAIT_TIME

### Community 156 - "Dictionary"
Cohesion: 0.29
Nodes (6): StudioDatabasePage::_entry_label(), StudioDatabasePage::find_mood_preset(), StudioDatabasePage::_get_entry(), StudioDatabasePage::_get_step(), StudioDatabasePage::_read_file(), StudioDatabasePage::_write_file()

### Community 157 - "StudioCameraDirector"
Cohesion: 0.05
Nodes (36): _director_basis(), _director_vec(), Ease, EASE_IN, EASE_IN_OUT, EASE_LINEAR, EASE_OUT, Shot (+28 more)

### Community 164 - "studio_events_page.cpp"
Cohesion: 0.10
Nodes (4): _is_valid_id(), _matches_event_pattern(), _preview_scene_path(), _read_json_object()

### Community 165 - "PlayState"
Cohesion: 0.50
Nodes (4): PlayState, PLAY_PAUSED, PLAY_RUNNING, PLAY_STOPPED

### Community 167 - "HoverTarget"
Cohesion: 0.25
Nodes (7): HoverTarget, actor, index, kind, name, reach, rect

### Community 169 - "DbBuiltinPreset"
Cohesion: 0.67
Nodes (3): DbBuiltinPreset, amounts, id

### Community 170 - "EditorExport"
Cohesion: 0.38
Nodes (3): EditorExport, EditorExportPlatform, EditorExportPlugin

### Community 172 - "_npc_row"
Cohesion: 0.38
Nodes (4): _npc_grid(), _npc_row(), _npc_spin(), StudioNpcGenerator::StudioNpcGenerator()

### Community 178 - "FieldWidget"
Cohesion: 0.25
Nodes (6): FieldWidget, label, option_values, row, widgets, Label

### Community 179 - "FaceRow"
Cohesion: 0.29
Nodes (5): FaceRow, edit, face, row, LineEdit

### Community 181 - "CharacterVisual"
Cohesion: 0.29
Nodes (5): CharacterVisual, portrait, record, rpg, sprite

### Community 184 - "BrowseTarget"
Cohesion: 0.50
Nodes (4): BrowseTarget, BROWSE_LAYER_TEXTURE, BROWSE_MUSIC, BROWSE_PROP_TEXTURE

### Community 185 - "Tool"
Cohesion: 0.33
Nodes (6): Tool, TOOL_COLLISION, TOOL_ERASE, TOOL_MAX, TOOL_PAINT, TOOL_PLACE

### Community 194 - "DialogueSnippet"
Cohesion: 0.50
Nodes (4): DialogueSnippet, label, line_start, text

### Community 204 - "DragMode"
Cohesion: 0.50
Nodes (4): DragMode, DRAG_NONE, DRAG_ORBIT, DRAG_PAN

### Community 205 - "Lighting"
Cohesion: 0.67
Nodes (3): Lighting, LIGHT_DAY, LIGHT_NIGHT

## Knowledge Gaps
- **1823 isolated node(s):** `GROUP_POSITION`, `GROUP_ROTATION`, `GROUP_SCALE`, `MENU_ADD_BOX`, `MENU_ADD_WEDGE` (+1818 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 2242 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **72 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `StudioPlayPage` connect `StudioPlayPage` to `._canvas_gui_input`, `studio_play_page.cpp`, `LightBlend3D`, `Actor`, `StudioCameraDirector`, `_get_int`, `HoverTarget`, `Walker`, `Walker3D`, `CharacterVisual`, `StudioScene3DEditor`, `String`, `._try_step_3d`, `StudioPropViewport`, `String`, `studio_scene3d_builder.cpp`, `EventWait`, `LogKind`, `LightBlend`, `TextEventType`, `HoverKind`, `FadeState`, `Mode`, `WalkerBehavior`?**
  _High betweenness centrality (0.199) - this node is a cross-community bridge._
- **Are the 2 inferred relationships involving `StudioScene3DEditor` (e.g. with `._world_changed()` and `._world_changed()`) actually correct?**
  _`StudioScene3DEditor` has 2 INFERRED edges - model-reasoned connections that need verification._
- **What connects `GROUP_POSITION`, `GROUP_ROTATION`, `GROUP_SCALE` to the rest of the system?**
  _1823 weakly-connected nodes found - possible missing edges._
- **Should `StudioPlayPage` be split into smaller, more focused modules?**
  _Cohesion score 0.008403099810152189 - nodes in this community are weakly interconnected._
- **Why does `Texture2D` connect `studio_scene3d_builder.cpp` to `StudioPlayPage`, `StudioStoryPage`, `StudioMapsPage`, `._canvas_gui_input`, `StudioCharactersPage`, `editor_plugin.cpp`, `StudioFolderTree`, `String`, `SheetEditor`, `SheetEditor`, `._get_layers`, `EditorPlugin`, `Ref`, `_get_int`, `Walker`, `Dictionary`, `Walker3D`, `CharacterVisual`, `String`, `RpgSprite`, `._canvas_gui_input`?**
  _High betweenness centrality (0.125) - this node is a cross-community bridge._
- **Should `StudioStoryPage` be split into smaller, more focused modules?**
  _Cohesion score 0.013709005529046428 - nodes in this community are weakly interconnected._
- **Why does `StudioScene3DEditor` connect `StudioScene3DEditor` to `Callable`, `.set_edit_event_callback`, `State`, `StudioGizmo3D`, `.get_ray_direction`, `studio_scene3d_editor.cpp`, `._array`, `MenuId`, `StudioGizmo3D`, `FieldWidget`, `.save_if_dirty`, `FieldType`, `._item`, `StudioDatabasePage::_entry_list_gui_input`, `.shortcut_input`, `._selected`, `studio_maps_page.cpp`?**
  _High betweenness centrality (0.117) - this node is a cross-community bridge._