#include "Travel/VoxelLandTravelPreflight.h"

#include "Configuration/VoxelLandNetworkSettings.h"
#include "Configuration/VoxelLandProjectRecipeResolver.h"
#include "Data/Assets/Graphs/VoxelLandTerrainGraph.h"
#include "Data/Terrain/Worlds/VoxelLandWorldConfig.h"
#include "Travel/VoxelLandTravelRecord.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"
#include "UObject/StrongObjectPtr.h"

bool FVoxelLandTravelPreflight::Resolve(FVoxelLandTravelRecord& Record, FString& OutError)
{
	constexpr int32 MaxMapPackageChars = 256;
	if (Record.DestinationPackage.Len() > MaxMapPackageChars
		|| !FPackageName::IsValidLongPackageName(Record.DestinationPackage, true)
		|| !FPackageName::DoesPackageExist(Record.DestinationPackage))
	{
		OutError = TEXT("Choose an available cooked map by its long package name.");
		return false;
	}

	const UVoxelLandNetworkSettings& Settings = *GetDefault<UVoxelLandNetworkSettings>();
	FVoxelLandMapBinding Binding;
	if (FVoxelLandProjectRecipeResolver::CaptureMapPackage(Settings, Record.DestinationPackage, Binding, OutError)
		!= EVoxelLandAdmissionCode::WaitingForDriver)
	{
		if (OutError.IsEmpty())
		{
			OutError = TEXT("The destination map is not configured for VoxelLand gameplay.");
		}
		return false;
	}
	const FAssetData MapAsset =
		FAssetRegistryModule::GetRegistry().GetAssetByObjectPath(Binding.Map.ToSoftObjectPath());
	if (!MapAsset.IsValid() || MapAsset.AssetClassPath != UWorld::StaticClass()->GetClassPathName())
	{
		OutError = TEXT("The destination binding must name a cooked World asset.");
		return false;
	}
	Record.RecipeId = Binding.RecipeId;
	Record.StartupChunk = Binding.StartupChunk;
	FVoxelLandRecipeRegistration Entry;
	if (FVoxelLandProjectRecipeResolver::ResolveRecipe(Settings, Binding.RecipeId, Entry, OutError)
		!= EVoxelLandAdmissionCode::PreparingTerrain)
	{
		return false;
	}
	Record.RecipePath = Entry.Config.ToSoftObjectPath();
	const TStrongObjectPtr<UVoxelLandWorldConfig> Recipe(Entry.Config.LoadSynchronous());
	if (!Recipe.IsValid())
	{
		OutError = TEXT("Could not load the destination's cooked terrain recipe.");
		return false;
	}
	if ((Recipe->TerrainSource != EVoxelLandTerrainSource::HeightTerrain && !Recipe->IsDirectDensity())
		|| (Recipe->WorldExtent != EVoxelLandWorldExtent::Finite && !Recipe->IsInfinite()))
	{
		OutError = TEXT("The destination recipe has an invalid terrain source or extent.");
		return false;
	}
	if (!Recipe->IsDirectDensity())
	{
		return Recipe->ValidateSettings(OutError);
	}
	if (!Recipe->ValidateDirectDensitySettings(OutError))
	{
		return false;
	}
	if (!Recipe->IsInfinite() && !Recipe->DensityBounds.Contains(Record.StartupChunk))
	{
		OutError = TEXT("The destination startup chunk is outside its finite direct-density bounds.");
		return false;
	}

	FVoxelLandGraphSnapshot Snapshot;
	return Recipe->TerrainOutputId.IsValid() ? Recipe->CaptureBoundOutput(Snapshot, OutError)
											 : Recipe->Graph->CaptureSnapshot(Snapshot, OutError);
}
