#include "Generation/Navigation/VoxelLandNavigationTileExtractor.h"

#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "Hash/xxhash.h"

class FVoxelLandNavigationHashStream final
{
public:
	void Write32(uint32 Value)
	{
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Buffer[Position++] = static_cast<uint8>(Value >> (8 * Index));
		}
		if (Position == UE_ARRAY_COUNT(Buffer))
		{
			Flush();
		}
	}

	void Write64(uint64 Value)
	{
		Write32(static_cast<uint32>(Value));
		Write32(static_cast<uint32>(Value >> 32));
	}

	void WritePosition(const FInt64Vector& Value)
	{
		Write64(static_cast<uint64>(Value.X));
		Write64(static_cast<uint64>(Value.Y));
		Write64(static_cast<uint64>(Value.Z));
	}

	uint64 Finalize()
	{
		Flush();
		return Hasher.Finalize().Hash;
	}

private:
	void Flush()
	{
		if (Position != 0)
		{
			Hasher.Update(Buffer, Position);
			Position = 0;
		}
	}

	FXxHash64Builder Hasher;
	uint8 Buffer[256];
	int32 Position = 0;
};

uint64 FVoxelLandNavigationTileExtractor::HashLayout(const FVoxelLandNavigationTileLayout& Layout)
{
	const FVoxelLandNavigationTileRequest& Request = Layout.Request;
	FVoxelLandNavigationHashStream Hash;
	Hash.Write32(FVoxelLandNavigationTileLayout::ExporterVersion);
	Hash.Write32(Request.GridRevision);
	Hash.Write64(Request.GenerationFingerprint);
	Hash.Write64(static_cast<uint64>(Request.GridOrigin.X));
	Hash.Write64(static_cast<uint64>(Request.GridOrigin.Y));
	Hash.Write32(static_cast<uint32>(Request.Tile.X));
	Hash.Write32(static_cast<uint32>(Request.Tile.Y));
	Hash.Write32(static_cast<uint32>(Request.TileSizeCells));
	Hash.Write32(static_cast<uint32>(Request.BorderCells));
	Hash.Write32(Request.SampleLOD);
	Hash.Write64(static_cast<uint64>(Request.MinZ));
	Hash.Write64(static_cast<uint64>(Request.MaxZ));
	uint64 ScaleBits = 0;
	FMemory::Memcpy(&ScaleBits, &Layout.BaseVoxelSizeCm, sizeof(ScaleBits));
	Hash.Write64(ScaleBits);
	Hash.Write32(Request.Domain.IsSet() ? 1 : 0);
	if (Request.Domain.IsSet())
	{
		Hash.WritePosition(Request.Domain->Min);
		Hash.WritePosition(Request.Domain->Max);
	}
	return Hash.Finalize();
}

TOptional<uint64> FVoxelLandNavigationTileExtractor::HashGeometry(
	const FVoxelLandNavigationTileGeometry& Geometry, TFunctionRef<bool()> IsCancelled)
{
	FVoxelLandNavigationHashStream Hash;
	Hash.Write64(Geometry.Layout.ContentKey);
	Hash.Write32(static_cast<uint32>(Geometry.CoreIndexCount));
	Hash.Write32(static_cast<uint32>(Geometry.VerticesQ.Num()));
	Hash.Write32(static_cast<uint32>(Geometry.Indices.Num()));
	constexpr int32 ChunkElements = 4096;
	for (int32 Index = 0; Index < Geometry.VerticesQ.Num(); ++Index)
	{
		if (Index % ChunkElements == 0 && IsCancelled())
		{
			return {};
		}
		const FIntVector& Vertex = Geometry.VerticesQ[Index];
		Hash.Write32(static_cast<uint32>(Vertex.X));
		Hash.Write32(static_cast<uint32>(Vertex.Y));
		Hash.Write32(static_cast<uint32>(Vertex.Z));
	}
	for (int32 Index = 0; Index < Geometry.Indices.Num(); ++Index)
	{
		if (Index % ChunkElements == 0 && IsCancelled())
		{
			return {};
		}
		Hash.Write32(Geometry.Indices[Index]);
	}
	return Hash.Finalize();
}
