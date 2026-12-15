[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$QtSdk,
    [Parameter(Mandatory)][string]$VcpkgInstalled,
    [Parameter(Mandatory)][string]$JavaHome,
    [string]$VsBuildTools=(Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\2022\BuildTools'),
    [ValidateSet('Configure','Build','Stage')][string]$Step='Configure',
    [ValidateSet('Generic','Official')][string]$Profile='Generic',
    [string]$ReleaseConfig,
    [ValidateRange(1,4)][int]$Parallel=2,
    [switch]$BuildTests
)
$ErrorActionPreference='Stop'
$src=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if(-not (Test-Path -LiteralPath (Join-Path $src 'release\BASELINE.json') -PathType Leaf)){throw 'Wrong source tree'}
$qt=(Resolve-Path -LiteralPath $QtSdk).Path
$deps=(Resolve-Path -LiteralPath $VcpkgInstalled).Path
$java=(Resolve-Path -LiteralPath $JavaHome).Path
$vs=(Resolve-Path -LiteralPath $VsBuildTools).Path
$private=Join-Path $src 'build-private'
$tag=if($Profile -eq 'Official'){'app-official'}else{'app'}
$build=Join-Path $private "$tag-msvc"
$stage=Join-Path $private "$tag-runtime-stage"
$tmp=Join-Path $private "$tag-temp"
$dev=Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1'
$cmake=Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$ninja=Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
$toolchain=Join-Path $src 'cmake\vcpkg\scripts\buildsystems\vcpkg.cmake'
foreach($f in @($dev,$cmake,$ninja,$toolchain,(Join-Path $qt 'lib\cmake\Qt6\Qt6Config.cmake'),(Join-Path $deps 'vcpkg\status'),(Join-Path $java 'bin\javac.exe'))){
    $i=Get-Item -LiteralPath $f -Force
    if($i.PSIsContainer -or $i.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected toolchain input'}
}
if($Step -eq 'Configure'){
    if(($Profile -eq 'Official') -ne [bool]$ReleaseConfig){throw 'Official configure requires its explicit approved public identity record; generic configure takes no record'}
} elseif($ReleaseConfig) {
    throw 'Supply the release record only during Configure'
}
$releaseId=''
if($ReleaseConfig){
    $p=Get-Item -LiteralPath $ReleaseConfig -Force
    if($p.PSIsContainer -or $p.Attributes -band [IO.FileAttributes]::ReparsePoint -or $p.Length -gt 2048){throw 'Invalid opt-in release record'}
    $cfg=[IO.File]::ReadAllText($p.FullName)|ConvertFrom-Json -AsHashtable
    if($cfg.Count -ne 3 -or $cfg.format -cne 'deep-freeze-public-identity-v1' -or
       $cfg.mojangPublicScopeConfirmed -isnot [bool] -or -not $cfg.mojangPublicScopeConfirmed -or
       $cfg.publicClientId -cnotmatch '^[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}$'){
       throw 'An explicit owner-confirmed public Application ID record is required'
    }
    $releaseId=$cfg.publicClientId
}
$ship=if($releaseId){'ON'}else{'OFF'}
$tests=if($BuildTests){'ON'}else{'OFF'}
foreach($d in @($private,$tmp)){
    if(-not (Test-Path -LiteralPath $d)){[void](New-Item -ItemType Directory -Path $d)}
    if((Get-Item -LiteralPath $d -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unsafe build directory'}
}
$env:TEMP=$tmp;$env:TMP=$tmp
$env:JAVA_HOME=$java
$env:GIT_CONFIG_NOSYSTEM='1';$env:GIT_CONFIG_GLOBAL='NUL';$env:GIT_TERMINAL_PROMPT='0'
$env:VSCMD_SKIP_SENDTELEMETRY='1';$env:VCPKG_DISABLE_METRICS='1';$env:VCPKG_BINARY_SOURCES='clear'
foreach($v in @('CL','_CL_','LINK','_LINK_','CC','CXX','CMAKE_PREFIX_PATH','CMAKE_TOOLCHAIN_FILE','QT_PLUGIN_PATH','QML_IMPORT_PATH','JAVA_TOOL_OPTIONS','JDK_JAVA_OPTIONS','_JAVA_OPTIONS')){
    Remove-Item -LiteralPath ("Env:"+$v) -ErrorAction SilentlyContinue
}
$windows=[Environment]::GetFolderPath('Windows')
$env:PATH=@((Join-Path $windows 'System32'),$windows,(Join-Path $windows 'System32\Wbem'),
            (Join-Path $windows 'System32\WindowsPowerShell\v1.0'),
            (Join-Path ([Environment]::GetFolderPath('ProgramFiles')) 'Git\cmd'),
            (Split-Path -Parent $cmake),(Split-Path -Parent $ninja)) -join ';'
& $dev -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
if($env:VSCMD_ARG_TGT_ARCH -notin @('amd64','x64')){throw 'Expected x64 MSVC'}
$env:PATH=((Join-Path $qt 'bin'),(Join-Path $java 'bin'),$env:PATH)-join ';'
switch($Step){
    Configure {
        if (Test-Path -LiteralPath (Join-Path $build 'CMakeCache.txt')) {throw 'Use a fresh build for each release or generic profile'}
        $args=@('-S',$src,'-B',$build,'-G','Ninja',"-DCMAKE_MAKE_PROGRAM:FILEPATH=$ninja",
                '-C',(Join-Path $src 'release\profiles\generic.cmake'),
                '-DCMAKE_BUILD_TYPE:STRING=Release',"-DCMAKE_INSTALL_PREFIX:PATH=$stage",
                "-DCMAKE_PREFIX_PATH:STRING=$qt;$deps\x64-windows",
                "-DQt6_DIR:PATH=$qt\lib\cmake\Qt6","-DCMAKE_TOOLCHAIN_FILE:FILEPATH=$toolchain",
                "-DVCPKG_INSTALLED_DIR:PATH=$deps",'-DVCPKG_MANIFEST_INSTALL:BOOL=OFF','-DVCPKG_APPLOCAL_DEPS:BOOL=OFF',
                '-DVCPKG_TARGET_TRIPLET:STRING=x64-windows','-DVCPKG_HOST_TRIPLET:STRING=x64-windows',
                '-DFETCHCONTENT_FULLY_DISCONNECTED:BOOL=ON','-DENABLE_LTO:BOOL=OFF',
                "-DBUILD_TESTING:BOOL=$tests",'-DLauncher_WARNING_AS_ERROR:BOOL=OFF',
                '-DLauncher_APP_BINARY_NAME:STRING=deepfreeze',"-DLauncher_MSA_CLIENT_ID:STRING=$releaseId",
                "-DDEEP_FREEZE_SHIP_PUBLIC_MSA_ID:BOOL=$ship")
        & $cmake @args
        if($LASTEXITCODE){exit $LASTEXITCODE}
        $cache=Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt')
        foreach($n in @('Launcher_CURSEFORGE_API_KEY','Launcher_IMGUR_CLIENT_ID','Launcher_BUILD_ARTIFACT','Launcher_UPDATER_GITHUB_REPO',
                         'Launcher_NEWS_RSS_URL','Launcher_NEWS_OPEN_URL','Launcher_TRANSLATION_FILES_URL','Launcher_LOGIN_CALLBACK_URL',
                         'Launcher_DEEP_FREEZE_PACK_SHA256')){
            if($cache -cnotcontains "$($n):STRING="){throw "Unexpected release configuration $n"}
        }
        if($cache -cnotcontains "Launcher_MSA_CLIENT_ID:STRING=$releaseId" -or $cache -cnotcontains "DEEP_FREEZE_SHIP_PUBLIC_MSA_ID:BOOL=$ship" -or
           $cache -cnotcontains 'DEEP_FREEZE_BUILD_QA:BOOL=OFF'){throw 'Unexpected identity or QA configuration'}
        'Verified fixed build configuration; providers/feeds/optional pack blank.'
    }
    Build {
        $flags=Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt')
        # The launcher and test executable both use whole-program optimization
        # on MSVC. Link them sequentially to reduce peak resident memory.
        & $cmake --build $build --target DeepFreeze DeepFreeze_filelink NewLaunch NewLaunchLegacy JavaCheck --parallel $Parallel
        if($LASTEXITCODE){exit $LASTEXITCODE}
        if($flags -ccontains 'BUILD_TESTING:BOOL=ON'){
            & $cmake --build $build --target LauncherTests --parallel $Parallel
            exit $LASTEXITCODE
        }
        exit 0
    }
    Stage {
        if(Test-Path -LiteralPath $stage){throw 'Never overlay an existing runtime stage'}
        & $cmake --install $build --config Release --prefix $stage
        exit $LASTEXITCODE
    }
}
