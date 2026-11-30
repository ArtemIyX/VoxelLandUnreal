#if WITH_DEV_AUTOMATION_TESTS

#include "Data/Meshing/VoxelLandMaterialAppearance.h"
#include "Data/Terrain/ChunkLocal/VoxelLandChunkLocalTerrainConfig.h"
#include "Generation/DistantTerrain/VoxelLandDistantTileBuilder.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Generation/Terrain/Heightfield/VoxelLandHeightGrid.h"
#include "Async/Async.h"
#include "Misc/AutomationTest.h"

class FVoxelLandDistantTileFixture final
{
public:
	using FTile = FVoxelLandDistantTileGeometry;
	using FTilePtr = FTile::FPtr;
	using FGridPtr = TSharedPtr<const FVoxelLandM4HeightGrid, ESPMode::ThreadSafe>;

	static constexpr int32 BaseSpacing = 4;
	static constexpr int32 NormalStep = 3;
	static constexpr int64 MinX = -301;
	static constexpr int64 MinY = -139;
	static constexpr int64 MaxY = 241;

	static FString VerifyInfinite();
	static bool NeverCancel() { return false; }
	bool operator()() { return ++Polls >= 3; }

	static FVoxelLandDistantTileRequest Request(const int64 X, const int64 Y, const uint8 Lod,
		const EVoxelLandDistantTileEdge Edges = EVoxelLandDistantTileEdge::None)
	{
		FVoxelLandDistantTileRequest Out;
		Out.Key = {FInt64Point(X, Y), Lod};
		Out.BaseSpacingCm = BaseSpacing;
		Out.NormalStepCm = NormalStep;
		Out.FinerEdges = Edges;
		Out.SourceRevision = 3;
		return Out;
	}

	static FGridPtr MakeGrid()
	{
		constexpr int32 CellsX = 32;
		constexpr int32 CellsY = 20;
		constexpr int64 GridSpacing = 19;
		TArray<int32> Heights;
		Heights.Reserve((CellsX + 1) * (CellsY + 1));
		for (int32 Y = 0; Y <= CellsY; ++Y)
		{
			for (int32 X = 0; X <= CellsX; ++X)
			{
				const int32 Slope = X < CellsX / 2 ? X * 300 : 4800 + (X - CellsX / 2) * 1600;
				const int32 Ridge = X == CellsX / 2 && Y >= 8 && Y <= 12 ? 59062 : 0;
				Heights.Add(Slope + Ridge + Y * 282 - 4300);
			}
		}
		FGridPtr Grid;
		if (!FVoxelLandM4HeightGrid::Create(MinX, MinY, CellsX, CellsY, GridSpacing, Heights, Grid))
		{
			return nullptr;
		}
		return Grid;
	}

	static bool SameTile(const FTile& A, const FTile& B)
	{
		return A.Request == B.Request && A.AxisX == B.AxisX && A.AxisY == B.AxisY && A.HeightsQ8 == B.HeightsQ8
			&& A.EncodedHeights == B.EncodedHeights && A.Normals == B.Normals && A.Rim == B.Rim
			&& A.Encoding == B.Encoding && A.MinHeightCm == B.MinHeightCm && A.MaxHeightCm == B.MaxHeightCm;
	}

