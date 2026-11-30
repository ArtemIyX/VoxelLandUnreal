#include "Rendering/Components/VoxelLandChunkComponent.h"
#include "Rendering/Materials/VoxelLandTerrainMaterial.h"
#include "DynamicMeshBuilder.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Engine.h"
#include "LocalVertexFactory.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "RenderingThread.h"
#include "RHIResourceUtils.h"
#include "SceneManagement.h"
#include "StaticMeshResources.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#if WITH_EDITOR
#include "Rendering/Diagnostics/VoxelLandPreviewUploadObservation.h"
#endif

class FVoxelLandChunkComponentInternals final
{
public:
	class FVoxelLandIndexBuffer final : public FIndexBuffer
	{
	public:
		TArray<uint32> Indices;

		virtual void InitRHI(FRHICommandListBase& RHICmdList) override
		{
			IndexBufferRHI = UE::RHIResourceUtils::CreateIndexBufferFromArray(RHICmdList, TEXT("VoxelLandChunkIndices"),
				EBufferUsageFlags::Static | EBufferUsageFlags::ShaderResource, MakeConstArrayView(Indices));
		}
	};

	class FVoxelLandChunkProxy final : public FPrimitiveSceneProxy
	{
	public:
		FVoxelLandChunkProxy(
			UVoxelLandChunkComponent* Component, TSharedPtr<const FVoxelLandMeshData, ESPMode::ThreadSafe> InMesh,
			TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe> InClipmapVisibilityState
#if WITH_EDITOR
			,
			TSharedPtr<FVoxelLandPreviewUploadObservation, ESPMode::ThreadSafe> InObservation
#endif
			)
			: FPrimitiveSceneProxy(Component)
			, Mesh(MoveTemp(InMesh))
			, ClipmapVisibilityState(MoveTemp(InClipmapVisibilityState))
			, Factory(GetScene().GetFeatureLevel(), "VoxelLandChunk")
#if WITH_EDITOR
			, UploadObservation(MoveTemp(InObservation))
#endif
		{
			UMaterialInterface* Material = Component->GetMaterial(0);
			if (!Material || !Material->GetMaterial() || Material->GetMaterial()->MaterialDomain != MD_Surface)
			{
				Material = UMaterial::GetDefaultMaterial(MD_Surface);
			}
			MaterialProxy = Material->GetRenderProxy();
			Relevance = Material->GetRelevance_Concurrent(GetScene().GetShaderPlatform());
		}

		virtual ~FVoxelLandChunkProxy() override
		{
			Buffers.PositionVertexBuffer.ReleaseResource();
			Buffers.StaticMeshVertexBuffer.ReleaseResource();
			Buffers.ColorVertexBuffer.ReleaseResource();
			IndexBuffer.ReleaseResource();
			Factory.ReleaseResource();
		}

