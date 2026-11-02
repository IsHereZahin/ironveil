using UnrealBuildTool;

public class IronveilEditorTarget : TargetRules
{
	public IronveilEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Ironveil");
		ExtraModuleNames.Add("IronveilEditor");
	}
}
