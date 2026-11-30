#if WITH_DEV_AUTOMATION_TESTS

#include "World/Streaming/Distant/VoxelLandDistantStream.h"

#include "Data/Meshing/VoxelLandMaterialAppearance.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Generation/Terrain/Heightfield/VoxelLandHeightGrid.h"
#include "World/Streaming/Distant/VoxelLandDistantTileSink.h"
#include "Async/Async.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandDistantStreamTransactionTest, "VoxelLand.M17.Distant.StreamTransaction",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

class FVoxelLandDistantStreamTestSink final : public IVoxelLandDistantTileSink
{
public:
	bool Stage(uint64 Page, const FVoxelLandDistantTileGeometry::FPtr& Geometry,
		const FVoxelLandDistantTileAppearance::FPtr& Appearance) override
	{
		++StageCalls;
		if (!Geometry || !Appearance || Geometry != Appearance->Geometry || Pages.Contains(Page))
		{
			++InvalidCalls;
			return false;
		}
		Pages.Add(Page, Appearance);
		LastStaged = Page;
		return true;
	}

	bool Publish(TConstArrayView<uint64> NewVisible) override
	{
		++PublishAttempts;
		if (!bCanPublish)
		{
			return false;
		}
		for (const uint64 Page : NewVisible)
		{
			if (!Pages.Contains(Page))
			{
				++InvalidCalls;
				return false;
			}
		}
		Visible.Reset();
		Visible.Append(NewVisible.GetData(), NewVisible.Num());
		++PublishedRevisions;
		return true;
	}

	void Retire(uint64 Page) override
	{
		if (Visible.Contains(Page) || Pages.Remove(Page) != 1)
		{
			++InvalidCalls;
			return;
		}
		Retired.Add(Page);
	}

	void Reset() override
	{
		++ResetCalls;
		Visible.Reset();
		Pages.Reset();
	}

	TMap<uint64, FVoxelLandDistantTileAppearance::FPtr> Pages;
	TArray<uint64> Visible;
	TArray<uint64> Retired;
	uint64 LastStaged = 0;
	int32 StageCalls = 0;
	int32 PublishAttempts = 0;
	int32 PublishedRevisions = 0;
	int32 ResetCalls = 0;
	int32 InvalidCalls = 0;
	bool bCanPublish = false;
};

class FVoxelLandDistantStreamTestCommand final : public IAutomationLatentCommand
{
public:
	explicit FVoxelLandDistantStreamTestCommand(FAutomationTestBase& InTest)
		: Test(InTest)
		, Fixture(Async(EAsyncExecution::ThreadPool, &FVoxelLandDistantStreamTestCommand::BuildFiniteFixture))
		, Deadline(FPlatformTime::Seconds() + 15.0)
	{
	}

	bool Update() override
	{
		if (FPlatformTime::Seconds() >= Deadline)
		{
			Test.AddError(FString::Printf(TEXT("Distant stream did not finish phase %u."), uint32(Phase)));
			return true;
		}

		if (Phase == EPhase::Fixture)
		{
			return StartFixture();
		}

		Stream->Advance();
		switch (Phase)
		{
			case EPhase::Initial:
				return VerifyInitial();
			case EPhase::Replacement:
				return VerifyReplacement();
			case EPhase::Terminal:
				return VerifyTerminal();
			case EPhase::Recovery:
				return VerifyRecovery();
			default:
				checkNoEntry();
				return true;
		}
	}

private:
	using FGeneratorPtr = TSharedPtr<const FVoxelLandGenerator, ESPMode::ThreadSafe>;

	enum class EPhase : uint8
	{
		Fixture,
		Initial,
		Replacement,
		Terminal,
		Recovery
	};

