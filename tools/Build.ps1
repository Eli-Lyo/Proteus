# Run from an x64 VS 2022 Developer PowerShell. Qt6_ROOT is the shared MSVC kit.
[CmdletBinding()]
param(
    [ValidateSet('Debug','Release')][string] $Configuration = 'Release',
    [string] $QtRoot = $env:Qt6_ROOT,
    [string] $CodecCache,
    [string] $ToolCache,
    [ValidateRange(1,128)][int] $Parallel = 4,
    [switch] $SkipTests
)
$ErrorActionPreference = 'Stop'
function Invoke-BuildCommand {
    param([string] $Program, [string[]] $Options)
    & $Program @Options
    if ($LASTEXITCODE) { throw "$Program failed with exit code $LASTEXITCODE" }
}
if (!$QtRoot -or !(Test-Path -LiteralPath "$QtRoot\lib\cmake\Qt6\Qt6Config.cmake")) {
    throw 'Set Qt6_ROOT or -QtRoot to the Qt MSVC kit directory.'
}
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64') { throw 'Use an x64 Visual Studio Developer PowerShell.' }
foreach ($program in 'cl.exe','ninja.exe','cmake.exe','ctest.exe','git.exe','tar.exe') {
    Get-Command $program -CommandType Application -ErrorAction Stop | Out-Null
}
$originalPath = $env:Path
$codePage = (chcp.com) -replace '[^0-9]', ''
$qt = (Resolve-Path -LiteralPath $QtRoot).Path
$configure = @('--preset','msvc-x64',"-DQt6_DIR=$qt\lib\cmake\Qt6",'-DBUILD_TESTING=ON')
if ($CodecCache) { $configure += "-DENGINEER_CODEC_CACHE=$([IO.Path]::GetFullPath($CodecCache))" }
if ($ToolCache) { $configure += "-DENGINEER_TOOL_CACHE=$([IO.Path]::GetFullPath($ToolCache))" }
$mode = $Configuration.ToLowerInvariant()
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    $env:Path = "$qt\bin;$originalPath"
    chcp.com 65001 | Out-Null
    Invoke-BuildCommand cmake $configure
    Invoke-BuildCommand cmake @('--build','--preset',"msvc-$mode",'--parallel',$Parallel)
    $app = "build\msvc-x64\$Configuration\Proteus.exe"
    Invoke-BuildCommand "$qt\bin\windeployqt.exe" @("--$mode",'--no-compiler-runtime',
        '--no-translations','--no-opengl-sw','--no-system-d3d-compiler','--no-system-dxc-compiler',
        '--skip-plugin-types','generic,networkinformation,tls','--verbose','0',$app)
    if (!$SkipTests) {
        Invoke-BuildCommand ctest @('--preset',"msvc-$mode",'-j','2','--output-on-failure')
    }
    Write-Host "Built $app"
} finally {
    Pop-Location
    if ($codePage) { chcp.com $codePage | Out-Null }
    $env:Path = $originalPath
}
