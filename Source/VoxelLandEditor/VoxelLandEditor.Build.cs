using UnrealBuildTool;

public class VoxelLandEditor : ModuleRules
{
    public VoxelLandEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "CoreUObject",
                "VoxelLandData",
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "Engine",
                "RenderCore",
                "RHI",
                "Slate",
                "SlateCore",
                "InputCore",
                "VoxelLandAlgo",
                "VoxelLand",
                "VoxelLandRender",
                "VoxelLandPCG",
                "PCG",
                "UnrealEd",
                "AssetTools",
                "AssetRegistry",
                "GraphEditor",
                "PropertyEditor",
                "Projects",
                "ToolMenus",
                "ApplicationCore",
                "EditorFramework",
                "AdvancedPreviewScene",
                "MaterialBaking"
            }
        );
    }
}
