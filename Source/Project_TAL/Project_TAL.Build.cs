// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class Project_TAL : ModuleRules
{
	public Project_TAL(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"NavigationSystem",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"Niagara",
			"Paper2D",
			"UMG",
			"Slate"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { "SlateCore" });
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("ImageCore");
			PrivateDependencyModuleNames.Add("UnrealEd");
		}

		PublicIncludePaths.AddRange(new string[] {
			"Project_TAL",
			"Project_TAL/Battle",
			"Project_TAL/Battle/Runtime",
			"Project_TAL/Battle/Runtime",
            "Project_TAL/Battle/Parts",
            "Project_TAL/Battle/Turns",
			"Project_TAL/Variant_Strategy",
			"Project_TAL/Variant_Strategy/UI",
			"Project_TAL/Variant_TwinStick",
			"Project_TAL/Variant_TwinStick/AI",
			"Project_TAL/Variant_TwinStick/Gameplay",
			"Project_TAL/Variant_TwinStick/UI"
		});

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
