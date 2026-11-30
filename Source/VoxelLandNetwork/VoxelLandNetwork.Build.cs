using UnrealBuildTool;

public class VoxelLandNetwork : ModuleRules
{
    public VoxelLandNetwork(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "CoreUObject",
                "Engine",
                "DeveloperSettings",
                "GameplayTags",
                "VoxelLandData"
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "VoxelLand",
                "VoxelLandAlgo",
                "AssetRegistry",
                "EngineSettings"
            }
        );
        SetupIrisSupport(Target);
    }
}