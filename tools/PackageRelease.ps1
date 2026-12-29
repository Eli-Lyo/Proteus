# Run after the Release build and windeployqt in an x64 VS 2022 developer shell.
[CmdletBinding()]
param([string] $RedistDirectory = $env:VCToolsRedistDir, [string] $BuildDirectory)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
Add-Type -AssemblyName System.IO.Compression

$root = Split-Path -Parent $PSScriptRoot
$build = if ($BuildDirectory) { (Resolve-Path -LiteralPath $BuildDirectory).Path } else { Join-Path $root 'build\msvc-x64' }
$release = Join-Path $build 'Release'
$cache = Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt')
if ($cache -match '^PROTEUS_LIBRAW_SOURCE:[^=]+=.+') { throw 'Local LibRaw builds require their own distribution and source review.' }
$version = ($cache | Where-Object { $_ -like 'PROTEUS_VERSION:INTERNAL=*' }) -replace '^.*?=', ''
$qtCmake = ($cache | Where-Object { $_ -like 'Qt6_DIR:*=*' }) -replace '^.*?=', ''
$qt = (Resolve-Path -LiteralPath (Join-Path $qtCmake '..\..\..')).Path
$app = Get-Item -LiteralPath (Join-Path $release 'Proteus.exe')
if (!$version -or $app.VersionInfo.ProductVersion -ne $version -or
    $app.VersionInfo.ProductName -ne 'Proteus' -or $app.VersionInfo.OriginalFilename -ne $app.Name) {
    throw 'Rebuild the application before packaging.'
}
if (!$app.VersionInfo.LegalCopyright -or !$app.VersionInfo.Comments) {
    throw 'Rebuild Proteus with the creator credit in its version resource before packaging.'
}
if (!$RedistDirectory) { throw 'Supply the x64 MSVC redist directory or enter the VS developer shell.' }
$crt = Join-Path $RedistDirectory 'x64\Microsoft.VC143.CRT'
$runtime = [Collections.Generic.List[string]]::new()
$runtime.Add(('file','sha256','origin','file_version','evidence' -join [char]9))
function Confirm-RuntimeCopy($name, $source, $origin, $proof) {
    $item = Get-Item -LiteralPath (Join-Path $release $name)
    $hash = (Get-FileHash -LiteralPath $item.FullName).Hash
    if ((Get-FileHash -LiteralPath $source).Hash -ne $hash) {
        throw "Runtime copy mismatch for $name"
    }
    $runtime.Add(($name, $hash.ToLowerInvariant(), $origin, $item.VersionInfo.FileVersion, $proof -join [char]9))
}
foreach ($name in 'msvcp140.dll','msvcp140_1.dll','msvcp140_2.dll','vcruntime140.dll','vcruntime140_1.dll') {
    $source = Join-Path $crt $name
    $signature = Get-AuthenticodeSignature -LiteralPath $source
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch '(^|, )O=Microsoft Corporation(,|$)') {
        throw "Check the VC143 release runtime signer and trust chain for $name"
    }
    Copy-Item -LiteralPath $source -Destination $release -Force
    Confirm-RuntimeCopy $name $source 'Microsoft.VC143.CRT' 'identical, valid Microsoft signature'
}

$notices = Join-Path $release 'notices\qt'
New-Item -ItemType Directory -Path $notices -Force | Out-Null
foreach ($name in 'LGPLv3','GPLv3') {
    Copy-Item -LiteralPath (Join-Path $release "tools\ffmpeg\notices\FFmpeg-COPYING.$name.txt") -Destination (Join-Path $notices "$name.txt") -Force
}
$files = @(Get-Content -LiteralPath (Join-Path $PSScriptRoot 'PortableFiles.txt'))
foreach ($name in $files -cmatch '^(Qt6|[^/]+/q).+\.dll$') {
    $directory = if ($name.StartsWith('Qt6')) { 'bin' } else { 'plugins' }
    Confirm-RuntimeCopy $name "$qt/$directory/$name" "Qt/$directory" 'identical to installed SDK'
}
if ($runtime.Count -ne 22) { throw 'Review the Qt and MSVC runtime inventory.' }
foreach ($module in 'qtbase','qtimageformats','qtsvg','qttranslations') {
    $manifest = Get-ChildItem -LiteralPath (Join-Path $qt 'sbom') -Filter "$module-*.cdx.json" -File
    if (@($manifest).Count -ne 1) { throw "Expected one module manifest for $module." }
    Copy-Item -LiteralPath $manifest.FullName -Destination $notices -Force
    $files += "notices/qt/$($manifest.Name)"
}
Copy-Item -LiteralPath (Join-Path $root 'resources\RuntimeNotices.txt') -Destination (Join-Path $release 'notices') -Force
Copy-Item -LiteralPath (Join-Path $root 'resources\QuickStart-zh_CN.txt') -Destination $release -Force