	static FGeneratorPtr BuildFiniteFixture()
	{
		constexpr int32 SpacingCm = 8000;
		const int32 HeightsQ8[] = {0, 256, 512, 768};
		TSharedPtr<const FVoxelLandM4HeightGrid, ESPMode::ThreadSafe> Grid;
		if (!FVoxelLandM4HeightGrid::Create(SpacingCm, SpacingCm, 1, 1, SpacingCm, MakeArrayView(HeightsQ8), Grid))
		{
			return nullptr;
		}

		FVoxelLandProgramDraft Draft;
		Draft.FormatVersion = 2;
		Draft.RegisterCount = 1;
		Draft.Constants = {0.0f};
		FVoxelLandInstruction Load;
		Load.Op = EVoxelLandOpcode::LoadConstant;
		FVoxelLandInstruction Store;
		Store.Op = EVoxelLandOpcode::StoreDensity;
		Draft.Instructions = {Load, Store};

		FVoxelLandGeneratorSettings Settings;
		Settings.Profile.VoxelSizeCm = 100.f;
		FGeneratorPtr Generator;
		if (FVoxelLandProgram::Validate(Draft, Settings.Program)
			|| FVoxelLandGenerator::CreateM4HeightField(Settings, Grid, false, Generator))
		{
			return nullptr;
		}
		return Generator;
	}

	bool StartFixture()
	{
		if (!Fixture.IsReady())
		{
			return false;
		}
		const FGeneratorPtr Generator = Fixture.Get();
		if (!Test.TestTrue(TEXT("Finite fixture source is available"), Generator.IsValid()))
		{
			return true;
		}
		Stream = MakeUnique<FVoxelLandDistantStream>(FVoxelLandDistantPlanSettings{}, Generator);
		Sink = MakeShared<FVoxelLandDistantStreamTestSink>();
		Stream->SetSink(Sink);
		Stream->SetAppearance(nullptr);
		Stream->UpdateView(FVector::ZeroVector);
		Phase = EPhase::Initial;
		return false;
	}

	bool VerifyInitial()
	{
		if (Sink->PublishAttempts == 0)
		{
			return false;
		}
		if (!Test.TestTrue(TEXT("Staged page stays invisible while publication is blocked"),
				Sink->Visible.IsEmpty() && Sink->PublishedRevisions == 0 && Sink->Pages.Num() == 1))
		{
			return true;
		}

		Sink->bCanPublish = true;
		Stream->Advance();
		if (!Test.TestTrue(TEXT("Commit makes the complete finite fixture visible"),
				Sink->Visible.Num() == 1 && Sink->StageCalls == 1 && Sink->Retired.IsEmpty()))
		{
			return true;
		}
		OriginalPage = Sink->Visible[0];
		OriginalGeometry = Sink->Pages.FindChecked(OriginalPage)->Geometry;
		OriginalAppearanceRevision = Sink->Pages.FindChecked(OriginalPage)->AppearanceRevision;
		const int32 PriorRevisions = Sink->PublishedRevisions;
		const int64 TileSpanCm =
			int64{FVoxelLandDistantPlanSettings::BaseSpacingCm} * FVoxelLandDistantTileRequest::CellsPerAxis;
		Stream->UpdateView(FVector(static_cast<double>(TileSpanCm + 1), 0.0, 0.0));
		Stream->Advance();
		Test.TestTrue(TEXT("Crossing a snap cell reuses the overlapping finite page"),
			Sink->PublishedRevisions == PriorRevisions + 1 && Sink->StageCalls == 1 && IsOnlyVisible(OriginalPage));

		Sink->bCanPublish = false;
		Replacement = MakeShared<FVoxelLandMaterialAppearance, ESPMode::ThreadSafe>();
		Stream->SetAppearance(Replacement);
		Stream->Advance();
		Test.TestTrue(TEXT("Pending appearance replacement preserves the visible page"), IsOnlyVisible(OriginalPage));
		Phase = EPhase::Replacement;
		return false;
	}

