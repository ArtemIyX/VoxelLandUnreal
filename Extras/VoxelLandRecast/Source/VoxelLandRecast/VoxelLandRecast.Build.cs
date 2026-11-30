using UnrealBuildTool;

public class VoxelLandRecast : ModuleRules
{
    public VoxelLandRecast(ReadOnlyTargetRules Target) : base(Target)
    {
        if (!Target.bCompileRecast)
        {
            throw new BuildException("VoxelLandRecast requires bCompileRecast. Disable the companion plugin to use terrain navigation with another backend.");
        }

        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "VoxelLandData" });
        PrivateDependencyModuleNames.AddRange(new[] { "CoreUObject", "Engine", "Navmesh", "VoxelLand", "VoxelLandAlgo" });
    }
}
