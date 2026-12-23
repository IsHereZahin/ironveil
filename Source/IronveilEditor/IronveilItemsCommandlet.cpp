#include "IronveilItemsCommandlet.h"

#include "Templates/SubclassOf.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"

namespace
{
	using FBuilder = FIronveilMeshBuilder;

	const FString ItemsRoot = TEXT("/Game/Items");
	const FString ModelsRoot = TEXT("/Game/Items/Models");
	const TCHAR* RiflePath = TEXT("/Game/Weapons/Rifle/Meshes/SM_Rifle.SM_Rifle");

	// Surfaces as linear colours; alpha 1 marks bare metal (M_Item makes it metallic and glossier).
	const FLinearColor Olive(0.055f, 0.065f, 0.032f, 0.f);
	const FLinearColor OliveLight(0.1f, 0.11f, 0.06f, 0.f);
	const FLinearColor Tan(0.3f, 0.23f, 0.13f, 0.f);
	const FLinearColor Khaki(0.2f, 0.16f, 0.09f, 0.f);
	const FLinearColor Black(0.016f, 0.016f, 0.018f, 0.f);
	const FLinearColor Charcoal(0.04f, 0.04f, 0.045f, 0.f);
	const FLinearColor Steel(0.2f, 0.2f, 0.21f, 1.f);
	const FLinearColor DarkSteel(0.05f, 0.05f, 0.055f, 1.f);
	const FLinearColor Brass(0.55f, 0.36f, 0.1f, 1.f);
	const FLinearColor Copper(0.5f, 0.2f, 0.08f, 1.f);
	const FLinearColor Wood(0.17f, 0.075f, 0.03f, 0.f);
	const FLinearColor White(0.68f, 0.68f, 0.65f, 0.f);
	const FLinearColor Grey(0.3f, 0.3f, 0.3f, 0.f);
	const FLinearColor Red(0.45f, 0.03f, 0.025f, 0.f);
	const FLinearColor Navy(0.02f, 0.03f, 0.07f, 0.f);
	const FLinearColor Lens(0.01f, 0.03f, 0.04f, 1.f);
	const FLinearColor Teal(0.02f, 0.25f, 0.22f, 0.f);
	const FLinearColor Orange(0.8f, 0.3f, 0.03f, 0.f);

	FLinearColor Darker(const FLinearColor& Color, float Factor = 0.6f)
	{
		return FLinearColor(Color.R * Factor, Color.G * Factor, Color.B * Factor, Color.A);
	}

	/** A box of Size (full size) centred at Center, turned by Turn. */
	void Box(FBuilder& B, const FVector3f& Center, const FVector3f& Size, const FLinearColor& Color, const FRotator3f& Turn = FRotator3f::ZeroRotator)
	{
		B.AddBox(0, Center, Size * 0.5f, FQuat4f(Turn.Quaternion()), Color);
	}

	void Tube(FBuilder& B, const FVector3f& Base, const FVector3f& Axis, float Length, float Radius, const FLinearColor& Color, float TopRadius = -1.f, int32 Sides = 14)
	{
		B.AddTube(0, Base, Axis, Length, Radius, TopRadius < 0.f ? Radius : TopRadius, Sides, Color);
	}

