#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$EngineRoot,
    [Parameter(Mandatory)][string]$Work,
    [ValidateRange(1,128)][int]$Jobs = 4,
    [Parameter(Mandatory)][ValidateSet('Prepare','Build','Test','Package','Smoke')][string]$Phase
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Read-HostJson([string]$Path) {
    Get-Content -LiteralPath $Path -Raw -Encoding utf8 | ConvertFrom-Json -AsHashtable
}

function Invoke-HostTool([string]$Tool, [string[]]$Arguments) {
    # A pipeline also waits for the Windows GUI game executable to terminate.
    $entry = if ($Arguments[0] -like '*.dll') { $Arguments[0] } else { $Tool }
    $record = Join-Path $run ('Process-' + [IO.Path]::GetFileNameWithoutExtension($entry) + '.log')
    & $Tool @Arguments 2>&1 | Tee-Object -LiteralPath $record -Encoding utf8 | Out-Host
    $code = $LASTEXITCODE
    if ($code -ne 0) { throw "$Tool failed with exit code $code" }
}

function Get-HostTemplates {
    $files = @{}
    $files['DreamCameraHost.uproject'] = @'
{
    "FileVersion": 3,
    "DisableEnginePluginsByDefault": true,
    "Modules": [
        { "Name": "DreamCameraHost", "Type": "Runtime", "LoadingPhase": "Default" }
    ],
    "Plugins": [
        { "Name": "DreamCamera", "Enabled": true },
        { "Name": "GameplayCameras", "Enabled": false },
        { "Name": "CameraShakePreviewer", "Enabled": false },
        { "Name": "CameraCalibrationCore", "Enabled": false },
        { "Name": "Angelscript", "Enabled": false },
        { "Name": "AngelscriptEnhancedInput", "Enabled": false },
        { "Name": "AngelscriptGAS", "Enabled": false }
    ]
}
'@
    $files['Config\DefaultEngine.ini'] = @'
[/Script/EngineSettings.GameMapsSettings]
GameDefaultMap=/Engine/Maps/Entry
EditorStartupMap=/Engine/Maps/Entry
ServerDefaultMap=/Engine/Maps/Entry
'@
    $files['Config\DefaultGame.ini'] = @'
[/Script/EngineSettings.GeneralProjectSettings]
ProjectName=DreamCameraHost
ProjectID=2DF396D56D1B481BB659E4BBAF0B9CBA

[/Script/UnrealEd.ProjectPackagingSettings]
bCookAll=False
bUseZenStore=False
+MapsToCook=(FilePath="/Engine/Maps/Entry")
'@
    foreach ($kind in 'Game','Editor') {
        $name = if ($kind -eq 'Game') { 'DreamCameraHost' } else { 'DreamCameraHostEditor' }
        $files["Source\$name.Target.cs"] = @"
using UnrealBuildTool;

public class $($name)Target : TargetRules
{
    public $($name)Target(TargetInfo Target) : base(Target)
    {
        Type = TargetType.$kind;
        DefaultBuildSettings = BuildSettingsVersion.V7;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
        ExtraModuleNames.Add("DreamCameraHost");
    }
}
"@
    }
    $files['Source\DreamCameraHost\DreamCameraHost.Build.cs'] = @'
using UnrealBuildTool;

public class DreamCameraHost : ModuleRules
{
    public DreamCameraHost(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "Projects", "DreamCamera" });
    }
}
'@
    $files['Source\DreamCameraHost\DreamCameraHost.cpp'] = @'
#include "CoreMinimal.h"
#include "DreamCameraComponent.h"
#include "DreamCameraNodes.h"
#include "DreamCameraRig.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/PlatformProperties.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/CommandLine.h"
#include "Modules/ModuleManager.h"
#include "UObject/UObjectGlobals.h"

class FDreamCameraHostModule final : public FDefaultGameModuleImpl
{
    FDelegateHandle OnMap;

