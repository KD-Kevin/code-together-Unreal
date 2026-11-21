using UnrealBuildTool;

public class CodeTogetherHost : ModuleRules
{
    public CodeTogetherHost(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.Add("Core");
    }
}
