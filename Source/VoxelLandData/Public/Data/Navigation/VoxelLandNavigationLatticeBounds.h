#pragma once

#include "CoreMinimal.h"

struct FVoxelLandNavigationLatticeBounds
{
	FInt64Vector Min = FInt64Vector::ZeroValue;
	FInt64Vector Max = FInt64Vector::ZeroValue;

	[[nodiscard]] bool ContainsOwner(const FInt64Vector& Point) const
	{
		return Point.X >= Min.X && Point.X < Max.X && Point.Y >= Min.Y && Point.Y < Max.Y && Point.Z >= Min.Z
			&& Point.Z < Max.Z;
	}
};