# Use an explicit inventory. Stale executables, local expansions and extra DLLs stay out.
$manual = 'Proteus 使用手册.txt'
$documents = @{'LICENSE' = 'LICENSE'; 'AUTHORS.md' = 'AUTHORS.md'
    'THIRD_PARTY_NOTICES.md' = 'THIRD_PARTY_NOTICES.md'
    'docs/REDISTRIBUTION.md' = 'docs/REDISTRIBUTION.md'; $manual = "docs/$manual"}
foreach ($doc in 'docs/UPSTREAM.tsv','docs/RC1-DEPENDENCIES.md','docs/COMPATIBILITY.md',
    'SOURCE-ACCESS.txt','docs/RC7-REVIEW.zh-CN.md',
    'third_party/redistribution/MediaBuild.txt','third_party/redistribution/MediaPatches.tsv',
    'third_party/redistribution/MediaRuntime.tsv',
    'docs/LICENSING.zh-CN.md','docs/BUILD.md','docs/COMPONENTS.tsv','third_party/ffmpeg/libiconv-COPYING.LIB.txt',
    'third_party/ffmpeg/FFmpeg-COPYING.LGPLv3.txt','third_party/ffmpeg/FFmpeg-COPYING.LGPLv2.1.txt',
    'third_party/ffmpeg/lame-COPYING.txt','third_party/ffmpeg/FFmpeg-LICENSE.md',
    'third_party/ffmpeg/GCC-COPYING.RUNTIME.txt','third_party/pro-raw/LibRaw-COPYRIGHT.txt',
    'third_party/pro-raw/LibRaw-LICENSE.LGPL.txt',
    'third_party/redistribution/Qt-Attributions.txt','third_party/ffmpeg/libvpx-PATENTS.txt','third_party/ffmpeg/dav1d-PATENTS.txt',
    'third_party/redistribution/MSYS2-Receipts.tsv') {
    $documents[$doc] = $doc
}
$payload = [ordered]@{}
foreach ($rel in @($files) + @($documents.Keys | Sort-Object)) {
    if (!$rel -or $rel -match '(^/|[:\\]|(^|/)\.\.(/|$))' -or $payload.Contains($rel)) {
        throw "Invalid portable path $rel"
    }
    $path = if ($documents.ContainsKey($rel)) { Join-Path $root $documents[$rel] } else { Join-Path $release $rel }
    $file = Get-Item -LiteralPath $path
    if ($file.PSIsContainer -or !$file.Length -or $file.Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "Invalid portable file $path"
    }
    $payload.Add($rel, $file.FullName)
}
# The PDFium bundle renames the IJG notice. Preserve that file and resolve
# the relative link in its original libjpeg_turbo.md using the identical bytes.
$payload.Add('tools/pdf/licenses/README.ijg', $payload['tools/pdf/licenses/libjpeg_turbo.ijg'])
foreach ($rel in $manual,'QuickStart-zh_CN.txt') {
    if (!(Select-String -LiteralPath $payload[$rel] -Pattern $version -SimpleMatch -Quiet -Encoding UTF8)) {
        throw "Update $rel for $version before packaging."
    }
}
$packages = Join-Path $build 'packages'
New-Item -ItemType Directory -Path $packages -Force | Out-Null
[IO.File]::WriteAllLines("$packages\runtime-files.tsv", $runtime, [Text.UTF8Encoding]::new($false))
$name = "Proteus-v$version-win-x64.zip"
$archive = Join-Path $packages $name
$temp = Join-Path $packages "$name.$([guid]::NewGuid()).partial"
try {
    $zip = [IO.Compression.ZipFile]::Open($temp, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($rel in $payload.Keys) {
            [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $payload[$rel], $rel,
                [IO.Compression.CompressionLevel]::Optimal) | Out-Null
        }
    } finally { $zip.Dispose() }
    Move-Item -LiteralPath $temp -Destination $archive -Force
} finally {
    if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp }
}
Get-FileHash -LiteralPath $archive -Algorithm SHA256