		virtual void CreateRenderThreadResources(FRHICommandListBase& RHICmdList) override
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_RenderResourceSetup);
			TArray<FDynamicMeshVertex> Vertices;
			Vertices.Reserve(Mesh->Vertices.Num());
			const bool bHasMaterialBlend =
				!Mesh->MaterialBlend.IsEmpty() && ensure(Mesh->MaterialBlend.Num() == Mesh->Vertices.Num());
			const bool bHasAmbientVisibility = !Mesh->AmbientVisibility.IsEmpty();
			for (int32 Index = 0; Index < Mesh->Vertices.Num(); ++Index)
			{
				const FVoxelLandMeshVertex& Source = Mesh->Vertices[Index];
				FDynamicMeshVertex Vertex(Source.Position);
				Vertex.TextureCoordinate[0] = Source.UV;
				const float AmbientVisibility = bHasAmbientVisibility ? Mesh->AmbientVisibility[Index] / 255.0f : 1.0f;
				Vertex.TextureCoordinate[FVoxelLandTerrainMaterial::AmbientOcclusionUVIndex] =
					FVector2f(AmbientVisibility, 0.0f);
				Vertex.Color = Source.Color;
				Vertex.SetTangents(
					Source.Tangent, FVector3f::CrossProduct(Source.Normal, Source.Tangent), Source.Normal);
				if (bHasMaterialBlend)
				{
					SetMaterialTexCoords(Vertex, Mesh->MaterialBlend[Index]);
				}
				Vertices.Add(Vertex);
			}
			constexpr uint32 MaterialTexCoords = FVoxelLandTerrainMaterial::AmbientOcclusionUVIndex + 1;
			if (bHasMaterialBlend)
			{
				Buffers.StaticMeshVertexBuffer.SetUseFullPrecisionUVs(true);
			}
			const uint32 TexCoordCount = bHasMaterialBlend || bHasAmbientVisibility ? MaterialTexCoords : 1;
			Buffers.InitFromDynamicVertex(RHICmdList, &Factory, Vertices, TexCoordCount);
			IndexBuffer.Indices = Mesh->Indices;
			IndexBuffer.InitResource(RHICmdList);
#if WITH_EDITOR
			if (UploadObservation)
			{
				UploadObservation->RecordUpload(RHICmdList);
				UploadObservation.Reset();
			}
#endif
		}

		static void SetMaterialTexCoords(FDynamicMeshVertex& Vertex, const FVoxelLandMaterialBlend& Blend)
		{
			constexpr int32 FirstSlotTexCoord = 1;
			constexpr int32 FirstWeightTexCoord = 3;
			constexpr float Normalize = 1.f / FVoxelLandMaterialBlend::WeightSum;
			for (int32 Entry = 0; Entry < FVoxelLandMaterialBlend::LayerCount; Entry += 2)
			{
				Vertex.TextureCoordinate[FirstSlotTexCoord + Entry / 2] =
					FVector2f(Blend.Slots[Entry], Blend.Slots[Entry + 1]);
				Vertex.TextureCoordinate[FirstWeightTexCoord + Entry / 2] =
					FVector2f(Blend.Weights[Entry], Blend.Weights[Entry + 1]) * Normalize;
			}
		}

		static bool IsCollisionView(const FEngineShowFlags& Flags)
		{
			// The separate Chaos proxy owns the installed collision geometry.
			return Flags.CollisionPawn || Flags.CollisionVisibility;
		}

		virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily,
			uint32 VisibilityMap, FMeshElementCollector& Collector) const override
		{
			if (!IsClipmapVisible() || IsCollisionView(ViewFamily.EngineShowFlags))
			{
				return;
			}
			const bool bWireframe =
				AllowDebugViewmodes() && ViewFamily.EngineShowFlags.Wireframe && GEngine && GEngine->WireframeMaterial;
			const FMaterialRenderProxy* DrawMaterial = MaterialProxy;
			if (bWireframe)
			{
				FColoredMaterialRenderProxy* WireframeProxy = new FColoredMaterialRenderProxy(
					GEngine->WireframeMaterial->GetRenderProxy(), FLinearColor(0.0f, 0.5f, 1.0f));
				Collector.RegisterOneFrameMaterialProxy(WireframeProxy);
				DrawMaterial = WireframeProxy;
			}
			for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
			{
				if (!(VisibilityMap & (1u << ViewIndex)))
				{
					continue;
				}
				FMeshBatch& Batch = Collector.AllocateMesh();
				Batch.VertexFactory = &Factory;
				Batch.MaterialRenderProxy = DrawMaterial;
				Batch.bWireframe = bWireframe;
				// Surface Nets triangles follow the outward density gradient. Unreal's
				// rasterizer front-face convention requires the opposite cull mode.
				Batch.ReverseCulling = !IsLocalToWorldDeterminantNegative();
				Batch.CastShadow = !bWireframe && IsShadowCast(Views[ViewIndex]);
				Batch.Type = PT_TriangleList;
				Batch.DepthPriorityGroup = SDPG_World;
				FMeshBatchElement& Element = Batch.Elements[0];
				Element.PrimitiveUniformBuffer = GetUniformBuffer();
				Element.IndexBuffer = &IndexBuffer;
				Element.FirstIndex = 0;
				Element.MinVertexIndex = 0;
				Element.MaxVertexIndex = Mesh->Vertices.Num() - 1;
				Element.NumPrimitives = Mesh->Indices.Num() / 3;
				Collector.AddMesh(ViewIndex, Batch);
			}
		}

		virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
		{
			FPrimitiveViewRelevance Result;
			if (!IsClipmapVisible() || IsCollisionView(View->Family->EngineShowFlags))
			{
				return Result;
			}
			Result.bDrawRelevance = IsShown(View);
			Result.bDynamicRelevance = true;
			Result.bShadowRelevance = IsShadowCast(View);
			Result.bRenderInMainPass = ShouldRenderInMainPass();
			Result.bRenderCustomDepth = ShouldRenderCustomDepth();
			Result.bUsesLightingChannels = GetLightingChannelMask() != GetDefaultLightingChannelMask();
			Relevance.SetPrimitiveViewRelevance(Result);
			return Result;
		}

		virtual SIZE_T GetTypeHash() const override
		{
			static size_t Unique;
			return reinterpret_cast<SIZE_T>(&Unique);
		}

		virtual uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }

	private:
		bool IsClipmapVisible() const { return !ClipmapVisibilityState || ClipmapVisibilityState->Load(); }

		TSharedPtr<const FVoxelLandMeshData, ESPMode::ThreadSafe> Mesh;
		TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe> ClipmapVisibilityState;
		FStaticMeshVertexBuffers Buffers;
		FVoxelLandIndexBuffer IndexBuffer;
		FLocalVertexFactory Factory;