	// Check every fine/equal edge point against either a shared page sample or a real finer rim point.
	static bool SameXBorder(const FTile& Left, const FTile& Right)
	{
		const int32 LeftX = Left.AxisX.Num() - 2;
		const int32 RightX = 1;
		if (Left.AxisX[LeftX] != Right.AxisX[RightX] || Left.Encoding != Right.Encoding)
		{
			return false;
		}
		for (int32 Y = 1; Y < Right.AxisY.Num() - 1; ++Y)
		{
			const int64 Along = Right.AxisY[Y];
			const int32 RightIndex = Right.GetPageIndex(RightX, Y);
			if (!MatchesLeftSample(Left, Right, LeftX, Along, RightIndex))
			{
				return false;
			}
		}
		return true;
	}

private:
	static bool MatchesLeftSample(const FTile& Left, const FTile& Right, int32 LeftX, int64 Along, int32 RightIndex)
	{
		const int32 LeftY = Left.AxisY.IndexOfByKey(Along);
		if (LeftY != INDEX_NONE)
		{
			const int32 LeftIndex = Left.GetPageIndex(LeftX, LeftY);
			return Left.HeightsQ8[LeftIndex] == Right.HeightsQ8[RightIndex]
				&& Left.EncodedHeights[LeftIndex] == Right.EncodedHeights[RightIndex]
				&& Left.Normals[LeftIndex] == Right.Normals[RightIndex];
		}
		for (const FVoxelLandDistantTileRimSample& Rim : Left.Rim)
		{
			if (Rim.Edge == EVoxelLandDistantTileEdge::PositiveX && Rim.PointCm.Y == Along)
			{
				return Rim.PointCm.X == Left.AxisX[LeftX] && Rim.HeightQ8 == Right.HeightsQ8[RightIndex]
					&& Rim.EncodedHeight == Right.EncodedHeights[RightIndex] && Rim.Normal == Right.Normals[RightIndex];
			}
		}
		return false;
	}

