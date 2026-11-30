#include "VoxelLandProjectRecipeResolver.h"

#include "Configuration/VoxelLandNetworkSettings.h"
#include "Data/World/Initialization/VoxelLandWorldDescriptor.h"
#include "Engine/World.h"
#include "GameMapsSettings.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

FString FVoxelLandProjectRecipeResolver::GetLogicalWorldPackage(const UWorld& World)
{
	return UWorld::RemovePIEPrefix(World.GetOutermost()->GetName());
}

bool FVoxelLandProjectRecipeResolver::IsTransitionPackage(const FString& WorldPackage)
{
	const UGameMapsSettings* Settings = UGameMapsSettings::GetGameMapsSettings();
	return Settings && !Settings->TransitionMap.IsNull()
		&& WorldPackage == Settings->TransitionMap.GetLongPackageName();
}

FString FVoxelLandProjectRecipeResolver::GetMapPackage(const FVoxelLandMapBinding& Binding)
{
	return Binding.Map.ToSoftObjectPath().GetLongPackageName();
}

bool FVoxelLandProjectRecipeResolver::IsBoundMap(const UVoxelLandNetworkSettings& Settings, const UWorld& World)
{
	const FString WorldPackage = GetLogicalWorldPackage(World);
	if (IsTransitionPackage(WorldPackage))
	{
		return false;
	}
	for (const FVoxelLandMapBinding& Binding : Settings.MapBindings)
	{
		if (GetMapPackage(Binding) == WorldPackage)
		{
			return true;
		}
	}
	return false;
}

EVoxelLandAdmissionCode FVoxelLandProjectRecipeResolver::CaptureMap(
	const UVoxelLandNetworkSettings& Settings, const UWorld& World, FVoxelLandMapBinding& OutBinding, FString& OutError)
{
	return CaptureMapPackage(Settings, GetLogicalWorldPackage(World), OutBinding, OutError);
}

EVoxelLandAdmissionCode FVoxelLandProjectRecipeResolver::CaptureMapPackage(const UVoxelLandNetworkSettings& Settings,
	const FString& WorldPackage, FVoxelLandMapBinding& OutBinding, FString& OutError)
{
	OutError.Reset();
	if (IsTransitionPackage(WorldPackage))
	{
		return EVoxelLandAdmissionCode::Inactive;
	}
	const FVoxelLandMapBinding* Match = nullptr;
	for (const FVoxelLandMapBinding& Candidate : Settings.MapBindings)
	{
		if (GetMapPackage(Candidate) != WorldPackage)
		{
			continue;
		}
		if (Match != nullptr)
		{
			OutError = FString::Printf(TEXT("VoxelLand map '%s' has duplicate bindings."), *WorldPackage);
			return EVoxelLandAdmissionCode::InvalidRegistry;
		}
		Match = &Candidate;
	}
	if (Match == nullptr)
	{
		return EVoxelLandAdmissionCode::Inactive;
	}
	const EVoxelLandAdmissionCode Validation = ValidateRegistry(Settings, OutError);
	if (Validation != EVoxelLandAdmissionCode::Inactive)
	{
		return Validation;
	}
	OutBinding = *Match;
	return EVoxelLandAdmissionCode::WaitingForDriver;
}

EVoxelLandAdmissionCode FVoxelLandProjectRecipeResolver::ResolveRecipe(const UVoxelLandNetworkSettings& Settings,
	const FString& RecipeId, FVoxelLandRecipeRegistration& OutRecipe, FString& OutError)
{
	OutError.Reset();
	const EVoxelLandAdmissionCode Validation = ValidateRegistry(Settings, OutError);
	if (Validation != EVoxelLandAdmissionCode::Inactive)
	{
		return Validation;
	}
	for (const FVoxelLandRecipeRegistration& Entry : Settings.Recipes)
	{
		if (Entry.RecipeId == RecipeId)
		{
			OutRecipe = Entry;
			return EVoxelLandAdmissionCode::PreparingTerrain;
		}
	}
	OutError = FString::Printf(TEXT("VoxelLand recipe '%s' is not registered locally."), *RecipeId);
	return EVoxelLandAdmissionCode::UnknownRecipe;
}

EVoxelLandAdmissionCode FVoxelLandProjectRecipeResolver::ValidateRegistry(
	const UVoxelLandNetworkSettings& Settings, FString& OutError)
{
	if (Settings.Recipes.Num() > UVoxelLandNetworkSettings::MaxRecipeCount
		|| Settings.MapBindings.Num() > UVoxelLandNetworkSettings::MaxMapCount)
	{
		OutError = TEXT("VoxelLand recipe or map registry exceeds its configured limit.");
		return EVoxelLandAdmissionCode::InvalidRegistry;
	}
	TSet<FString> RecipeIds;
	for (const FVoxelLandRecipeRegistration& Entry : Settings.Recipes)
	{
		if (!FVoxelLandWorldDescriptor::IsValidRecipeId(Entry.RecipeId) || Entry.Config.IsNull()
			|| RecipeIds.Contains(Entry.RecipeId))
		{
			OutError = FString::Printf(TEXT("Invalid or duplicate VoxelLand recipe '%s'."), *Entry.RecipeId);
			return EVoxelLandAdmissionCode::InvalidRegistry;
		}
		RecipeIds.Add(Entry.RecipeId);
	}
	TSet<FString> MapPackages;
	for (const FVoxelLandMapBinding& Binding : Settings.MapBindings)
	{
		const FString Package = GetMapPackage(Binding).ToLower();
		if (!FPackageName::IsValidLongPackageName(Package) || MapPackages.Contains(Package)
			|| !FVoxelLandWorldDescriptor::IsValidRecipeId(Binding.RecipeId))
		{
			OutError = FString::Printf(TEXT("Invalid or duplicate VoxelLand map package '%s'."), *Package);
			return EVoxelLandAdmissionCode::InvalidRegistry;
		}
		MapPackages.Add(Package);
	}
	return EVoxelLandAdmissionCode::Inactive;
}