    static bool CheckPlugins()
    {
        bool bFound = false;
        for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetEnabledPlugins())
        {
            const FString& Name = Plugin->GetName();
            if (Name == TEXT("GameplayCameras") || Name.StartsWith(TEXT("Angelscript")) ||
                Name == TEXT("CameraShakePreviewer") || Name == TEXT("CameraCalibrationCore") ||
                (Plugin->GetLoadedFrom() == EPluginLoadedFrom::Project && Name != TEXT("DreamCamera")))
            {
                UE_LOG(LogTemp, Error, TEXT("Unexpected enabled plugin %s"), *Name);
                return false;
            }
            bFound |= Name == TEXT("DreamCamera") && Plugin->GetLoadedFrom() == EPluginLoadedFrom::Project;
        }
        return bFound;
    }

    static void Run(UWorld* World)
    {
        const bool bReady = World && World->IsGameWorld() && World->GetWorldSettings() &&
            World->GetMapName() == TEXT("Entry") && FPlatformProperties::RequiresCookedData() && CheckPlugins();
        if (!bReady)
        {
            UE_LOG(LogTemp, Error, TEXT("DreamCameraHost FAIL map, cook or plugin set"));
            FPlatformMisc::RequestExitWithStatus(false, 1);
            return;
        }

        auto* Component = NewObject<UDreamCameraComponent>(World->GetWorldSettings());
        Component->RegisterComponent();
        auto* Asset = NewObject<UDreamCameraAsset>(Component);
        auto* Rig = NewObject<UDreamCameraRig>(Asset);
        Rig->Name = FName(TEXT("Follow"));
        auto* Pivot = NewObject<UDreamCameraPivotNode>(Rig);
        Pivot->Offset = FVector(0., 0., 85.);
        auto* Boom = NewObject<UDreamCameraBoomNode>(Rig);
        Boom->Length = 280.f;
        Boom->SocketOffset = FVector(0., 15., 0.);
        auto* Lens = NewObject<UDreamCameraFOVNode>(Rig);
        Lens->FieldOfView = 73.f;
        Rig->Nodes.Add(Pivot);
        Rig->Nodes.Add(Boom);
        Rig->Nodes.Add(Lens);
        Asset->Rigs.Add(Rig);
        Asset->DefaultRig = Rig->Name;
        Asset->bCollision = false;
        Component->SetCameraAsset(Asset);

        FDreamCameraContext Context;
        Context.Frame = 1;
        Context.DeltaSeconds = 1.f / 60.f;
        Context.Origin = FVector(100., 20., 10.);
        Context.bCut = true;
        const FDreamCameraResult View = Component->EvaluateCamera(Context);
        const bool bOK = View.bValid && View.Frame == Context.Frame && View.MainRig == Rig->Name &&
            View.Visual.Location.Equals(FVector(-180., 35., 95.), 0.01) &&
            FMath::IsNearlyEqual(View.Visual.FieldOfView, 73.f, 0.001f);
        UE_LOG(LogTemp, Display, TEXT("DreamCameraHost %s cooked=1 rig=%s eye=%s fov=%.3f"),
            bOK ? TEXT("PASS") : TEXT("FAIL"), *View.MainRig.ToString(),
            *View.Visual.Location.ToString(), View.Visual.FieldOfView);
        FPlatformMisc::RequestExitWithStatus(false, bOK ? 0 : 1);
    }

public:
    virtual void StartupModule() override
    {
        if (FParse::Param(FCommandLine::Get(), TEXT("DreamCameraSmoke")))
        {
            OnMap = FCoreUObjectDelegates::PostLoadMapWithWorld.AddStatic(&Run);
        }
    }

    virtual void ShutdownModule() override
    {
        FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(OnMap);
    }
};

IMPLEMENT_PRIMARY_GAME_MODULE(FDreamCameraHostModule, DreamCameraHost, "DreamCameraHost");
'@
    return $files
}

function Get-TextDigest([string]$Text) {
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($Text)))
}

if (!$IsWindows) { throw 'Use Windows with the Win64 UE 5.8 toolchain.' }
if (![IO.Path]::IsPathFullyQualified($Work)) { throw 'Work must be an absolute path.' }
$Work = [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath($Work))
$engine = (Resolve-Path -LiteralPath (Join-Path $EngineRoot 'Engine')).ProviderPath
$plugin = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).ProviderPath
$version = Read-HostJson "$engine\Build\Build.version"
if ($version.MajorVersion -ne 5 -or $version.MinorVersion -ne 8) { throw 'UE 5.8 is required.' }
$bin = Join-Path $engine 'Binaries'
$dotnet = "$bin\ThirdParty\DotNet\10.0\win-x64\dotnet.exe"
$ubt = "$bin\DotNET\UnrealBuildTool\UnrealBuildTool.dll"
$uat = "$bin\DotNET\AutomationTool\AutomationTool.dll"
$editor = "$bin\Win64\UnrealEditor-Cmd.exe"
foreach ($tool in $dotnet,$ubt,$uat,$editor) {
    if (!(Test-Path -LiteralPath $tool -PathType Leaf)) { throw "Missing prebuilt engine tool $tool" }
}

