<#
.SYNOPSIS
Runs the runtime smoke test and the AI tool tests on a scratch copy of a game project.
The capture tests open off-screen windows; -SkipRender leaves them out and reports them as skipped.

.EXAMPLE
.\tools\studio_ai_test.ps1 -Project "C:\path\to\game"
#>
param(
	[Parameter(Mandatory = $true)][string]$Project,
	[string]$Godot,
	[switch]$SkipRender
)

# Not a param default: Windows PowerShell 5.1 leaves $PSScriptRoot empty there.
if (-not $Godot) { $Godot = Join-Path $PSScriptRoot "..\bin\godot.windows.editor.x86_64.console.exe" }

if (-not (Test-Path -LiteralPath $Godot)) { Write-Error "No editor build at $Godot"; exit 1 }
if (-not (Test-Path -LiteralPath (Join-Path $Project "project.godot"))) { Write-Error "No project.godot in $Project"; exit 1 }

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

if ($failed -eq 0) {
	Remove-Item -LiteralPath $scratch -Recurse -Force
} else {
	Write-Host "Kept for inspection: $scratch"
}
exit $failed
