#include "Generation/Navigation/VoxelLandNavigationTraversal.h"

#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "Data/Navigation/VoxelLandNavigationTraversalCandidate.h"
#include "Data/Navigation/VoxelLandNavigationTraversalSettings.h"
#include "Generation/Navigation/VoxelLandNavigationTileExtractor.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

class FVoxelLandNavigationTraversalScan final
{
public:
	static constexpr int32 Units = FVoxelLandNavigationTileLayout::QuantizationUnitsPerCell;
	static constexpr int32 UnknownHeight = MIN_int32;
	static constexpr int32 MaxAxis = 128;
	static constexpr int32 MaxProjectionChecks = 2 * 1024 * 1024;
	static constexpr int32 MaxCandidateCount = 8192;
	static inline const FIntPoint PositiveDirections[] = {{1, 0}, {0, 1}};

	const FVoxelLandNavigationTileGeometry& Geometry;
	const FVoxelLandNavigationTraversalSettings& Settings;
	TArray<int32> Heights;
	FIntPoint FirstProbe;
	FIntPoint Dimensions;
	int32 StepQ = 0;
	int32 Checks = 0;

	[[nodiscard]] bool Initialize();
	[[nodiscard]] EVoxelLandNavigationTileStatus Project(TFunctionRef<bool()> IsCancelled);
	[[nodiscard]] EVoxelLandNavigationTileStatus Emit(
		TArray<FVoxelLandNavigationTraversalCandidate>& Out, TFunctionRef<bool()> IsCancelled) const;

private:
	static bool TryProject(const FVector2d& P, const FVector3d& A, const FVector3d& B, const FVector3d& C, int32& OutZ);
	[[nodiscard]] int Index(FIntPoint Local) const;
	[[nodiscard]] bool Owns(FIntPoint Probe) const;
	[[nodiscard]] FInt64Vector ToGlobal(FIntPoint Probe, int32 HeightQ) const;
	[[nodiscard]] uint64 MakeId(
		const FInt64Vector& A, const FInt64Vector& B, EVoxelLandNavigationTraversalType Type) const;
};

bool FVoxelLandNavigationTraversalScan::Initialize()
{
	const FVoxelLandNavigationTileLayout& Layout = Geometry.Layout;
	FVoxelLandNavigationTileLayout Resolved;
	if (FVoxelLandNavigationTileExtractor::Resolve(Layout.Request, Layout.BaseVoxelSizeCm, Resolved).Status
			!= EVoxelLandNavigationTileStatus::Ready
		|| Resolved.ContentKey != Layout.ContentKey || Resolved.OriginLattice != Layout.OriginLattice
		|| Resolved.SampleStride != Layout.SampleStride || Resolved.PaddedBounds.Min != Layout.PaddedBounds.Min
		|| Resolved.PaddedBounds.Max != Layout.PaddedBounds.Max || Resolved.CoreBounds.Min != Layout.CoreBounds.Min
		|| Resolved.CoreBounds.Max != Layout.CoreBounds.Max)
	{
		return false;
	}
	const int32 Step = Settings.ProbeSpacingCells;
	if (Step <= 0 || Step > 32 || Layout.SampleStride <= 0 || Step % Layout.SampleStride
		|| Layout.Request.TileSizeCells % Step || Layout.Request.BorderCells < Step || Layout.Request.BorderCells > 64
		|| !FMath::IsFinite(Layout.BaseVoxelSizeCm) || Layout.BaseVoxelSizeCm <= 0
		|| !FMath::IsFinite(Settings.MinRiseCm) || !FMath::IsFinite(Settings.MaxRiseCm) || Settings.MinRiseCm <= 0
		|| Settings.MaxRiseCm < Settings.MinRiseCm || Settings.MaxCandidates < 2
		|| Settings.MaxCandidates > MaxCandidateCount || Geometry.Indices.Num() > 1024 * 1024
		|| Geometry.Indices.Num() % 3)
	{
		return false;
	}
	StepQ = Step * Units;
	// Place probes at cell centers. Adjacent nominal tiles use the same phase.
	const FIntPoint Low(static_cast<int32>(Layout.PaddedBounds.Min.X - Layout.OriginLattice.X),
		static_cast<int32>(Layout.PaddedBounds.Min.Y - Layout.OriginLattice.Y));
	const FIntPoint High(static_cast<int32>(Layout.PaddedBounds.Max.X - Layout.OriginLattice.X),
		static_cast<int32>(Layout.PaddedBounds.Max.Y - Layout.OriginLattice.Y));
	FirstProbe = FIntPoint(FMath::CeilToInt(double(Low.X) / Step - 0.5), FMath::CeilToInt(double(Low.Y) / Step - 0.5));
	const FIntPoint Last(FMath::CeilToInt(double(High.X) / Step - 0.5), FMath::CeilToInt(double(High.Y) / Step - 0.5));
	Dimensions = Last - FirstProbe;
	if (Dimensions.X <= 0 || Dimensions.Y <= 0 || Dimensions.X > MaxAxis || Dimensions.Y > MaxAxis)
	{
		return false;
	}
	Heights.Init(UnknownHeight, Dimensions.X * Dimensions.Y);
	return true;
}

