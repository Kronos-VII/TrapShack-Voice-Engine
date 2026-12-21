# Windows PowerShell 5.1-compatible build, validation, and release menu.
[CmdletBinding()]
param(
    [ValidateSet('Menu','Build','BuildInstall','Install','Publish','RetryPush','Version')]
    [string]$Action = 'Menu'
)

$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot

$projectFile = Join-Path $PSScriptRoot 'CMakeLists.txt'
$versionPattern = '(?m)^(?<prefix>project\(TrapShackVoiceEngine\s+VERSION\s+)(?<version>\d+\.\d+\.\d+)(?=\s|\))'
$repository = 'https://github.com/Kronos-VII/TrapShack-Voice-Engine'
$originPattern = '^(https://github\.com/|git@github\.com:|ssh://git@github\.com/)Kronos-VII/TrapShack-Voice-Engine(\.git)?/?$'
$releasePaths = @(
    '.github/workflows', '.gitignore', 'CMakeLists.txt', 'README.md',
    'Build-Windows.ps1', 'Install-Preview.ps1', 'TrapShack-Tools.bat',
    'TrapShack-Windows.ps1', 'src', 'tests', 'docs', 'third_party'
)
$bundle = Join-Path $PSScriptRoot 'build/TrapShackVoiceEngine_artefacts/Release/VST3/TrapShack Voice Engine.vst3'
$tools = Join-Path $PSScriptRoot 'build/.launcher'
$builder = Join-Path $PSScriptRoot 'Build-Windows.ps1'
$installer = Join-Path $PSScriptRoot 'Install-Preview.ps1'

function Get-ProjectVersion {
    $versionMatch = [regex]::Match([IO.File]::ReadAllText($projectFile), $versionPattern)
    if (-not $versionMatch.Success) { throw 'Could not read the project version in CMakeLists.txt.' }
    [version]$versionMatch.Groups['version'].Value
}

function Add-BuildToolPaths {
    if ($env:ProgramFiles) {
        foreach ($folder in @('CMake/bin','Git/cmd')) {
            $candidate = Join-Path $env:ProgramFiles $folder
            if (Test-Path -LiteralPath $candidate -PathType Container) {
                $env:Path = "$env:Path;$candidate"
            }
        }
    }
}

