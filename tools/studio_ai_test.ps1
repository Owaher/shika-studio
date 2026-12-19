<#
.SYNOPSIS
Runs the runtime smoke test and the AI tool tests on a scratch copy of a game project.
The capture, preview and editor reload tests open off-screen windows; -SkipRender leaves them out and reports
them as skipped. Run one at a time.

.EXAMPLE
.\tools\studio_ai_test.ps1 -Project "C:\path\to\game"
#>
param(
	[Parameter(Mandatory = $true)][string]$Project,
	[string]$Godot,
	# Legacy geometry recorded before a change to the builders (see runtime/tests/ai_geometry_test.gd).
	[string]$Baseline,
	# Walk paths recorded before Phase 6A (see runtime/tests/ai_maps_test.gd). Re-record it after editing maps.
	[string]$WalkBaseline,
	[switch]$SkipRender
)

# Not a param default: Windows PowerShell 5.1 leaves $PSScriptRoot empty there.
if (-not $Godot) { $Godot = Join-Path $PSScriptRoot "..\bin\godot.windows.editor.x86_64.console.exe" }

if (-not (Test-Path -LiteralPath $Godot)) { Write-Error "No editor build at $Godot"; exit 1 }
if (-not (Test-Path -LiteralPath (Join-Path $Project "project.godot"))) { Write-Error "No project.godot in $Project"; exit 1 }

# SHA-256 of every authored file in the real project, taken again at the end: the tests only touch the copy.
function Get-AuthoredHashes {
	$hashes = @{}
	foreach ($folder in "scenes", "maps", "props", "data\materials", "events", "dialogue") {
		$root = Join-Path $Project $folder
		if (Test-Path -LiteralPath $root) {
			Get-ChildItem -LiteralPath $root -Recurse -File -Filter *.json | ForEach-Object { $hashes[$_.FullName] = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }
		}
	}
	foreach ($name in "data\lighting_presets.json", "data\studio_folders.json") {
		$file = Join-Path $Project $name
		if (Test-Path -LiteralPath $file) { $hashes[$file] = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash }
	}
	return $hashes
}
$authored = Get-AuthoredHashes

$scratch = Join-Path ([System.IO.Path]::GetTempPath()) ("studio_ai_test_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
robocopy $Project $scratch /E /XD .git .tmp /NFL /NDL /NJH /NJS /NP | Out-Null
if ($LASTEXITCODE -ge 8) { Write-Error "Copying the project failed"; exit 1 }

$failed = 0
Write-Host "Scratch copy: $scratch"
& $Godot --headless --path $scratch --import | Out-Null
& $Godot --headless --path $scratch -s res://runtime/tests/smoke_cli.gd
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "smoke test FAILED" }
& $Godot --headless --path $scratch -s res://runtime/tests/ai_test.gd -- --scratch
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI tool test FAILED" }
$captureArgs = @("--scratch")
if ($SkipRender) { $captureArgs += "--skip-render"; Write-Host "Render tests SKIPPED (-SkipRender)" }
& $Godot --headless --path $scratch -s res://runtime/tests/ai_capture_test.gd -- @captureArgs
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI capture test FAILED" }

$materialArgs = @("--scratch")
if ($SkipRender) { $materialArgs += "--skip-render" }
& $Godot --headless --path $scratch -s res://runtime/tests/ai_materials_test.gd -- @materialArgs
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI materials test FAILED" }
& $Godot --headless --path $scratch -s res://runtime/tests/ai_environment_test.gd -- @materialArgs
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI environment test FAILED" }

& $Godot --headless --path $scratch -s res://runtime/tests/ai_decals_test.gd -- @captureArgs
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI decals test FAILED" }
& $Godot --headless --path $scratch -s res://runtime/tests/ai_vegetation_test.gd -- @captureArgs
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI vegetation test FAILED" }
& $Godot --headless --path $scratch -s res://runtime/tests/ai_sprites_test.gd -- @captureArgs
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI sprites test FAILED" }

