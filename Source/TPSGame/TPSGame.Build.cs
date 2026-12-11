// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class TPSGame : ModuleRules
{
	public TPSGame(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"UMG",
			"Slate",
			"NavigationSystem",
            "GameplayTasks",
            "AnimGraphRuntime",
            "Niagara",
            "PhysicsCore",
            "DeveloperSettings"
        });

		PrivateDependencyModuleNames.AddRange(new string[] { });

        PublicIncludePaths.AddRange(new string[] {
            "TPSGame",
            "TPSGame/Templates",
            "TPSGame/Templates/Variant_Platforming",
            "TPSGame/Templates/Variant_Platforming/Animation",
            "TPSGame/Templates/Variant_Combat",
            "TPSGame/Templates/Variant_Combat/AI",
            "TPSGame/Templates/Variant_Combat/Animation",
            "TPSGame/Templates/Variant_Combat/Gameplay",
            "TPSGame/Templates/Variant_Combat/Interfaces",
            "TPSGame/Templates/Variant_Combat/UI",
            "TPSGame/Templates/Variant_SideScrolling",
            "TPSGame/Templates/Variant_SideScrolling/AI",
            "TPSGame/Templates/Variant_SideScrolling/Gameplay",
            "TPSGame/Templates/Variant_SideScrolling/Interfaces",
            "TPSGame/Templates/Variant_SideScrolling/UI"
        });

        // Uncomment if you are using Slate UI
        // PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

        // Uncomment if you are using online features
        // PrivateDependencyModuleNames.Add("OnlineSubsystem");

        // To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
    }
}