function Get-Validator {
    $version = 'v2.0.0-beta3'
    $archiveHash = 'DA158E918B60430C6A5223CD99CC2E746BDA604E583258C400898CAF4E95C523'
    $exeHash = 'F1CE09D84523CE72C20B03AC28F7F7EA5C316DC3209E501756BA39067FBF6ED6'
    $exe = Join-Path $tools "pluginval-$version.exe"
    if ((Test-Path -LiteralPath $exe -PathType Leaf) -and
        (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -eq $exeHash) { return $exe }

    New-Item -ItemType Directory -Path $tools -Force | Out-Null
    $staging = Join-Path $tools ([Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $staging | Out-Null
    try {
        Write-Host 'Downloading pluginval for the one-time setup...'
        $zip = Join-Path $staging 'pluginval_Windows.zip'
        Invoke-WebRequest -UseBasicParsing -Uri "https://github.com/Tracktion/pluginval/releases/download/$version/pluginval_Windows.zip" -OutFile $zip -TimeoutSec 90
        if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $archiveHash) {
            throw 'The pluginval download did not match the expected checksum.'
        }
        Expand-Archive -LiteralPath $zip -DestinationPath $staging
        $unpacked = Join-Path $staging 'pluginval.exe'
        if ((Get-FileHash -LiteralPath $unpacked -Algorithm SHA256).Hash -ne $exeHash) {
            throw 'The extracted pluginval executable did not match the expected checksum.'
        }
        Move-Item -LiteralPath $unpacked -Destination $exe -Force
    } finally {
        Remove-Item -LiteralPath $staging -Recurse -Force
    }
    $exe
}

function Test-BuiltPlugin {
    $expected = (Get-ProjectVersion).ToString()
    $manifest = Join-Path $bundle 'Contents/Resources/moduleinfo.json'
    if (-not (Test-Path -LiteralPath $manifest -PathType Leaf)) {
        throw 'Build the Windows VST3 first. Its module manifest is missing.'
    }
    $versionMatch = [regex]::Match([IO.File]::ReadAllText($manifest), '"Version"\s*:\s*"(?<version>\d+\.\d+\.\d+)"')
    if (-not $versionMatch.Success -or $versionMatch.Groups['version'].Value -ne $expected) {
        throw "The existing VST3 does not match v$expected. Build it again before installing."
    }

    $validator = Get-Validator
    $report = Join-Path $tools ("pluginval-v$expected-" + [Guid]::NewGuid().ToString('N') + '.xml')
    $arguments = @('validate','--strictness-level','5','--skip-gui-tests',
        '--junit-xml', ('"{0}"' -f $report), ('"{0}"' -f $bundle))
    Write-Host "Validating v$expected with pluginval..."
    $result = Start-Process -FilePath $validator -ArgumentList $arguments -NoNewWindow -Wait -PassThru
    if ($result.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $report -PathType Leaf)) {
        throw "pluginval did not complete successfully. Report path: $report"
    }
    [xml]$results = Get-Content -LiteralPath $report -Raw
    if ($results.SelectNodes('//testcase[not(skipped)]').Count -eq 0 -or
        $results.SelectNodes('//failure|//error').Count -ne 0) {
        throw "pluginval did not record a passing test run. Report path: $report"
    }
    Write-Host "Validation passed. Report: $report" -ForegroundColor Green
}

# The same kit goes to dist on this PC and to GitHub Releases.
function New-ReleaseKit {
    $version = (Get-ProjectVersion).ToString()
    $module = 'Contents/x86_64-win/TrapShack Voice Engine.vst3'
    $bundlePath = 'build/TrapShackVoiceEngine_artefacts/Release/VST3'
    $dist = Join-Path $PSScriptRoot 'dist'
    $kit = Join-Path $dist "TrapShack-Voice-Engine-v$version-kit.zip"
    $tar = Join-Path $env:SystemRoot 'System32/tar.exe'
    $staging = Join-Path $tools ('kit-' + [Guid]::NewGuid().ToString('N'))
    $root = Join-Path $staging 'TrapShackVoiceEngine'
    $check = Join-Path $staging 'check'
    New-Item -ItemType Directory -Path $dist, $check, (Join-Path $root $bundlePath) -Force | Out-Null
    try {
        foreach ($item in $releasePaths) {
            $parent = Split-Path -Parent (Join-Path $root $item)
            New-Item -ItemType Directory -Path $parent -Force | Out-Null
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot $item) -Destination $parent -Recurse
        }
        Get-ChildItem -LiteralPath $root -Recurse -Directory -Filter '__pycache__' | Remove-Item -Recurse -Force
        Copy-Item -LiteralPath $bundle -Destination (Join-Path $root $bundlePath) -Recurse

        $new = Join-Path $staging 'kit.zip'
        & $tar -a -cf $new -C $staging 'TrapShackVoiceEngine'
        if ($LASTEXITCODE -ne 0) { throw 'Could not create the release kit.' }
        & $tar -xf $new -C $check
        if ($LASTEXITCODE -ne 0) { throw 'Could not read the release kit back.' }
        $packed = Join-Path $check "TrapShackVoiceEngine/$bundlePath/TrapShack Voice Engine.vst3/$module"
        if ((Get-FileHash -LiteralPath $packed).Hash -ne (Get-FileHash -LiteralPath (Join-Path $bundle $module)).Hash) {
            throw 'The plugin in the release kit differs from the validated build.'
        }
        Move-Item -LiteralPath $new -Destination $kit -Force
    } finally {
        Remove-Item -LiteralPath $staging -Recurse -Force
    }
    Write-Host "Release kit: $kit" -ForegroundColor Green
}

function Build-Plugin {
    & $builder
    Test-BuiltPlugin
    New-ReleaseKit
}

