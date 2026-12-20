# Run only AFTER building and validating the Windows plugin. Installs the complete VST3 bundle.
# Default destination is per-user VST3 location; some hosts may require the system-wide location.
[CmdletBinding(SupportsShouldProcess)]
param([switch]$SystemWide, [switch]$Update)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
$source = Join-Path $PSScriptRoot "build/TrapShackVoiceEngine_artefacts/Release/VST3/TrapShack Voice Engine.vst3"
$module = Join-Path $source "Contents/x86_64-win/TrapShack Voice Engine.vst3"
if (-not (Test-Path -LiteralPath $module -PathType Leaf)) { throw "Build the Windows x64 VST3 first using Build-Windows.ps1." }
$parent = if ($SystemWide) { Join-Path $env:CommonProgramFiles "VST3" } else { Join-Path $env:LOCALAPPDATA "Programs/Common/VST3" }
$dest = Join-Path $parent "TrapShack Voice Engine.vst3"
$existing = Test-Path -LiteralPath $dest
if ($existing -and -not $Update) { throw "An existing bundle is already present. Close your audio hosts and use -Update to back up and replace it." }
if ($existing -and -not (Test-Path -LiteralPath $dest -PathType Container)) { throw "The existing VST3 is a single file. Move it out of the VST3 folder before installing this bundle." }
$action = if ($existing) { "Back up and update the VST3 bundle" } else { "Install VST3 bundle" }
if ($PSCmdlet.ShouldProcess($dest,$action)) {
    New-Item -ItemType Directory -Path $parent -Force | Out-Null
    $id = [Guid]::NewGuid().ToString("N")
    $staging = Join-Path $parent (".trapshack-install-" + $id)
    $backup = $null
    try {
        Copy-Item -LiteralPath $source -Destination $staging -Recurse
        if ($existing) {
            # Keep the previous build outside the host's VST3 scan folder.
            $backupParent = Join-Path (Split-Path -Parent $parent) "TrapShack Voice Engine Backups"
            New-Item -ItemType Directory -Path $backupParent -Force | Out-Null
            $backup = Join-Path $backupParent ((Get-Date -Format "yyyyMMdd-HHmmss") + "-" + $id)
            [IO.Directory]::Move($dest, $backup)
        }
        try {
            # Same-volume rename exposes only the full, staged VST3 bundle.
            [IO.Directory]::Move($staging, $dest)
        } catch {
            if ($backup) {
                try {
                    [IO.Directory]::Move($backup, $dest)
                } catch {
                    throw "Installation failed. Restore the previous bundle from '$backup' to '$dest'."
                }
            }
            throw
        }
    } finally {
        if (Test-Path -LiteralPath $staging) { Remove-Item -LiteralPath $staging -Recurse -Force }
    }
    if ($backup) { Write-Host "Previous bundle backed up to $backup" }
    Write-Host "Installed to $dest. Restart or rescan your host." -ForegroundColor Green
}
