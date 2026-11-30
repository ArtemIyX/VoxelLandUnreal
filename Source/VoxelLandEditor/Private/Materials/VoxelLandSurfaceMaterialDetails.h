#pragma once

#include "IDetailCustomization.h"
#include "Layout/Visibility.h"

class FReply;
class UVoxelLandSurfaceMaterial;

class FVoxelLandSurfaceMaterialDetails final : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:
	static FReply Validate(TWeakObjectPtr<UVoxelLandSurfaceMaterial> Surface);
	static FReply Bake(TWeakObjectPtr<UVoxelLandSurfaceMaterial> Surface);
	static FReply Preview(TWeakObjectPtr<UVoxelLandSurfaceMaterial> Surface);
	static EVisibility MaterialControlsVisibility(TWeakObjectPtr<UVoxelLandSurfaceMaterial> Surface);
};