function Install-Plugin {
    # Wave Link 3 runs as Elgato.WaveLink. Older releases used the other names.
    if (Get-Process -Name 'Elgato.WaveLink','WaveLink','Wave Link' -ErrorAction SilentlyContinue) {
        throw 'Close Wave Link and any other VST3 hosts, then choose Install the existing build.'
    }
    Write-Host 'An administrator prompt will open to install into Common Files/VST3.'
    $quotedInstaller = "'" + $installer.Replace("'", "''") + "'"
    $command = @"
try {
    & $quotedInstaller -SystemWide -Update
    exit 0
} catch {
    Write-Host `$($_.Exception.Message) -ForegroundColor Red
    Read-Host 'Press Enter to close'
    exit 1
}
"@
    $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($command))
    $arguments = @('-NoProfile','-ExecutionPolicy','RemoteSigned','-EncodedCommand',$encoded)
    $result = Start-Process -FilePath (Join-Path $PSHOME 'powershell.exe') -ArgumentList $arguments -Verb RunAs -Wait -PassThru
    if ($result.ExitCode -ne 0) { throw 'The installer did not finish. Close your audio hosts and retry the install.' }
    Write-Host 'Installed. Reopen Wave Link and rescan effects.' -ForegroundColor Green
}

function Invoke-Git {
    param([string[]]$Arguments)
    & git @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Git $($Arguments[0]) failed. See the Git message above." }
}

function Get-Head {
    $commit = & git rev-parse --verify --quiet HEAD
    if ($LASTEXITCODE -eq 0) { return [string]$commit }
    ''
}

function Initialize-ReleaseRepository {
    if (-not (Get-Command git -CommandType Application -ErrorAction SilentlyContinue)) {
        throw 'Install Git for Windows and reopen this launcher.'
    }
    if (-not (Test-Path -LiteralPath (Join-Path $PSScriptRoot '.git'))) {
        Invoke-Git -Arguments @('init','-b','main') | Out-Host
    }
    $root = Invoke-Git -Arguments @('rev-parse','--show-toplevel')
    if ([IO.Path]::GetFullPath([string]$root) -ne [IO.Path]::GetFullPath($PSScriptRoot)) {
        throw 'Run the launcher from the root of the TrapShack Git checkout.'
    }
    if ((Invoke-Git -Arguments @('branch','--show-current')) -ne 'main') {
        throw 'Open the project on its main branch before publishing.'
    }
    if (@(Invoke-Git -Arguments @('remote')) -notcontains 'origin') {
        Invoke-Git -Arguments @('remote','add','origin',"$repository.git")
    }
    $fetchURLs = @(Invoke-Git -Arguments @('remote','get-url','--all','origin'))
    $pushURLs = @(Invoke-Git -Arguments @('remote','get-url','--push','--all','origin'))
    if ($fetchURLs.Count -ne 1 -or $pushURLs.Count -ne 1 -or
        $fetchURLs[0] -notmatch $originPattern -or $pushURLs[0] -notmatch $originPattern) {
        throw "This launcher publishes to $repository. Check the checkout's origin first."
    }
}

function Get-RemoteMain {
    $branches = @(Invoke-Git -Arguments @('ls-remote','--heads','origin'))
    $main = @($branches | Where-Object { $_ -match '\srefs/heads/main$' })
    if ($main.Count -eq 1) { return ($main[0] -split '\s+')[0] }
    if ($branches.Count -gt 0) { throw 'GitHub has branches but no main branch. Open the intended checkout before publishing.' }
    ''
}

function Assert-FastForward {
    param([string]$RemoteMain, [string]$LocalHead)
    if (-not $RemoteMain) { return }
    if (-not $LocalHead) { throw 'This folder has no Git history and GitHub already has commits. Run the launcher from your existing clone.' }
    if ($RemoteMain -eq $LocalHead) { return }
    Invoke-Git -Arguments @('fetch','--no-tags','origin','main') | Out-Host
    & git merge-base --is-ancestor $RemoteMain $LocalHead
    if ($LASTEXITCODE -ne 0) { throw 'GitHub is ahead or has a different history. Sync your main branch before publishing.' }
}

function Assert-CleanIndex {
    & git diff --cached --quiet
    if ($LASTEXITCODE -ne 0) { throw 'Existing staged changes found. Commit or unstage them before using Publish.' }
}

function Initialize-GitIdentity {
    foreach ($field in @('user.name','user.email')) {
        $configured = & git config --get $field
        if ($LASTEXITCODE -eq 0 -and $configured) { continue }
        $label = if ($field -eq 'user.name') { 'Name for your Git commits' } else { 'Email for your Git commits (a GitHub noreply address works)' }
        $value = Read-Host $label
        if ([string]::IsNullOrWhiteSpace($value)) { throw "Git needs $field to make the release commit." }
        Invoke-Git -Arguments @('config','--local',$field,$value)
    }
}

function Push-Release {
    param([string]$Tag, [string]$Head)
    $tagHead = & git rev-parse --verify --quiet "refs/tags/${Tag}^{commit}"
    if ($LASTEXITCODE -eq 0) {
        if ($tagHead -ne $Head) { throw "The tag $Tag already belongs to another commit." }
    } else {
        Invoke-Git -Arguments @('tag','-a',$Tag,'-m',"Release $Tag")
    }
    try {
        Invoke-Git -Arguments @('push','--atomic','-u','origin','HEAD:refs/heads/main',"refs/tags/$Tag") | Out-Host
    } catch {
        throw "The release commit and tag are saved locally. Fix the Git error above, then choose Retry GitHub push to send $Tag without another version bump."
    }
    Write-Host "Pushed $Tag. GitHub now builds and tests it, then publishes it here:" -ForegroundColor Green
    Write-Host "$repository/releases"
    Write-Host "Progress: $repository/actions"
}

function Publish-Update {
    Initialize-ReleaseRepository
    Assert-CleanIndex
    $before = Get-Head
    $remoteMain = Get-RemoteMain
    Assert-FastForward -RemoteMain $remoteMain -LocalHead $before
    $current = Get-ProjectVersion
    if ($before -and $remoteMain -ne $before -and
        (Invoke-Git -Arguments @('log','-1','--format=%s')) -eq "Release v$current") {
        throw "Release v$current is already committed locally. Choose Retry GitHub push."
    }

    $next = [version]::new($current.Major, $current.Minor, ($current.Build + 1))
    if ($before) {
        $previousText = (Invoke-Git -Arguments @('show','HEAD:CMakeLists.txt')) -join "`n"
        $versionMatch = [regex]::Match($previousText, $versionPattern)
        if ($versionMatch.Success -and $next -le [version]$versionMatch.Groups['version'].Value) {
            throw 'The version in your working folder is older than the committed project version.'
        }
    }
    $tag = "v$next"
    if (@(Invoke-Git -Arguments @('tag','--list',$tag)).Count -gt 0 -or
        @(Invoke-Git -Arguments @('ls-remote','--tags','--refs','origin',"refs/tags/$tag")).Count -gt 0) {
        throw "Version $tag is already tagged. Sync your checkout and check CMakeLists.txt."
    }
    Initialize-GitIdentity

    $originalBytes = [IO.File]::ReadAllBytes($projectFile)
    $originalText = [IO.File]::ReadAllText($projectFile)
    $newText = [regex]::Replace($originalText, $versionPattern, ('${prefix}' + $next.ToString()))
    $touchedIndex = $false
    try {
        Write-Host "Preparing v$current -> $tag"
        [IO.File]::WriteAllText($projectFile, $newText)
        Build-Plugin
        Assert-CleanIndex
        $touchedIndex = $true
        Invoke-Git -Arguments (@('add','-A','--') + $releasePaths)
        Invoke-Git -Arguments @('diff','--cached','--name-status') | Out-Host
        Write-Host "Destination: $repository (main and $tag)"
        if ((Read-Host 'Type PUSH to commit and publish these files') -cne 'PUSH') {
            Write-Host 'Publish cancelled.'
            return
        }

        Invoke-Git -Arguments @('commit','-m',"Release $tag") | Out-Host
        Push-Release -Tag $tag -Head (Get-Head)
    } finally {
        if ((Get-Head) -eq $before) {
            if ([IO.File]::ReadAllText($projectFile) -ceq $newText) {
                [IO.File]::WriteAllBytes($projectFile, $originalBytes)
            }
            if ($touchedIndex) {
                if ($before) {
                    Invoke-Git -Arguments (@('reset','--quiet','HEAD','--') + $releasePaths)
                } else {
                    Invoke-Git -Arguments (@('rm','--cached','-r','-f','-q','--ignore-unmatch','--') + $releasePaths)
                }
            }
        }
    }
}

