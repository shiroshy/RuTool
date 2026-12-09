param(
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$SdkRoot,
    [string]$ToolingRoot,
    [string]$Cppcheck,
    [string]$BuildDirectory,
    [string]$InstallDirectory,
    [string]$KeysFile,
    [string]$Version = '2.2.0',
    [switch]$WithTests,
    [string]$PrivateSupportDirectory,
    [switch]$OfficialPublish,
    [switch]$Benchmarks
)
$ErrorActionPreference = 'Stop'
$taskSource = Split-Path $PSScriptRoot -Parent
$taskWorkspace = Split-Path $taskSource -Parent
if (!$SdkRoot) {
    $SdkRoot = Join-Path $taskWorkspace 'work/rutool2-sdk'
    if (!(Test-Path -LiteralPath $SdkRoot)) { $SdkRoot = Join-Path $env:LOCALAPPDATA 'RuTool2Toolchain/sdk' }
}
if (!$ToolingRoot) {
    $ToolingRoot = Join-Path $taskWorkspace 'work/rutool2-tooling'
    if (!(Test-Path -LiteralPath $ToolingRoot)) { $ToolingRoot = Join-Path $env:LOCALAPPDATA 'RuTool2Toolchain/python-tools' }
}
if (!$Cppcheck) {
    $Cppcheck = Join-Path $env:LOCALAPPDATA 'RuTool2Toolchain/cppcheck-2.22.0/cppcheck.exe'
    if (!(Test-Path -LiteralPath $Cppcheck)) { $Cppcheck = Join-Path $env:LOCALAPPDATA 'RuTool2Toolchain/cppcheck-build/bin/cppcheck.exe' }
}
if (!$BuildDirectory) { $BuildDirectory = Join-Path $env:LOCALAPPDATA "RuTool2Builds/$Configuration" }
$taskQt = Join-Path $SdkRoot '6.8.3/mingw_64'
$taskCompiler = Join-Path $SdkRoot 'Tools/mingw1310_64/bin'
$taskCmake = Join-Path $ToolingRoot 'Scripts/cmake.exe'
$taskCtest = Join-Path $ToolingRoot 'Scripts/ctest.exe'
foreach ($taskRequired in @($taskQt, $taskCompiler, $taskCmake, $taskCtest, $Cppcheck)) {
    if (!(Test-Path -LiteralPath $taskRequired)) { throw "Missing toolchain path: $taskRequired" }
}
$taskPreviousPath = $env:PATH
try {
    $env:PATH = "$taskCompiler;$taskQt/bin;$ToolingRoot/Scripts;$taskPreviousPath"
    $taskTestFlag = if ($WithTests) { 'ON' } else { 'OFF' }
    $taskBenchmarkFlag = if ($Benchmarks) { 'ON' } else { 'OFF' }
    $taskOfficialFlag = if ($OfficialPublish) { "ON" } else { "OFF" }
    & $taskCmake -S $taskSource -B $BuildDirectory -G Ninja "-DCMAKE_BUILD_TYPE=$Configuration" "-DCMAKE_PREFIX_PATH=$taskQt" "-DCPPCHECK_EXECUTABLE=$Cppcheck" '-DRUTOOL_STATIC_ANALYSIS=ON' '-DRUTOOL_WARNINGS_AS_ERRORS=ON' "-DRUTOOL_BENCHMARKS=$taskBenchmarkFlag" "-DRUTOOL_APP_VERSION=$Version" "-DBUILD_TESTING=$taskTestFlag" "-DRUTOOL_OFFICIAL_PUBLISH=$taskOfficialFlag" "-DRUTOOL_PRIVATE_SUPPORT_DIR=$PrivateSupportDirectory"
    if ($LASTEXITCODE) { throw 'CMake configuration failed' }
    & $taskCmake --build $BuildDirectory -j 4
    if ($LASTEXITCODE) { throw 'C++ compilation or static analysis failed' }
    if ($WithTests) {
        & $taskCtest --test-dir $BuildDirectory --output-on-failure
        if ($LASTEXITCODE) { throw 'CTest failed; inspect test reports' }
    }
    if ($InstallDirectory) {
        & $taskCmake --install $BuildDirectory --prefix $InstallDirectory
        if ($LASTEXITCODE) { throw 'Qt deployment failed' }
        if ($KeysFile) {
            $taskConfig = Join-Path $InstallDirectory 'bin/app/config'
            $taskKeys = Get-Content -Raw -LiteralPath $KeysFile | ConvertFrom-Json
            if ($taskKeys.FormatVersion -ne 1 -or $taskKeys.RutPassword -isnot [string] -or [string]::IsNullOrEmpty($taskKeys.RutPassword) -or [Text.Encoding]::UTF8.GetByteCount($taskKeys.RutPassword) -gt 4096) { throw 'Invalid installer keys file.' }
            New-Item -ItemType Directory -Force $taskConfig | Out-Null
            Copy-Item -LiteralPath $KeysFile -Destination (Join-Path $taskConfig 'installer-keys.json') -Force
            Copy-Item -LiteralPath (Join-Path $taskSource 'config/update-public.der') -Destination $taskConfig -Force
        }
    }
    Write-Output "PASS: $Configuration Windows build and Cppcheck (developer tests: $WithTests). Output: $BuildDirectory"
} finally { $env:PATH = $taskPreviousPath }