	int32 Polls = 0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandDistantTileFiniteTest, "VoxelLand.DistantTerrain.FiniteTile",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FVoxelLandDistantTileFiniteTest::RunTest(const FString&)
{
	using F = FVoxelLandDistantTileFixture;
	FVoxelLandDistantTileKey Key;
	TestTrue(TEXT("Negative coordinates floor to their logical tile"),
		FVoxelLandDistantTileBuilder::TryMakeKey(FInt64Point(-1, -128), F::BaseSpacing, 0, Key));
	TestTrue(TEXT("Both negative points resolve to tile [-1,-1]"), Key.Coordinate == FInt64Point(-1, -1));
	TestFalse(TEXT("An overflowing logical key is refused"),
		FVoxelLandDistantTileBuilder::TryMakeKey(FInt64Point(MAX_int64, MIN_int64), F::BaseSpacing, 0, Key));
	TestTrue(TEXT("A failed key calculation preserves the previous key"), Key.Coordinate == FInt64Point(-1, -1));

	const F::FGridPtr Grid = F::MakeGrid();
	if (!TestTrue(TEXT("Completed test grid"), Grid.IsValid()))
	{
		return false;
	}
	const FVoxelLandDistantTileRequest CoarseRequest = F::Request(-1, 0, 1, EVoxelLandDistantTileEdge::PositiveX);
	F::FTilePtr EqualLeft;
	F::FTilePtr FineLow;
	F::FTilePtr FineHigh;
	F::FTilePtr Coarse;
	const FVoxelLandError Errors[] = {
		FVoxelLandDistantTileBuilder::BuildFinite(F::Request(-1, 0, 0), *Grid, EqualLeft, F::NeverCancel),
		FVoxelLandDistantTileBuilder::BuildFinite(F::Request(0, 1, 0), *Grid, FineHigh, F::NeverCancel),
		FVoxelLandDistantTileBuilder::BuildFinite(F::Request(0, 0, 0), *Grid, FineLow, F::NeverCancel),
		FVoxelLandDistantTileBuilder::BuildFinite(CoarseRequest, *Grid, Coarse, F::NeverCancel)};
	for (const FVoxelLandError& Error : Errors)
	{
		if (Error)
		{
			AddError(Error.Message);
			return false;
		}
	}

	TestTrue(TEXT("Equal spacing shares raw and encoded borders and normals"), F::SameXBorder(*EqualLeft, *FineLow));
	TestTrue(TEXT("The finer neighbor's odd border vertices match the coarse rim"), F::SameXBorder(*Coarse, *FineLow));
	TestTrue(TEXT("The clipped upper fine neighbor also matches the coarse rim"), F::SameXBorder(*Coarse, *FineHigh));
	TestEqual(TEXT("Coarse tile renders the exact off-lattice finite endpoint"), Coarse->AxisY[Coarse->AxisY.Num() - 2],
		F::MaxY);
	TestEqual(TEXT("Finite halo stays at the true world edge"), Coarse->AxisY.Last(), F::MaxY);

	F::FTilePtr Corner;
	const FVoxelLandError CornerError =
		FVoxelLandDistantTileBuilder::BuildFinite(F::Request(-3, -2, 0), *Grid, Corner, F::NeverCancel);
	if (CornerError)
	{
		AddError(CornerError.Message);
		return false;
	}
	TestEqual(TEXT("Negative finite corner preserves exact X endpoint"), Corner->AxisX[1], F::MinX);
	TestEqual(TEXT("Negative finite corner preserves exact Y endpoint"), Corner->AxisY[1], F::MinY);

	for (int32 Index = 0; Index < Coarse->HeightsQ8.Num(); ++Index)
	{
		int32 Expected = 0;
		const int32 PageWidth = Coarse->AxisX.Num();
		const bool bSampled =
			Grid->Sample(Coarse->AxisX[Index % PageWidth], Coarse->AxisY[Index / PageWidth], Expected);
		const double RawCm = static_cast<double>(Expected) / FVoxelLandDistantHeightEncoding::Q8PerCm;
		const double Decoded = Coarse->Encoding.DecodeCm(Coarse->EncodedHeights[Index]);
		if (!bSampled || Expected != Coarse->HeightsQ8[Index] || Decoded < Coarse->MinHeightCm
			|| Decoded > Coarse->MaxHeightCm
			|| FMath::Abs(RawCm - Decoded) > Coarse->Encoding.GetMaximumErrorCm() + UE_DOUBLE_SMALL_NUMBER)
		{
			AddError(TEXT("Finite page changed a completed grid sample or exceeded its encoding or render bounds."));
			return false;
		}
	}

	F::FTilePtr Rebuilt;
	const FVoxelLandError RebuildError =
		FVoxelLandDistantTileBuilder::BuildFinite(CoarseRequest, *Grid, Rebuilt, F::NeverCancel);
	TestTrue(TEXT("Repeated work reproduces the canonical geometry"),
		!RebuildError && Rebuilt && F::SameTile(*Coarse, *Rebuilt));

	F::FTilePtr Prior = Coarse;
	F Cancellation;
	const FVoxelLandError CancelError =
		FVoxelLandDistantTileBuilder::BuildFinite(CoarseRequest, *Grid, Prior, Cancellation);
	TestTrue(TEXT("Mid-sampling cancellation preserves the previous result"),
		CancelError.Code == EVoxelLandErrorCode::Cancelled && Prior == Coarse);
	const FVoxelLandError EmptyError =
		FVoxelLandDistantTileBuilder::BuildFinite(F::Request(100, 0, 0), *Grid, Prior, F::NeverCancel);
	TestTrue(TEXT("A disjoint finite tile never publishes a border strip"),
		EmptyError.Code == EVoxelLandErrorCode::InvalidContext && Prior == Coarse);

	FVoxelLandMaterialAppearance Appearance;
	Appearance.SlotCount = 2;
	FVoxelLandDistantTileAppearance::FPtr DefaultAppearance;
	FVoxelLandDistantTileAppearance::FPtr RevisedAppearance;
	const FVoxelLandError DefaultError =
		FVoxelLandDistantTileBuilder::BuildAppearance(Coarse, Appearance, 14, DefaultAppearance, F::NeverCancel);
	FVoxelLandResolvedMaterialRule& Rule = Appearance.Rules.AddDefaulted_GetRef();
	Rule.Slot = 1;
	Rule.Threshold = -10000.0;
	const FVoxelLandError AppearanceError =
		FVoxelLandDistantTileBuilder::BuildAppearance(Coarse, Appearance, 15, RevisedAppearance, F::NeverCancel);
	if (DefaultError || AppearanceError)
	{
		AddError(DefaultError ? DefaultError.Message : AppearanceError.Message);
		return false;
	}
	TestTrue(TEXT("Appearance revisions reuse the same geometry"),
		DefaultAppearance->Geometry == Coarse && RevisedAppearance->Geometry == Coarse
			&& DefaultAppearance->AppearanceRevision != RevisedAppearance->AppearanceRevision);
	TestTrue(TEXT("Appearance change reaches core and finer rim samples"),
		DefaultAppearance->Page[0].Slots[0] == 0 && RevisedAppearance->Page[0].Slots[0] == 1
			&& RevisedAppearance->Rim[0].Slots[0] == 1 && RevisedAppearance->Rim[0].Weights[0] == MAX_uint8);
	return true;
}

FString FVoxelLandDistantTileFixture::VerifyInfinite()
{
	FVoxelLandProgramDraft Draft;
	Draft.FormatVersion = 2;
	Draft.RegisterCount = 1;
	Draft.Constants = {0.25f};
	FVoxelLandInstruction Load;
	Load.Op = EVoxelLandOpcode::LoadConstant;
	FVoxelLandInstruction Store;
	Store.Op = EVoxelLandOpcode::StoreDensity;
	Draft.Instructions = {Load, Store};
	FVoxelLandGeneratorSettings Settings;
	Settings.Profile.VoxelSizeCm = 100.f;
	TSharedPtr<const FVoxelLandGenerator, ESPMode::ThreadSafe> Source;
	if (FVoxelLandProgram::Validate(Draft, Settings.Program) || FVoxelLandGenerator::Create(Settings, Source))
	{
		return TEXT("Could not prepare the authored infinite test program.");
	}
	FVoxelLandM4UnlimitedConfig Config;
	Config.AuthoredHeightGenerator = Source;
	Config.HeightDetail.bEnabled = true;
	Config.HeightDetail.AmplitudeQ8 = 400 * 256;
	TSharedPtr<const FVoxelLandGenerator, ESPMode::ThreadSafe> Generator;
	if (const FVoxelLandError Error = FVoxelLandGenerator::CreateM4Unlimited(Settings, Config, Generator))
	{
		return Error.Message;
	}

	const FVoxelLandDistantTileRequest LeftRequest = Request(-1, -1, 1, EVoxelLandDistantTileEdge::PositiveX);
	const FVoxelLandDistantTileRequest RightRequest = Request(0, -1, 0);
	FTilePtr Right;
	FTilePtr Left;
	FTilePtr Repeat;
	const FVoxelLandError Errors[] = {
		FVoxelLandDistantTileBuilder::BuildInfinite(RightRequest, *Generator, Right, NeverCancel),
		FVoxelLandDistantTileBuilder::BuildInfinite(LeftRequest, *Generator, Left, NeverCancel),
		FVoxelLandDistantTileBuilder::BuildInfinite(RightRequest, *Generator, Repeat, NeverCancel)};
	for (const FVoxelLandError& Error : Errors)
	{
		if (Error)
		{
			return Error.Message;
		}
	}
	if (!SameXBorder(*Left, *Right) || !SameTile(*Right, *Repeat)
		|| Left->Encoding.MinQ8 != -FVoxelLandDistantHeightEncoding::MaxSourceHeightQ8
		|| Left->Encoding.MaxQ8 != FVoxelLandDistantHeightEncoding::MaxSourceHeightQ8)
	{
		return TEXT("Infinite tiles changed shared border data or the global encoding across build order.");
	}
	FVoxelLandDistantTileFixture Cancellation;
	const FVoxelLandError CancelError =
		FVoxelLandDistantTileBuilder::BuildInfinite(LeftRequest, *Generator, Repeat, Cancellation);
	if (CancelError.Code != EVoxelLandErrorCode::Cancelled || !SameTile(*Right, *Repeat))
	{
		return TEXT("Cancelled infinite work changed the previous immutable tile.");
	}
	return {};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandDistantTileInfiniteTest, "VoxelLand.DistantTerrain.InfiniteTile",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FVoxelLandDistantTileInfiniteTest::RunTest(const FString&)
{
	const FString Failure = Async(EAsyncExecution::ThreadPool, &FVoxelLandDistantTileFixture::VerifyInfinite).Get();
	if (!Failure.IsEmpty())
	{
		AddError(Failure);
		return false;
	}
	return true;
}

#endif