# A workspace is either new or owned by a previous invocation of this script.
$marker = Join-Path $Work '.dreamcamera-host.json'
$project = Join-Path $Work 'DreamCameraHost.uproject'
$dir = [IO.DirectoryInfo]::new($Work)
if (!$dir.Parent) { throw 'A volume root is not a workspace.' }
for ($ancestor = $dir.Parent; $ancestor; $ancestor = $ancestor.Parent) {
    if (!$ancestor.Exists) { continue }
    if (($ancestor.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        $ancestor.FullName -eq $engine -or $ancestor.FullName -eq $plugin -or
        (Test-Path -LiteralPath "$($ancestor.FullName)\.git") -or
        $ancestor.GetFiles('*.uproject').Length -or $ancestor.GetFiles('*.uplugin').Length) {
        throw "Use an external workspace outside projects, repositories, engines and links. Found $ancestor"
    }
}
$state = @{ format = 'DreamCameraHost-1'; engine = $engine; files = @{}; built = $false; stage = '' }
if (Test-Path -LiteralPath $Work) {
    if (!$dir.Exists -or ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        !(Test-Path -LiteralPath $marker -PathType Leaf)) { throw "Unrecognized work directory $Work" }
    foreach ($managed in $marker,"$Work\Evidence","$Work\Content") {
        if ((Test-Path -LiteralPath $managed) -and ((Get-Item -LiteralPath $managed -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Linked workspace path $managed"
        }
    }
    $state = Read-HostJson $marker
    if ($state.format -ne 'DreamCameraHost-1' -or $state.engine -ne $engine) { throw 'Workspace or engine mismatch.' }
} elseif ($Phase -ne 'Prepare') {
    throw 'Run Prepare first.'
}

$templates = Get-HostTemplates
$copies = @{ 'Plugins\DreamCamera\DreamCamera.uplugin' = "$plugin\DreamCamera.uplugin" }
foreach ($folder in 'Source','Content','Resources','Config','Shaders') {
    $root = Join-Path $plugin $folder
    if (!(Test-Path -LiteralPath $root -PathType Container)) { continue }
    foreach ($file in Get-ChildItem -LiteralPath $root -Recurse -File) {
        $relative = [IO.Path]::GetRelativePath($plugin, $file.FullName)
        $copies["Plugins\DreamCamera\$relative"] = $file.FullName
    }
}
$hashes = @{}
foreach ($key in $templates.Keys) { $hashes[$key] = Get-TextDigest $templates[$key] }
foreach ($key in $copies.Keys) { $hashes[$key] = (Get-FileHash -LiteralPath $copies[$key] -Algorithm SHA256).Hash }
foreach ($key in $state.files.Keys) {
    if (!$hashes.ContainsKey($key)) { throw "Input removed or renamed ($key). Use a fresh Work directory." }
}
$changed = @()
foreach ($key in $hashes.Keys) {
    $target = Join-Path $Work $key
    for ($path = $target; $path -ne $Work; $path = [IO.Path]::GetDirectoryName($path)) {
        if ((Test-Path -LiteralPath $path) -and ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Linked workspace path $path"
        }
    }
    if (Test-Path -LiteralPath $target) {
        $current = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash
        if ($current -ne $state.files[$key]) { throw "Preserving unexpected or modified file $target" }
        if ($current -eq $hashes[$key]) { continue }
    }
    $changed += $key
}

function Save-HostState {
    $state | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $marker -Encoding utf8
}

if ($Phase -eq 'Prepare') {
    [void][IO.Directory]::CreateDirectory("$Work\Content")
    foreach ($key in $changed) {
        $target = Join-Path $Work $key
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
        if ($copies.ContainsKey($key)) {
            [IO.File]::Copy($copies[$key], $target, $true)
        } else {
            Set-Content -LiteralPath $target -Value $templates[$key] -NoNewline -Encoding utf8
        }
        if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $hashes[$key]) {
            throw "Input changed during preparation ($key)"
        }
    }
    if ($changed.Count) {
        $state.files = $hashes
        $state.built = $false
        $state.stage = ''
        Save-HostState
    }
    Write-Output "Prepared $project ($($changed.Count) inputs updated)"
    return
}
if ($changed.Count) { throw 'Inputs changed. Run Prepare and Build before testing or packaging.' }
if ($Phase -ne 'Build' -and !$state.built) { throw 'Build the prepared editor first.' }

$run = Join-Path $Work ("Evidence\{0}-{1}-{2}" -f $Phase,(Get-Date -Format 'yyyyMMdd-HHmmssfff'),$PID)
[void][IO.Directory]::CreateDirectory($run)
Write-Output "Evidence $run"
function Build-HostTarget([string]$Target) {
    Invoke-HostTool $dotnet @($ubt,$Target,'Win64','Development',"-Project=$project",'-WaitMutex',
        '-NoEngineChanges','-NoHotReloadFromIDE','-NoUBA',"-MaxParallelActions=$Jobs","-Log=$run\$Target.log")
}

$headless = @('/Engine/Maps/Entry','-nullrhi','-unattended','-nosound','-nop4','-NoSplash',
    '-NoCrashDialog','-NoLiveCoding','-NoAutoSave',"-AbsLog=$run\Runtime.log")
switch ($Phase) {
    'Build' {
        $state.built = $false
        Save-HostState
        Build-HostTarget 'DreamCameraHostEditor'
        $state.built = $true
        Save-HostState
    }
    'Test' {
        $report = Join-Path $run 'Automation'
        Invoke-HostTool $editor (@($project) + $headless + @('-ExecCmds=Automation RunTests DreamCamera.',
            '-TestExit=Automation Test Queue Empty',"-ReportExportPath=$report"))
        $index = Read-HostJson "$report\index.json"
        $executed = @($index.tests | Where-Object { $_.fullTestPath -like 'DreamCamera.*' })
        $failed = @($executed | Where-Object { $_.state -ne 'Success' -or $_.errors -ne 0 })
        if (!$executed.Count -or $failed.Count -or $index.failed -or $index.notRun -or $index.inProcess) {
            throw "Missing, failed or incomplete tests. Inspect $report\index.json"
        }
        Write-Output "Passed $($executed.Count) DreamCamera tests"
    }
    'Package' {
        $state.stage = ''
        Save-HostState
        Build-HostTarget 'DreamCameraHost'
        $stage = Join-Path $run 'Stage'
        Invoke-HostTool $dotnet @($uat,"-ScriptsForProject=$project",'BuildCookRun',"-project=$project",
            '-nop4','-unattended','-platform=Win64','-clientconfig=Development','-skipbuild','-skipbuildeditor',
            '-nocompile','-nocompileeditor','-cook','-map=/Engine/Maps/Entry','-AdditionalCookerOptions=-nullrhi -SkipZenStore',
            '-stage',"-stagingdirectory=$stage",'-pak','-iostore','-package','-nodebuginfo','-utf8output','-NoXGE')
        $game = Join-Path $stage 'Windows\DreamCameraHost\Binaries\Win64\DreamCameraHost.exe'
        if (!(Test-Path -LiteralPath $game -PathType Leaf)) { throw "Missing packaged game $game" }
        $state.stage = Split-Path -Leaf $run
        Save-HostState
        Write-Output "Packaged $game"
    }
    'Smoke' {
        if ($state.stage -notmatch '^Package-\d{8}-\d{9}-\d+$') { throw 'Package this revision first.' }
        $game = Join-Path $Work "Evidence\$($state.stage)\Stage\Windows\DreamCameraHost\Binaries\Win64\DreamCameraHost.exe"
        Invoke-HostTool $game ($headless + @('-DreamCameraSmoke','-benchmark','-fps=30','-seconds=15'))
        $log = Join-Path $run 'Runtime.log'
        $proof = Select-String -LiteralPath $log -Encoding utf8 -SimpleMatch 'DreamCameraHost PASS cooked=1 rig=Follow'
        if (!$proof -or (Select-String -LiteralPath $log -Encoding utf8 -Quiet -Pattern 'DreamCameraHost FAIL|Fatal error|Ensure condition failed')) {
            throw "Missing or invalid cooked camera evaluation. Inspect $log"
        }
        Write-Output $proof.Line
    }
}
