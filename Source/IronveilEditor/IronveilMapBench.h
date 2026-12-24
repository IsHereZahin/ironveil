#pragma once

#include "CoreMinimal.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"

/** What the hamlet's small buildings (IronveilMapHamlet) and the open land's structures (IronveilMapFarmland) are put together with. */
namespace IronveilMapBench
{
	/** The yaw that turns a building's front (its local -Y) toward a map direction. */
	inline float Facing(const FVector2D& Direction)
	{
		return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, -Direction.X)));
	}

	inline FVector Ground(const FIronveilMapKit& Kit, const FVector2D& Metres, float Lift = 0.f)
	{
		const FVector2D World = FIronveilMapGeography::ToWorld2D(Metres);
		return FVector(World.X, World.Y, Kit.Geography.HeightAt(Metres) + Lift);
	}

	/** The map point at local (X, Y) metres of a frame at Center turned by Yaw. */
	inline FVector2D At(const FVector2D& Center, float Yaw, double X, double Y)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		const FVector2D AxisX(FMath::Sin(Radians), FMath::Cos(Radians));
		return Center + AxisX * X + FVector2D(AxisX.Y, -AxisX.X) * Y;
	}

	/** Whether nothing stands on a footprint yet and no road runs over it; half sizes in metres along the frame's axes. */
	inline bool Free(const FIronveilMapKit& Kit, const TCHAR* What, const FVector2D& Center, float Yaw, const FVector2D& Half)
	{
		for (int32 Across = -2; Across <= 2; ++Across)
		{
			for (int32 Along = -2; Along <= 2; ++Along)
			{
				const FVector2D Point = At(Center, Yaw, Half.X * Across * 0.5, Half.Y * Along * 0.5);
				if (!Kit.IsFree(Point, 0.2) || Kit.Geography.RoadDistance(Point) < 0.6)
				{
					UE_LOG(LogIronveilContent, Display, TEXT("Brackenford: no room for the %s at (%.1f, %.1f)."), What, Center.X, Center.Y);
					return false;
				}
			}
		}
		return true;
	}

	/** What every part of a builder here goes through: seen, and walked and shot through unless it says otherwise. */
	struct FBench
	{
		FIronveilMapKit& Kit;
		FMapFrame Frame;

		void Box(EMapSurface Look, const FVector& Center, const FVector& Size, const FQuat& Turn = FQuat::Identity, bool bSolid = false) const
		{
			Kit.Box(Frame, Look, Center, Size, Turn, bSolid ? EMapCollision::Block : EMapCollision::None, EMapCull::Prop);
		}
		/** A straight member between two points, Width along the frame's own sideways and Depth the other way. */
		void Beam(EMapSurface Look, const FVector& From, const FVector& To, float Width, float Depth, bool bSolid = false) const
		{
			Box(Look, (From + To) * 0.5f, FVector((To - From).Size(), Width, Depth), FRotationMatrix::MakeFromX(To - From).ToQuat(), bSolid);
		}
		void Solid(const FVector& Center, const FVector& Size) const { Kit.Solid(Frame, Center, Size); }
		void Tube(EMapSurface Look, const FVector& From, const FVector& To, float Diameter, bool bSolid = false) const
		{
			Kit.Cylinder(Look, Frame.World((From + To) * 0.5f), Diameter, static_cast<float>((To - From).Size()), Frame.Rotation(FRotationMatrix::MakeFromZ(To - From).ToQuat()),
				bSolid ? EMapCollision::Block : EMapCollision::None, EMapCull::Prop);
		}
	};

	/** Runs a builder inside a merge of its own. */
	inline void Merged(FIronveilMapKit& Kit, const FString& Root, const TCHAR* Name, TFunctionRef<void()> Lay)
	{
		Kit.BeginMerge(Root, Name);
		Lay();
		Kit.EndMerge();
	}
}
