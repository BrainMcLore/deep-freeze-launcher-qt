<#
.SYNOPSIS
Runs the bounded native parser regressions. Does not start the launcher,
Minecraft, Java or a Microsoft login. No download or profile import.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$QtSdk,
    [string]$BuildFolder='app-msvc',
    [string]$VsBuildTools=(Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\2022\BuildTools'),
    [switch]$RequireReviewedPublicPins
)
$ErrorActionPreference='Stop'
if($BuildFolder -cnotmatch '^app-(?:official-)?msvc$'){throw 'Expected an owned build folder'}
$source=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if(-not(Test-Path -LiteralPath (Join-Path $source 'release/BASELINE.json'))){throw 'Wrong source tree'}
$base=(Get-Item -LiteralPath (Join-Path $source 'build-private')).FullName
$build=Join-Path $base $BuildFolder
$qt=(Resolve-Path -LiteralPath $QtSdk).Path
$testExe=Join-Path $build 'LauncherTests.exe'
$ctest=Join-Path $VsBuildTools 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe'
foreach($leaf in @($testExe,$ctest,(Join-Path $qt 'bin/Qt6Core.dll'))){
    $info=Get-Item -LiteralPath $leaf -Force
    if($info.PSIsContainer -or $info.Attributes -band [IO.FileAttributes]::ReparsePoint -or $info.Length -lt 4096){
        throw 'Expected exact locally compiled parser or SDK'
    }
    if($leaf -ceq $testExe){
        try {
            $locked=[IO.File]::Open($testExe,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::None)
            try {
                if($locked.ReadByte() -ne 0x4d -or $locked.ReadByte() -ne 0x5a){throw 'Compiled parser is not a Windows binary'}
            } finally { $locked.Dispose() }
        } catch { throw 'The parser is not ready. Wait for the build to exit successfully.' }
    }
}
$scratch=Join-Path $base ('parser-smoke-'+[guid]::NewGuid().ToString('N'))
[void](New-Item -Path $scratch -ItemType Directory)
foreach($d in @('appdata','temp','local','home')){[void](New-Item -Path (Join-Path $scratch $d) -ItemType Directory)}
$env:HOME=Join-Path $scratch 'home'
$env:USERPROFILE=$env:HOME
$env:APPDATA=Join-Path $scratch 'appdata'
$env:LOCALAPPDATA=Join-Path $scratch 'local'
$env:TMP=Join-Path $scratch 'temp'
$env:TEMP=$env:TMP
$windows=[Environment]::GetFolderPath('Windows')
$env:PATH=@((Join-Path $qt 'bin'),(Join-Path $windows 'System32'),$windows)-join ';'
$env:QT_QPA_PLATFORM='offscreen'
$env:QT_PLUGIN_PATH=Join-Path $qt 'plugins'
$env:QT_LOGGING_RULES='*.debug=false'
$suites='^(GradleSpecifier|MojangVersionFormat|NativeGameLaunch|ParseUtils|JavaVersion|Index|Version|ModrinthUrl|MetaComponentParse|CatPack|Commandline)$'
$suiteLog=Join-Path $scratch 'ctest.txt'
& $ctest --test-dir $build --output-on-failure -R $suites | Tee-Object -FilePath $suiteLog
if($LASTEXITCODE -or -not (Select-String -LiteralPath $suiteLog -Pattern '100% tests passed, 0 tests failed out of 11' -SimpleMatch)){
    throw 'Expected exactly 11/11 parser test groups'
}
$pinLog=Join-Path $scratch 'exact-native-launch-pins.txt'
Push-Location -LiteralPath $scratch
try {
    & $testExe NativeGameLaunch_test -o "$pinLog,txt"
    if($LASTEXITCODE){throw 'Native parser failed'}
} finally { Pop-Location }
if($RequireReviewedPublicPins -and ((Select-String -LiteralPath $pinLog -Pattern '^SKIP') -or
        -not (Select-String -LiteralPath $pinLog -Pattern 'PASS.*exactObservedPublicMetadataIsCompatibleWithNativeParser'))){
    throw 'Expected the three reviewed public metadata pins and zero skipped native cases'
}
Select-String -LiteralPath $pinLog -Pattern '^Totals:','PASS.*exactObservedPublicMetadataIsCompatibleWithNativeParser' | ForEach-Object Line
'Parser fixtures only; no product, Java, sign-in or game execution.'
