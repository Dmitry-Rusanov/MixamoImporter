using UnrealBuildTool;

public class MixamoImporter : ModuleRules
{
    public MixamoImporter(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "Core", "CoreUObject", "Engine", "UnrealEd", "AssetRegistry",
            "InterchangeCore", "InterchangeEngine", "InterchangePipelines",
            "IKRig", "IKRigEditor", "ContentBrowser", "DesktopPlatform", "InputCore", "PropertyEditor", "Slate", "SlateCore", "ToolMenus"
        });
        AddEngineThirdPartyPrivateStaticDependencies(Target, "FBX");
    }
}