bool FVoxelLandNavigationTraversalScan::TryProject(
	const FVector2d& P, const FVector3d& A, const FVector3d& B, const FVector3d& C, int32& OutZ)
{
	const FVector3d AB = B - A;
	const FVector3d AC = C - A;
	const FVector2d Relative(P.X - A.X, P.Y - A.Y);
	const double Area = AB.X * AC.Y - AB.Y * AC.X;
	if (Area <= 0)
	{
		return false;
	}
	const double WeightB = Relative.X * AC.Y - Relative.Y * AC.X;
	const double WeightC = AB.X * Relative.Y - AB.Y * Relative.X;
	if (WeightB < 0 || WeightC < 0 || WeightB + WeightC > Area)
	{
		return false;
	}
	OutZ = FMath::RoundToInt(A.Z + (AB.Z * WeightB + AC.Z * WeightC) / Area);
	return true;
}

int FVoxelLandNavigationTraversalScan::Index(FIntPoint Local) const
{
	return Local.X + Dimensions.X * Local.Y;
}

EVoxelLandNavigationTileStatus FVoxelLandNavigationTraversalScan::Project(TFunctionRef<bool()> IsCancelled)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_NavigationTraversalRaster);
	for (int32 Offset = 0; Offset < Geometry.Indices.Num(); Offset += 3)
	{
		if ((Offset % 768) == 0 && IsCancelled())
		{
			return EVoxelLandNavigationTileStatus::Cancelled;
		}
		const uint32 AIndex = Geometry.Indices[Offset];
		const uint32 BIndex = Geometry.Indices[Offset + 1];
		const uint32 CIndex = Geometry.Indices[Offset + 2];
		const uint32 VertexCount = static_cast<uint32>(Geometry.VerticesQ.Num());
		if (AIndex >= VertexCount || BIndex >= VertexCount || CIndex >= VertexCount)
		{
			return EVoxelLandNavigationTileStatus::Failed;
		}
		const FVector3d A(Geometry.VerticesQ[static_cast<int32>(AIndex)]);
		const FVector3d B(Geometry.VerticesQ[static_cast<int32>(BIndex)]);
		const FVector3d C(Geometry.VerticesQ[static_cast<int32>(CIndex)]);
		const int32 MinX = FMath::Max(0, FMath::CeilToInt(FMath::Min3(A.X, B.X, C.X) / StepQ - 0.5) - FirstProbe.X);
		const int32 MinY = FMath::Max(0, FMath::CeilToInt(FMath::Min3(A.Y, B.Y, C.Y) / StepQ - 0.5) - FirstProbe.Y);
		const int32 MaxX =
			FMath::Min(Dimensions.X - 1, FMath::FloorToInt(FMath::Max3(A.X, B.X, C.X) / StepQ - 0.5) - FirstProbe.X);
		const int32 MaxY =
			FMath::Min(Dimensions.Y - 1, FMath::FloorToInt(FMath::Max3(A.Y, B.Y, C.Y) / StepQ - 0.5) - FirstProbe.Y);
		for (int32 Y = MinY; Y <= MaxY; ++Y)
		{
			for (int32 X = MinX; X <= MaxX; ++X)
			{
				if (++Checks > MaxProjectionChecks)
				{
					return EVoxelLandNavigationTileStatus::BudgetRefused;
				}
				const FVector2d Point((X + FirstProbe.X + 0.5) * StepQ, (Y + FirstProbe.Y + 0.5) * StepQ);
				int32 Height;
				if (TryProject(Point, A, B, C, Height))
				{
					int32& Current = Heights[Index(FIntPoint(X, Y))];
					Current = FMath::Max(Current, Height);
				}
			}
		}
	}
	return EVoxelLandNavigationTileStatus::Ready;
}

FInt64Vector FVoxelLandNavigationTraversalScan::ToGlobal(FIntPoint Probe, int32 HeightQ) const
{
	const FIntPoint Lattice = Probe + FirstProbe;
	return Geometry.Layout.OriginLattice * int64(Units)
		 + FInt64Vector(int64(Lattice.X) * StepQ + StepQ / 2, int64(Lattice.Y) * StepQ + StepQ / 2, HeightQ);
}

