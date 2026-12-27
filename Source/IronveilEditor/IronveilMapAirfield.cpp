#include "IronveilMapAirfield.h"

#include "Engine/StaticMesh.h"
#include "IronveilMapAirfieldParts.h"
#include "IronveilMapGround.h"
#include "IronveilMapKit.h"
#include "Materials/MaterialInterface.h"

namespace IronveilMapAirfieldDetail
{
	namespace
	{
		/** The unseen walls stand this far outside the waiting round (cm): a body's own radius and a little, so its middle can reach the round's edge. */
		constexpr double UnseenRoom = 40.0;
		constexpr double UnseenThickness = 100.0;
		/** Far over a jump, with nothing to climb. */
		constexpr double UnseenHeight = 800.0;
		constexpr int32 UnseenSides = 16;

		/** What of the slice's library the airfield is built of, each by the name it is saved under there. */
		struct FSavedLook
		{
			EMapSurface Look;
			const TCHAR* Name;
		};
		const FSavedLook SavedLooks[] = { { EMapSurface::Concrete, TEXT("Concrete") }, { EMapSurface::PaintWhite, TEXT("PaintWhite") } };

		struct FSavedShape
		{
			EMapMesh Kind;
			const TCHAR* Name;
			/** Whether another mesh casts its shadow for it, as a tree's does. */
			bool bShadow;
		};
		const FSavedShape SavedShapes[] = { { EMapMesh::Cube, TEXT("Cube"), false }, { EMapMesh::Fir, TEXT("FirOpenA"), true }, { EMapMesh::Fir2, TEXT("FirOpenB"), true },
			{ EMapMesh::Fir3, TEXT("FirForestA"), true }, { EMapMesh::FirThin, TEXT("FirThinA"), true }, { EMapMesh::TallPine2, TEXT("ScotsPineB"), true }, { EMapMesh::PineOld, TEXT("ScotsPineOldA"), true },
			{ EMapMesh::TreeBroad, TEXT("MapleTree"), true }, { EMapMesh::TreeRain, TEXT("OakTree"), true }, { EMapMesh::Banyan, TEXT("GreatTree"), true }, { EMapMesh::Birch2, TEXT("Birch2"), true } };

		/** A ring of unseen walls round the place where the players wait, each long enough to close it on its outer side. */
		void AddUnseenWalls(FIronveilMapKit& Kit)
		{
			const double Inner = IronveilDeparture::WaitingRadius + UnseenRoom;
			const double Length = 2.0 * (Inner + UnseenThickness) * FMath::Tan(UE_DOUBLE_PI / UnseenSides);
			const FVector Middle(IronveilDeparture::Waiting, IronveilDeparture::GroundHeight + UnseenHeight * 0.5);
			for (int32 Side = 0; Side < UnseenSides; ++Side)
			{
				const FRotator Turn(0.0, 360.0 * Side / UnseenSides, 0.0);
				// As a railing's panel: players only, so the camera behind a player at the edge is not pushed in.
				Kit.Box(EMapSurface::Concrete, Middle + Turn.Vector() * (Inner + UnseenThickness * 0.5), FVector(UnseenThickness, Length, UnseenHeight), Turn.Quaternion(),
					EMapCollision::Railing, EMapCull::Never);
			}
		}
	}
}

bool IronveilMapAirfield::LoadArt(IronveilMapArt::FLibrary& Out)
{
	namespace Detail = IronveilMapAirfieldDetail;
	const FString Root = IronveilMapArt::SliceArtRoot;
	Out.Terrain = Detail::LoadSaved<UMaterialInterface>(IronveilMapGround::TerrainLook);
	bool bWhole = Out.Terrain != nullptr;
	for (const Detail::FSavedLook& Saved : Detail::SavedLooks)
	{
		UMaterialInterface*& Surface = Out.Surfaces[static_cast<int32>(Saved.Look)];
		Surface = Detail::LoadSaved<UMaterialInterface>(Root / FString::Printf(TEXT("MI_BD_%s"), Saved.Name));
		bWhole &= Surface != nullptr;
	}
	for (const Detail::FSavedShape& Saved : Detail::SavedShapes)
	{
		UStaticMesh*& Mesh = Out.Meshes[static_cast<int32>(Saved.Kind)];
		Mesh = Detail::LoadSaved<UStaticMesh>(Root / FString::Printf(TEXT("SM_BD_%s"), Saved.Name));
		bWhole &= Mesh != nullptr;
		if (UStaticMesh* const Shadow = Saved.bShadow ? Detail::LoadSaved<UStaticMesh>(Root / FString::Printf(TEXT("SM_BD_%s_Shadow"), Saved.Name)) : nullptr)
		{
			Out.ShadowCasters.Add(Mesh, Shadow);
		}
	}
	return bWhole;
}

bool IronveilMapAirfield::BuildGround(const IronveilMapArt::FLibrary& Art, TArray<FGround>& Out)
{
	Out.Add({ IronveilMapAirfieldDetail::BuildPaving(Art), true });
	Out.Add({ IronveilMapAirfieldDetail::BuildLamps(Art), false });
	TArray<UStaticMesh*> Land;
	const bool bLand = IronveilMapAirfieldDetail::BuildLand(Art, Land);
	for (UStaticMesh* const Piece : Land)
	{
		Out.Add({ Piece, false });
	}
	return bLand && Out[0].Mesh && Out[1].Mesh;
}

bool IronveilMapAirfield::Build(FIronveilMapKit& Kit)
{
	IronveilMapAirfieldDetail::AddUnseenWalls(Kit);
	return IronveilMapAirfieldDetail::AddLand(Kit);
}
