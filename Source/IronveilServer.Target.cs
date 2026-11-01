using UnrealBuildTool;

// Dedicated server. Needs an engine built from source: the Epic Games Launcher build cannot compile Server targets.
public class IronveilServerTarget : TargetRules
{
	public IronveilServerTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Server;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Ironveil");
	}
}
