# SPDX-License-Identifier: GPL-3.0-only
# Scan actual portable and expansion payloads for local path markers.
[CmdletBinding()]
param([Parameter(Mandatory)][string] $Directory)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archives = @(Get-ChildItem -LiteralPath $Directory -File | Where-Object {
    $_.Name -like 'Proteus-*-win-x64.zip' -or $_.Name -like 'Proteus-*.prex'
})
if (!$archives.Count) { throw 'No Proteus packages found.' }
$patterns = @('[a-z]:[\\/]+users[\\/]+(?!qt[\\/]+work[\\/])[^\\/\x00\s]{1,80}[\\/]',
              '[a-z]:[\\/]+(?:engineer_sample_v0\.1|documents[\\/]+codex|proteus-beta|work[\\/]+qt)[\\/]')
foreach ($name in 'USERPROFILE','LOCALAPPDATA','APPDATA') {
    $p = [Environment]::GetEnvironmentVariable($name)
    if ($p -and $p.Length -gt 5) {
        $patterns += [regex]::Escape($p)
        $patterns += [regex]::Escape($p.Replace('\','/'))
    }
}
$pattern = [regex]::new(($patterns -join '|'),[Text.RegularExpressions.RegexOptions]'IgnoreCase,CultureInvariant')
$hits = [Collections.Generic.List[string]]::new()
foreach ($file in $archives) {
    $zip = [IO.Compression.ZipFile]::OpenRead($file.FullName)
    try {
        $count = 0
        foreach ($entry in $zip.Entries) {
            if ($entry.FullName -notmatch '\.(exe|dll|com|txt|md|ini|json|tsv|xml|config|cfg)$') { continue }
            $count++
            $inputFile = $entry.Open()
            try {
                $reader = [IO.StreamReader]::new($inputFile, [Text.Encoding]::UTF8, $true)
                $buf = [char[]]::new(131072)
                $tail = ''
                while (($n = $reader.Read($buf,0,$buf.Length)) -gt 0) {
                    # Look for ASCII and UTF-16 strings, even across chunk boundaries.
                    $text = $tail + ([string]::new($buf,0,$n)).Replace([string][char]0,'')
                    if ($pattern.IsMatch($text)) {
                        $hits.Add($file.Name + '/' + $entry.FullName)
                        break
                    }
                    $tail = $text.Substring([Math]::Max(0,$text.Length-512))
                }
            } finally { $inputFile.Dispose() }
        }
        if (!$count) { throw "No inspectable files in $file" }
        Write-Host "Checked $count release files in $($file.Name)"
    } finally { $zip.Dispose() }
}
if ($hits.Count) { throw "Review private path markers in: $($hits -join ', ')" }
