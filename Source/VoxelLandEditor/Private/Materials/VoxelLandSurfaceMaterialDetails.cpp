#include "Materials/VoxelLandSurfaceMaterialDetails.h"
#include "Data/Assets/Materials/VoxelLandSurfaceMaterial.h"
#include "Materials/VoxelLandSurfaceBakeValidation.h"
#include "Materials/VoxelLandSurfaceMaterialBaker.h"
#include "Materials/VoxelLandSurfaceMaterialPreview.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Misc/MessageDialog.h"
#include "Misc/ScopedSlowTask.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelLandSurfaceMaterialDetails"

TSharedRef<IDetailCustomization> FVoxelLandSurfaceMaterialDetails::MakeInstance()
{
	return MakeShared<FVoxelLandSurfaceMaterialDetails>();
}

void FVoxelLandSurfaceMaterialDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);
	if (Objects.Num() != 1)
	{
		return;
	}
	const TWeakObjectPtr<UVoxelLandSurfaceMaterial> Surface = Cast<UVoxelLandSurfaceMaterial>(Objects[0].Get());
	if (!Surface.IsValid())
	{
		return;
	}
	const TAttribute<EVisibility> Controls = TAttribute<EVisibility>::Create(
		TAttribute<EVisibility>::FGetter::CreateStatic(&MaterialControlsVisibility, Surface));
	DetailBuilder.EditCategory(TEXT("Bake"))
		.AddCustomRow(LOCTEXT("SurfaceBake", "Surface Bake"))
		.WholeRowContent()[SNew(SHorizontalBox)
						   + SHorizontalBox::Slot().AutoWidth().Padding(3.0f)[SNew(SButton)
								   .Text(LOCTEXT("Validate", "Validate"))
								   .Visibility(Controls)
								   .OnClicked(FOnClicked::CreateStatic(&Validate, Surface))]
						   + SHorizontalBox::Slot().AutoWidth().Padding(3.0f)[SNew(SButton)
								   .Text(LOCTEXT("Bake", "Bake Surface"))
								   .Visibility(Controls)
								   .OnClicked(FOnClicked::CreateStatic(&Bake, Surface))]
						   + SHorizontalBox::Slot().AutoWidth().Padding(3.0f)[SNew(SButton)
								   .Text(LOCTEXT("Preview", "Preview Surface"))
								   .OnClicked(FOnClicked::CreateStatic(&Preview, Surface))]];
}

EVisibility FVoxelLandSurfaceMaterialDetails::MaterialControlsVisibility(
	TWeakObjectPtr<UVoxelLandSurfaceMaterial> Surface)
{
	return Surface.IsValid() && Surface->SourceMode == EVoxelLandSurfaceSourceMode::UnrealMaterial
			 ? EVisibility::Visible
			 : EVisibility::Collapsed;
}

FReply FVoxelLandSurfaceMaterialDetails::Validate(TWeakObjectPtr<UVoxelLandSurfaceMaterial> Surface)
{
	if (!Surface.IsValid())
	{
		return FReply::Handled();
	}
	FVoxelLandSurfaceBakeValidation Result;
	FText Error;
	if (!FVoxelLandSurfaceMaterialBaker::Validate(*Surface, Result, Error))
	{
		FMessageDialog::Open(EAppMsgType::Ok, Error);
		return FReply::Handled();
	}
	FText Freshness;
	if (Surface->IsGeneratedSurfaceCurrent(Freshness))
	{
		Freshness = LOCTEXT("Current", "Surface bake is current.");
	}
	FText Defaults;
	const FText Missing[] = {LOCTEXT("Black", "Base color is black."), LOCTEXT("Flat", "Normal is flat."),
		LOCTEXT("AO", "Ambient occlusion is 1."), LOCTEXT("Roughness", "Roughness is 0.5."),
		LOCTEXT("Metallic", "Metallic is 0.")};
	const EVoxelLandSurfaceCaptureChannels Channels[] = {EVoxelLandSurfaceCaptureChannels::BaseColor,
		EVoxelLandSurfaceCaptureChannels::Normal, EVoxelLandSurfaceCaptureChannels::Occlusion,
		EVoxelLandSurfaceCaptureChannels::Roughness, EVoxelLandSurfaceCaptureChannels::Metallic};
	FString MissingText;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Channels); ++Index)
	{
		if (!EnumHasAnyFlags(Result.Channels, Channels[Index]))
		{
			MissingText += TEXT(" ") + Missing[Index].ToString();
		}
	}
	Defaults = FText::FromString(MissingText);
	FMessageDialog::Open(EAppMsgType::Ok,
		FText::Format(
			LOCTEXT("Report",
				"{0}\n\nBase Color {1}, Normal {2}, ORMH {3}\nProjected editor scratch {4} bytes\nProjected palette source {5} bytes\nProjected desktop palette payload {6} bytes\nDisconnected outputs use defaults.{7}"),
			Freshness, FText::FromString(Result.Spec.BaseColor.Size.ToString()),
			FText::FromString(Result.Spec.Normal.Size.ToString()), FText::FromString(Result.Spec.ORMH.Size.ToString()),
			FText::AsNumber(Result.EstimatedScratchBytes), FText::AsNumber(Result.EstimatedPaletteSourceBytes),
			FText::AsNumber(Result.EstimatedPaletteCookedBytes), Defaults));
	return FReply::Handled();
}

FReply FVoxelLandSurfaceMaterialDetails::Bake(TWeakObjectPtr<UVoxelLandSurfaceMaterial> Surface)
{
	if (Surface.IsValid())
	{
		FScopedSlowTask Progress(1.0f, LOCTEXT("Baking", "Capturing the surface material"));
		Progress.MakeDialog(true);
		Progress.EnterProgressFrame();
		FText Error;
		struct FCancelOnRequest
		{
			FScopedSlowTask& Task;
			bool operator()() const { return Task.ShouldCancel(); }
		};
		const FCancelOnRequest IsCancelled{Progress};
		if (!FVoxelLandSurfaceMaterialBaker::Bake(*Surface, Error, IsCancelled))
		{
			FMessageDialog::Open(EAppMsgType::Ok, Error);
		}
	}
	return FReply::Handled();
}

FReply FVoxelLandSurfaceMaterialDetails::Preview(TWeakObjectPtr<UVoxelLandSurfaceMaterial> Surface)
{
	FText Error;
	if (Surface.IsValid() && !FVoxelLandSurfaceMaterialPreview::Open(*Surface, Error))
	{
		FMessageDialog::Open(EAppMsgType::Ok, Error);
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
