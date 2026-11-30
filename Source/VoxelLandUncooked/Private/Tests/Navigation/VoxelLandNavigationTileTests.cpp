#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Reverse.h"
#include "Async/Async.h"
#include "Data/Field/Chunks/VoxelLandChunkData.h"
#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "Data/Terrain/ChunkLocal/VoxelLandChunkLocalTerrainConfig.h"
#include "Generation/Collision/VoxelLandCollisionField.h"
#include "Generation/Navigation/VoxelLandNavigationTileExtractor.h"
#include "../TerrainOverlay/Filters/VoxelLandTerrainRegionFilterTestFixture.h"
#include "Misc/AutomationTest.h"

namespace VoxelLandNavigationTests
{
using EStatus = EVoxelLandNavigationTileStatus;
using FExtractor = FVoxelLandNavigationTileExtractor;
using FTileGeometry = FVoxelLandNavigationTileGeometry;
using FLayout = FVoxelLandNavigationTileLayout;
using FChunkMap = FVoxelLandCollisionField::FChunkMap;
constexpr double VoxelSizeCm = 100.0;
constexpr int32 Units = FLayout::QuantizationUnitsPerCell;

FVoxelLandNavigationTileRequest MakeRequest()
{
	FVoxelLandNavigationTileRequest Request;
	Request.GridOrigin = FInt64Point(-8, -8);
	Request.TileSizeCells = 16;
	Request.BorderCells = 2;
	Request.MinZ = -8;
	Request.MaxZ = 8;
	Request.GenerationFingerprint = 0x123456789abcdef0ull;
	return Request;
}

bool Resolve(FAutomationTestBase& Test, const FVoxelLandNavigationTileRequest& Request, FLayout& Layout)
{
	const FVoxelLandNavigationTileResult Result = FExtractor::Resolve(Request, VoxelSizeCm, Layout);
	if (Result.Status != EStatus::Ready)
	{
		Test.AddError(Result.Error);
	}
	return Test.TestTrue(TEXT("Resolve aligned logical tile"), Result.Status == EStatus::Ready);
}

bool GatherKeys(FAutomationTestBase& Test, const FLayout& Layout, TArray<FVoxelLandChunkKey>& Out)
{
	const FVoxelLandCollisionField EmptyField(VoxelSizeCm, {});
	const FVoxelLandNavigationTileResult Result = FExtractor::CollectSourceKeys(EmptyField, Layout, Out);
	return Test.TestTrue(TEXT("Collect nonempty source footprint"), Result.Status == EStatus::Ready && !Out.IsEmpty());
}

FVoxelLandCollisionField::FChunkPtr MakeChunk(
	const FVoxelLandChunkKey& Key, TFunctionRef<int32(const FIntVector&)> Density)
{
	const TSharedRef<FVoxelLandChunkData, ESPMode::ThreadSafe> Chunk =
		MakeShared<FVoxelLandChunkData, ESPMode::ThreadSafe>();
	Chunk->Key = Key;
	Chunk->Density.Reserve(FVoxelLandChunkData::SampleCount);
	const FIntVector Base = Key.Coordinate * FVoxelLandChunkData::Cells;
	constexpr int32 End = FVoxelLandChunkData::SamplesPerAxis - 1;
	for (int32 Z = -1; Z < End; ++Z)
	{
		for (int32 Y = -1; Y < End; ++Y)
		{
			for (int32 X = -1; X < End; ++X)
			{
				const int32 Sample = Density(Base + FIntVector(X, Y, Z));
				Chunk->Density.Add(static_cast<int16>(FMath::Clamp(Sample, int32(MIN_int16), int32(MAX_int16))));
			}
		}
	}
	return Chunk;
}

FChunkMap MakeChunks(TConstArrayView<FVoxelLandChunkKey> Keys, TFunctionRef<int32(const FIntVector&)> Density)
{
	FChunkMap Chunks;
	for (const FVoxelLandChunkKey& Key : Keys)
	{
		Chunks.Add(Key, MakeChunk(Key, Density));
	}
	return Chunks;
}

bool Extract(
	FAutomationTestBase& Test, const FVoxelLandCollisionField& Field, const FLayout& Layout, FTileGeometry& Geometry)
{
	const FVoxelLandNavigationTileResult Result = FExtractor::Extract(Field, Layout, Geometry, [] { return false; });
	if (Result.Status != EStatus::Ready)
	{
		Test.AddError(Result.Error);
	}
	return Test.TestTrue(TEXT("Completed field exports a nonempty tile"), Result.Status == EStatus::Ready);
}

bool CheckIndexedSurface(FAutomationTestBase& Test, const FTileGeometry& Geometry, const FVector3d& AirDirection,
	double* OutCoreArea = nullptr)
{
	if (!Test.TestTrue(TEXT("A reader receives separate complete triangles for core and padding"),
			Geometry.GeometryHash != 0 && Geometry.Layout.ContentKey != 0 && Geometry.CoreIndexCount > 0
				&& Geometry.CoreIndexCount < Geometry.Indices.Num() && Geometry.CoreIndexCount % 3 == 0
				&& Geometry.Indices.Num() % 3 == 0))
	{
		return false;
	}
	double CoreArea = 0.0;
	for (int32 I = 0; I < Geometry.Indices.Num(); I += 3)
	{
		const uint32 A = Geometry.Indices[I];
		const uint32 B = Geometry.Indices[I + 1];
		const uint32 C = Geometry.Indices[I + 2];
		const uint32 VertexCount = static_cast<uint32>(Geometry.VerticesQ.Num());
		if (A >= VertexCount || B >= VertexCount || C >= VertexCount)
		{
			Test.AddError(TEXT("Independent tile reader encountered an out-of-range vertex index."));
			return false;
		}
		const FVector3d P = Geometry.GetLocalVertexCm(A);
		const FVector3d Normal =
			FVector3d::CrossProduct(Geometry.GetLocalVertexCm(B) - P, Geometry.GetLocalVertexCm(C) - P);
		if (Normal.ContainsNaN() || FVector3d::DotProduct(Normal, AirDirection) <= 0.0)
		{
			Test.AddError(TEXT("Independent tile reader encountered a degenerate or reversed face."));
			return false;
		}
		if (I < Geometry.CoreIndexCount)
		{
			CoreArea += 0.5 * Normal.Size();
		}
	}
	if (OutCoreArea)
	{
		*OutCoreArea = CoreArea;
	}
	return true;
}

FIntVector GlobalVertex(const FTileGeometry& Geometry, int32 Index)
{
	const FInt64Vector Origin = Geometry.Layout.OriginLattice * int64(Units);
	return FIntVector(Origin) + Geometry.VerticesQ[Index];
}

TSet<FIntPoint> SeamSegments(const FTileGeometry& Geometry, int32 SeamAxis, int32 CoordinateQ)
{
	TSet<FIntPoint> Segments;
	const int32 Along = 1 - SeamAxis;
	for (int32 Index = 0; Index < Geometry.CoreIndexCount; Index += 3)
	{
		for (int32 Edge = 0; Edge < 3; ++Edge)
		{
			const FIntVector A = GlobalVertex(Geometry, Geometry.Indices[Index + Edge]);
			const FIntVector B = GlobalVertex(Geometry, Geometry.Indices[Index + (Edge + 1) % 3]);
			if (A[SeamAxis] == CoordinateQ && B[SeamAxis] == CoordinateQ && A[Along] != B[Along])
			{
				Segments.Add(FIntPoint(FMath::Min(A[Along], B[Along]), FMath::Max(A[Along], B[Along])));
			}
		}
	}
	return Segments;
}

bool CompareSeam(FAutomationTestBase& Test, const FTileGeometry& A, const FTileGeometry& B, int32 Axis, int32 Boundary)
{
	// Dual vertices sit half a sampling step before the shared primal edge origin.
	const int32 CoordinateQ = Boundary * Units - A.Layout.SampleStride * Units / 2;
	const TSet<FIntPoint> AEdges = SeamSegments(A, Axis, CoordinateQ);
	const TSet<FIntPoint> BEdges = SeamSegments(B, Axis, CoordinateQ);
	const int32 ExpectedCount = A.Layout.Request.TileSizeCells / A.Layout.SampleStride;
	bool bMatches = AEdges.Num() == ExpectedCount && BEdges.Num() == ExpectedCount;
	for (const FIntPoint& Segment : AEdges)
	{
		bMatches &= BEdges.Contains(Segment);
	}
	return Test.TestTrue(TEXT("Adjacent tile cores share exactly one uninterrupted edge row"), bMatches);
}

bool SameGeometry(const FTileGeometry& A, const FTileGeometry& B)
{
	return A.Layout.ContentKey == B.Layout.ContentKey && A.GeometryHash == B.GeometryHash
		&& A.CoreIndexCount == B.CoreIndexCount && A.VerticesQ == B.VerticesQ && A.Indices == B.Indices;
}

using FGeneratorPtr = TSharedPtr<const FVoxelLandGenerator, ESPMode::ThreadSafe>;

FGeneratorPtr CreateGenerator(bool bHeight, bool bFinite, FString& Error)
{
	FVoxelLandGeneratorSettings Settings;
	Settings.Profile.VoxelSizeCm = VoxelSizeCm;
	FVoxelLandProgramDraft Draft;
	Draft.FormatVersion = FVoxelLandProgramDraft::CurrentFormatVersion;
	Draft.RegisterCount = 1;
	FVoxelLandInstruction Load;
	Load.Op = bHeight ? EVoxelLandOpcode::LoadConstant : EVoxelLandOpcode::LoadZ;
	if (bHeight)
	{
		Draft.Constants = {0.f};
	}
	FVoxelLandInstruction Store;
	Store.Op = EVoxelLandOpcode::StoreDensity;
	Draft.Instructions = {Load, Store};
	if (const FVoxelLandError Failure = FVoxelLandProgram::Validate(Draft, Settings.Program))
	{
		Error = Failure.Message;
		return {};
	}
	FGeneratorPtr Generator;
	if (bHeight && bFinite)
	{
		constexpr int32 CellsPerAxis = 4;
		TArray<int32> Heights;
		Heights.Init(25 * 256, FMath::Square(CellsPerAxis + 1));
		TSharedPtr<const FVoxelLandM4HeightGrid, ESPMode::ThreadSafe> Grid;
		if (!FVoxelLandM4HeightGrid::Create(-6400, -6400, CellsPerAxis, CellsPerAxis, 3200, Heights, Grid))
		{
			Error = TEXT("Could not create the deterministic height grid.");
			return {};
		}
		Error = FVoxelLandM6SphereTestFixture::CreateGenerator(Settings, Grid, false, Generator).Message;
		return Generator;
	}
	if (bHeight)
	{
		FVoxelLandM4UnlimitedConfig Config;
		Config.BaseQ8 = 25 * 256;
		if (const FVoxelLandError Failure = FVoxelLandGenerator::Create(Settings, Config.AuthoredHeightGenerator))
		{
			Error = Failure.Message;
			return {};
		}
		Error = FVoxelLandGenerator::CreateM4Unlimited(Settings, Config, Generator).Message;
		return Generator;
	}
	if (bFinite)
	{
		FVoxelLandDensityBounds& Bounds = Settings.DirectDensityBounds.Emplace();
		Bounds.MinChunk = FIntVector(-2);
		Bounds.MaxChunkExclusive = FIntVector(2);
	}
	Error = FVoxelLandGenerator::Create(Settings, Generator).Message;
	return Generator;
}

FString GenerateChunks(const FVoxelLandGenerator& Generator, TConstArrayView<FVoxelLandChunkKey> Keys, FChunkMap& Map)
{
	TUniquePtr<FVoxelLandWorkerContext> Worker;
	if (const FVoxelLandError Failure = Generator.CreateWorker(Worker))
	{
		return Failure.Message;
	}
	for (const FVoxelLandChunkKey& Key : Keys)
	{
		FVoxelLandCollisionField::FChunkPtr Chunk;
		if (const FVoxelLandError Failure = Generator.GenerateChunk(Key, *Worker, Chunk))
		{
			return Failure.Message;
		}
		if (!Chunk.IsValid())
		{
			return TEXT("Generator returned no immutable source data.");
		}
		Map.Add(Key, MoveTemp(Chunk));
	}
	return {};
}
}

