# Run in PowerShell from the project folder. Requires VS 2022 C++ Desktop workload, CMake, Git.
# Do not run as Administrator for building.
[CmdletBinding()]
param([string]$JucePath = "", [switch]$CoreOnly, [ValidateRange(1, 64)][int]$Jobs = 4)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
if (-not (Get-Command cmake -ErrorAction SilentlyContinue) -or -not (Get-Command ctest -ErrorAction SilentlyContinue)) { throw "Install CMake and add cmake and ctest to PATH." }
if (-not $CoreOnly -and -not $JucePath -and -not (Get-Command git -ErrorAction SilentlyContinue)) { throw "Install Git and add it to PATH, or pass -JucePath to a local JUCE 8.0.6 checkout." }
$dir = if ($CoreOnly) { "build-core" } else { "build" }
# CMake refuses a cache made in another folder. Keep the old build and start fresh
# when this project was moved or copied. Nothing is deleted.
$cache = Join-Path $dir 'CMakeCache.txt'
if (Test-Path -LiteralPath $cache -PathType Leaf) {
    $configured = Select-String -LiteralPath $cache -Pattern '^CMAKE_HOME_DIRECTORY:INTERNAL=(.*)$' | Select-Object -First 1
    $here = $PSScriptRoot.TrimEnd('\').Replace('\', '/')
    if ($configured -and $configured.Matches[0].Groups[1].Value.TrimEnd('/') -ne $here) {
        $old = "$dir-old-" + (Get-Date -Format 'yyyyMMdd-HHmmss')
        Move-Item -LiteralPath $dir -Destination $old
        Write-Host "This project was moved. The previous build folder is kept as $old." -ForegroundColor Yellow
        # Reuse the pluginval copy. Its checksum is verified again before use.
        $tools = Join-Path $old '.launcher'
        if (Test-Path -LiteralPath $tools) {
            New-Item -ItemType Directory -Path $dir -Force | Out-Null
            Copy-Item -LiteralPath $tools -Destination (Join-Path $dir '.launcher') -Recurse
        }
    }
}
# JUCE keeps the old version number in this generated file. Make it rebuild it.
if (-not $CoreOnly -and (Test-Path -LiteralPath $dir)) {
    Get-ChildItem -LiteralPath $dir -Recurse -Depth 3 -Filter '*_resources.rc' | Remove-Item -Force
}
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
