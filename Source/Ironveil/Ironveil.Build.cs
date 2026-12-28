using UnrealBuildTool;

public class Ironveil : ModuleRules
{
	public Ironveil(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Lets includes be written relative to the module root, e.g. "Combat/HealthComponent.h".
		PublicIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"GameplayTags",
			"AIModule",
			"NavigationSystem",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"UMG",
			"Slate",
			"SlateCore",
			"DeveloperSettings"
		});

		// GWhiteTexture, for the HUD's canvas shapes (teammate markers); the frame timers and the graphics chip's name, for
		// the performance readout.
		PrivateDependencyModuleNames.AddRange(new string[] { "RenderCore", "RHI" });

		// The deploy screen drawn while a map loads (UI/IronveilLoadingScreen), and two-bone IK for the lobby hero's emotes.
		PrivateDependencyModuleNames.AddRange(new string[] { "MoviePlayer", "AnimationCore" });

		// The list of what lies in a folder, to have a match's things ready before they are needed (Core/IronveilMatchAssets).
		PrivateDependencyModuleNames.Add("AssetRegistry");

		// The grip of a limp body on the ground (Characters/IronveilCharacterDeath.cpp).
		PrivateDependencyModuleNames.Add("PhysicsCore");
	}
}