bool FVoxelLandNavigationTraversalScan::Owns(FIntPoint Probe) const
{
	const FVoxelLandNavigationLatticeBounds& Bounds = Geometry.Layout.CoreBounds;
	const FInt64Vector Point = ToGlobal(Probe, 0);
	return Point.X >= Bounds.Min.X * Units && Point.X < Bounds.Max.X * Units && Point.Y >= Bounds.Min.Y * Units
		&& Point.Y < Bounds.Max.Y * Units;
}

uint64 FVoxelLandNavigationTraversalScan::MakeId(
	const FInt64Vector& A, const FInt64Vector& B, EVoxelLandNavigationTraversalType Type) const
{
	constexpr uint64 OffsetBasis = 14695981039346656037ull;
	constexpr uint64 Prime = 1099511628211ull;
	const uint64 Values[] = {Geometry.Layout.Request.GenerationFingerprint, Geometry.Layout.Request.GridRevision,
		static_cast<uint64>(Type), uint64(A.X), uint64(A.Y), uint64(A.Z), uint64(B.X), uint64(B.Y), uint64(B.Z)};
	uint64 Hash = OffsetBasis;
	for (uint64 Value : Values)
	{
		for (int32 Byte = 0; Byte < 8; ++Byte)
		{
			Hash = (Hash ^ (Value & 0xffull)) * Prime;
			Value >>= 8;
		}
	}
	return Hash;
}

EVoxelLandNavigationTileStatus FVoxelLandNavigationTraversalScan::Emit(
	TArray<FVoxelLandNavigationTraversalCandidate>& Out, TFunctionRef<bool()> IsCancelled) const
{
	const double Scale = Geometry.Layout.BaseVoxelSizeCm / Units;
	for (int32 Y = 0; Y < Dimensions.Y; ++Y)
	{
		if (IsCancelled())
		{
			return EVoxelLandNavigationTileStatus::Cancelled;
		}
		for (int32 X = 0; X < Dimensions.X; ++X)
		{
			const FIntPoint A(X, Y);
			const int32 HeightA = Heights[Index(A)];
			if (HeightA == UnknownHeight || !Owns(A))
			{
				continue;
			}
			for (const FIntPoint Direction : PositiveDirections)
			{
				const FIntPoint B = A + Direction;
				if (B.X >= Dimensions.X || B.Y >= Dimensions.Y)
				{
					continue;
				}
				const int32 HeightB = Heights[Index(B)];
				const double Delta = FMath::Abs(int64(HeightA) - HeightB) * Scale;
				if (HeightB == UnknownHeight || Delta < Settings.MinRiseCm || Delta > Settings.MaxRiseCm)
				{
					continue;
				}
				if (Out.Num() + 2 > Settings.MaxCandidates)
				{
					return EVoxelLandNavigationTileStatus::BudgetRefused;
				}
				const FInt64Vector PointA = ToGlobal(A, HeightA);
				const FInt64Vector PointB = ToGlobal(B, HeightB);
				const FInt64Vector& High = HeightA > HeightB ? PointA : PointB;
				const FInt64Vector& Low = HeightA > HeightB ? PointB : PointA;
				using EType = EVoxelLandNavigationTraversalType;
				Out.Add({MakeId(High, Low, EType::Drop), FVector3d(High) * Scale, FVector3d(Low) * Scale, EType::Drop});
				Out.Add(
					{MakeId(Low, High, EType::Climb), FVector3d(Low) * Scale, FVector3d(High) * Scale, EType::Climb});
			}
		}
	}
	return Out.IsEmpty() ? EVoxelLandNavigationTileStatus::ReadyEmpty : EVoxelLandNavigationTileStatus::Ready;
}

EVoxelLandNavigationTileStatus FVoxelLandNavigationTraversal::Collect(const FVoxelLandNavigationTileGeometry& Geometry,
	const FVoxelLandNavigationTraversalSettings& Settings, TArray<FVoxelLandNavigationTraversalCandidate>& Out,
	TFunctionRef<bool()> IsCancelled)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_NavigationTraversalCandidates);
	if (IsCancelled())
	{
		return EStatus::Cancelled;
	}
	FVoxelLandNavigationTraversalScan Scan{Geometry, Settings};
	if (!Scan.Initialize())
	{
		return EStatus::Failed;
	}
	const EStatus Projected = Scan.Project(IsCancelled);
	if (Projected != EStatus::Ready)
	{
		return Projected;
	}
	TArray<FVoxelLandNavigationTraversalCandidate> Candidates;
	const EStatus Emitted = Scan.Emit(Candidates, IsCancelled);
	if (Emitted == EStatus::Ready || Emitted == EStatus::ReadyEmpty)
	{
		if (IsCancelled())
		{
			return EStatus::Cancelled;
		}
		Out = MoveTemp(Candidates);
	}
	return Emitted;
}
