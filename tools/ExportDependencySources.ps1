# SPDX-License-Identifier: GPL-3.0-only
# Read verified upstream source archives only. No downloads or dependency execution.
[CmdletBinding()]
param(
    [string]$Output,
    [string]$CodecCache,
    [string]$ToolCache,
    [switch]$CoreOnly,
    [switch]$IncludeUpstream
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (!$CodecCache) { $CodecCache = Join-Path $root 'build\codec-cache' }
if (!$ToolCache) { $ToolCache = Join-Path $root 'build\tool-cache' }
$files = [ordered]@{}
$index = [Collections.Generic.List[string]]::new()
$index.Add(('file', 'sha256', 'recipe', 'upstream' -join [char]9))

function Add-SourceArchive($name, $digest, $recipe, $url) {
    if ($name -notmatch '^(codec|tool)-cache/[a-z0-9._/-]+\.(tar\.gz|tar\.xz|src\.tar\.zst|zip)$' -or
        $name.Contains('..') -or $digest -notmatch '^[a-f0-9]{64}$') {
        throw "Invalid source pin in $recipe"
    }
    $cache = if ($name.StartsWith('codec-cache/')) { $CodecCache } else { $ToolCache }
    $path = Join-Path $cache ($name -split '/', 2)[1]
    $actual = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $digest) { throw "Source hash mismatch for $name ($recipe)" }
    $files[$name] = @{ Path = $path; Digest = $actual }
    $index.Add(($name, $actual, $recipe, $url -join [char]9))
}

# A changed recipe layout must fail visibly instead of silently skipping a source.
function Read-CachedSources($recipe, $prefix, $pattern, $expected) {
    $text = Get-Content -LiteralPath (Join-Path $root $recipe) -Raw
    $pins = [regex]::Matches($text, $pattern)
    if ($pins.Count -ne $expected) { throw "Review the source pins in $recipe" }
    foreach ($pin in $pins) {
        $name = $pin.Groups[1].Value
        $url = $pin.Groups[2].Value
        $digest = $pin.Groups[3].Value
        if ($name -like 'ffmpeg-*.tar.xz') { $url += "/$name" }
        elseif ($name -notlike 'miniz-*.zip') { $name += '.tar.gz' }
        Add-SourceArchive "$prefix/$name" $digest $recipe $url
    }
}

