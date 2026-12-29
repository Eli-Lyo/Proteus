# SPDX-License-Identifier: GPL-3.0-only
# Run only trusted release archives. The check executes code from the ZIP.
[CmdletBinding()]
param(
    [Parameter(Mandatory, Position = 0)][string] $Archive,
    [string] $ExpectedVersion = '0.1.0-rc.7',
    [ValidatePattern('^[0-9a-fA-F]{64}$')][string] $ExpectedSha256,
    [string] $Report
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

function Expand-PortableCore([string] $Path, [string] $Folder) {
    $inputFile = [IO.File]::OpenRead($Path)
    try {
        if ($inputFile.Length -gt 256MB) { throw 'Expected a portable core ZIP.' }
        $digest = (Get-FileHash -InputStream $inputFile -Algorithm SHA256).Hash
        if ($ExpectedSha256 -and $ExpectedSha256 -ne $digest) { throw 'ZIP hash mismatch.' }
        $inputFile.Position = 0
        $zip = [IO.Compression.ZipArchive]::new($inputFile, [IO.Compression.ZipArchiveMode]::Read)
        try {
            $total = 0L
            if ($zip.Entries.Count -gt 2048) { throw 'Unexpected core file count.' }
            foreach ($entry in $zip.Entries) {
                $name = $entry.FullName
                if ($name -match '[:\\]|(^|/)(\.{1,2}|)(/|$)|[. ](/|$)|(^|/)(con|prn|nul|aux|com\d|lpt\d)(\.|/|$)' -or
                    $name -match '^extensions/' -or [IO.Path]::IsPathRooted($name)) {
                    throw 'Unexpected ZIP entry.'
                }
                $file = [IO.Path]::GetFullPath([IO.Path]::Combine($Folder, $name))
                if (!$file.StartsWith($Folder + '\', [StringComparison]::OrdinalIgnoreCase)) {
                    throw 'ZIP path escaped the temporary directory.'
                }
                $total += $entry.Length
                if ($entry.Length -gt 128MB -or $total -gt 512MB) { throw 'Unexpected core payload size.' }
                [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file)) | Out-Null
                [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $file, $false)
            }
        } finally { $zip.Dispose() }
        return $digest
    } finally { $inputFile.Dispose() }
}

function Assert-X64Image([string] $Path) {
    $image = [IO.BinaryReader]::new([IO.File]::OpenRead($Path))
    try {
        if ($image.ReadUInt16() -ne 0x5A4D) { throw "Invalid executable $Path" }
        $image.BaseStream.Position = 0x3C
        $image.BaseStream.Position = $image.ReadUInt32()
        if ($image.ReadUInt32() -ne 0x4550 -or $image.ReadUInt16() -ne 0x8664) {
            throw "Expected an x64 executable or DLL at $Path"
        }
    } finally { $image.Dispose() }
}

function Invoke-PortableBinary([string] $File, [string[]] $Arguments = @(), [int] $ExpectedExit = 0) {
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = [IO.Path]::Combine($package, $File)
    $start.WorkingDirectory = [IO.Path]::GetDirectoryName($start.FileName)
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.WindowStyle = [Diagnostics.ProcessWindowStyle]::Hidden
    $start.RedirectStandardError = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardInput = $true
    # Arguments here are fixed tokens or absolute file names without embedded quotes.
    $start.Arguments = ($Arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
    $child = $start.EnvironmentVariables
    $child.Clear()
    $child['SystemRoot'] = $env:SystemRoot
    $child['WINDIR'] = $env:SystemRoot
    $child['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
    if ($File -like 'tools/*' -and $File -notlike 'tools/ffmpeg/*') {
        # The controller gives PDF and archive workers access to the core DLLs.
        $child['PATH'] = "$package;" + $child['PATH']
    }
    foreach ($variable in 'TEMP','TMP','LOCALAPPDATA','APPDATA','USERPROFILE') { $child[$variable] = $work }
    $child['PROTEUS_PORTABLE_TEST'] = '1'
    $process = [Diagnostics.Process]::Start($start)
    try {
        $process.StandardInput.Close()
        $stderr = $process.StandardError.ReadToEndAsync()
        $stdout = $process.StandardOutput.ReadToEndAsync()
        if (!$process.WaitForExit(30000)) {
            $process.Kill()
            $process.WaitForExit()
            throw "$File timed out."
        }
        if ($process.ExitCode -ne $ExpectedExit) {
            throw "$File terminated with $($process.ExitCode). $($stderr.Result)"
        }
        return $stdout.Result.Trim()
    } finally { $process.Dispose() }
}

function New-PortablePdf([string] $Path) {
    $pdf = "%PDF-1.4`n"
    $xref = "xref`n0 4`n0000000000 65535 f `n"
    $number = 1
    foreach ($object in '/Type /Catalog /Pages 2 0 R', '/Type /Pages /Kids [3 0 R] /Count 1',
                         '/Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources << >>') {
        $xref += $pdf.Length.ToString('D10') + " 00000 n `n"
        $pdf += "$number 0 obj`n<< $object >>`nendobj`n"
        $number++
    }
    $pdf += "$xref`ntrailer`n<< /Size 4 /Root 1 0 R >>`nstartxref`n$($pdf.Length)`n%%EOF`n"
    [IO.File]::WriteAllText($Path, $pdf, [Text.Encoding]::ASCII)
}

function Test-PortableHelpers {
    $pdf = Join-Path $work '样本 A.pdf'
    New-PortablePdf $pdf
    if ((Invoke-PortableBinary 'tools/pdf/engineer_pdf.exe' @($pdf)) -ne '1') { throw 'PDF probe failed.' }
    $source = Join-Path $work '归档 A.zip'
    $target = Join-Path $work '归档 B.tar'
    $zip = [IO.Compression.ZipFile]::Open($source, [IO.Compression.ZipArchiveMode]::Create)
    try { [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $pdf, 'sample.pdf') | Out-Null }
    finally { $zip.Dispose() }
    $tool = 'tools/archive/engineer_archive.exe'
    Invoke-PortableBinary $tool @('--convert', $source, 'zip', 'tar', $target) | Out-Null
    $probe = Invoke-PortableBinary $tool @('--probe', $target, 'tar') | ConvertFrom-Json
    if ($probe.entries -ne 1) { throw 'Archive round trip failed.' }
    $media = Join-Path $work '短片 1.webm'
    # Synthetic test frames and silence exercise the shipped video and audio encoders.
    Invoke-PortableBinary 'tools/ffmpeg/ffmpeg.exe' @(
        '-nostdin','-v','error','-f','lavfi','-i','testsrc2=size=64x64:rate=10:duration=0.3',
        '-f','lavfi','-i','anullsrc=sample_rate=44100:channel_layout=mono',
        '-t','0.3','-c:v','libvpx-vp9','-c:a','libopus',$media
    ) | Out-Null
    $probe = Invoke-PortableBinary 'tools/ffmpeg/ffprobe.exe' @(
        '-v','error','-show_entries','stream=codec_name','-of','json',$media
    ) | ConvertFrom-Json
    if ('vp9' -notin $probe.streams.codec_name -or 'opus' -notin $probe.streams.codec_name) {
        throw 'Expected VP9 and Opus streams.'
    }
    # Invalid arguments must fail before COM activation, even on a PC without a suite.
    $guard = Invoke-PortableBinary 'tools/office/engineer_office.exe' @() 2
    if ($guard -notmatch 'arguments') { throw 'Unexpected Office helper response.' }
}

if (![Environment]::Is64BitProcess -or $env:PROCESSOR_ARCHITECTURE -ne 'AMD64') {
    throw 'Use the x64 edition of Windows PowerShell 5.1 or PowerShell 7 on Windows x64.'
}
$os = Get-ItemProperty -LiteralPath 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
if ([int]$os.CurrentBuildNumber -lt 17763) { throw 'The Qt 6.12 baseline is Windows 10 build 17763.' }
$archiveFile = (Get-Item -LiteralPath $Archive).FullName
foreach ($dll in 'icuuc.dll','d3d11.dll','d3d12.dll') {
    if (![IO.File]::Exists([IO.Path]::Combine([Environment]::SystemDirectory, $dll))) {
        throw "Missing Windows component required by Qt: $dll"
    }
}
if ($Report) {
    $reportPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Report)
    if ([IO.Path]::GetExtension($reportPath) -ne '.json' -or (Test-Path -LiteralPath $reportPath)) {
        throw 'Select a new .json report path.'
    }
}
$base = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$leaf = 'Proteus 验收 ' + [guid]::NewGuid().ToString('N')
$work = Join-Path $base $leaf
$package = Join-Path $work '便携版 x64'
New-Item -ItemType Directory -Path $work -ErrorAction Stop | Out-Null
try {
    $digest = Expand-PortableCore $archiveFile $package
    $app = [Diagnostics.FileVersionInfo]::GetVersionInfo((Join-Path $package 'Proteus.exe'))
    if ($app.ProductName -ne 'Proteus' -or $app.ProductVersion -cne $ExpectedVersion -or
        $app.FileVersion -cne $ExpectedVersion -or $app.IsDebug -or $ExpectedVersion -match 'beta|alpha') {
        throw 'Expected a matching RC1 or later Release build with isolated self-test support.'
    }
    # Require local runtime files even when a globally installed CRT could mask a packaging error.
    $required = @(
        'Qt6Core.dll','Qt6Gui.dll','Qt6Widgets.dll','Qt6Svg.dll','platforms/qwindows.dll',
        'msvcp140.dll','msvcp140_1.dll','msvcp140_2.dll','vcruntime140.dll','vcruntime140_1.dll',
        'imageformats/qjpeg.dll','imageformats/qtiff.dll','imageformats/qwebp.dll',
        'imageformats/qgif.dll','imageformats/qico.dll','iconengines/qsvgicon.dll',
        'brotlicommon.dll','brotlidec.dll','heif.dll','jxl_dec.dll',
        'tools/pdf/pdfium.dll','tools/archive/archive.dll'
    )
    foreach ($rel in $required) {
        if (![IO.File]::Exists([IO.Path]::Combine($package, $rel))) { throw "Missing $rel" }
    }
    $images = @(Get-ChildItem -LiteralPath $package -Recurse -File |
        Where-Object { $_.Extension -in '.dll','.exe' })
    foreach ($image in $images) { Assert-X64Image $image.FullName }
    Test-PortableHelpers
    Invoke-PortableBinary 'Proteus.exe' | Out-Null
    $result = [ordered]@{
        Result = 'pass'
        TimeUtc = [DateTime]::UtcNow.ToString('o')
        WindowsBuild = "$($os.CurrentBuildNumber).$($os.UBR)"
        WindowsEdition = $os.EditionID
        PowerShell = $PSVersionTable.PSVersion.ToString()
        Proteus = $app.ProductVersion
        Qt = [Diagnostics.FileVersionInfo]::GetVersionInfo((Join-Path $package 'Qt6Core.dll')).FileVersion
        VC143 = [Diagnostics.FileVersionInfo]::GetVersionInfo((Join-Path $package 'msvcp140.dll')).FileVersion
        CoreSha256 = $digest
        ComparedToExpectedDigest = [bool]$ExpectedSha256
        X64Files = $images.Count
        Checks = @('isolated Qt launch','translation switch','image round trips','PDF probe',
                   'ZIP to TAR','VP9 and Opus','Built-in Office helper argument guard')
    }
    $json = $result | ConvertTo-Json
    if ($Report) {
        $out = [IO.File]::Open($reportPath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
        try {
            $bytes = [Text.Encoding]::UTF8.GetBytes($json)
            $out.Write($bytes, 0, $bytes.Length)
        } finally { $out.Dispose() }
    }
    Write-Output $json
} finally {
    $folder = Get-Item -LiteralPath $work -Force
    if ($folder.FullName -ne [IO.Path]::Combine($base, $leaf) -or
        ($folder.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        (Get-ChildItem -LiteralPath $folder.FullName -Recurse -Force -Attributes ReparsePoint)) {
        throw 'Unexpected test directory or link. Temporary files were retained.'
    }
    Remove-Item -LiteralPath $folder.FullName -Recurse -Force
}
