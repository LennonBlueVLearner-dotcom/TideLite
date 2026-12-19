using UnrealBuildTool;

public class TideLab : ModuleRules
{
    public TideLab(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] {"Core","CoreUObject","Engine","TideLite","ProceduralMeshComponent"});
    }
}
