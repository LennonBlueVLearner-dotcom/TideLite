using UnrealBuildTool;

public class TideLite : ModuleRules
{
    public TideLite(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "ProceduralMeshComponent"
        });
    }
}