	/** The upper half of an ellipsoid of Radii about Center (a helmet's shell). */
	void Dome(FBuilder& B, const FVector3f& Center, const FVector3f& Radii, const FLinearColor& Color, int32 Rings = 7, int32 Sides = 20)
	{
		TArray<TArray<int32>> Rows;
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			const float Lat = UE_HALF_PI * Ring / Rings;
			TArray<int32>& Row = Rows.AddDefaulted_GetRef();
			for (int32 Side = 0; Side <= Sides; ++Side)
			{
				const float Lon = UE_TWO_PI * Side / Sides;
				const FVector3f Unit(FMath::Cos(Lat) * FMath::Cos(Lon), FMath::Cos(Lat) * FMath::Sin(Lon), FMath::Sin(Lat));
				// An ellipsoid's normal leans by its radii.
				Row.Add(B.AddVertex(Center + Unit * Radii, (Unit / Radii).GetSafeNormal(), Color));
			}
		}
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const float Lat = UE_HALF_PI * (Ring + 0.5f) / Rings;
				const float Lon = UE_TWO_PI * (Side + 0.5f) / Sides;
				const FVector3f Out(FMath::Cos(Lat) * FMath::Cos(Lon), FMath::Cos(Lat) * FMath::Sin(Lon), FMath::Sin(Lat));
				B.AddQuad(0, Rows[Ring][Side], Rows[Ring][Side + 1], Rows[Ring + 1][Side + 1], Rows[Ring + 1][Side], Out);
			}
		}
	}

	// --- Ammunition, healing, throwables.

	/** A cardboard or steel box of rounds with the calibre's colour round its middle and a lid. */
	void AmmoBox(FBuilder& B, const FVector3f& Size, const FLinearColor& Body, const FLinearColor& Band)
	{
		Box(B, FVector3f(0.f, 0.f, Size.Z * 0.5f), Size, Body);
		Box(B, FVector3f(0.f, 0.f, Size.Z * 0.5f), FVector3f(Size.X * 0.3f, Size.Y + 0.3f, Size.Z + 0.3f), Band);
		Box(B, FVector3f(0.f, 0.f, Size.Z - 0.5f), FVector3f(Size.X + 0.4f, Size.Y + 0.4f, 1.f), Darker(Body));
	}

	/** One round lying on its side: a case of CaseColor, the bullet in front. */
	void Round(FBuilder& B, const FVector3f& Base, float Length, float Radius, const FLinearColor& CaseColor, const FLinearColor& TipColor)
	{
		const FVector3f Along(1.f, 0.f, 0.f);
		Tube(B, Base + FVector3f(0.f, 0.f, Radius), Along, Length * 0.7f, Radius, CaseColor, -1.f, 10);
		Tube(B, Base + FVector3f(Length * 0.7f, 0.f, Radius), Along, Length * 0.3f, Radius * 0.85f, TipColor, Radius * 0.25f, 10);
	}

	FLinearColor AmmoColor(TSubclassOf<UAmmoDefinition> Ammo)
	{
		return FLinearColor(GetDefault<UAmmoDefinition>(Ammo)->Color.R * 0.6f, GetDefault<UAmmoDefinition>(Ammo)->Color.G * 0.6f, GetDefault<UAmmoDefinition>(Ammo)->Color.B * 0.6f, 0.f);
	}

	void BuildAmmo556(FBuilder& B)
	{
		AmmoBox(B, FVector3f(24.f, 13.f, 10.f), Olive, AmmoColor(UAmmoDef_Rifle::StaticClass()));
		// A carry handle on the lid.
		Box(B, FVector3f(0.f, 0.f, 10.6f), FVector3f(9.f, 1.2f, 1.2f), Black);
	}

	void BuildAmmo9mm(FBuilder& B)
	{
		AmmoBox(B, FVector3f(16.f, 10.f, 7.f), FLinearColor(0.32f, 0.2f, 0.08f, 0.f), AmmoColor(UAmmoDef_Pistol::StaticClass()));
		Round(B, FVector3f(-3.f, 7.5f, 0.f), 3.f, 0.5f, Brass, Copper);
		Round(B, FVector3f(2.f, 8.f, 0.f), 3.f, 0.5f, Brass, Copper);
	}

	void BuildAmmo762(FBuilder& B)
	{
		AmmoBox(B, FVector3f(26.f, 14.f, 11.f), Darker(OliveLight), AmmoColor(UAmmoDef_Rifle762::StaticClass()));
		Box(B, FVector3f(0.f, 0.f, 11.6f), FVector3f(10.f, 1.2f, 1.2f), Black);
	}

	void BuildAmmo12G(FBuilder& B)
	{
		AmmoBox(B, FVector3f(18.f, 11.f, 8.f), FLinearColor(0.3f, 0.06f, 0.04f, 0.f), AmmoColor(UAmmoDef_Shotgun::StaticClass()));
		// Shells spilled beside it: red hulls on brass heads.
		for (int32 Shell = 0; Shell < 3; ++Shell)
		{
			const FVector3f Base(-5.f + Shell * 4.f, 8.5f + Shell * 0.8f, 1.f);
			Tube(B, Base, FVector3f(1.f, 0.f, 0.f), 1.2f, 1.15f, Brass, -1.f, 10);
			Tube(B, Base + FVector3f(1.2f, 0.f, 0.f), FVector3f(1.f, 0.f, 0.f), 5.8f, 1.1f, FLinearColor(0.5f, 0.04f, 0.03f, 0.f), -1.f, 10);
		}
	}

	void BuildAmmo338(FBuilder& B)
	{
		AmmoBox(B, FVector3f(14.f, 9.f, 7.5f), Charcoal, AmmoColor(UAmmoDef_Magnum::StaticClass()));
		for (int32 Index = 0; Index < 3; ++Index)
		{
			Round(B, FVector3f(-6.f + Index * 0.6f, 6.5f + Index * 2.f, 0.f), 9.2f, 0.75f, Brass, Copper);
		}
	}

	void BuildBandage(FBuilder& B)
	{
		// A rolled field dressing lying on its side, its end unrolled.
		Tube(B, FVector3f(0.f, -4.5f, 3.6f), FVector3f(0.f, 1.f, 0.f), 9.f, 3.6f, White, -1.f, 16);
		Box(B, FVector3f(6.f, 0.f, 0.15f), FVector3f(9.f, 8.6f, 0.3f), White);
		Box(B, FVector3f(0.f, 0.f, 7.3f), FVector3f(2.f, 9.2f, 0.25f), Grey);
	}

	void BuildFirstAid(FBuilder& B)
	{
		Box(B, FVector3f(0.f, 0.f, 4.5f), FVector3f(24.f, 16.f, 9.f), White);
		Box(B, FVector3f(0.f, 0.f, 6.f), FVector3f(24.4f, 16.4f, 0.8f), Grey);
		// The first aid sign's green: a red cross on white is the Red Cross's own emblem, and protected.
		const FLinearColor Green(0.02f, 0.26f, 0.11f, 0.f);
		Box(B, FVector3f(0.f, 0.f, 9.1f), FVector3f(8.f, 2.6f, 0.3f), Green);
		Box(B, FVector3f(0.f, 0.f, 9.1f), FVector3f(2.6f, 8.f, 0.3f), Green);
		Box(B, FVector3f(0.f, -8.6f, 6.f), FVector3f(8.f, 1.2f, 1.4f), Grey);
	}

	void BuildMedkit(FBuilder& B)
	{
		// A soft red bag: zip round the middle, carry handles, two pale straps over the lid.
		Box(B, FVector3f(0.f, 0.f, 7.5f), FVector3f(34.f, 20.f, 15.f), Red);
		Box(B, FVector3f(0.f, 0.f, 11.f), FVector3f(34.4f, 20.4f, 1.f), Black);
		for (const float Along : { -11.f, 11.f })
		{
			Box(B, FVector3f(Along, 0.f, 7.6f), FVector3f(2.6f, 20.5f, 15.4f), White);
		}
		for (const float Side : { -1.f, 1.f })
		{
			Box(B, FVector3f(0.f, Side * 6.f, 16.f), FVector3f(14.f, 1.4f, 1.6f), Black);
		}
	}

	void BuildEnergyDrink(FBuilder& B)
	{
		const FVector3f Up(0.f, 0.f, 1.f);
		Tube(B, FVector3f::ZeroVector, Up, 0.6f, 3.0f, Steel, 3.3f, 18);
		Tube(B, FVector3f(0.f, 0.f, 0.6f), Up, 10.8f, 3.3f, Teal, -1.f, 18);
		Tube(B, FVector3f(0.f, 0.f, 4.2f), Up, 2.4f, 3.33f, Orange, -1.f, 18);
		Tube(B, FVector3f(0.f, 0.f, 11.4f), Up, 0.8f, 3.3f, Steel, 2.8f, 18);
	}

	/** A grenade body lying on its side, its fuze toward +X. */
	void Fuze(FBuilder& B, float FrontX, float AxisZ)
	{
		Tube(B, FVector3f(FrontX, 0.f, AxisZ), FVector3f(1.f, 0.f, 0.f), 2.4f, 1.1f, Steel, -1.f, 10);
		Box(B, FVector3f(FrontX - 2.f, 0.f, AxisZ + 2.8f), FVector3f(6.f, 1.4f, 0.4f), Steel, FRotator3f(-12.f, 0.f, 0.f));
		Tube(B, FVector3f(FrontX + 1.f, 1.2f, AxisZ), FVector3f(0.f, 1.f, 0.f), 1.6f, 1.f, Steel, -1.f, 8);
	}

	void BuildFrag(FBuilder& B)
	{
		B.AddBlob(0, FVector3f(0.f, 0.f, 3.4f), FVector3f(4.2f, 3.4f, 3.4f), 2, 0.06f, 7, [](const FVector3f&) { return Olive; });
		Fuze(B, 3.6f, 3.4f);
	}

	void Canister(FBuilder& B, const FLinearColor& Body, const FLinearColor& Band, float Radius, float Length)
	{
		Tube(B, FVector3f(-Length * 0.5f, 0.f, Radius), FVector3f(1.f, 0.f, 0.f), Length, Radius, Body, -1.f, 16);
		Tube(B, FVector3f(-Length * 0.15f, 0.f, Radius), FVector3f(1.f, 0.f, 0.f), Length * 0.18f, Radius * 1.02f, Band, -1.f, 16);
		Fuze(B, Length * 0.5f, Radius);
	}

	void BuildSmoke(FBuilder& B) { Canister(B, FLinearColor(0.16f, 0.17f, 0.15f, 0.f), White, 3.2f, 13.f); }
	void BuildFlash(FBuilder& B)
	{
		Canister(B, Black, Steel, 3.f, 12.f);
		// The ports the flash bursts out of.
		for (int32 Ring = 0; Ring < 3; ++Ring)
		{
			Tube(B, FVector3f(-4.5f + Ring * 3.f, 0.f, 3.f), FVector3f(1.f, 0.f, 0.f), 0.5f, 3.05f, DarkSteel, -1.f, 16);
		}
	}
	void BuildIncendiary(FBuilder& B) { Canister(B, Red, Black, 3.3f, 14.f); }

	// --- Armour and backpacks.

	void HelmetShell(FBuilder& B, const FLinearColor& Shell, float Scale)
	{
		Dome(B, FVector3f(0.f, 0.f, 1.2f), FVector3f(13.f, 11.f, 15.f) * Scale, Shell);
		// The rim, a little proud of the shell.
		Dome(B, FVector3f(0.f, 0.f, 0.f), FVector3f(13.8f, 11.8f, 2.4f) * Scale, Darker(Shell, 0.7f));
	}

	void BuildHelmet1(FBuilder& B)
	{
		HelmetShell(B, Olive, 1.f);
		for (const float Side : { -1.f, 1.f })
		{
			Box(B, FVector3f(1.f, Side * 10.5f, 1.f), FVector3f(1.6f, 0.4f, 4.f), Black);
		}
	}

	void BuildHelmet2(FBuilder& B)
	{
		HelmetShell(B, Tan, 1.02f);
		Box(B, FVector3f(12.5f, 0.f, 10.f), FVector3f(2.f, 4.f, 3.f), Black, FRotator3f(-30.f, 0.f, 0.f));
		for (const float Side : { -1.f, 1.f })
		{
			Box(B, FVector3f(0.f, Side * 10.8f, 7.f), FVector3f(9.f, 0.8f, 1.6f), Black, FRotator3f(0.f, 0.f, Side * 18.f));
		}
	}

	void BuildHelmet3(FBuilder& B)
	{
		HelmetShell(B, Charcoal, 1.05f);
		for (const float Side : { -1.f, 1.f })
		{
			// Ear guards.
			Box(B, FVector3f(-1.f, Side * 11.8f, 5.f), FVector3f(8.f, 1.6f, 7.f), Black);
		}
		// A visor across the front.
		Box(B, FVector3f(12.f, 0.f, 7.f), FVector3f(1.f, 17.f, 6.5f), Lens, FRotator3f(-15.f, 0.f, 0.f));
	}

	void BuildVest1(FBuilder& B)
	{
		// A soft vest lying on its back.
		Box(B, FVector3f(0.f, 0.f, 2.5f), FVector3f(44.f, 34.f, 5.f), Navy);
		for (const float Side : { -1.f, 1.f })
		{
			Box(B, FVector3f(20.f, Side * 10.f, 4.5f), FVector3f(10.f, 6.f, 3.f), Darker(Navy));
		}
		Box(B, FVector3f(2.f, 0.f, 5.2f), FVector3f(14.f, 18.f, 0.4f), FLinearColor(0.05f, 0.06f, 0.1f, 0.f));
	}

	void BuildVest2(FBuilder& B)
	{
		Box(B, FVector3f(0.f, 0.f, 3.5f), FVector3f(40.f, 30.f, 7.f), Olive);
		for (const float Side : { -1.f, 1.f })
		{
			Box(B, FVector3f(-2.f, Side * 16.5f, 3.f), FVector3f(24.f, 3.f, 5.f), Darker(Olive, 0.8f));
			Box(B, FVector3f(19.f, Side * 9.f, 6.f), FVector3f(9.f, 6.f, 3.f), Darker(Olive, 0.8f));
		}
		for (int32 Pouch = -1; Pouch <= 1; ++Pouch)
		{
			Box(B, FVector3f(-8.f, Pouch * 8.f, 8.5f), FVector3f(12.f, 7.f, 4.f), OliveLight);
		}
	}

	void BuildVest3(FBuilder& B)
	{
		Box(B, FVector3f(0.f, 0.f, 4.f), FVector3f(44.f, 34.f, 8.f), Black);
		Box(B, FVector3f(21.f, 0.f, 6.f), FVector3f(6.f, 26.f, 6.f), Charcoal);
		Box(B, FVector3f(-24.f, 0.f, 3.f), FVector3f(8.f, 18.f, 4.f), Charcoal);
		for (const float Side : { -1.f, 1.f })
		{
			Box(B, FVector3f(-2.f, Side * 18.5f, 4.f), FVector3f(26.f, 3.f, 7.f), Charcoal);
		}
		for (int32 Pouch = 0; Pouch < 4; ++Pouch)
		{
			Box(B, FVector3f(-9.f, -10.5f + Pouch * 7.f, 10.f), FVector3f(12.f, 6.f, 4.f), Charcoal);
		}
	}

	void BuildBackpack1(FBuilder& B)
	{
		Box(B, FVector3f(0.f, 0.f, 7.f), FVector3f(32.f, 24.f, 14.f), OliveLight);
		Box(B, FVector3f(-4.f, 0.f, 15.f), FVector3f(14.f, 18.f, 4.f), Olive);
		Box(B, FVector3f(14.f, 0.f, 13.f), FVector3f(6.f, 24.4f, 2.f), Olive);
	}

	void BuildBackpack2(FBuilder& B)
	{
		Box(B, FVector3f(0.f, 0.f, 9.f), FVector3f(42.f, 30.f, 18.f), Tan);
		for (const float Side : { -1.f, 1.f })
		{
			Box(B, FVector3f(-2.f, Side * 16.5f, 7.f), FVector3f(20.f, 4.f, 12.f), Khaki);
		}
		Box(B, FVector3f(-4.f, 0.f, 19.f), FVector3f(20.f, 22.f, 4.f), Khaki);
		Box(B, FVector3f(19.f, 0.f, 16.5f), FVector3f(6.f, 30.4f, 3.f), Khaki);
	}

	void BuildBackpack3(FBuilder& B)
	{
		Box(B, FVector3f(0.f, 0.f, 11.f), FVector3f(54.f, 34.f, 22.f), Charcoal);
		// A sleeping roll strapped across the top.
		Tube(B, FVector3f(30.f, -17.f, 9.f), FVector3f(0.f, 1.f, 0.f), 34.f, 6.f, Olive, -1.f, 16);
		for (const float Side : { -1.f, 1.f })
		{
			Box(B, FVector3f(-4.f, Side * 19.f, 9.f), FVector3f(26.f, 5.f, 14.f), Black);
		}
		Box(B, FVector3f(-6.f, 0.f, 23.5f), FVector3f(26.f, 26.f, 5.f), Black);
		for (int32 Strip = 0; Strip < 3; ++Strip)
		{
			Box(B, FVector3f(-14.f + Strip * 8.f, 0.f, 26.2f), FVector3f(1.2f, 24.f, 0.4f), Charcoal);
		}
	}

	// --- Attachments: lying along X; sights' pivots under their mount, the suppressor's at its back on its axis,
	// grips' at their clamp, so the same model sits right on a weapon.

	void BuildRedDot(FBuilder& B)
	{
		Box(B, FVector3f(0.f, 0.f, 0.6f), FVector3f(5.f, 3.f, 1.2f), Black);
		Box(B, FVector3f(0.f, 0.f, 2.8f), FVector3f(5.5f, 3.2f, 3.2f), Charcoal);
		Tube(B, FVector3f(2.75f, 0.f, 2.8f), FVector3f(1.f, 0.f, 0.f), 0.6f, 1.5f, Black, -1.f, 14);
		Tube(B, FVector3f(-2.95f, 0.f, 2.8f), FVector3f(1.f, 0.f, 0.f), 0.25f, 1.25f, FLinearColor(0.3f, 0.02f, 0.02f, 1.f), -1.f, 14);
	}

	void BuildHolo(FBuilder& B)
	{
		Box(B, FVector3f(0.f, 0.f, 0.6f), FVector3f(8.f, 3.6f, 1.2f), Black);
		for (const float Side : { -1.f, 1.f })
		{
			Box(B, FVector3f(1.f, Side * 1.8f, 3.2f), FVector3f(6.f, 0.6f, 4.4f), Charcoal);
		}
		Box(B, FVector3f(1.f, 0.f, 5.6f), FVector3f(6.f, 4.2f, 0.8f), Charcoal);
		Box(B, FVector3f(3.5f, 0.f, 3.2f), FVector3f(0.2f, 3.f, 3.6f), Lens);
		Box(B, FVector3f(-2.5f, 0.f, 2.f), FVector3f(3.f, 3.2f, 2.4f), Charcoal);
	}

	/** A scope tube with its eyepiece behind and objective bell in front, on two rings. */
	void Scope(FBuilder& B, float Length, float TubeRadius, float BellRadius, bool bTurrets)
	{
		const FVector3f Along(1.f, 0.f, 0.f);
		const float AxisZ = 2.4f + BellRadius;
		Tube(B, FVector3f(-Length * 0.5f, 0.f, AxisZ), Along, Length, TubeRadius, Black, -1.f, 16);
		Tube(B, FVector3f(-Length * 0.5f - 3.f, 0.f, AxisZ), Along, 3.f, TubeRadius * 1.35f, Black, TubeRadius, 16);
		Tube(B, FVector3f(Length * 0.5f, 0.f, AxisZ), Along, Length * 0.22f, TubeRadius, Black, BellRadius, 16);
		Tube(B, FVector3f(Length * 0.72f - 0.1f, 0.f, AxisZ), Along, 0.2f, BellRadius * 0.92f, Lens, -1.f, 16);
		for (const float Ring : { -0.25f, 0.25f })
		{
			Box(B, FVector3f(Length * Ring, 0.f, AxisZ * 0.5f), FVector3f(1.6f, 2.4f, AxisZ), Charcoal);
		}
		if (bTurrets)
		{
			Tube(B, FVector3f(0.f, 0.f, AxisZ + TubeRadius), FVector3f(0.f, 0.f, 1.f), 1.6f, 1.1f, Black, -1.f, 10);
			Tube(B, FVector3f(0.f, TubeRadius, AxisZ), FVector3f(0.f, 1.f, 0.f), 1.6f, 1.1f, Black, -1.f, 10);
		}
	}

	void BuildScope2x(FBuilder& B) { Scope(B, 9.f, 1.7f, 2.1f, false); }
	void BuildScope4x(FBuilder& B) { Scope(B, 16.f, 1.6f, 2.6f, true); }
	void BuildScope8x(FBuilder& B) { Scope(B, 24.f, 1.7f, 3.3f, true); }

	void BuildSuppressor(FBuilder& B)
	{
		const FVector3f Along(1.f, 0.f, 0.f);
		Tube(B, FVector3f(0.f, 0.f, 0.f), Along, 1.f, 1.1f, DarkSteel, -1.f, 12);
		Tube(B, FVector3f(1.f, 0.f, 0.f), Along, 17.f, 1.9f, Black, -1.f, 16);
		Tube(B, FVector3f(18.f, 0.f, 0.f), Along, 1.f, 1.9f, Charcoal, 1.4f, 16);
	}

	void BuildExtendedMag(FBuilder& B)
	{
		// Lying on its side, a little curved.
		Box(B, FVector3f(-4.f, 0.f, 1.7f), FVector3f(12.f, 8.f, 3.4f), Black);
		Box(B, FVector3f(6.5f, 0.6f, 1.7f), FVector3f(10.f, 8.f, 3.4f), Black, FRotator3f(0.f, 8.f, 0.f));
		Box(B, FVector3f(-10.6f, 0.f, 1.7f), FVector3f(1.4f, 9.f, 3.8f), Charcoal);
	}

	void BuildVerticalGrip(FBuilder& B)
	{
		Box(B, FVector3f(0.f, 0.f, -0.6f), FVector3f(4.f, 2.6f, 1.2f), Black);
		Tube(B, FVector3f(0.f, 0.f, -1.2f), FVector3f(0.f, 0.f, -1.f), 9.f, 1.6f, Charcoal, 1.4f, 14);
	}

	void BuildAngledGrip(FBuilder& B)
	{
		Box(B, FVector3f(0.f, 0.f, -0.6f), FVector3f(7.f, 2.6f, 1.2f), Black);
		Box(B, FVector3f(-0.5f, 0.f, -2.6f), FVector3f(7.5f, 2.4f, 3.f), Charcoal, FRotator3f(28.f, 0.f, 0.f));
	}

	void BuildTacticalStock(FBuilder& B)
	{
		// Lying on its side: the buffer tube and the stock on it.
		Tube(B, FVector3f(0.f, 0.f, 2.f), FVector3f(1.f, 0.f, 0.f), 14.f, 1.4f, Black, -1.f, 12);
		Box(B, FVector3f(-4.f, 0.f, 2.2f), FVector3f(11.f, 9.f, 4.2f), Charcoal);
		Box(B, FVector3f(-10.f, 0.f, 2.2f), FVector3f(1.5f, 13.f, 4.4f), Black);
	}

	// --- Guns: grip at the pivot, barrel along +Y, up along +Z, drawn about a metre long and scaled to fit.

	void BuildSMG(FBuilder& B)
	{
		const FVector3f Forward(0.f, 1.f, 0.f);
		Box(B, FVector3f(0.f, 6.f, 6.5f), FVector3f(4.4f, 22.f, 7.f), Black);
		Box(B, FVector3f(0.f, 6.f, 10.3f), FVector3f(2.f, 16.f, 0.8f), Charcoal);
		Tube(B, FVector3f(0.f, 17.f, 7.f), Forward, 10.f, 1.7f, Black);
		Tube(B, FVector3f(0.f, 27.f, 7.f), Forward, 5.f, 0.8f, DarkSteel);
		Box(B, FVector3f(0.f, 9.5f, -4.f), FVector3f(2.6f, 4.f, 16.f), Black, FRotator3f(0.f, 0.f, -6.f));
		Box(B, FVector3f(0.f, -1.f, -0.5f), FVector3f(3.f, 4.f, 9.f), Charcoal, FRotator3f(0.f, 0.f, 14.f));
		Box(B, FVector3f(0.f, 1.5f, 2.f), FVector3f(1.f, 6.f, 0.8f), Black);
		for (const float Side : { -1.f, 1.f })
		{
			Tube(B, FVector3f(Side * 1.3f, -4.f, 6.f), FVector3f(0.f, -1.f, 0.f), 18.f, 0.45f, Steel, -1.f, 8);
		}
		Box(B, FVector3f(0.f, -22.f, 4.5f), FVector3f(4.4f, 1.6f, 9.f), Black);
	}

	void BuildShotgun(FBuilder& B)
	{
		const FVector3f Forward(0.f, 1.f, 0.f);
		Box(B, FVector3f(0.f, 6.f, 7.f), FVector3f(4.6f, 24.f, 7.f), DarkSteel);
		Tube(B, FVector3f(0.f, 18.f, 9.4f), Forward, 46.f, 1.25f, DarkSteel);
		Tube(B, FVector3f(0.f, 18.f, 6.3f), Forward, 38.f, 1.35f, DarkSteel);
		Box(B, FVector3f(0.f, 31.f, 6.2f), FVector3f(5.2f, 15.f, 4.8f), Wood);
		Box(B, FVector3f(0.f, 63.6f, 10.9f), FVector3f(0.6f, 0.6f, 0.6f), Steel);
		Box(B, FVector3f(0.f, 0.5f, 2.2f), FVector3f(1.f, 6.f, 0.8f), Black);
		Box(B, FVector3f(0.f, -3.f, -0.5f), FVector3f(3.2f, 4.5f, 10.f), Wood, FRotator3f(0.f, 0.f, 16.f));
		Box(B, FVector3f(0.f, -21.f, 5.f), FVector3f(4.f, 30.f, 8.f), Wood, FRotator3f(0.f, 0.f, -4.f));
		Box(B, FVector3f(0.f, -36.6f, 4.f), FVector3f(4.4f, 1.6f, 10.f), Black);
	}

	void BuildDMR(FBuilder& B)
	{
		const FVector3f Forward(0.f, 1.f, 0.f);
		Box(B, FVector3f(0.f, 4.f, 7.5f), FVector3f(5.f, 26.f, 8.f), Tan);
		Box(B, FVector3f(0.f, 8.f, 12.1f), FVector3f(2.2f, 30.f, 1.2f), Black);
		Box(B, FVector3f(0.f, 27.f, 8.f), FVector3f(5.4f, 20.f, 6.4f), Tan);
		Tube(B, FVector3f(0.f, 37.f, 8.5f), Forward, 34.f, 1.05f, DarkSteel);
		Tube(B, FVector3f(0.f, 70.f, 8.5f), Forward, 6.f, 1.5f, Black);
		Box(B, FVector3f(0.f, 8.f, -1.5f), FVector3f(3.f, 7.f, 12.f), Black, FRotator3f(0.f, 0.f, -8.f));
		Box(B, FVector3f(0.f, -2.f, -0.5f), FVector3f(3.f, 4.5f, 9.f), Black, FRotator3f(0.f, 0.f, 16.f));
		Box(B, FVector3f(0.f, 0.5f, 2.6f), FVector3f(1.f, 6.f, 0.8f), Black);
		Box(B, FVector3f(0.f, -20.f, 6.f), FVector3f(4.2f, 24.f, 7.5f), Tan);
		Box(B, FVector3f(0.f, -17.f, 10.5f), FVector3f(3.6f, 14.f, 2.f), Tan);
		Box(B, FVector3f(0.f, -32.8f, 5.5f), FVector3f(4.6f, 1.6f, 9.5f), Black);
	}

	void BuildSniper(FBuilder& B)
	{
		const FVector3f Forward(0.f, 1.f, 0.f);
		Box(B, FVector3f(0.f, 22.f, 5.5f), FVector3f(5.f, 34.f, 6.f), OliveLight);
		Box(B, FVector3f(0.f, 2.f, 9.f), FVector3f(4.2f, 22.f, 6.f), DarkSteel);
		Tube(B, FVector3f(0.f, 13.f, 10.f), Forward, 80.f, 1.25f, DarkSteel, 1.f);
		Tube(B, FVector3f(0.f, 93.f, 10.f), Forward, 5.f, 1.6f, Black);
		Tube(B, FVector3f(2.1f, -3.f, 10.f), FVector3f(1.f, 0.f, 0.f), 4.f, 0.55f, Steel, -1.f, 8);
		Box(B, FVector3f(6.2f, -3.f, 10.f), FVector3f(1.6f, 1.6f, 1.6f), Steel);
		Box(B, FVector3f(0.f, 4.f, 1.5f), FVector3f(3.f, 6.f, 5.f), Black);
		Box(B, FVector3f(0.f, -6.f, -0.5f), FVector3f(3.2f, 4.5f, 9.f), OliveLight, FRotator3f(0.f, 0.f, 18.f));
		Box(B, FVector3f(0.f, -1.f, 2.6f), FVector3f(1.f, 6.f, 0.8f), Black);
		Box(B, FVector3f(0.f, -24.f, 5.5f), FVector3f(4.6f, 30.f, 8.f), OliveLight);
		Box(B, FVector3f(0.f, -20.f, 10.f), FVector3f(4.f, 14.f, 2.2f), OliveLight);
		Box(B, FVector3f(0.f, -39.8f, 5.f), FVector3f(5.f, 1.6f, 10.f), Black);
		for (const float Side : { -1.f, 1.f })
		{
			Box(B, FVector3f(Side * 1.6f, 28.f, 1.6f), FVector3f(0.8f, 18.f, 0.8f), Black);
		}
	}

	UMaterial* MakeItemMaterial()
	{
		UMaterial* Material = IronveilMapMaterials::New(ItemsRoot, TEXT("M_Item"));
		if (!Material)
		{
			return nullptr;
		}
		FIronveilMaterialGraph Graph(*Material);
		const FIronveilMaterialPin Vertex = Graph.VertexColor();
		// Stored gamma-encoded, so squared back; alpha marks bare metal.
		const FIronveilMaterialPin Color = Graph.Power({ Vertex.Expression, 0 }, 2.2f);
		const FIronveilMaterialPin Metal = { Vertex.Expression, 4 };
		Graph.Output(Color, MP_BaseColor);
		Graph.Output(Graph.Mul(Metal, Graph.Scalar(0.85f)), MP_Metallic);
		Graph.Output(Graph.Lerp(Graph.Scalar(0.72f), Graph.Scalar(0.36f), Metal), MP_Roughness);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	struct FModel
	{
		const TCHAR* Name;
		void (*Build)(FBuilder&);
		/** Guns only: their length against Epic's rifle (0 for items, drawn at real size). */
		float LengthOfRifle = 0.f;
	};
}