function Retry-Update {
    Initialize-ReleaseRepository
    $head = Get-Head
    $tag = "v$(Get-ProjectVersion)"
    if (-not $head -or (Invoke-Git -Arguments @('log','-1','--format=%s')) -ne "Release $tag") {
        throw 'No release commit matches the current version. Choose Publish a new version first.'
    }
    Assert-FastForward -RemoteMain (Get-RemoteMain) -LocalHead $head
    Write-Host "Resend $tag from commit $head to ${repository}?"
    if ((Read-Host 'Type PUSH to continue') -cne 'PUSH') { return }
    Push-Release -Tag $tag -Head $head
}

function Invoke-Action {
    param([string]$Selected)
    switch ($Selected) {
        'BuildInstall' { Build-Plugin; Install-Plugin }
        'Build'        { Build-Plugin }
        'Install'      { Test-BuiltPlugin; Install-Plugin }
        'Publish'      { Publish-Update }
        'RetryPush'    { Retry-Update }
        'Version'      { (Get-ProjectVersion).ToString() }
    }
}

if ($Action -ne 'Version') { Add-BuildToolPaths }
if ($Action -ne 'Menu') {
    Invoke-Action -Selected $Action
    return
}

$choices = @{
    '1'='BuildInstall'; '2'='Build'; '3'='Install'; '4'='Publish'; '5'='RetryPush'
}
while ($true) {
    Write-Host ''
    Write-Host "TrapShack Voice Engine v$(Get-ProjectVersion)" -ForegroundColor Cyan
    Write-Host '  1  Build, validate, and install'
    Write-Host '  2  Build and validate only'
    Write-Host '  3  Install the existing build'
    Write-Host '  4  Publish a new version to GitHub (automatic patch bump)'
    Write-Host '  5  Retry GitHub push without bumping the version'
    Write-Host '  Q  Quit'
    $selection = Read-Host 'Choose an option'
    if ($null -eq $selection -or $selection -eq 'Q') { break }
    if (-not $choices.ContainsKey($selection)) { continue }
    try {
        Invoke-Action -Selected $choices[$selection]
    } catch {
        Write-Host $_.Exception.Message -ForegroundColor Red
    }
}
