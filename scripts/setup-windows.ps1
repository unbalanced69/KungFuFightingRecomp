# Kung Fu Fighting's Windows setup (run by Setup.cmd): from your own disc image to the game, with questions only where
# there is a choice to make.
#
#   1. Checks the tools the build needs: Python 3.8+ and a C++ compiler (Visual Studio 2022 or its Build Tools with
#      "C++ Clang tools for Windows", or MSYS2 GCC with CMake and Ninja). Offers to install what is missing with winget,
#      or opens its download page.
#   2. Asks for your disc image (.cue, .bin or .iso) in a file window; after the first time it can reuse what it read.
#   3. Finds FFmpeg's development files (the movies), or offers to download the LGPL shared build into ffmpeg\ here.
#   4. Builds the game with scripts\prepare.py, RecompLauncher's own setup step, into recompdata\ here.
#   5. Makes a shortcut in this folder and offers Start menu and desktop ones.
#
# Options (all optional; given, that question is not asked):
#   -Disc <file>          the disc image
#   -FFmpeg <folder>      FFmpeg's development folder (include\, lib\, bin\)
#   -Shortcuts yes|no     Start menu and desktop shortcuts or not
#   -ShortcutDir <folder> put those shortcuts in that folder instead (tests)
#   -Jobs <n>             parallel compile jobs (default: one per 4 GB of RAM)
#   -Yes                  answer every yes/no question with yes
# KFF_FFMPEG_URL: download FFmpeg from there instead. Nothing is written outside this folder except what you agree to:
# installed tools and the shortcuts.
param(
    [string]$Disc = "",
    [string]$FFmpeg = "",
    [ValidateSet("", "yes", "no")][string]$Shortcuts = "",
    [string]$ShortcutDir = "",
    [int]$Jobs = 0,
    [switch]$Yes
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue" # Invoke-WebRequest and Expand-Archive crawl with the progress bar
$root = Split-Path -Parent $PSScriptRoot
$data = Join-Path $root "recompdata"
# CMake writes long build commands to UTF-8 .bat files and cmd reads them in the console's code page: without this the
# build fails in folders with accented letters. prepare.py's lines are read as UTF-8 too.
try { [Console]::OutputEncoding = New-Object Text.UTF8Encoding $false } catch { }
$env:PYTHONIOENCODING = "utf-8"
$game = "Kung Fu Fighting"
$ffmpegUrl = "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-lgpl-shared.zip"
if ($env:KFF_FFMPEG_URL) { $ffmpegUrl = $env:KFF_FFMPEG_URL }

function Say([string]$text, [string]$color = "Gray") { Write-Host $text -ForegroundColor $color }
function Step([string]$text) { Write-Host ""; Write-Host "== $text" -ForegroundColor Cyan }
function Ask([string]$question) {
    if ($Yes) { Say "$question yes"; return $true }
    $answer = Read-Host "$question [Y/n]"
    return [string]::IsNullOrWhiteSpace($answer) -or $answer.Trim().ToLower().StartsWith("y")
}
function Have([string]$command) { return [bool](Get-Command $command -CommandType Application -ErrorAction SilentlyContinue) }
# A file or folder window, in front of this one.
function Show-Window($dialog) {
    $owner = New-Object System.Windows.Forms.Form -Property @{ TopMost = $true }
    try { return $dialog.ShowDialog($owner) -eq [System.Windows.Forms.DialogResult]::OK } finally { $owner.Dispose() }
}

# A missing tool: install it with winget if the player agrees, else open its page. Either way setup stops, because a
# fresh install is only on PATH in a new window.
function Get-Tool([string]$name, [string]$page, [string[]]$wingetArgs) {
    Say "Missing: $name." Yellow
    if (Have "winget") {
        if (Ask "Install $name now with winget (Windows' own installer)?") {
            & winget install --accept-package-agreements --accept-source-agreements @wingetArgs
            if ($LASTEXITCODE -eq 0) { Say "Installed. Run Setup again (a new window sees the new tool)." Green; exit 1 }
            Say "winget could not install it (code $LASTEXITCODE)." Yellow
        }
    }
    Say "Get it from $page, install it, then run Setup again."
    if (Ask "Open that page now?") { Start-Process $page }
    exit 1
}

Say "$game - setup" White
Say "This builds the game from your own disc image, on this PC. No game files are downloaded."

# Folders that trip builds up: OneDrive (files held in the cloud, locked while syncing) and Program Files (needs admin).
if ($root -match '\\OneDrive' -or $root -like "$env:ProgramFiles*" -or ($env:OneDrive -and $root -like "$env:OneDrive*")) {
    Say "Note: this folder ($root) is in OneDrive or Program Files, where builds often fail. A plain folder such as" Yellow
    Say "C:\Games\KungFuFighting is safer: move this folder there if the build stops." Yellow
}

# A release zip unpacked in another time zone can give files dates in the future; CMake and Ninja then re-run the
# configure step for ever. Such files are given today's date (not the build output, the disc files or Git's own).
$now = Get-Date
$future = @(Get-ChildItem -LiteralPath $root -Recurse -File -Force -ErrorAction SilentlyContinue |
    Where-Object { $_.LastWriteTime -gt $now -and
                   $_.FullName.Substring($root.Length) -notmatch '^\\(build[^\\]*|recompdata|disc|ffmpeg|work|\.git)\\' })
foreach ($f in $future) { try { $f.LastWriteTime = $now } catch { } }
if ($future.Count -gt 0) { Say "($($future.Count) file(s) had dates in the future: set to now.)" }

# ---- 1. Tools ----------------------------------------------------------------------------------------------------------
Step "Checking the tools"
$python = $null
foreach ($p in @("py", "python", "python3")) {
    if (-not $python -and (Have $p)) {
        # (Windows' "python" may be the Microsoft Store's stub, which only prints a hint: hidden here.)
        $ErrorActionPreference = "Continue"
        & $p -c "import sys; sys.exit(sys.version_info < (3, 8))" 2>$null | Out-Null
        if ($LASTEXITCODE -eq 0) { $python = $p }
        $ErrorActionPreference = "Stop"
    }
}
if (-not $python) { Get-Tool "Python 3.8 or newer" "https://www.python.org/downloads/windows/" @("--id", "Python.Python.3.12", "-e") }
Say "  Python: $(& $python --version)"

# The same choice scripts\prepare.py makes: GCC when it is all on PATH, else Visual Studio's clang++.
$compiler = $null
if ((Have "g++") -and (Have "cmake") -and (Have "ninja")) { $compiler = "GCC (g++ on PATH)" }
$installer = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer"
if (-not $compiler -and (Test-Path "$installer\vswhere.exe")) {
    $vs = & "$installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($vs) {
        $add = @()
        if (-not (Test-Path "$vs\VC\Tools\Llvm\x64\bin\clang++.exe")) {
            $add += "--add", "Microsoft.VisualStudio.Component.VC.Llvm.Clang", "--add", "Microsoft.VisualStudio.Component.VC.Llvm.ClangToolset"
        }
        $vsCMake = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake"
        if (-not (((Test-Path "$vsCMake\CMake\bin\cmake.exe") -or (Have "cmake")) -and
                  ((Test-Path "$vsCMake\Ninja\ninja.exe") -or (Have "ninja")))) {
            $add += "--add", "Microsoft.VisualStudio.Component.VC.CMake.Project"
        }
        if ($add) {
            Say "Visual Studio is installed, but without all of ""C++ Clang tools for Windows"" and ""C++ CMake tools for Windows""." Yellow
            if (Ask "Add them now with the Visual Studio Installer?") {
                & "$installer\setup.exe" modify --installPath "$vs" @add --passive --norestart
                Say "When the Visual Studio Installer has finished, run Setup again." Green
                exit 1
            }
            Say "Open the Visual Studio Installer, Modify, Individual components: tick those two, then run Setup again."
            exit 1
        }
        $compiler = "Visual Studio's clang++ ($vs)"
    }
}
if (-not $compiler) {
    Get-Tool "Visual Studio 2022 Build Tools with C++ Clang tools (about 6 GB)" "https://visualstudio.microsoft.com/visual-cpp-build-tools/" `
        @("--id", "Microsoft.VisualStudio.2022.BuildTools", "-e", "--override",
          "--passive --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --add Microsoft.VisualStudio.Component.VC.Llvm.Clang --add Microsoft.VisualStudio.Component.VC.Llvm.ClangToolset")
}
Say "  C++ compiler: $compiler"

# ---- 2. The disc image -------------------------------------------------------------------------------------------------
Step "Your disc image"
$reuse = $false
if (-not $Disc -and (Test-Path -LiteralPath "$data\disc\disc.txt") -and (Test-Path -LiteralPath "$data\disc\game.iso")) {
    $reuse = Ask "Use the disc read last time?"
}
if (-not $Disc -and -not $reuse) {
    Say "Choose your $game (USA) (Proto) (2001-04-30) disc image in the window that opens."
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = New-Object System.Windows.Forms.OpenFileDialog
    $dialog.Title = "Your $game (USA) (Proto) disc image"
    $dialog.Filter = "Disc images (*.cue;*.bin;*.iso)|*.cue;*.bin;*.iso|All files (*.*)|*.*"
    if (-not (Show-Window $dialog)) { Say "No disc image chosen: setup stopped." Yellow; exit 1 }
    $Disc = $dialog.FileName
}
if ($reuse) { Say "  $data\disc" } else {
    if (-not (Test-Path -LiteralPath $Disc -PathType Leaf)) { Say "Can't read the disc image: $Disc" Red; exit 1 }
    $Disc = (Resolve-Path -LiteralPath $Disc).ProviderPath
    Say "  $Disc"
}

# ---- 3. FFmpeg ---------------------------------------------------------------------------------------------------------
Step "FFmpeg (for the game's movies)"
function Find-FFmpegIn([string]$dir) {
    if (-not $dir -or -not (Test-Path -LiteralPath $dir -PathType Container)) { return $null }
    foreach ($d in @($dir) + @(Get-ChildItem -LiteralPath $dir -Directory | ForEach-Object { $_.FullName })) {
        if ((Test-Path -LiteralPath "$d\include\libavcodec\avcodec.h") -and (Test-Path -LiteralPath "$d\lib") -and
            (Test-Path -LiteralPath "$d\bin")) { return $d }
    }
    return $null
}
$last = $null
if (Test-Path -LiteralPath "$data\prepare.json") {
    try { $last = (Get-Content -LiteralPath "$data\prepare.json" -Raw -Encoding UTF8 | ConvertFrom-Json).ffmpeg } catch { }
}
$found = $null
if ($FFmpeg) {
    $found = Find-FFmpegIn $FFmpeg
    if (-not $found) { Say "That isn't an FFmpeg development folder (it needs include\, lib\ and bin\): $FFmpeg" Red; exit 1 }
}
foreach ($candidate in @($env:KFF_FFMPEG_ROOT, $last, (Join-Path $root "ffmpeg"))) {
    if (-not $found) { $found = Find-FFmpegIn $candidate }
}
if (-not $found) {
    Say "The build needs FFmpeg's development files (an LGPL shared build): about 90 MB, from"
    Say "  $ffmpegUrl"
    if (Ask "Download it into this folder's ffmpeg\ now?") {
        $target = Join-Path $root "ffmpeg"
        $zip = Join-Path $root "ffmpeg-download.zip"
        $unpack = Join-Path $root "ffmpeg-download"
        Say "Downloading..."
        try {
            # curl.exe comes with Windows 10 1803+: it shows progress and retries; else Invoke-WebRequest.
            if (Have "curl.exe") {
                & curl.exe -L --fail --retry 3 -o $zip $ffmpegUrl
                if ($LASTEXITCODE -ne 0) { throw "curl exited $LASTEXITCODE" }
            } else {
                [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
                Invoke-WebRequest -Uri $ffmpegUrl -OutFile $zip -UseBasicParsing
            }
        } catch {
            if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
            Say "The download failed ($_). Check the internet connection and run Setup again." Red
            exit 1
        }
        if (Test-Path -LiteralPath $unpack) { Remove-Item -LiteralPath $unpack -Recurse -Force }
        Expand-Archive -LiteralPath $zip -DestinationPath $unpack
        $inner = Find-FFmpegIn $unpack
        if (-not $inner) { Say "The download doesn't hold an FFmpeg build; setup stopped." Red; exit 1 }
        if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Recurse -Force }
        Move-Item -LiteralPath $inner -Destination $target
        Remove-Item -LiteralPath $zip -Force
        if (Test-Path -LiteralPath $unpack) { Remove-Item -LiteralPath $unpack -Recurse -Force }
        $found = $target
    } else {
        Say "Choose the folder of an FFmpeg shared build (with include, lib and bin) in the window that opens."
        Add-Type -AssemblyName System.Windows.Forms
        $folder = New-Object System.Windows.Forms.FolderBrowserDialog
        $folder.Description = "FFmpeg development folder (include, lib, bin)"
        if (-not (Show-Window $folder)) { Say "No FFmpeg folder chosen: setup stopped." Yellow; exit 1 }
        $found = Find-FFmpegIn $folder.SelectedPath
        if (-not $found) { Say "That isn't an FFmpeg development folder (it needs include\, lib\ and bin\)." Red; exit 1 }
    }
}
$found = (Resolve-Path -LiteralPath $found).ProviderPath.TrimEnd('\')
Say "  $found"

# ---- 4. Build ----------------------------------------------------------------------------------------------------------
Step "Building the game (the first time takes a while; later builds only redo what changed)"
if ($Jobs -gt 0) { $env:KFF_JOBS = "$Jobs" }
$buildArgs = @("-I", (Join-Path $root "scripts\prepare.py"), "--ffmpeg=$found", "--data=$data")
if (-not $reuse) { $buildArgs += "--game=$Disc" }
$shown = -1
& $python @buildArgs | ForEach-Object {
    # prepare.py talks to RecompLauncher ("progress 0.42 text", "wrong-input game reason"): shown as a percentage here.
    if ($_ -match '^progress ([0-9.]+) (.*)$') {
        $percent = [int]([double]::Parse($Matches[1], [Globalization.CultureInfo]::InvariantCulture) * 100)
        if ($percent -ne $shown) { $shown = $percent; Say ("  {0,3}%  {1}" -f $percent, $Matches[2]) }
    } elseif ($_ -notmatch '^wrong-input ') { Say "  $_" Yellow }
}
$status = $LASTEXITCODE
$exe = Join-Path $data "build\kff-recomp.exe"
if ($status -ne 0 -or -not (Test-Path -LiteralPath $exe)) {
    Say ""
    Say "Setup stopped (code $status). The lines above say why; fix that and run Setup again." Red
    exit 1
}
Say "Built: $exe" Green

# ---- 5. Shortcuts ------------------------------------------------------------------------------------------------------
# They name the memory cards' folder: without one the game's cards are only kept while it runs. It is beside the
# settings, so a newer release's folder finds the same saves.
Step "Shortcuts"
$user = if ($env:PS2X_USER_DIR) { $env:PS2X_USER_DIR } else { Join-Path $env:APPDATA "KungFuFighting_Recomp" }
$places = @($root)
$make = if ($Shortcuts) { $Shortcuts -eq "yes" } else { Ask "Add $game to the Start menu and the desktop?" }
if ($make) {
    $places += if ($ShortcutDir) { @($ShortcutDir) } else { @([Environment]::GetFolderPath("Programs"), [Environment]::GetFolderPath("Desktop")) }
}
foreach ($place in $places) {
    $place = (New-Item -ItemType Directory -Force -Path $place).FullName # (Shell.Application wants backslashes)
    # Shell.Application, not WScript.Shell: that one fails on letters outside the PC's own code page. It fills in an
    # existing (here empty) .lnk file.
    $lnk = Join-Path $place "$game.lnk"
    [IO.File]::WriteAllBytes($lnk, [byte[]]@())
    $link = (New-Object -ComObject Shell.Application).NameSpace([string]$place).ParseName("$game.lnk").GetLink
    $link.Path = $exe
    $link.Arguments = "--card-dir ""$user\memcards"""
    $link.WorkingDirectory = $root
    $link.SetIconLocation($exe, 0)
    $link.Description = "$game (native PC port)"
    $link.Save($lnk)
    Say "  $lnk"
}

Say ""
Say "Done. Start the game with the ""$game"" shortcut." Green
Say "Settings and memory cards are kept in $user."
exit 0
