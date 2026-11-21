using UnrealBuildTool;

public class CodeTogetherHostEditorTarget : TargetRules
{
    public CodeTogetherHostEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V6;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_7;
        ExtraModuleNames.Add("CodeTogetherHost");
    }
}