UIronveilItemsCommandlet::UIronveilItemsCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UIronveilItemsCommandlet::Main(const FString& Params)
{
	UMaterial* Material = MakeItemMaterial();
	if (!Material)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Items: the material could not be made."));
		return 1;
	}
	// Guns are drawn about a metre long and scaled against the rifle every weapon is held like.
	const UStaticMesh* Rifle = LoadObject<UStaticMesh>(nullptr, RiflePath);
	const FBox RifleBounds = Rifle ? Rifle->GetBoundingBox() : FBox(FVector(-3.f, -25.f, -8.f), FVector(3.f, 55.f, 12.f));
	const float RifleLength = RifleBounds.Max.Y - RifleBounds.Min.Y;
	UE_LOG(LogIronveilContent, Display, TEXT("Items: the rifle runs %.1f to %.1f cm along its barrel, %.1f to %.1f cm up."),
		RifleBounds.Min.Y, RifleBounds.Max.Y, RifleBounds.Min.Z, RifleBounds.Max.Z);

	const FModel Models[] = {
		{ TEXT("SM_Item_Ammo556"), BuildAmmo556 }, { TEXT("SM_Item_Ammo9mm"), BuildAmmo9mm }, { TEXT("SM_Item_Ammo762"), BuildAmmo762 },
		{ TEXT("SM_Item_Ammo12G"), BuildAmmo12G }, { TEXT("SM_Item_Ammo338"), BuildAmmo338 },
		{ TEXT("SM_Item_Bandage"), BuildBandage }, { TEXT("SM_Item_FirstAid"), BuildFirstAid }, { TEXT("SM_Item_Medkit"), BuildMedkit },
		{ TEXT("SM_Item_EnergyDrink"), BuildEnergyDrink },
		{ TEXT("SM_Item_Frag"), BuildFrag }, { TEXT("SM_Item_Smoke"), BuildSmoke }, { TEXT("SM_Item_Flash"), BuildFlash },
		{ TEXT("SM_Item_Incendiary"), BuildIncendiary },
		{ TEXT("SM_Item_Helmet1"), BuildHelmet1 }, { TEXT("SM_Item_Helmet2"), BuildHelmet2 }, { TEXT("SM_Item_Helmet3"), BuildHelmet3 },
		{ TEXT("SM_Item_Vest1"), BuildVest1 }, { TEXT("SM_Item_Vest2"), BuildVest2 }, { TEXT("SM_Item_Vest3"), BuildVest3 },
		{ TEXT("SM_Item_Backpack1"), BuildBackpack1 }, { TEXT("SM_Item_Backpack2"), BuildBackpack2 }, { TEXT("SM_Item_Backpack3"), BuildBackpack3 },
		{ TEXT("SM_Item_RedDot"), BuildRedDot }, { TEXT("SM_Item_Holo"), BuildHolo }, { TEXT("SM_Item_Scope2x"), BuildScope2x },
		{ TEXT("SM_Item_Scope4x"), BuildScope4x }, { TEXT("SM_Item_Scope8x"), BuildScope8x }, { TEXT("SM_Item_Suppressor"), BuildSuppressor },
		{ TEXT("SM_Item_ExtendedMag"), BuildExtendedMag }, { TEXT("SM_Item_VerticalGrip"), BuildVerticalGrip },
		{ TEXT("SM_Item_AngledGrip"), BuildAngledGrip }, { TEXT("SM_Item_TacticalStock"), BuildTacticalStock },
		{ TEXT("SM_Gun_SMG"), BuildSMG, 0.75f }, { TEXT("SM_Gun_Shotgun"), BuildShotgun, 1.05f }, { TEXT("SM_Gun_DMR"), BuildDMR, 1.15f },
		{ TEXT("SM_Gun_Sniper"), BuildSniper, 1.3f },
	};
	int32 Saved = 0;
	for (const FModel& Model : Models)
	{
		FBuilder Drawn;
		Model.Build(Drawn);
		const FIronveilMeshBuilder* Final = &Drawn;
		FBuilder Scaled;
		if (Model.LengthOfRifle > 0.f)
		{
			const FBox3f Bounds = Drawn.GetBounds();
			const float Scale = Model.LengthOfRifle * RifleLength / FMath::Max(Bounds.Max.Y - Bounds.Min.Y, 1.f);
			Scaled.Append(Drawn, FTransform3f(FQuat4f::Identity, FVector3f::ZeroVector, FVector3f(Scale)));
			Final = &Scaled;
		}
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(ModelsRoot / Model.Name, { Final }, { 1.f }, { Material }, EIronveilMeshCollision::None);
		const FBox3f Bounds = Final->GetBounds();
		UE_LOG(LogIronveilContent, Display, TEXT("  %s: %d triangles, %.0f x %.0f x %.0f cm."), Model.Name, Final->NumTriangles(),
			Bounds.Max.X - Bounds.Min.X, Bounds.Max.Y - Bounds.Min.Y, Bounds.Max.Z - Bounds.Min.Z);
		Saved += Mesh ? 1 : 0;
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Items: %d of %d models saved."), Saved, UE_ARRAY_COUNT(Models));
	return Saved == UE_ARRAY_COUNT(Models) ? 0 : 1;
}
