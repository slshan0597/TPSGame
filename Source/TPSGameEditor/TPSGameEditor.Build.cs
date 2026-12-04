using UnrealBuildTool;

public class TPSGameEditor: ModuleRules
{
    public TPSGameEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "TPSGame" });

        PrivateDependencyModuleNames.AddRange(new string[] { "AnimGraph", "AnimGraphRuntime", "BlueprintGraph", "UnrealEd" });
    }
}