#if WITH_EDITOR
		TSharedPtr<FVoxelLandPreviewUploadObservation, ESPMode::ThreadSafe> UploadObservation;
#endif
		const FMaterialRenderProxy* MaterialProxy = nullptr;
		FMaterialRelevance Relevance;
	};
};

UVoxelLandChunkComponent::UVoxelLandChunkComponent()
{
	BodyInstance.SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
	SetCastShadow(true);
}

bool UVoxelLandChunkComponent::SetMesh(TSharedPtr<const FVoxelLandMeshData, ESPMode::ThreadSafe> InMesh)
{
	check(IsInGameThread());
	if (!InMesh || InMesh->Vertices.IsEmpty() || InMesh->Indices.IsEmpty() || InMesh->Indices.Num() % 3 != 0
		|| !InMesh->Bounds.IsValid
		|| (!InMesh->AmbientVisibility.IsEmpty() && InMesh->AmbientVisibility.Num() != InMesh->Vertices.Num()))
	{
		return false;
	}
	for (uint32 Index : InMesh->Indices)
	{
		if (Index >= static_cast<uint32>(InMesh->Vertices.Num()))
		{
			return false;
		}
	}
	for (const FVoxelLandMeshVertex& Vertex : InMesh->Vertices)
	{
		if (Vertex.Position.ContainsNaN() || Vertex.Normal.ContainsNaN() || Vertex.Tangent.ContainsNaN()
			|| !InMesh->Bounds.IsInsideOrOn(Vertex.Position))
		{
			return false;
		}
	}
	Mesh = MoveTemp(InMesh);
	UpdateSingleSurfaceSlot();
	UpdateBounds();
	MarkRenderStateDirty();
	return true;
}

void UVoxelLandChunkComponent::SetClipmapVisibilityState(TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe> State)
{
	check(IsInGameThread() && !IsRegistered());
	ClipmapVisibilityState = MoveTemp(State);
}

void UVoxelLandChunkComponent::CommitClipmapVisibility(TArray<TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe>> Show,
	TArray<TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe>> Hide)
{
	check(IsInGameThread());
	if (Show.IsEmpty() && Hide.IsEmpty())
	{
		return;
	}
	ENQUEUE_RENDER_COMMAND(VoxelLandCommitClipmapVisibility)
	([Show = MoveTemp(Show), Hide = MoveTemp(Hide)](FRHICommandListImmediate&) {
		TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_CommitClipmapVisibility);
		for (const TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe>& State : Hide)
		{
			check(State.IsValid());
			State->Store(false);
		}
		for (const TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe>& State : Show)
		{
			check(State.IsValid());
			State->Store(true);
		}
	});
}

