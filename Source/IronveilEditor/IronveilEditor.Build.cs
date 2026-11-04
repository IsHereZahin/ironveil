using UnrealBuildTool;

/** Editor-only tools: the commandlets that generate content (the hero and its animations, the bot StateTree, the arena map). */
public class IronveilEditor : ModuleRules
{
	public IronveilEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicIncludePaths.Add(ModuleDirectory);

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UnrealEd",
			"AssetRegistry",
			"AnimGraph",
			"AnimGraphRuntime",
			"BlueprintGraph",
			"NavigationSystem",
			"StateTreeModule",
			"StateTreeEditorModule",
			"GameplayStateTreeModule",
			"PropertyBindingUtils",
			"IKRig",
			"IKRigDeveloper",
			"SkeletalMeshUtilitiesCommon",
			"TargetPlatform",
			"MaterialEditor",
			"AudioEditor",
			"Ironveil"
		});
	}
}
