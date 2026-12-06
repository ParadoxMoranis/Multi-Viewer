[CmdletBinding()]
param(
    [string]$MsysRoot = 'C:\msys64',
    [switch]$SkipMsysPackages
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if ($env:OS -ne 'Windows_NT') { throw 'Run this script in Windows PowerShell or pwsh on Windows x64.' }
if (-not [Environment]::Is64BitOperatingSystem) { throw 'Windows x64 is required.' }
$MsysRoot = (Resolve-Path -LiteralPath $MsysRoot).Path
$ucrt = Join-Path $MsysRoot 'ucrt64'
$bin = Join-Path $ucrt 'bin'
if (-not (Test-Path -LiteralPath "$MsysRoot\usr\bin\bash.exe")) {
    throw 'Install and update MSYS2 first: https://www.msys2.org/'
}

# CI may install these with msys2/setup-msys2; users can use this same list.
$packages = @(
    'gcc', 'binutils', 'cmake', 'ninja', 'pkgconf', 'python',
    'qt6-base', 'qt6-pdf', 'qt6-svg', 'mpv', 'libzip', 'poppler', 'ffmpeg',
    'texlive-core', 'texlive-lang-chinese', 'texlive-lang-cjk',
    'texlive-latex-extra', 'texlive-latex-recommended', 'texlive-fonts-recommended'
) | ForEach-Object { "mingw-w64-ucrt-x86_64-$_" }
if (-not $SkipMsysPackages) {
    $previousSystem = $env:MSYSTEM
    try {
        $env:MSYSTEM = 'UCRT64'
        & "$MsysRoot\usr\bin\bash.exe" -lc ("pacman -S --needed --noconfirm " + ($packages -join ' '))
        if ($LASTEXITCODE -ne 0) { throw "MSYS2 package installation failed ($LASTEXITCODE)." }
    } finally { $env:MSYSTEM = $previousSystem }
}
if (-not (Test-Path -LiteralPath "$bin\fc-cache.exe")) { throw 'MSYS2 UCRT64 packages are missing.' }

[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$ProgressPreference = 'SilentlyContinue'
$tools = Join-Path $env:LOCALAPPDATA 'NativeStudyWorkbench\tools'
$pandocVersion = '3.14'
$pandocRoot = Join-Path $tools "pandoc\$pandocVersion"
$pandocBin = Join-Path $pandocRoot "pandoc-$pandocVersion"
$temporary = Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $temporary, $pandocRoot | Out-Null
try {
    # Official native binary, version and release asset digest pinned together.
    $archive = Join-Path $temporary 'pandoc.zip'
    Invoke-WebRequest -UseBasicParsing -Uri "https://github.com/jgm/pandoc/releases/download/$pandocVersion/pandoc-$pandocVersion-windows-x86_64.zip" -OutFile $archive
    $expected = '0144b96e8c7b023fd382ec5ef5bdc475e873f1019d6fa72502492df2c9a94a3b'
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $archive).Hash.ToLowerInvariant() -ne $expected) {
        throw 'Official Pandoc ZIP SHA-256 mismatch.'
    }
    Expand-Archive -LiteralPath $archive -DestinationPath $pandocRoot -Force
    if (-not (Test-Path -LiteralPath "$pandocBin\pandoc.exe")) { throw 'Unexpected Pandoc ZIP layout.' }

    # Static faces provide the exact family names requested by Qt and XeLaTeX.
    # Immutable upstream revisions, not changing main-branch font URLs.
    $cjkRevision = 'f8d157532fbfaeda587e826d4cd5b21a49186f7c'
    $latinRevision = 'ffebf8c1ee449e544955a7e813c54f9b73848eac'
    $fontSources = @(
        "noto-cjk/$cjkRevision/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Regular.otf",
        "noto-cjk/$cjkRevision/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Bold.otf",
        "noto-cjk/$cjkRevision/Serif/OTF/SimplifiedChinese/NotoSerifCJKsc-Regular.otf",
        "noto-cjk/$cjkRevision/Serif/OTF/SimplifiedChinese/NotoSerifCJKsc-Bold.otf",
        "noto-cjk/$cjkRevision/Sans/Mono/NotoSansMonoCJKsc-Regular.otf",
        "noto-fonts/$latinRevision/hinted/ttf/NotoSerif/NotoSerif-Regular.ttf",
        "noto-fonts/$latinRevision/hinted/ttf/NotoSerif/NotoSerif-Bold.ttf",
        "noto-fonts/$latinRevision/hinted/ttf/NotoSerif/NotoSerif-Italic.ttf",
        "noto-fonts/$latinRevision/hinted/ttf/NotoSerif/NotoSerif-BoldItalic.ttf",
        "noto-fonts/$latinRevision/hinted/ttf/NotoSansMono/NotoSansMono-Regular.ttf",
        "noto-fonts/$latinRevision/hinted/ttf/NotoSansMono/NotoSansMono-Bold.ttf"
    )
    $userFonts = Join-Path $env:LOCALAPPDATA 'Microsoft\Windows\Fonts'
    # Fontconfig used by MSYS2 XeTeX does not necessarily scan per-user Windows fonts.
    $texFonts = Join-Path $ucrt 'share\fonts\native-study-workbench'
    New-Item -ItemType Directory -Force -Path $userFonts, $texFonts | Out-Null
    $registry = 'HKCU:\Software\Microsoft\Windows NT\CurrentVersion\Fonts'
    New-Item -Path $registry -Force | Out-Null
    if (-not ('WorkbenchFonts' -as [type])) {
        Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class WorkbenchFonts {
    [DllImport("gdi32.dll", CharSet = CharSet.Unicode)]
    public static extern int AddFontResourceEx(string filename, uint flags, IntPtr reserved);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr SendMessageTimeout(IntPtr window, uint message, UIntPtr wparam,
        IntPtr lparam, uint flags, uint timeout, out UIntPtr result);
}
'@
    }
    foreach ($source in $fontSources) {
        $filename = ($source -split '/')[-1]
        $download = Join-Path $temporary $filename
        Invoke-WebRequest -UseBasicParsing -Uri "https://raw.githubusercontent.com/notofonts/$source" -OutFile $download
        $installed = Join-Path $userFonts $filename
        Copy-Item -LiteralPath $download -Destination $installed -Force
        Copy-Item -LiteralPath $download -Destination (Join-Path $texFonts $filename) -Force
        New-ItemProperty -Path $registry -Name $filename -Value $installed -PropertyType String -Force | Out-Null
        if ([WorkbenchFonts]::AddFontResourceEx($installed, 0, [IntPtr]::Zero) -eq 0) {
            throw "Windows failed to register font $filename."
        }
    }
    [UIntPtr]$result = [UIntPtr]::Zero
    [WorkbenchFonts]::SendMessageTimeout([IntPtr]0xffff, 0x001d, [UIntPtr]::Zero,
        [IntPtr]::Zero, 2, 5000, [ref]$result) | Out-Null
    & "$bin\fc-cache.exe" -f $texFonts
    if ($LASTEXITCODE -ne 0) { throw "Fontconfig cache failed ($LASTEXITCODE)." }
    $fontManifest = Join-Path $tools 'fonts-sha256.txt'
    Get-ChildItem -LiteralPath $texFonts -File | Sort-Object Name | ForEach-Object {
        '{0}  {1}' -f (Get-FileHash -Algorithm SHA256 -LiteralPath $_.FullName).Hash.ToLowerInvariant(), $_.Name
    } | Set-Content -LiteralPath $fontManifest -Encoding ascii
} finally {
    Remove-Item -LiteralPath $temporary -Recurse -Force
}

# Current process, persistent user sessions, and later GitHub Actions steps.
$env:PATH = "$pandocBin;$bin;$env:PATH"
$userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
$entries = @($userPath -split ';' | Where-Object { $_ -and $_ -ne $pandocBin -and $_ -ne $bin })
[Environment]::SetEnvironmentVariable('Path', (@($pandocBin, $bin) + $entries -join ';'), 'User')
if ($env:GITHUB_PATH) {
    $pandocBin, $bin | Out-File -LiteralPath $env:GITHUB_PATH -Append -Encoding utf8
}
Write-Host "Installed Pandoc $pandocVersion and Noto fonts; UCRT64 runtime: $bin"
Write-Host 'Open a new terminal before building/running outside this process.'
