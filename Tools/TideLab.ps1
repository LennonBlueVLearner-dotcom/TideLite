# UE 5.9 Development Editor. Run in a separate PowerShell process for local SDK environment variables.
param(
    [ValidateSet("Preview","Shots","Bench","Build","Android","Materials")]
    [string]$Mode="Preview",
    [string]$Engine=$env:UE59_ENGINE,
    [ValidateRange(0,300)] [int]$Warmup=5,
    [ValidateRange(1,1800)] [int]$Seconds=20,
    [ValidateRange(0,240)] [int]$Cap=0,
    [switch]$Simple
)
$ErrorActionPreference='Stop'
$root = Split-Path -Parent $PSScriptRoot
if (!$Engine) {
    $Engine = @("$HOME\Epic Games\UE_5.9\Engine","$env:ProgramFiles\Epic Games\UE_5.9\Engine") |
        Where-Object {Test-Path "$_\Binaries\Win64\UnrealEditor-Cmd.exe"} | Select-Object -First 1
}
if (!$Engine -or !(Test-Path "$Engine\Binaries\Win64\UnrealEditor-Cmd.exe")) {
    throw 'Pass -Engine pointing at UE_5.9\Engine.'
}
if (Test-Path "$root\Build\SDK\HostWin64") { $env:UE_SDKS_ROOT="$root\Build\SDK" }
$project="$root\TideLab\TideLab.uproject"
New-Item -ItemType Directory -Path "$root\Build\DDC" -Force | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
if ($Mode -eq 'Build') {
    & "$Engine\Build\BatchFiles\Build.bat" TideLabEditor Win64 Development "-Project=$project" -NoHotReloadFromIDE -NoXGE -MaxParallelActions=3
    exit $LASTEXITCODE
}
if ($Mode -eq 'Android') {
    if (Test-Path "$root\Build\Android\platforms\android-36\android.jar") {
        $env:ANDROID_HOME="$root\Build\Android"
        $env:ANDROID_SDK_ROOT=$env:ANDROID_HOME
        $env:NDKROOT="$env:ANDROID_HOME\ndk\27.2.12479018"
        $env:NDK_ROOT=$env:NDKROOT
        $env:GRADLE_USER_HOME="$root\Build\Gradle"
    }
    if (!(Test-Path "$Engine\Intermediate\Build\Android") -and !(Test-Path "$Engine\Binaries\Android\UnrealGame.target")) {
        throw 'Missing UE Android target. Install Android under Unreal Engine 5.9 target platforms in Epic Games Launcher.'
    }
    & "$Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun "-project=$project" -platform=Android -clientconfig=Development -cookflavor=ETC2 -build -cook -map=/Engine/Maps/Entry -stage -pak -package -archive "-archivedirectory=$root\Build\AndroidUE-$stamp" -noP4 -unattended -utf8output
    exit $LASTEXITCODE
}
$editor="$Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$common=@($project,'-d3d11','-DDC=(Local)',"-LocalDataCachePath=$root\Build\DDC",'-NoZenAutoLaunch',
    '-NoSplash','-NoSound','-NoP4','-NoLiveCoding','-NoAnalytics','-NoAssetRegistryCache','-NoSaveLayout','-NoEpicPortal','-NoSteam')
if ($Mode -eq 'Materials') {
    & $editor @common -run=pythonscript "-script=$root\Tools\create_mobile_material.py" -AllowCommandletRendering -RenderOffscreen -unattended
    exit $LASTEXITCODE
}
$common+=@('-game','-FeatureLevelES31','-NoVSync','-windowed','-ForceRes','-ResX=1280','-ResY=720','-NoScreenMessages')
if ($Simple) { $common+='-TideSimple' }
if ($Mode -eq 'Preview') {
    if ($Cap -eq 0) { $Cap=60 }
    & $editor @common "-ExecCmds=t.MaxFPS $Cap"
    exit $LASTEXITCODE
}
$common+=@('-RenderOffscreen','-Unattended','-NoLogTimes','-NoCrashDialog')
if ($Mode -eq 'Shots') {
    foreach ($pass in 'On','Off') {
        $extra=@()
        if ($pass -eq 'Off') {$extra+='-TideNoWake'}
        $log="$root\Build\Shots-$stamp-$pass.log"
        & $editor @common -TideShots -benchmark -fps=60 @extra "-abslog=$log"
        if ($LASTEXITCODE -ne 0 -or !(Select-String -LiteralPath $log -SimpleMatch 'TIDELITE_PROBE_DONE' -Quiet)) {
            throw "Capture did not complete. See $log"
        }
    }
    & "$root\Tests\CompareUE.ps1"
    return
}
$log="$root\Build\Bench-$stamp.log"
if ($Cap -gt 0) { $common+="-ExecCmds=t.MaxFPS $Cap" }
& $editor @common -TideBench -TideCSV "-TideWarmup=$Warmup" "-TideSeconds=$Seconds" "-abslog=$log"
if ($LASTEXITCODE -ne 0 -or !(Select-String -LiteralPath $log -SimpleMatch 'TIDELITE_DONE' -Quiet)) {
    throw "Bench did not complete. See $log"
}
& python -B "$root\Tests\test_run_stats.py" $log "$root\TideLab\Saved\Profiling\TideLite"
if ($LASTEXITCODE -ne 0) {throw 'CSV verification failed.'}
& python -B "$root\Tools\AndroidRun.py" --log $log --out "$root\Build\Bench-$stamp"
if ($LASTEXITCODE -ne 0) {throw 'Summary failed.'}
Get-Content "$root\Build\Bench-$stamp\report.md" -Encoding UTF8
