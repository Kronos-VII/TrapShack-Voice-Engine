# Run in PowerShell from the project folder. Requires VS 2022 C++ Desktop workload, CMake, Git.
# Do not run as Administrator for building.
[CmdletBinding()]
param([string]$JucePath = "", [switch]$CoreOnly, [ValidateRange(1, 64)][int]$Jobs = 4)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
if (-not (Get-Command cmake -ErrorAction SilentlyContinue) -or -not (Get-Command ctest -ErrorAction SilentlyContinue)) { throw "Install CMake and add cmake and ctest to PATH." }
if (-not $CoreOnly -and -not $JucePath -and -not (Get-Command git -ErrorAction SilentlyContinue)) { throw "Install Git and add it to PATH, or pass -JucePath to a local JUCE 8.0.6 checkout." }
$dir = if ($CoreOnly) { "build-core" } else { "build" }
$argsList = @("-S", ".", "-B", $dir, "-G", "Visual Studio 17 2022", "-A", "x64")
if ($CoreOnly) { $argsList += "-DTVE_CORE_ONLY=ON" }
else { $argsList += "-DTVE_CORE_ONLY=OFF" }
if ($JucePath) { $argsList += "-DTVE_JUCE_PATH=$JucePath" }
& cmake @argsList
if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed." }
& cmake --build $dir --config Release --parallel $Jobs
if ($LASTEXITCODE -ne 0) { throw "Build failed." }
& ctest --test-dir $dir -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "DSP tests failed." }
if (-not $CoreOnly) {
    $bundle = Join-Path $dir "TrapShackVoiceEngine_artefacts/Release/VST3/TrapShack Voice Engine.vst3"
    $module = Join-Path $bundle "Contents/x86_64-win/TrapShack Voice Engine.vst3"
    $standalone = Join-Path $dir "TrapShackVoiceEngine_artefacts/Release/Standalone/TrapShack Voice Engine.exe"
    if (-not (Test-Path -LiteralPath $module -PathType Leaf)) { throw "Build completed but the Windows x64 VST3 module was not found." }
    if (-not (Test-Path -LiteralPath $standalone -PathType Leaf)) { throw "Build completed but the Standalone executable was not found." }
    Write-Host "VST3 built: $(Resolve-Path -LiteralPath $bundle)" -ForegroundColor Green
    Write-Host "Validate it in pluginval and a test host before copying the entire bundle to Common Files/VST3."
}
