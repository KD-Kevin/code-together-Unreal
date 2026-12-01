using UnrealBuildTool;

public class CodeTogetherEditor : ModuleRules
{
    public CodeTogetherEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        RuntimeDependencies.Add("$(PluginDir)/Resources/UserRobot.mesh", StagedFileType.NonUFS);
        RuntimeDependencies.Add("$(PluginDir)/Resources/Sounds/...", StagedFileType.NonUFS);
        if (Target.Platform == UnrealTargetPlatform.Win64)
            PublicSystemLibraries.Add("winmm.lib");
        PrivateDefinitions.Add("WITH_OGGVORBIS=" + (Target.Platform == UnrealTargetPlatform.Win64 ? "1" : "0"));
        PrivateDependencyModuleNames.AddRange(new[] { "ApplicationCore", "TargetPlatform", "VorbisAudioDecoder" });
        RuntimeDependencies.Add("$(PluginDir)/Resources/AgentWorkspace.cjs", StagedFileType.NonUFS);
        RuntimeDependencies.Add("$(PluginDir)/Resources/SessionAgents.cjs", StagedFileType.NonUFS);
        RuntimeDependencies.Add("$(PluginDir)/Resources/DeveloperSceneRelay.cjs", StagedFileType.NonUFS);
        RuntimeDependencies.Add("$(PluginDir)/Resources/code-permissions.cjs", StagedFileType.NonUFS);
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "DesktopPlatform", "EditorFramework", "Engine", "InputCore", "Json", "LevelEditor", "Projects", "Slate", "SlateCore", "UnrealEd", "WorkspaceMenuStructure" });
    }
}