class FVoxelLandNavigationResolutionFixture final
{
public:
	static int32 NarrowSlot(const FIntVector& Point)
	{
		constexpr int32 DensityUnits = 1024;
		constexpr int32 AirColumnX = 1;
		const int32 Ground = DensityUnits * Point.Z - DensityUnits / 4;
		const int32 Slot = DensityUnits / 2 - DensityUnits * FMath::Abs(Point.X - AirColumnX);
		return FMath::Max(Ground, Slot);
	}

	static bool HasUpwardTriangleAtSlot(const FVoxelLandNavigationTileGeometry& Geometry)
	{
		using namespace VoxelLandNavigationTests;
		using FVertexIndex = uint32;
		constexpr int32 ProbeX = Units + Units / 8;
		for (int32 Offset = 0; Offset < Geometry.CoreIndexCount; Offset += 3)
		{
			const FVertexIndex* Indices = Geometry.Indices.GetData() + Offset;
			const FIntVector A = GlobalVertex(Geometry, static_cast<int32>(Indices[0]));
			const FIntVector B = GlobalVertex(Geometry, static_cast<int32>(Indices[1]));
			const FIntVector C = GlobalVertex(Geometry, static_cast<int32>(Indices[2]));
			const FVector3d Normal = FVector3d::CrossProduct(FVector3d(B - A), FVector3d(C - A));
			if (Normal.Z > 0.0 && FMath::Min3(A.X, B.X, C.X) < ProbeX && FMath::Max3(A.X, B.X, C.X) > ProbeX)
			{
				return true;
			}
		}
		return false;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandNavigationResolutionTest, "VoxelLand.Navigation.ResolutionTradeoff",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FVoxelLandNavigationResolutionTest::RunTest(const FString&)
{
	using namespace VoxelLandNavigationTests;
	FVoxelLandNavigationTileRequest Request = MakeRequest();
	FLayout Fine;
	FLayout Coarse;
	TArray<FVoxelLandChunkKey> Keys;
	TArray<FVoxelLandChunkKey> CoarseKeys;
	if (!Resolve(*this, Request, Fine) || !GatherKeys(*this, Fine, Keys))
	{
		return false;
	}
	Request.SampleLOD = 1;
	if (!Resolve(*this, Request, Coarse) || !GatherKeys(*this, Coarse, CoarseKeys))
	{
		return false;
	}
	for (const FVoxelLandChunkKey& Key : CoarseKeys)
	{
		Keys.AddUnique(Key);
	}
	const FVoxelLandCollisionField Field(
		VoxelSizeCm, MakeChunks(Keys, FVoxelLandNavigationResolutionFixture::NarrowSlot));
	FTileGeometry FineGeometry;
	FTileGeometry CoarseGeometry;
	if (!Extract(*this, Field, Fine, FineGeometry) || !Extract(*this, Field, Coarse, CoarseGeometry))
	{
		return false;
	}
	TestFalse(TEXT("LOD 0 preserves a slot between adjacent walking surfaces"),
		FVoxelLandNavigationResolutionFixture::HasUpwardTriangleAtSlot(FineGeometry));
	TestTrue(TEXT("LOD 1 can bridge a slot narrower than its sample lattice"),
		FVoxelLandNavigationResolutionFixture::HasUpwardTriangleAtSlot(CoarseGeometry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandNavigationGeometryTest, "VoxelLand.Navigation.TileGeometry",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FVoxelLandNavigationGeometryTest::RunTest(const FString&)
{
	using namespace VoxelLandNavigationTests;
	FLayout Layout;
	TArray<FVoxelLandChunkKey> Keys;
	if (!Resolve(*this, MakeRequest(), Layout) || !GatherKeys(*this, Layout, Keys))
	{
		return false;
	}

	const FVoxelLandCollisionField Flat(
		VoxelSizeCm, MakeChunks(Keys, [](const FIntVector& P) { return 1024 * P.Z - 256; }));
	FTileGeometry Geometry;
	double Area = 0.0;
	if (!Extract(*this, Flat, Layout, Geometry) || !CheckIndexedSurface(*this, Geometry, FVector3d(0, 0, 1), &Area))
	{
		return false;
	}
	TestEqual(TEXT("Fractional plane covers the full core area exactly once"), Area, FMath::Square(16 * VoxelSizeCm));
	const int32 HeightQ = (1 - 4 * static_cast<int32>(Layout.OriginLattice.Z)) * Units / 4;
	for (const FIntVector& Vertex : Geometry.VerticesQ)
	{
		if (Vertex.Z != HeightQ)
		{
			AddError(TEXT("A fractional flat plane vertex left the exact analytic height."));
			return false;
		}
	}

	const FVoxelLandCollisionField Ramp(
		VoxelSizeCm, MakeChunks(Keys, [](const FIntVector& P) { return 1024 * P.Z - 512 * P.X - 256; }));
	if (!Extract(*this, Ramp, Layout, Geometry) || !CheckIndexedSurface(*this, Geometry, FVector3d(-0.5, 0, 1)))
	{
		return false;
	}
	for (int32 Index = 0; Index < Geometry.VerticesQ.Num(); ++Index)
	{
		const FIntVector Point = GlobalVertex(Geometry, Index);
		if (FMath::Abs(2 * Point.Z - Point.X - Units / 2) > 4)
		{
			AddError(TEXT("A ramp vertex does not lie on the analytic plane within quantization precision."));
			return false;
		}
	}

	const FVoxelLandCollisionField Wall(
		VoxelSizeCm, MakeChunks(Keys, [](const FIntVector& P) { return 1024 * P.X + 256; }));
	return Extract(*this, Wall, Layout, Geometry) && CheckIndexedSurface(*this, Geometry, FVector3d(1, 0, 0));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandNavigationReadinessTest, "VoxelLand.Navigation.Readiness",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FVoxelLandNavigationReadinessTest::RunTest(const FString&)
{
	using namespace VoxelLandNavigationTests;
	FVoxelLandNavigationTileRequest Request = MakeRequest();
	FLayout Layout;
	TArray<FVoxelLandChunkKey> Keys;
	if (!Resolve(*this, Request, Layout) || !GatherKeys(*this, Layout, Keys))
	{
		return false;
	}

	FTileGeometry Prior;
	Prior.Layout = Layout;
	Prior.GeometryHash = 123;
	Prior.VerticesQ = {FIntVector(1, 2, 3)};
	Prior.Indices = {0};
	FTileGeometry Out = Prior;
	FChunkMap Incomplete = MakeChunks(Keys, [](const FIntVector& P) { return 1024 * P.Z - 256; });
	const FVoxelLandChunkKey Missing = Keys.Last();
	Incomplete.Remove(Missing);
	const FVoxelLandCollisionField Partial(VoxelSizeCm, MoveTemp(Incomplete));
	const FVoxelLandNavigationTileResult Pending = FExtractor::Extract(Partial, Layout, Out, [] { return false; });
	TestTrue(TEXT("A missing padded owner returns Pending and names its canonical source"),
		Pending.Status == EStatus::Pending && Pending.MissingSourceKey.IsSet()
			&& Pending.MissingSourceKey.GetValue() == Missing);
	TestTrue(TEXT("Pending extraction leaves the caller output unchanged"), SameGeometry(Prior, Out));
	for (const int32 Value : {-1024, 1024})
	{
		const FVoxelLandCollisionField Uniform(
			VoxelSizeCm, MakeChunks(Keys, [Value](const FIntVector&) { return Value; }));
		TestTrue(TEXT("Fully solid and fully air completed tiles are ReadyEmpty"),
			FExtractor::Extract(Uniform, Layout, Out, [] { return false; }).Status == EStatus::ReadyEmpty
				&& Out.CoreIndexCount == 0 && Out.Indices.IsEmpty() && Out.VerticesQ.IsEmpty()
				&& Out.GeometryHash != 0);
	}

	const FVoxelLandCollisionField Flat(
		VoxelSizeCm, MakeChunks(Keys, [](const FIntVector& P) { return 1024 * P.Z - 256; }));
	Out = Prior;
	int32 Polls = 0;
	TestTrue(TEXT("Extraction polls cancellation while reading the field"),
		FExtractor::Extract(Flat, Layout, Out, [&Polls] { return ++Polls == 4; }).Status == EStatus::Cancelled);
	TestTrue(TEXT("Cancelled extraction preserves the caller output"), SameGeometry(Prior, Out));

	FLayout Unchanged = Layout;
	Request.SampleLOD = 2;
	TestTrue(TEXT("Unsupported LOD reports a specific outcome"),
		FExtractor::Resolve(Request, VoxelSizeCm, Unchanged).Status == EStatus::UnsupportedResolution);
	Request.SampleLOD = 1;
	Request.GridOrigin.X += 1;
	TestTrue(TEXT("Misaligned coarse origin is invalid"),
		FExtractor::Resolve(Request, VoxelSizeCm, Unchanged).Status == EStatus::Failed);
	Request = MakeRequest();
	Request.GridOrigin.Y = MAX_int64;
	TestTrue(TEXT("Overflowing logical grid origin is rejected"),
		FExtractor::Resolve(Request, VoxelSizeCm, Unchanged).Status == EStatus::Failed);
	Request = MakeRequest();
	Request.BorderCells = FExtractor::MaxBorderCells + 1;
	TestTrue(TEXT("Oversized border is rejected before allocation"),
		FExtractor::Resolve(Request, VoxelSizeCm, Unchanged).Status == EStatus::BudgetRefused);
	Request = MakeRequest();
	Request.Domain = FVoxelLandNavigationLatticeBounds{FInt64Vector(64), FInt64Vector(96)};
	TestTrue(TEXT("An explicitly disjoint zone reports OutsideDomain"),
		FExtractor::Resolve(Request, VoxelSizeCm, Unchanged).Status == EStatus::OutsideDomain);
	TestEqual(TEXT("Unaccepted requests leave the previous layout intact"), Unchanged.ContentKey, Layout.ContentKey);

	Request = MakeRequest();
	Request.GridOrigin = FInt64Point(96, 96);
	if (!Resolve(*this, Request, Unchanged))
	{
		return false;
	}
	FVoxelLandDensityBounds FiniteBox;
	FiniteBox.MinChunk = FIntVector::ZeroValue;
	FiniteBox.MaxChunkExclusive = FIntVector(1);
	const FVoxelLandCollisionField Exterior(VoxelSizeCm, {}, FiniteBox);
	TestTrue(TEXT("Proven direct-density exterior is OutsideDomain without needing a source pin"),
		FExtractor::Extract(Exterior, Unchanged, Out, [] { return false; }).Status == EStatus::OutsideDomain);
	return TestTrue(TEXT("Outside extraction leaves the caller output unchanged"), SameGeometry(Prior, Out));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandNavigationSeamsTest, "VoxelLand.Navigation.Seams",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FVoxelLandNavigationSeamsTest::RunTest(const FString&)
{
	using namespace VoxelLandNavigationTests;
	const FIntPoint Tiles[] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
	for (const uint8 Lod : {uint8(0), uint8(1)})
	{
		FLayout Layouts[4];
		FTileGeometry Results[4];
		TSet<FVoxelLandChunkKey> Needed;
		FVoxelLandNavigationTileRequest Request = MakeRequest();
		Request.GridOrigin = FInt64Point(-32, -32);
		Request.TileSizeCells = 32;
		Request.SampleLOD = Lod;
		for (int32 I = 0; I < UE_ARRAY_COUNT(Tiles); ++I)
		{
			Request.Tile = Tiles[I];
			TArray<FVoxelLandChunkKey> Keys;
			if (!Resolve(*this, Request, Layouts[I]) || !GatherKeys(*this, Layouts[I], Keys))
			{
				return false;
			}
			for (const FVoxelLandChunkKey& Key : Keys)
			{
				Needed.Add(Key);
			}
		}
		TArray<FVoxelLandChunkKey> Ordered = Needed.Array();
		const auto Plane = [](const FIntVector& P) {
			return 1024 * P.Z - 256;
		};
		const FVoxelLandCollisionField First(VoxelSizeCm, MakeChunks(Ordered, Plane));
		for (int32 I = 0; I < UE_ARRAY_COUNT(Tiles); ++I)
		{
			if (!Extract(*this, First, Layouts[I], Results[I]))
			{
				return false;
			}
			const int32 Side = Request.TileSizeCells / Layouts[I].SampleStride;
			TestEqual(
				TEXT("Each owned quad contributes exactly two triangles"), Results[I].CoreIndexCount, 6 * Side * Side);
		}
		CompareSeam(*this, Results[0], Results[1], 0, 0);
		CompareSeam(*this, Results[2], Results[3], 0, 0);
		CompareSeam(*this, Results[0], Results[2], 1, 0);
		CompareSeam(*this, Results[1], Results[3], 1, 0);
		const int32 Corner = -Layouts[0].SampleStride * Units / 2;
		for (const FTileGeometry& Geometry : Results)
		{
			bool bOwnsCorner = false;
			for (int32 I = 0; I < Geometry.CoreIndexCount; ++I)
			{
				bOwnsCorner |= GlobalVertex(Geometry, Geometry.Indices[I]) == FIntVector(Corner, Corner, Units / 4);
			}
			TestTrue(TEXT("All four neighboring cores meet at the identical quantized corner"), bOwnsCorner);
		}
		Algo::Reverse(Ordered);
		const FVoxelLandCollisionField Reversed(VoxelSizeCm, MakeChunks(Ordered, Plane));
		for (int32 I = UE_ARRAY_COUNT(Tiles) - 1; I >= 0; --I)
		{
			FTileGeometry Repeated;
			if (!Extract(*this, Reversed, Layouts[I], Repeated))
			{
				return false;
			}
			TestTrue(TEXT("Reversed source and request order preserve exact geometry and identity"),
				SameGeometry(Results[I], Repeated));
		}
	}
	return true;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FVoxelLandNavigationGeneratedTest, "VoxelLand.Navigation.Generated",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

void FVoxelLandNavigationGeneratedTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {
		TEXT("Finite.Height"), TEXT("Infinite.Height"), TEXT("Finite.DirectDensity"), TEXT("Infinite.DirectDensity")};
	Commands = Names;
}

bool FVoxelLandNavigationGeneratedTest::RunTest(const FString& Parameters)
{
	using namespace VoxelLandNavigationTests;
	FString Failure;
	const bool bHeight = Parameters.EndsWith(TEXT("Height"));
	const bool bFinite = Parameters.StartsWith(TEXT("Finite"));
	const FGeneratorPtr Generator = Async(EAsyncExecution::Thread, [bHeight, bFinite, &Failure] {
		return CreateGenerator(bHeight, bFinite, Failure);
	}).Get();
	if (!TestTrue(TEXT("Build the selected real generator"), Generator.IsValid()))
	{
		AddError(Failure);
		return false;
	}
	FVoxelLandNavigationTileRequest Request = MakeRequest();
	Request.TileSizeCells = 8;
	FLayout LeftLayout;
	FLayout RightLayout;
	TArray<FVoxelLandChunkKey> Keys;
	TArray<FVoxelLandChunkKey> RightKeys;
	if (!Resolve(*this, Request, LeftLayout) || !GatherKeys(*this, LeftLayout, Keys))
	{
		return false;
	}
	Request.Tile.X = 1;
	if (!Resolve(*this, Request, RightLayout) || !GatherKeys(*this, RightLayout, RightKeys))
	{
		return false;
	}
	for (const FVoxelLandChunkKey& Key : RightKeys)
	{
		Keys.AddUnique(Key);
	}
	FChunkMap Chunks;
	Failure = Async(EAsyncExecution::Thread, [&Generator, &Keys, &Chunks] {
		return GenerateChunks(*Generator, Keys, Chunks);
	}).Get();
	if (!Failure.IsEmpty())
	{
		AddError(Failure);
		return false;
	}
	const FVoxelLandCollisionField Field(VoxelSizeCm, MoveTemp(Chunks), Generator->GetDirectDensityBounds());
	FTileGeometry Left;
	FTileGeometry Right;
	return Extract(*this, Field, LeftLayout, Left) && Extract(*this, Field, RightLayout, Right)
		&& CheckIndexedSurface(*this, Left, FVector3d(0, 0, 1)) && CheckIndexedSurface(*this, Right, FVector3d(0, 0, 1))
		&& CompareSeam(*this, Left, Right, 0, 0);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandNavigationCompletedFilterTest, "VoxelLand.Navigation.CompletedFilterSeam",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FVoxelLandNavigationCompletedFilterTest::RunTest(const FString&)
{
	using namespace VoxelLandNavigationTests;
	using FFilter = FVoxelLandM6RegionFilterTestFixture;
	FLayout Layouts[2][2];
	TArray<FVoxelLandChunkKey> Keys;
	for (uint8 Lod = 0; Lod < 2; ++Lod)
	{
		FVoxelLandNavigationTileRequest Request = MakeRequest();
		Request.GridOrigin = FInt64Point(-8, 0);
		Request.TileSizeCells = 8;
		Request.BorderCells = 4;
		Request.SampleLOD = Lod;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			Request.Tile.X = Side;
			TArray<FVoxelLandChunkKey> Source;
			if (!Resolve(*this, Request, Layouts[Lod][Side]) || !GatherKeys(*this, Layouts[Lod][Side], Source))
			{
				return false;
			}
			for (const FVoxelLandChunkKey& Key : Source)
			{
				Keys.AddUnique(Key);
			}
		}
	}

	FChunkMap Forward;
	FChunkMap Reversed;
	const FString Error = Async(EAsyncExecution::Thread, [&Keys, &Forward, &Reversed]() -> FString {
		FVoxelLandGeneratorSettings Settings;
		FFilter::FGridPtr Grid;
		if (!FFilter::FFixture::CreateInputs(25, Settings, Grid))
		{
			return TEXT("Could not prepare the completed-filter height fixture.");
		}
		FVoxelLandM6Stamp Stamp;
		Stamp.Id = FGuid(0x4d36, 3, 1, 11);
		Stamp.OriginCm = FInt64Vector(0, 150, 25);
		Stamp.RadiusCm = 425;
		Settings.M6Stamps.Stamps = MakeArrayView(&Stamp, 1);
		Settings.M6Redistance.bEnabled = true;
		Settings.M6Redistance.BandVoxels = 2;
		const FVoxelLandM6FilterStage Smooth = FFilter::Stage(
			11, EVoxelLandM6FilterKind::Smooth, FInt64Vector(-400, -100, -300), FInt64Vector(400, 400, 600), 18000);
		FGeneratorPtr Generator;
		if (!FFilter::CreateFinite(Settings, Grid, MakeArrayView(&Smooth, 1), false, Generator))
		{
			return TEXT("Could not create the finite terrain generator with an active smooth filter.");
		}
		const FString ForwardError = GenerateChunks(*Generator, Keys, Forward);
		if (!ForwardError.IsEmpty())
		{
			return ForwardError;
		}
		Algo::Reverse(Keys);
		return GenerateChunks(*Generator, Keys, Reversed);
	}).Get();
	if (!Error.IsEmpty())
	{
		AddError(Error);
		return false;
	}
	const FVoxelLandCollisionField First(VoxelSizeCm, MoveTemp(Forward));
	const FVoxelLandCollisionField Second(VoxelSizeCm, MoveTemp(Reversed));
	double Density = 0.0;
	TestTrue(TEXT("Completed terrain adds solid geometry above the original height plane at the seam"),
		First.Sample(FVector3d(0, 150, 225), Density) == EVoxelLandCollisionFieldStatus::Available && Density < 0.0);

	const auto SeamTriangles = [](const FTileGeometry& Geometry) {
		TArray<FString> Triangles;
		for (int32 Index = 0; Index < Geometry.Indices.Num(); Index += 3)
		{
			const FIntVector A = GlobalVertex(Geometry, Geometry.Indices[Index]);
			const FIntVector B = GlobalVertex(Geometry, Geometry.Indices[Index + 1]);
			const FIntVector C = GlobalVertex(Geometry, Geometry.Indices[Index + 2]);
			// The two padded tiles overlap by four cells on either side.
			if (FMath::Abs(A.X + B.X + C.X) < 6 * Units)
			{
				Triangles.Add(A.ToString() + TEXT("|") + B.ToString() + TEXT("|") + C.ToString());
			}
		}
		Triangles.Sort();
		return Triangles;
	};

	for (uint8 Lod = 0; Lod < 2; ++Lod)
	{
		FTileGeometry Tiles[2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			FTileGeometry Repeated;
			if (!Extract(*this, First, Layouts[Lod][Side], Tiles[Side])
				|| !Extract(*this, Second, Layouts[Lod][Side], Repeated))
			{
				return false;
			}
			TestTrue(TEXT("Regenerating filtered source chunks in reverse order preserves exact geometry and keys"),
				SameGeometry(Tiles[Side], Repeated));
		}
		const TArray<FString> Left = SeamTriangles(Tiles[0]);
		const TArray<FString> Right = SeamTriangles(Tiles[1]);
		TestTrue(TEXT("Both tiles export identical oriented triangles through their filtered seam overlap"),
			!Left.IsEmpty() && Left == Right);
	}
	return true;
}

#endif
