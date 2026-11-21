using UnrealBuildTool;

public class CodeTogetherEditor : ModuleRules
{
    public CodeTogetherEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "EditorFramework", "Engine", "InputCore", "LevelEditor", "Slate", "SlateCore", "UnrealEd", "WorkspaceMenuStructure" });
    }
}