$source = '(?m)^[ \t]*(?:fetch|source|engineer_config_reader)\(([\w.-]+)\s+"(https://[^"]+)"\s+([a-f0-9]{64})\b'
Read-CachedSources 'cmake/BuildImageCodecs.cmake' 'codec-cache' $source 6
Read-CachedSources 'cmake/DataFormats.cmake' 'tool-cache/data' $source 2
Read-CachedSources 'tools/archive/Build.cmake' 'tool-cache/archive' $source 3
$miniz = 'verified_archive\("(miniz-[\d.]+\.zip)"\s+"(https://[^"]+)"\s+"([a-f0-9]{64})"'
Read-CachedSources 'cmake/PrepareEngines.cmake' 'tool-cache' $miniz 1
$media = 'fetch\("(ffmpeg-[\d.]+\.tar\.xz)"\s+"(https://[^"]+)"\s+"([a-f0-9]{64})"'
Read-CachedSources 'cmake/BuildFFmpeg.cmake' 'tool-cache/ffmpeg' $media 1
if (!$CoreOnly) {
    Read-CachedSources 'tools/pro_video/Build.cmake' 'tool-cache/ffmpeg' $media 1
    Read-CachedSources 'cmake/BuildProRaw.cmake' 'tool-cache/pro-imaging' $source 3
    Read-CachedSources 'cmake/Studio.cmake' 'tool-cache/pro-imaging' $source 4
    $recipe = 'tools/fonts/Prepare.cmake'
    $fonts = Get-Content -LiteralPath (Join-Path $root $recipe) -Raw
    $revision = [regex]::Match($fonts, 'set\(revision "([a-f0-9]{40})"').Groups[1].Value
    $digest = [regex]::Match($fonts, 'set\(digest "([a-f0-9]{64})"').Groups[1].Value
    if (!$revision) { throw "Review the WOFF2 source pin in $recipe" }
    $url = "https://codeload.github.com/google/woff2/tar.gz/$revision"
    Add-SourceArchive "codec-cache/woff2-$revision.tar.gz" $digest $recipe $url
}
function Add-UpstreamSources {
    if ($CoreOnly -and $IncludeUpstream) { throw 'The upstream set covers the core and Studio.' }
    $pins = @(Import-Csv -LiteralPath "$root\docs\UPSTREAM.tsv" -Delimiter ([char]9))
    if ($pins.Count -ne 19) { throw 'Review the upstream source manifest.' }
    foreach ($row in $pins) {
        $file = $row.filename
        $direct = $file -eq 'libiconv-1.17.tar.gz' -or $file -like 'mingw-builds-*'
        if (!$IncludeUpstream -and !$direct) { continue }
        $tagged = $file -ceq 'mingw-w64-13.0.0.tar.gz' -and
            $row.url -ceq 'https://codeload.github.com/mingw-w64/mingw-w64/tar.gz/refs/tags/v13.0.0'
        if ($file -cmatch '^mingw-(builds|crt)-([a-f0-9]{40})\.tar\.gz$') {
            $repo = if ($Matches[1] -eq 'builds') { 'niXman/mingw-builds' } else { 'mingw-w64/mingw-w64' }
            $tagged = $row.url -ceq "https://codeload.github.com/$repo/tar.gz/$($Matches[2])"
            if (!$tagged) { throw "Unexpected snapshot location for $file" }
        }
        if ($file -notmatch '^[a-z0-9_.-]+\.tar\.(xz|zst|gz)$' -or
            (!$tagged -and !$row.url.EndsWith("/$file")) -or $row.url -notmatch '^https://') {
            throw "Invalid upstream source entry $file"
        }
        $key = "tool-cache/distribution/$file"
        if ($files.Contains($key)) { throw "Duplicate upstream source $key" }
        $origin = 'docs/UPSTREAM.tsv'
        if ($direct) {
            $origin = 'cmake/BuildMediaIconv.cmake'
            $script = Get-Content -LiteralPath "$root\$origin" -Raw
            $script = $script.Replace('${commit}', ($file -replace '^mingw-builds-([a-f0-9]{40})\.tar\.gz$', '$1'))
            $text = 'iconv_input("' + $file + '" "' + $row.url + '"'
            if (!$script.Contains($text) -or !$script.Contains($row.sha256)) { throw "Review $origin for $file" }
        }
        Add-SourceArchive $key $row.sha256 $origin $row.url
    }
}
Add-UpstreamSources
Write-Host "Verified $($files.Count) cache entries. Coverage is partial. See docs/REDISTRIBUTION.md."
if (!$Output) { return }

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$destination = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (![IO.Path]::GetExtension($destination).Equals('.zip', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Choose a new .zip output file.'
}
$staged = "$destination.$([guid]::NewGuid()).partial"
$utf8 = [Text.UTF8Encoding]::new($false)
$checks = [ordered]@{}
$epoch = [DateTimeOffset]::new(1980, 1, 1, 0, 0, 0, [TimeSpan]::Zero)
function Write-SourceEntry($name, [IO.Stream]$inputStream, $expected = '') {
    try {
        $hash = (Get-FileHash -InputStream $inputStream -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($expected -and $hash -ne $expected) { throw "Source changed during export: $name" }
        $inputStream.Position = 0
        $entry = $zip.CreateEntry($name, [IO.Compression.CompressionLevel]::NoCompression)
        $entry.LastWriteTime = $epoch
        $stream = $entry.Open()
        try { $inputStream.CopyTo($stream) } finally { $stream.Dispose() }
        $checks[$name] = $hash
    } finally { $inputStream.Dispose() }
}

try {
    $zip = [IO.Compression.ZipFile]::Open($staged, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($name in $files.Keys) {
            Write-SourceEntry $name ([IO.File]::OpenRead($files[$name].Path)) $files[$name].Digest
        }
        foreach ($name in 'LICENSE','AUTHORS.md','THIRD_PARTY_NOTICES.md','docs/REDISTRIBUTION.md','docs/UPSTREAM.tsv',
            'docs/RC1-DEPENDENCIES.md','docs/LICENSING.zh-CN.md','third_party/redistribution/Qt-Attributions.txt',
            'third_party/ffmpeg/dav1d-PATENTS.txt','third_party/redistribution/MSYS2-Receipts.tsv',
            'third_party/redistribution/MediaRuntime.tsv','third_party/redistribution/MediaPatches.tsv',
            'third_party/redistribution/MediaBuild.txt','third_party/ffmpeg/libvpx-PATENTS.txt',
            'docs/RC7-REVIEW.zh-CN.md','tools/CheckRuntimeSources.py','cmake/BuildMediaIconv.cmake') {
            Write-SourceEntry $name ([IO.File]::OpenRead((Join-Path $root $name)))
        }
        $table = ($index -join [char]10) + [char]10
        Write-SourceEntry 'SOURCES.tsv' ([IO.MemoryStream]::new($utf8.GetBytes($table)))
        $sums = (($checks.Keys | ForEach-Object { "$($checks[$_])  $_" }) -join [char]10) + [char]10
        Write-SourceEntry 'SHA256SUMS.txt' ([IO.MemoryStream]::new($utf8.GetBytes($sums)))
    } finally { $zip.Dispose() }
    # Move fails if the caller has already produced an asset at this path.
    [IO.File]::Move($staged, $destination)
    Get-FileHash -LiteralPath $destination -Algorithm SHA256
} finally {
    if ([IO.File]::Exists($staged)) { [IO.File]::Delete($staged) }
}