if (-not $WalkBaseline) { $WalkBaseline = Join-Path $Project ".tmp\phase6a_walk_baseline.json" }
$mapsArgs = @() + $captureArgs
if (Test-Path -LiteralPath $WalkBaseline) { $mapsArgs += "--baseline=" + (Resolve-Path -LiteralPath $WalkBaseline).Path.Replace("\", "/") }
& $Godot --headless --path $scratch -s res://runtime/tests/ai_maps_test.gd -- @mapsArgs
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI maps test FAILED" }
& $Godot --headless --path $scratch -s res://runtime/tests/ai_terrain_test.gd -- @captureArgs
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI terrain test FAILED" }

& $Godot --headless --path $scratch -s res://runtime/tests/ai_interchange_test.gd -- --scratch
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI interchange test FAILED" }
& $Godot --headless --path $scratch -s res://runtime/tests/ai_video_test.gd -- @captureArgs
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI video test FAILED" }

if (-not $Baseline) { $Baseline = Join-Path $Project ".tmp\phase3b_geometry_baseline.json" }
$geometryArgs = @("--scratch")
if (Test-Path -LiteralPath $Baseline) { $geometryArgs += "--baseline=" + (Resolve-Path -LiteralPath $Baseline).Path.Replace("\", "/") }
& $Godot --headless --path $scratch -s res://runtime/tests/ai_geometry_test.gd -- @geometryArgs
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI geometry test FAILED" }

# Headless checks first, then the ones that open windows, one at a time so they don't share GPU memory.
& $Godot --headless --path $scratch -s res://runtime/tests/ai_inspect_test.gd -- --scratch
if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI inspect test FAILED" }
if ($SkipRender) {
	Write-Host "Preview and reload tests SKIPPED (-SkipRender)"
} else {
	& $Godot --headless --path $scratch -s res://runtime/tests/ai_preview_test.gd -- --scratch
	if ($LASTEXITCODE -ne 0) { $failed = 1; Write-Host "AI preview test FAILED" }

	# The reload test needs the open editor: a throwaway plugin, only in the scratch copy.
	$addon = Join-Path $scratch "addons\ai_reload_test"
	New-Item -ItemType Directory -Force $addon | Out-Null
	Set-Content -Encoding ascii (Join-Path $addon "plugin.cfg") @('[plugin]', 'name="AI reload test"', 'description=""', 'author=""', 'version="1"', 'script="plugin.gd"')
	Set-Content -Encoding ascii (Join-Path $addon "plugin.gd") @('@tool', 'extends EditorPlugin', '', 'func _enter_tree() -> void:', "`tadd_child(load(`"res://runtime/tests/ai_reload_test.gd`").new())")
	$projectFile = Join-Path $scratch "project.godot"
	$text = [System.IO.File]::ReadAllText($projectFile)
	$enabled = 'enabled=PackedStringArray("res://addons/ai_reload_test/plugin.cfg")'
	if ($text -match '(?m)^enabled=PackedStringArray\(.*\)') {
		$text = $text -replace '(?m)^enabled=PackedStringArray\(.*\)', $enabled
	} else {
		$text += "`n[editor_plugins]`n`n$enabled`n"
	}
	[System.IO.File]::WriteAllText($projectFile, $text)
	$env:STUDIO_AI_TEST = "1"
	$editor = Start-Process -FilePath $Godot -ArgumentList "--headless", "--editor", "--path", "`"$scratch`"" -PassThru -NoNewWindow
	if (-not $editor.WaitForExit(300000)) {
		Stop-Process -Id $editor.Id -Force
		Write-Host "The editor didn't close within 5 minutes"
	}
	Remove-Item Env:STUDIO_AI_TEST
	$report = Join-Path $scratch ".tmp\ai_reload_result.txt"
	if (Test-Path -LiteralPath $report) {
		Get-Content -LiteralPath $report
		if (-not (Select-String -LiteralPath $report -Pattern ", 0 failed\." -Quiet)) { $failed = 1; Write-Host "AI reload test FAILED" }
	} else {
		$failed = 1
		Write-Host "AI reload test FAILED: the editor wrote no result"
	}
}

$after = Get-AuthoredHashes
$changed = @(@($authored.Keys) + @($after.Keys) | Sort-Object -Unique | Where-Object { $authored[$_] -ne $after[$_] })
if ($changed.Count -gt 0) {
	$failed = 1
	Write-Host "Authored files changed during the run FAILED:"
	$changed | ForEach-Object { Write-Host "  $_" }
} else {
	Write-Host "Authored files unchanged: $($authored.Count) SHA-256 hashes match."
}

if ($failed -eq 0) {
	Remove-Item -LiteralPath $scratch -Recurse -Force
} else {
	Write-Host "Kept for inspection: $scratch"
}
exit $failed
