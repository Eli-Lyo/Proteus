# SPDX-License-Identifier: GPL-3.0-only
# Create a local review set. No tag, remote, upload or signing operation.
[CmdletBinding()]
param(
    [string] $Destination,
    [string] $BuildDirectory,
    [string] $CodecCache,
    [string] $ToolCache,
    [string] $Python = 'python',
    [switch] $IncludeUpstream = $true
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (!$IncludeUpstream) { throw 'RC7 review sets require the upstream sources. For a partial inventory use ExportDependencySources.ps1.' }
$root = Split-Path -Parent $PSScriptRoot
$build = if ($BuildDirectory) { (Resolve-Path -LiteralPath $BuildDirectory).Path } else { Join-Path $root 'build\msvc-x64' }
function Invoke-LocalGit {
    param([string[]] $Options)
    $result = & git -C $root @Options
    if ($LASTEXITCODE) { throw "Local Git failed ($LASTEXITCODE)" }
    return $result
}
$revision = Invoke-LocalGit @('rev-parse','--verify','HEAD')
if (Invoke-LocalGit @('status','--porcelain','--untracked-files=normal')) {
    throw 'Review and commit the source tree before exporting a release.'
}
$paths = Invoke-LocalGit @('-c','core.quotepath=false','ls-tree','-r','--name-only','HEAD')
foreach ($path in $paths) {
    if ($path -match '^(build[^/]*|logs|dist|out|tests/fixtures/private|\.vs|\.vscode)/' -or
        $path -match '(^|/)(\.env(\..*)?|PROJECT_HANDOFF\.md|CMakeUserPresets\.json)$|\.(local\.ps1|pfx|p12|key|pem|dmp|log|exe|dll|pdb|prex|zip|ini)$') {
        throw "Review unexpected tracked file $path"
    }
}
foreach ($path in 'LICENSE','AUTHORS.md','README.md','README.zh-CN.md','THIRD_PARTY_NOTICES.md',
    'docs/REDISTRIBUTION.md','docs/BUILD.md','cmake/StudioRelease.h','cmake/StudioLegacy101.h','cmake/StudioLegacy102.h','cmake/StudioLegacy103.h','cmake/StudioLegacy104.h','cmake/StudioLegacy105.h','cmake/MediaCodecs.cmake','cmake/StudioLegacy110.h',
    'docs/COMPATIBILITY.md','docs/RC1-DEPENDENCIES.md','tools/Build.ps1','tools/TestPortable.ps1',
    'docs/LICENSING.zh-CN.md','docs/COMPONENTS.tsv','tools/ReviewRelease.py','tools/LicenseGuide.py',
    'docs/RC7-REVIEW.zh-CN.md','cmake/OfficeWorkerDigest.cmake','tools/OfficeWorker.cpp','SOURCE-ACCESS.txt','tools/CheckRuntimeSources.py') {
    if ($path -cnotin $paths) { throw "Missing source file $path" }
}
$cache = Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt')
$source = ($cache | Where-Object { $_ -like 'CMAKE_HOME_DIRECTORY:INTERNAL=*' }) -replace '^.*?=', ''
if (!$source -or !(Test-Path -LiteralPath "$source/CMakeLists.txt")) { throw 'Missing build source tree.' }
if ($BuildDirectory) {
    # An external build is useful for neutral paths. Check its inputs against the release commit.
    $changed = Invoke-LocalGit @("--work-tree=$source",'diff','--name-only','HEAD','--',
        'CMakeLists.txt','CMakePresets.json','LICENSE','AUTHORS.md','THIRD_PARTY_NOTICES.md','docs/LICENSING.zh-CN.md',
        'cmake','src','tools','resources','tests','third_party','translations')
    if ($changed) { throw "External build inputs differ from HEAD: $changed" }
}
$version = ($cache | Where-Object { $_ -like 'PROTEUS_VERSION:INTERNAL=*' }) -replace '^.*?=', ''
if ($version -notmatch '^\d+\.\d+\.\d+(-[a-z]+\.\d+)?$') { throw 'Configure and build first.' }
$prefix = "Proteus-v$version"
if (!$Destination) { $Destination = Join-Path $root "dist\$prefix" }
if (Test-Path -LiteralPath $Destination) { throw 'Choose a new output directory.' }
if (!$ToolCache) { $ToolCache = Join-Path $root 'build\tool-cache' }
& $Python -c 'import sys; sys.exit(sys.version_info < (3, 11))'
if ($LASTEXITCODE) { throw 'Python 3.11 or later is required for the offline review.' }
& $Python -B -X utf8 "$PSScriptRoot\TestReleaseReview.py"
if ($LASTEXITCODE) { throw 'Release review regression checks failed.' }
$studio = Get-Item -LiteralPath "$build\extensions\studio\Proteus-Studio-1.2.0.prex"
if ((Get-Content "$build\generated\StudioPackage.h" -Raw).Replace([string][char]13,'') -cne
    (Get-Content "$root\cmake\StudioRelease.h" -Raw).Replace([string][char]13,'')) {
    throw 'Review the generated Studio receipt and rebuild the host from the matching committed receipt.'
}
& "$PSScriptRoot\PackageRelease.ps1" -BuildDirectory $build | Out-Host
$dest = (New-Item -ItemType Directory -Path $Destination -ErrorAction Stop).FullName
Copy-Item -LiteralPath "$build\packages\$prefix-win-x64.zip" -Destination $dest
Copy-Item -LiteralPath $studio.FullName -Destination $dest
Copy-Item -LiteralPath "$PSScriptRoot\TestPortable.ps1" -Destination $dest
Copy-Item -LiteralPath "$root\AUTHORS.md" -Destination $dest
Copy-Item -LiteralPath "$root\THIRD_PARTY_NOTICES.md" -Destination $dest
Copy-Item -LiteralPath "$root\LICENSE" -Destination $dest
Copy-Item -LiteralPath "$root\SOURCE-ACCESS.txt","$root\docs\RC7-REVIEW.zh-CN.md","$build\packages\runtime-files.tsv" -Destination $dest
$portable = Join-Path $dest "$prefix-win-x64.zip"
& "$PSScriptRoot\TestReleasePaths.ps1" -Directory $dest
& "$PSScriptRoot\TestPortable.ps1" -Archive $portable -ExpectedVersion $version
if ($LASTEXITCODE) { throw 'Portable validation failed.' }
# Run the actual installer against the staged Studio package.
$previousStudio = $env:ENGINEER_STUDIO_TEST_ZIP
try {
    $env:ENGINEER_STUDIO_TEST_ZIP = Join-Path $dest $studio.Name
    & ctest --test-dir $build -C Release -R '^document\.install$' --no-tests=error --output-on-failure
    if ($LASTEXITCODE) { throw 'Staged expansion installation test failed.' }
} finally {
    $env:ENGINEER_STUDIO_TEST_ZIP = $previousStudio
}
Copy-Item -LiteralPath "$root\docs\Proteus 使用手册.txt" -Destination "$dest\Proteus-Manual-zh_CN.txt"
Invoke-LocalGit @('archive','--format=zip',"--prefix=$prefix/","--output=$dest\$prefix-source.zip",$revision)
& "$PSScriptRoot\ExportDependencySources.ps1" -CodecCache $CodecCache -ToolCache $ToolCache -IncludeUpstream:$IncludeUpstream -Output "$dest\$prefix-cached-sources.zip"
$options = @('--build',$build,'--version',$version,'--cache',$ToolCache,
    '--dest',$dest)
if ($IncludeUpstream) { $options += '--upstream' }
& $Python -B -X utf8 "$PSScriptRoot\ReviewRelease.py" @options
if ($LASTEXITCODE) { throw 'Release inventory check failed.' }
& $Python -X utf8 "$PSScriptRoot\LicenseGuide.py" "$dest\Proteus-Licenses-zh_CN.html"
if ($LASTEXITCODE) { throw 'License reading copy failed.' }
$record = @(
    "$prefix for Windows x64"
    "Source commit $revision"
    'Proteus was originally created by Eli-Lyo (https://github.com/Eli-Lyo).'
    'Official releases, expansions and updates will always be free of charge.'
    'Commercial use is permitted under GPL-3.0-only. Third-party terms still apply.'
    'See AUTHORS.md for attribution and origin terms on marked source files.'
    'Windows x64 public pre-release. Unsigned. See the release notes for known limitations.'
    "Project code and build instructions: $prefix-source.zip"
    "Dependency archives and source URLs: $prefix-cached-sources.zip (SOURCES.tsv)"
    'Review docs/LICENSING.zh-CN.md and docs/REDISTRIBUTION.md in the source ZIP.'
    'Open Proteus-Licenses-zh_CN.html locally to read the guide and the license texts.'
    'Proteus.cdx.json covers major libraries and executable files in the core and Studio.'
    'media-links.tsv lists archive members observed in the FFmpeg linker maps.'
    'See SOURCE-ACCESS.txt and RC7-REVIEW.zh-CN.md for the source layout and pending items.'
    'runtime-files.tsv and runtime-patches.tsv record SDK comparisons and patch application results.'
    'Office conversion is built into the core and requires a compatible desktop application. No office suite is bundled.'
    'AVC, HEVC and AAC conversion is disabled. No separate external codec installation is supported.'
    "Additional runtime source archives included: $([bool]$IncludeUpstream)"
)
[IO.File]::WriteAllLines("$dest\RELEASE.txt", [string[]]$record, [Text.Encoding]::ASCII)
foreach ($folder in $dest) {
    $checks = foreach ($file in Get-ChildItem -LiteralPath $folder -File | Sort-Object Name) {
        $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        "$hash  $($file.Name)"
    }
    [IO.File]::WriteAllText("$folder\SHA256SUMS.txt", [string]::Join([char]10,[string[]]$checks)+[char]10, [Text.Encoding]::ASCII)
}
Write-Host "Local review files in $dest"