void UVoxelLandChunkComponent::ClearMesh()
{
	check(IsInGameThread());
	Mesh.Reset();
	SingleSurfaceSlot = INDEX_NONE;
	UpdateBounds();
	MarkRenderStateDirty();
}

FPrimitiveSceneProxy* UVoxelLandChunkComponent::CreateSceneProxy()
{
	if (!Mesh || Mesh->Indices.IsEmpty())
	{
		return nullptr;
	}
	return new FVoxelLandChunkComponentInternals::FVoxelLandChunkProxy(this, Mesh, ClipmapVisibilityState
#if WITH_EDITOR
		,
		MoveTemp(PreviewUploadObservation)
#endif
	);
}

#if WITH_EDITOR
void UVoxelLandChunkComponent::SetPreviewUploadObservation(
	TSharedPtr<FVoxelLandPreviewUploadObservation, ESPMode::ThreadSafe> InObservation)
{
	check(IsInGameThread());
	PreviewUploadObservation = MoveTemp(InObservation);
}
#endif

FBoxSphereBounds UVoxelLandChunkComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	if (!Mesh || !Mesh->Bounds.IsValid)
	{
		return FBoxSphereBounds(FSphere(FVector::ZeroVector, 0.f)).TransformBy(LocalToWorld);
	}
	const FBox Box(FVector(Mesh->Bounds.Min), FVector(Mesh->Bounds.Max));
	return FBoxSphereBounds(Box.ExpandBy(0.1)).TransformBy(LocalToWorld);
}

UMaterialInterface* UVoxelLandChunkComponent::GetMaterial(int32 ElementIndex) const
{
	if (ElementIndex != 0)
	{
		return nullptr;
	}
	return SingleSurfaceSlot == INDEX_NONE ? TerrainMaterial.Get() : SingleSurfaceMaterial.Get();
}

void UVoxelLandChunkComponent::SetMaterial(int32 ElementIndex, UMaterialInterface* Material)
{
	if (ElementIndex == 0)
	{
		SetTerrainMaterials(Material, nullptr, 0);
	}
}

void UVoxelLandChunkComponent::SetTerrainMaterials(
	UMaterialInterface* Material, UMaterialInterface* SingleSurface, uint8 SlotCount)
{
	check(IsInGameThread());
	if (!Material || SingleSurface == Material || SlotCount == 0)
	{
		SingleSurface = nullptr;
	}
	if (TerrainMaterial != Material || SingleSurfaceMaterial != SingleSurface || MaterialSlotCount != SlotCount)
	{
		TerrainMaterial = Material;
		SingleSurfaceMaterial = SingleSurface;
		MaterialSlotCount = SlotCount;
		UpdateSingleSurfaceSlot();
		MarkRenderStateDirty();
	}
}

void UVoxelLandChunkComponent::UpdateSingleSurfaceSlot()
{
	const int32 Slot =
		Mesh && SingleSurfaceMaterial ? FVoxelLandTerrainMaterial::FindSingleSurfaceSlot(*Mesh) : INDEX_NONE;
	const int32 PriorSlot = SingleSurfaceSlot;
	SingleSurfaceSlot = Slot < MaterialSlotCount ? Slot : INDEX_NONE;
	if (SingleSurfaceSlot != INDEX_NONE && SingleSurfaceSlot != PriorSlot)
	{
		SetCustomPrimitiveDataFloat(FVoxelLandTerrainMaterial::SingleSurfaceSlotIndex, SingleSurfaceSlot);
	}
}

void UVoxelLandChunkComponent::GetUsedMaterials(
	TArray<UMaterialInterface*>& OutMaterials, bool bGetDebugMaterials) const
{
	UMaterialInterface* Material = GetMaterial(0);
	if (!Material || !Material->GetMaterial() || Material->GetMaterial()->MaterialDomain != MD_Surface)
	{
		Material = UMaterial::GetDefaultMaterial(MD_Surface);
	}
	OutMaterials.Add(Material);
}