	bool VerifyReplacement()
	{
		if (Sink->StageCalls < 2)
		{
			return false;
		}
		const uint64 ReplacementPage = Sink->LastStaged;
		const FVoxelLandDistantTileAppearance::FPtr Appearance = Sink->Pages.FindRef(ReplacementPage);
		if (!Test.TestTrue(
				TEXT("Replacement stages a newer appearance over the same geometry while old remains visible"),
				Appearance && Appearance->Geometry == OriginalGeometry
					&& Appearance->AppearanceRevision > OriginalAppearanceRevision && IsOnlyVisible(OriginalPage)))
		{
			return true;
		}
		Sink->bCanPublish = true;
		Stream->Advance();
		Test.TestTrue(TEXT("Publishing replacement retires the old page after the swap"),
			IsOnlyVisible(ReplacementPage) && !Sink->Pages.Contains(OriginalPage)
				&& Sink->Retired.Contains(OriginalPage));

		Test.AddExpectedMessage(
			TEXT("M17 tile (0,0) at LOD 0 failed: Distant terrain geometry or appearance is invalid."),
			ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
		const TSharedRef<FVoxelLandMaterialAppearance, ESPMode::ThreadSafe> Invalid =
			MakeShared<FVoxelLandMaterialAppearance, ESPMode::ThreadSafe>();
		Invalid->SlotCount = 0;
		Stream->SetAppearance(Invalid);
		Stream->Advance();
		Test.TestTrue(
			TEXT("Pending terminal revision preserves the last safe visible page"), IsOnlyVisible(ReplacementPage));
		Phase = EPhase::Terminal;
		return false;
	}

	bool VerifyTerminal()
	{
		if (!Sink->Visible.IsEmpty())
		{
			return false;
		}
		Test.TestTrue(TEXT("Terminal finite tile is omitted from publication and retires the superseded page"),
			Sink->Pages.IsEmpty() && Sink->StageCalls == 2 && Sink->Retired.Num() == 2);
		const int32 PriorRevisions = Sink->PublishedRevisions;
		Stream->Advance();
		Test.TestEqual(
			TEXT("Settled terminal revision does not repeatedly publish"), Sink->PublishedRevisions, PriorRevisions);
		Stream->SetAppearance(Replacement);
		Phase = EPhase::Recovery;
		return false;
	}

	bool VerifyRecovery()
	{
		if (Sink->Visible.IsEmpty())
		{
			return false;
		}
		const FVoxelLandDistantTileAppearance::FPtr Appearance = Sink->Pages.FindRef(Sink->Visible[0]);
		Test.TestTrue(TEXT("A new valid appearance recovers using the cached geometry"),
			Sink->Visible.Num() == 1 && Appearance && Appearance->Geometry == OriginalGeometry
				&& Sink->StageCalls == 3);
		const uint64 RecoveredPage = Sink->Visible[0];
		constexpr double OutsideWorldCm = 10000000.0;
		Sink->bCanPublish = false;
		Stream->UpdateView(FVector(OutsideWorldCm, 0.0, 0.0));
		Stream->Advance();
		Test.TestTrue(TEXT("An out-of-world teleport keeps the old revision until the sink commits"),
			IsOnlyVisible(RecoveredPage));
		Sink->bCanPublish = true;
		Stream->Advance();
		Test.TestTrue(TEXT("Committing outside the finite grid publishes no terrain"),
			Sink->Visible.IsEmpty() && Sink->Pages.IsEmpty() && Sink->StageCalls == 3);

		Stream->UpdateView(FVector::ZeroVector);
		Stream->Advance();
		const FVoxelLandDistantTileAppearance::FPtr Returned =
			Sink->Visible.Num() == 1 ? Sink->Pages.FindRef(Sink->Visible[0]) : nullptr;
		Test.TestTrue(TEXT("Returning from a teleport restores the cached finite geometry"),
			Returned && Returned->Geometry == OriginalGeometry && Sink->StageCalls == 4);

		Stream.Reset();
		Test.TestTrue(TEXT("Teardown resets the sink with no pages left visible or staged"),
			Sink->ResetCalls == 1 && Sink->Visible.IsEmpty() && Sink->Pages.IsEmpty() && Sink->InvalidCalls == 0);
		return true;
	}

	bool IsOnlyVisible(uint64 Page) const { return Sink->Visible.Num() == 1 && Sink->Visible[0] == Page; }

	FAutomationTestBase& Test;
	TFuture<FGeneratorPtr> Fixture;
	double Deadline;
	TUniquePtr<FVoxelLandDistantStream> Stream;
	TSharedPtr<FVoxelLandDistantStreamTestSink> Sink;
	TSharedPtr<FVoxelLandMaterialAppearance, ESPMode::ThreadSafe> Replacement;
	FVoxelLandDistantTileGeometry::FPtr OriginalGeometry;
	uint64 OriginalPage = 0;
	uint64 OriginalAppearanceRevision = 0;
	EPhase Phase = EPhase::Fixture;
};

bool FVoxelLandDistantStreamTransactionTest::RunTest(const FString& Parameters)
{
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FVoxelLandDistantStreamTestCommand>(*this));
	return true;
}

#endif
