using UnrealBuildTool;

/** Editor-only tools: the commandlets that generate content (the hero's animations, weapon effects and sounds, the bot StateTree, the arena and the Bengal Delta maps). */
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
			"AnimationCore",
			"BlueprintGraph",
			"NavigationSystem",
			"StateTreeModule",
			"StateTreeEditorModule",
			"GameplayStateTreeModule",
			"PropertyBindingUtils",
			"MaterialEditor",
			"MeshDescription",
			"StaticMeshDescription",
			"SkeletalMeshDescription",
			"SkeletalMeshUtilitiesCommon",
			"MeshReductionInterface",
			"MeshUtilitiesCommon",
			"Json",
			"PhysicsCore",
			"ImageCore",
			"AudioEditor",
			"Ironveil"
		});
	}
}
