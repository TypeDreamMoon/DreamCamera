using UnrealBuildTool;

public class DreamCameraTests : ModuleRules
{
	public DreamCameraTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "DreamCamera" });
	}
}
