using UnrealBuildTool;

/** Editor-only tools: the commandlet that generates the character animation assets (see IronveilContentCommandlet). */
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
			"Ironveil"
		});
	}
}
