<#
.SYNOPSIS
Builds a private setup candidate (generic or the separately approved public
identity) from an issued runtime and two reviewed local inputs. No execution,
installation, dependency download, signing or publication.
#>
[CmdletBinding()]
param(
    [ValidateSet('Generic','Official')][string]$Profile='Generic',
    [switch]$FileLinkBoundary,
    [Parameter(Mandatory)][string]$QtSdk,
    [Parameter(Mandatory)][string]$PythonExe,
    [Parameter(Mandatory)][string]$LegalStage,
    [Parameter(Mandatory)][string]$LegalReceipt,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{64}$')][string]$LegalReceiptSha256,
    [Parameter(Mandatory)][string]$QtReceipt,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{64}$')][string]$QtReceiptSha256,
    [ValidatePattern('^(0|[1-9][0-9]{0,5})(\.(0|[1-9][0-9]{0,5})){2,3}$')][string]$PackageVersion='0.7.0',
    [string]$VsBuildTools=(Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\2022\BuildTools')
)
$ErrorActionPreference='Stop'
$source=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if(-not(Test-Path -LiteralPath (Join-Path $source 'release/BASELINE.json'))){throw 'Wrong source tree'}
$private=(Get-Item -LiteralPath (Join-Path $source 'build-private') -Force).FullName
$tag=if($Profile -eq 'Official'){'app-official'}else{'app'}
if($FileLinkBoundary -and $Profile -ne 'Official'){throw 'The incremental file-link retest suffix is official-only'}
$suffix=if($FileLinkBoundary){'-filelink-boundary'}else{''}
$raw=Join-Path $private "$tag-runtime-stage$suffix"
$cache=Join-Path $private "$tag-msvc/CMakeCache.txt"
$mode=if($Profile -eq 'Official'){'offline-official-id-not-published'}else{'offline-generic-not-for-distribution'}
$label=if($FileLinkBoundary){'r7-official-setup-boundary-candidate'}elseif($Profile -eq 'Official'){'r7-official-setup-candidate'}else{'r7-offline-setup-candidate'}
$closure=Join-Path $private $label
if(Test-Path -LiteralPath $closure){throw 'Use a fresh candidate directory; never overlay an old artifact'}
function StrictLeaf([string]$Path){
    $f=Get-Item -LiteralPath $Path -Force
    if($f.PSIsContainer -or $f.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected input file type'}
    return $f.FullName
}
function Digest([string]$Path){
    return (Get-FileHash -Algorithm SHA256 -LiteralPath (StrictLeaf $Path)).Hash.ToLowerInvariant()
}
$python=StrictLeaf $PythonExe
$cmake=StrictLeaf (Join-Path $VsBuildTools 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe')
$ninja=StrictLeaf (Join-Path $VsBuildTools 'Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe')
$dev=StrictLeaf (Join-Path $VsBuildTools 'Common7/Tools/Launch-VsDevShell.ps1')
$qt=(Resolve-Path -LiteralPath $QtSdk).Path
$legal=(Resolve-Path -LiteralPath $LegalStage).Path
$legalProof=StrictLeaf $LegalReceipt
$qtProof=StrictLeaf $QtReceipt
if((Digest $legalProof) -cne $LegalReceiptSha256 -or (Digest $qtProof) -cne $QtReceiptSha256){throw 'Approval pins do not match reviewed inputs'}
$settings=Get-Content -LiteralPath (StrictLeaf $cache)
foreach($key in @('Launcher_CURSEFORGE_API_KEY','Launcher_IMGUR_CLIENT_ID','Launcher_BUILD_ARTIFACT',
                  'Launcher_UPDATER_GITHUB_REPO','Launcher_NEWS_RSS_URL','Launcher_NEWS_OPEN_URL','Launcher_TRANSLATION_FILES_URL',
                  'Launcher_LOGIN_CALLBACK_URL','Launcher_DEEP_FREEZE_PACK_SHA256')){
    if($settings -cnotcontains "$($key):STRING="){throw 'Expected blank provider and optional seed configuration'}
}
if($settings -cnotcontains 'DEEP_FREEZE_BUILD_QA:BOOL=OFF'){throw 'Expected a non-QA application'}
if($Profile -eq 'Official'){
    $matches=@($settings | Where-Object { $_ -cmatch '^Launcher_MSA_CLIENT_ID:STRING=[0-9a-f-]{36}$' })
    if($matches.Count -ne 1 -or $settings -cnotcontains 'DEEP_FREEZE_SHIP_PUBLIC_MSA_ID:BOOL=ON'){
        throw 'Expected the explicitly approved official application identity'
    }
    $identity=$matches[0].Substring('Launcher_MSA_CLIENT_ID:STRING='.Length)
    $identityDigest=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::ASCII.GetBytes($identity))).ToLowerInvariant()
    if($identityDigest -cne '4243714ad60ca2bd85cb4687f3e0b38b39383a1034a9ff0cf9cbdcfb016f6383'){
        throw 'The configured official application identity differs from the approved digest'
    }
} elseif($settings -cnotcontains 'DEEP_FREEZE_SHIP_PUBLIC_MSA_ID:BOOL=OFF' -or $settings -cnotcontains 'Launcher_MSA_CLIENT_ID:STRING='){
    throw 'Expected a blank-identity generic application'
}
$appDigest=Digest (Join-Path $raw 'deepfreeze.exe')
if($appDigest -cne (Digest (Join-Path $private "$tag-msvc/deepfreeze.exe"))){throw 'Staged product differs from the freshly compiled app'}
[void](New-Item -ItemType Directory -Path $closure)
$payload=Join-Path $closure 'payload-reviewed'
$setupBuild=Join-Path $closure 'setup-msvc'
$appLocal=Join-Path $closure 'app-local'
$outer=Join-Path $closure 'app-local-reviewed.json'
$bootstrap=Join-Path $closure 'bootstrap-msvc'
$blob=Join-Path $closure 'setup.blob'
$header=Join-Path $closure 'BootstrapPin.h'
$assemble=Join-Path $source 'release/build/Assemble-Setup.py'
$blobTool=Join-Path $source 'installer/bootstrap/pack_blob.py'
$env:VSCMD_SKIP_SENDTELEMETRY='1'
foreach($key in @('CL','_CL_','LINK','_LINK_','CC','CXX','CMAKE_PREFIX_PATH','CMAKE_TOOLCHAIN_FILE','QT_PLUGIN_PATH','QML_IMPORT_PATH','PYTHONHOME','PYTHONPATH')){
    Remove-Item -LiteralPath ("Env:"+$key) -ErrorAction SilentlyContinue
}
$windows=[Environment]::GetFolderPath('Windows')
$env:PATH=@((Join-Path $windows 'System32'),$windows,(Join-Path $windows 'System32\Wbem'),
            (Join-Path $windows 'System32\WindowsPowerShell\v1.0'),
            (Split-Path -Parent $cmake),(Split-Path -Parent $ninja)) -join ';'
$tmp=Join-Path $closure 'temp';[void](New-Item -Path $tmp -ItemType Directory);$env:TEMP=$tmp;$env:TMP=$tmp
& $dev -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
if($env:VSCMD_ARG_TGT_ARCH -notin @('amd64','x64')){throw 'Expected x64 MSVC'}
& $python -I -B $assemble self-test
if($LASTEXITCODE){throw 'Assembler policy failed'}
& $python -I -B $assemble payload --raw $raw --legal $legal --legal-receipt $legalProof --legal-receipt-sha256 $LegalReceiptSha256 --out $payload --version $PackageVersion
if($LASTEXITCODE){throw 'Exact install payload was refused'}
$pin=Digest (Join-Path $payload 'manifest.json')
& $cmake -S (Join-Path $source 'installer') -B $setupBuild -G Ninja "-DCMAKE_MAKE_PROGRAM:FILEPATH=$ninja" '-DCMAKE_BUILD_TYPE:STRING=Release' "-DQt6_DIR:PATH=$qt/lib/cmake/Qt6" "-DDEEP_FREEZE_INSTALLER_PAYLOAD_SHA256:STRING=$pin" "-DDEEP_FREEZE_INSTALLER_RELEASE_VERSION:STRING=$PackageVersion"
if($LASTEXITCODE){throw 'Qt Setup configure failed'}
& $cmake --build $setupBuild --target DeepFreezeSetup --parallel 2
if($LASTEXITCODE){throw 'Qt Setup compile failed'}
$setupExe=Join-Path $setupBuild 'DeepFreezeSetup.exe'
$setupDigest=Digest $setupExe
& $python -I -B $assemble app-local --payload $payload --payload-sha256 $pin --setup-qt-exe $setupExe --setup-qt-exe-sha256 $setupDigest --qt-sdk $qt --qt-receipt $qtProof --qt-receipt-sha256 $QtReceiptSha256 --out $appLocal --outer-receipt $outer
if($LASTEXITCODE){throw 'Exact app-local Qt Setup was refused'}
$outerDigest=Digest $outer
& $python -I -B $blobTool --root $appLocal --reviewed $outer --layout-sha256 $outerDigest --payload-sha256 $pin --blob $blob --header $header
if($LASTEXITCODE){throw 'Reviewed setup resource was refused'}
& $cmake -S (Join-Path $source 'installer/bootstrap') -B $bootstrap -G Ninja "-DCMAKE_MAKE_PROGRAM:FILEPATH=$ninja" '-DCMAKE_BUILD_TYPE:STRING=Release' "-DDEEP_FREEZE_BOOTSTRAP_BLOB:FILEPATH=$blob" "-DDEEP_FREEZE_BOOTSTRAP_PIN_HEADER:FILEPATH=$header"
if($LASTEXITCODE){throw 'Bootstrap configure failed'}
& $cmake --build $bootstrap --target DeepFreezeSetupBootstrap --parallel 1
if($LASTEXITCODE){throw 'Bootstrap compile failed'}
$output=Join-Path $bootstrap 'DeepFreezeSetup.exe'
$report=[ordered]@{mode=$mode;version=$PackageVersion;appSha256=$appDigest;payloadManifestSha256=$pin;
    qtSetupSha256=$setupDigest;outerManifestSha256=$outerDigest;blobSha256=(Digest $blob);bootstrapSha256=(Digest $output);
    bootstrapBytes=(Get-Item -LiteralPath $output).Length;nativeLauncherRun=$false;setupRun=$false;published=$false}
$receipt=Join-Path $closure 'candidate-sha256.json'
$utf8=[Text.UTF8Encoding]::new($false)
[IO.File]::WriteAllText($receipt,(ConvertTo-Json -InputObject $report -Compress)+"`n",$utf8)
$report
