#include "IronveilCanopyModel.h"

#include "Drop/IronveilCanopyComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "UObject/Package.h"

namespace IronveilCanopyModelDetail
{
	using FPin = FIronveilMaterialPin;
	using ECanopyData = UIronveilCanopyComponent::EData;

	const FString ModelsRoot = TEXT("/Game/Items/Models");
	const FString SheetsRoot = TEXT("/Game/Items/Sheets");
	/**
	 * Shown from this share of the screen's height: the whole wing up to 25 m from the eyes, the lighter ones to 62 m and past
	 * it (the wing's bounds have a radius of 3.47 m, and the usual view shows one of 1.78 m at 1 m over its whole height).
	 * What a model lacks must have faded by there: from 40 m on, as it was, half of the lines went in one picture.
	 */
	const TArray<float> ScreenSizes = { 1.f, 0.245f, 0.10f };
	/** Of each vertex, as the builder writes it: place, normal, colour and six pairs. */
	constexpr int32 FloatsAVertex = 22;
	constexpr int32 PairsAVertex = 6;

	FString SourceFolder() { return FPaths::ProjectDir() / TEXT("Local/Sources/Made/Canopy"); }

	UTexture2D* SaveTexture(const TCHAR* File, const TCHAR* Name, bool bNormal)
	{
		FImage Image;
		if (!FImageUtils::LoadImage(*(SourceFolder() / File), Image) || Image.SizeX <= 0)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Canopy: %s cannot be read."), File);
			return nullptr;
		}
		// Plain numbers in every channel.
		Image.GammaSpace = EGammaSpace::Linear;
		FImage Bytes;
		Image.CopyTo(Bytes, ERawImageFormat::BGRA8, EGammaSpace::Linear);
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(SheetsRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UTexture2D* const Texture = NewObject<UTexture2D>(Package, Name, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Bytes.SizeX, Bytes.SizeY, 1, 1, TSF_BGRA8, Bytes.RawData.GetData());
		Texture->SRGB = false;
		Texture->CompressionSettings = bNormal ? TC_Normalmap : TC_Default;
		Texture->LODGroup = bNormal ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
		// The wing is hidden until it opens, and streaming brings nothing for what is hidden: the first one of a match opened with
		// its print as a smear for a third of a second. Both sheets together are about 1.5 MB on a phone.
		Texture->NeverStream = true;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	/**
	 * The wing's shape and how it moves, the same sums as deform(), sewn(), bundle(), pilot() and node() in
	 * Tools/BuildCanopy.py, which draw the builder's own pictures: whoever changes one changes both. Sewn is 1 for a line that
	 * ends there: folded, they all come out of the bundle's mouth together. Going runs from 0 to 1 once the wing is let go: its
	 * lines sag and thin away in the first sixth of it, the cloth empties into loose folds, its nose falls and its tips are
	 * blown up: seen from behind it so shows its underside, never its edge as a streamer; and it crumples to a third of its
	 * width before it dissolves, or the holes would be seen eating a whole wing. The outermost line is sewn to the flap
	 * at the wing's end, 19 cm down (HEM there), just over its hem: any lower it ends in the empty air.
	 */
	const TCHAR* const WingCode = TEXT(R"(
struct FWing
{
	float Packed, Out, Wide, Flutter, Going, Clock;
	float2 Fallen;

	float3 Seam(float2 At)
	{
		float Trim = 1.0 - 0.32 * pow(abs(At.x), 3.2);
		float Turn = At.x * 0.863938;
		float Deep = abs(At.x) > 0.99 ? 19.0 : 0.0;
		float Belly = 0.276 * Deep * sign(At.x);
		return float3(66.0 - 67.5 * (1.0 - Trim) - At.y * 225.0 * Trim, (420.0 - Deep) * sin(Turn) + Belly * cos(Turn), (420.0 - Deep) * cos(Turn) - Belly * sin(Turn));
	}
	float4 Bundle(float Q)
	{
		float Grown = smoothstep(0.0, 0.5, Out);
		return float4(5.0 * sin(3.5 * Q + 1.0), 4.0 * sin(4.2 * Q), max(Out, 0.0) * 395.0 + (110.0 * Q - 50.0) * Grown, Grown);
	}
	float3 Crown() { return lerp(Bundle(1.0).xyz, float3(-8.0, 0.0, 458.0), smoothstep(0.15, 0.7, 1.0 - Packed)); }
	float4 Pilot()
	{
		float Left = 1.0 - smoothstep(0.15, 0.7, 1.0 - Packed);
		Left *= step(0.35, Left);
		float Ahead = saturate((Out + 0.25) * 2.0);
		return float4(Crown() + float3(0.0, 0.0, 95.0 * Ahead * Left), saturate(2.5 * Ahead) * Left);
	}
	float3 Moved(float3 P, float2 At, float Sewn)
	{
		float Far = abs(At.x);
		float Dive = saturate(Flutter - 1.0);
		float Limp = smoothstep(0.0, 0.75, Going);
		float Fill = smoothstep(Far * 0.5, Far * 0.5 + 0.5, 1.0 - Packed);
		float Pull = saturate(At.x > 0.0 ? Fallen.y : Fallen.x) * smoothstep(0.05, 0.4, Far) * smoothstep(0.55, 1.0, At.y);
		float3 Up = float3(0.0, sin(At.x * 0.863938), cos(At.x * 0.863938));
		float Over = max(length(P.yz) - 420.0, 0.0);
		float Cell = frac((At.x + 1.0) * 7.5);
		float Lifted = 4.0 * Cell * (1.0 - Cell) * smoothstep(0.7, 1.0, At.y) * Dive;
		float3 Full = P;
		Full.x = 66.0 + (P.x - 66.0) * (1.0 - 0.08 * Dive) * (1.0 - 0.55 * Limp) + 7.0 * Lifted + 14.0 * Limp * sin(7.0 * At.x + 2.0 * At.y);
		Full.y *= Wide * (1.0 - 0.58 * Limp);
		float Lift = 1.3 * (0.25 + 0.75 * At.y) * (1.0 + 0.8 * Far * Far * Far) * Flutter * sin(6.28318 * frac(2.2 * Clock) - 7.0 * At.y + 11.0 * At.x) - 16.0 * Pull;
		Lift += 2.4 * smoothstep(0.7, 1.0, At.y) * (0.7 + 0.3 * sin(6.28318 * frac(0.37 * Clock) + 4.0 * At.x)) * sin(6.28318 * frac(3.1 * Clock) + 15.0 * At.x);
		Lift += Lifted * (6.0 + 2.2 * sin(6.28318 * frac(6.0 * Clock) + 19.0 * At.x));
		Lift += Limp * (15.0 * sin(8.0 * At.x + 2.5 * At.y + 1.3) + 9.0 * sin(19.0 * At.x - 5.0 * At.y) - 0.8 * Over);
		Full += Up * Lift;
		Full.z += Limp * (105.0 * Far * Far - (1.0 - At.y) * (115.0 - 45.0 * Far) * (1.0 + 0.18 * sin(6.0 * At.x + 0.8)));
		Full = lerp(Full, float3(-20.0, 0.0, 370.0), 0.5 * smoothstep(0.3, 1.0, Going));
		float Loose = Sewn > 0.5 ? smoothstep(0.0, 0.25, Fill) : 1.0;
		float4 Middle = Bundle(At.y * Loose);
		float Girth = 17.0 * pow(max(sin(3.14159 * (0.05 + 0.9 * At.y)), 0.001), 0.6) * (1.0 + 0.10 * cos(21.9911 * At.x + 2.0 * At.y)) * (Over > 0.5 ? 1.0 : 0.8);
		Girth = lerp(1.5, Girth, Loose);
		float3 Bag = Middle.xyz + Girth * Middle.w * float3(cos(3.14159 * At.x), sin(3.14159 * At.x), 0.0);
		return lerp(Bag, Full, Fill);
	}
	float3 Node(float Height, float2 At, float3 Riser)
	{
		float3 Found = Riser + (Moved(Seam(At), At, 1.0) - Riser) * Height;
		Found.z -= 120.0 * saturate(Going * 6.0) * saturate(Height * (1.0 - Height));
		return Found;
	}
};
FWing Wing;
Wing.Packed = Packed; Wing.Out = Out; Wing.Wide = Wide; Wing.Flutter = Flutter; Wing.Going = Going; Wing.Clock = Clock;
Wing.Fallen = max(52.0 - float2(HandL.z, HandR.z), 0.0) / 45.0;
Along = 0.0;
if (What.x < 0.5)
{
	return Wing.Moved(P, Low, 0.0);
}
if (What.x > 2.5)
{
	float4 Chute = Wing.Pilot();
	return Chute.xyz + (P - float3(-8.0, 0.0, 458.0)) * Chute.w;
}
float Side = fmod(What.y + 0.1, 2.0) > 1.0 ? 1.0 : 0.0;
float Rear = What.y > 1.5 ? 1.0 : 0.0;
float3 Riser = float3(Rear > 0.5 ? -12.0 : 10.0, Side > 0.5 ? 17.0 : -17.0, Rear > 0.5 ? 58.0 : 60.0);
float3 Hand = Side > 0.5 ? HandR : HandL;
float3 Shoulder = (Side > 0.5 ? ShoulderR : ShoulderL) + float3(Rear > 0.5 ? -3.0 : 3.0, 0.0, 0.0);
float3 One = High.x < -3.5 ? Wing.Crown() : High.x < -1.5 ? Hand : High.x < -0.5 ? Shoulder : Wing.Node(High.x, Low, Riser);
float3 Two = High.y < -4.5 ? Wing.Pilot().xyz : High.y < -2.5 ? Riser * float3(1.0, -1.0, 1.0) : Wing.Node(High.y, Top, Riser);
Along = Two - One;
bool bHeld = abs(High.x + 2.0) < 0.5 && Strip.x < 0.5;
float3 Place = One + Along * (bHeld ? Strip.x * 100.0 / max(length(Along), 1.0) : Strip.x);
// The two halves of the handle's loop, up to where they meet.
Place.y += bHeld ? (High.x < -2.1 ? 1.6 : -1.6) * saturate((0.09 - Strip.x) / 0.045) : 0.0;
return Place;)");

	/**
	 * Where a line's edge goes: its strip turns its face to the eye and covers at least 2 pixels of every row or column it
	 * passes. With less, the phone's smoothing over time breaks it up into dots and ladders as soon as the view turns. Far off,
	 * where many stand side by side, about one pixel does. Keep is how much of its own dark colour is left. Those for near by
	 * only (What.x 2) go from 15 to 23 m, every second one of the rest (2.3) from 27 to 42 m, the brakes and all but two a side
	 * (1.4) from 45 to 57 m, the last of them, half a pixel wider as they stand alone, from 110 to 160 m; a view through a sight
	 * counts as nearer. Where the look goes along the wing (Span) those of its far side (Top.x) are finer,
	 * and from 15 m on go with the first ones: right behind the near side's they made a bar. Each goes as a whole, one after
	 * the other from the middle out: it pales and is no longer drawn; grown thin they went to pieces. So how far off and from
	 * where is asked of the whole wing (Home, from its middle to the eye). They throw no shadow: a strip turned to the sun laid
	 * dots over the strips turned to the eye. The same sum as placed() in Tools/BuildCanopy.py.
	 */
	const TCHAR* const LineCode = TEXT(R"(
Keep = 1.0;
if (What.x < 0.5 || What.x > 2.5)
{
	return Shift;
}
float3 Look = -(Ray + Shift);
float3 Side = cross(Along, Look);
Side /= max(length(Side), 0.001);
float Far = length(Home) * 1.77778 / ResolvedView.ViewToClip[1][1];
float Behind = -dot(Home, Span) * sign(Top.x) / max(length(Home) * length(Span), 0.001);
float Pixel = max(dot(-Look, ResolvedView.ViewForward), 1.0) * 2.0 / (ResolvedView.ViewToClip[0][0] * ResolvedView.ViewSizeAndInvSize.x);
float Real = abs(Strip.y);
float Whole = max(abs(dot(Side, ResolvedView.ViewRight)), abs(dot(Side, ResolvedView.ViewUp))) * (1.0 - 0.25 * smoothstep(0.866, 0.94, Behind));
float Alone = saturate((Far - 4500.0) / 1200.0);
float Wide = max(Real, Pixel * (lerp(Whole, 0.55, smoothstep(1800.0, 4500.0, Far)) + 0.2 * Alone * Alone));
float Near = saturate((Far - 1500.0) / 800.0);
float Gone = What.x > 2.15 ? saturate((Far - 2700.0) / 1500.0) : What.x > 1.5 ? Near : What.x > 1.2 ? Alone : 0.0;
Gone = max(Gone, saturate((Behind - 0.90) / 0.07) * Near);
// One that carries others at its upper end goes after them.
float Own = min(abs(Top.x) + (High.y < 0.99 ? 0.27 : 0.0), 1.0);
float Left = saturate(1.0 - (Gone - 0.75 * Own) * 4.0) * saturate((16000.0 - Far) / 5000.0);
Keep = lerp(0.93, 0.75, smoothstep(2000.0, 9000.0, Far)) * lerp(0.35, 1.0, Left);
Wide *= Left > 0.0 ? 1.0 - saturate(Going * 6.0) : 0.0;
#if SHADOW_DEPTH_SHADER
Wide = 0.0;
#endif
return Shift + Side * sign(Strip.y) * Wide;)");

	/**
	 * Where the cloth that was let go still is: on the last quarter of its way, crumpled small, it goes from its tips and hems
	 * inward, its rim ragged by patches a hand wide that stay where they are on the cloth. Single pixels, whichever took their turn, boiled in the phone's
	 * smoothing before a bright sky. The same sum as holds() in Tools/BuildCanopy.py.
	 */
	const TCHAR* const HoldsCode = TEXT(R"(
struct FCloth
{
	float Grain(float2 P)
	{
		float3 A = frac(P.xyx * 0.1031);
		A += dot(A, A.yzx + 33.33);
		return frac((A.x + A.y) * A.z);
	}
	float Patch(float2 P)
	{
		float2 I = floor(P);
		float2 F = P - I;
		F *= F * (3.0 - 2.0 * F);
		return lerp(lerp(Grain(I), Grain(I + float2(1.0, 0.0)), F.x), lerp(Grain(I + float2(0.0, 1.0)), Grain(I + float2(1.0, 1.0)), F.x), F.y);
	}
};
FCloth Cloth;
float2 Place = float2(At.x * 363.0, At.y * 225.0) + 500.0;
float Rag = 0.6 * Cloth.Patch(Place / 26.0) + 0.4 * Cloth.Patch(Place / 12.0 + float2(0.0, 7.0));
float Rear = 2.0 * At.y - 1.0;
float Inside = saturate(1.0 - sqrt(0.75 * At.x * At.x + 0.45 * Rear * Rear));
return 0.8 * Inside + 0.2 * saturate((Rag - 0.2) / 0.6) >= 0.95 * smoothstep(0.75, 1.0, Going) ? 1.0 : 0.0;)");

	/**
	 * What a pixel is made of. Dyed cloth is lit, and lets the sun and the open sky through to the side turned away from them. A
	 * line is not lit: it has the colour it was given and, far off, some of the sky or the land behind it. While the cloth is still
	 * folded its pleats lie in shade. The same sums as shaded() and picture() in Tools/BuildCanopy.py.
	 */
	const TCHAR* const ClothCode = TEXT(R"(
float3 Main = Livery > 2.5 ? float3(0.46, 0.43, 0.35) : Livery > 1.5 ? float3(0.50, 0.040, 0.026) : Livery > 0.5 ? float3(0.60, 0.19, 0.010) : float3(0.010, 0.205, 0.165);
float3 Pale = float3(0.62, 0.62, 0.57);
float Dark = Layout > 1.5 ? max(Print.x, Print.y) : Layout > 0.5 ? Print.y : Print.x;
float3 Dye = Kind > 0.75 ? lerp(Main, float3(0.0475, 0.0538, 0.060), Dark) : Main;
Dye = Kind > 0.4 ? lerp(Dye, Pale, Marks) : 1.0;
float3 Made = Dye * pow(Paint, 2.2) * Shade / 0.7;
float Folded = Kind > 0.4 ? 1.0 - smoothstep(abs(At.x) * 0.5, abs(At.x) * 0.5 + 0.5, 1.0 - Packed) : 0.0;
Made *= 1.0 - 0.6 * Folded * (0.5 - 0.5 * cos(21.9911 * At.x + 2.0 * At.y));
if (Kind > 0.1 && Kind < 0.4)
{
	float Down = smoothstep(0.0, 0.05, -normalize(Ray).z);
	Shining = lerp(lerp(float3(0.27, 0.36, 0.46), float3(0.090, 0.090, 0.060), Down), Made, saturate(At.x));
	return 0.0;
}
float3 Out = normalize(Facing);
Shining = Kind > 0.4 ? Made * (saturate(-dot(Out, Sun)) * Glow + (0.5 - 0.5 * Out.z) * 0.3) : 0.0;
return Made;)");

	/** M_DropCloth. The graph's own notes say which vertex channel is what; the head of Tools/BuildCanopy.py has them all. */
	UMaterial* MakeMaterial(UTexture2D* Mask, UTexture2D* Normal)
	{
		UMaterial* const Material = Mask && Normal ? IronveilMapMaterials::New(SheetsRoot, TEXT("M_DropCloth")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		// Only the first two channels reach the pixels.
		Material->NumCustomizedUVs = 2;
		FIronveilMaterialGraph Graph(*Material);
		auto Data = [&Graph](const TCHAR* Name, ECanopyData Index) { return Graph.CustomData(Name, static_cast<int32>(Index)); };
		// The cloth's shape leaps from frame to frame while it fills: its motion vectors need to know what it was before.
		auto Shape = [&Graph, &Data](const TCHAR* Name, ECanopyData Now, const TCHAR* NameBefore, ECanopyData Before) { return Graph.PreviousFrameSwitch(Data(Name, Now), Data(NameBefore, Before)); };
		auto Read = [&Graph](const FString& Name, ECanopyData First)
		{
			auto Axis = [&](const TCHAR* Which, int32 Offset) { return Graph.CustomData(FName(*(Name + Which)), static_cast<int32>(First) + Offset); };
			return Graph.Append(Graph.Append(Axis(TEXT("X"), 0), Axis(TEXT("Y"), 1)), Axis(TEXT("Z"), 2));
		};
		// The hands swing under the wing: with no word of where they were, the brake lines broke up into dots toward the fists.
		auto Place = [&Graph, &Read](const TCHAR* Name, ECanopyData Now, ECanopyData Before) { return Graph.PreviousFrameSwitch(Read(Name, Now), Read(FString(Name) + TEXT("Before"), Before)); };

		// Where the vertex goes, in the canopy's own space, and for a line's the way it runs.
		const FPin Rest = Graph.MeshPosition();
		const FPin Strip = Graph.TexCoord(5);
		const FPin Going = Shape(TEXT("Going"), ECanopyData::Going, TEXT("GoingBefore"), ECanopyData::GoingBefore);
		const FPin Moved = Graph.Custom(WingCode,
			{ { TEXT("P"), Rest }, { TEXT("Low"), Graph.TexCoord(1) }, { TEXT("What"), Graph.TexCoord(2) }, { TEXT("Top"), Graph.TexCoord(3) }, { TEXT("High"), Graph.TexCoord(4) }, { TEXT("Strip"), Strip },
				{ TEXT("Clock"), Graph.Time() }, { TEXT("Packed"), Shape(TEXT("Packed"), ECanopyData::Packed, TEXT("PackedBefore"), ECanopyData::PackedBefore) },
				{ TEXT("Out"), Shape(TEXT("Out"), ECanopyData::Out, TEXT("OutBefore"), ECanopyData::OutBefore) }, { TEXT("Wide"), Shape(TEXT("Wide"), ECanopyData::Wide, TEXT("WideBefore"), ECanopyData::WideBefore) },
				{ TEXT("Flutter"), Data(TEXT("Flutter"), ECanopyData::Flutter) }, { TEXT("Going"), Going },
				{ TEXT("HandL"), Place(TEXT("HandL"), ECanopyData::HandL, ECanopyData::HandLBefore) }, { TEXT("HandR"), Place(TEXT("HandR"), ECanopyData::HandR, ECanopyData::HandRBefore) },
				{ TEXT("ShoulderL"), Place(TEXT("ShoulderL"), ECanopyData::ShoulderL, ECanopyData::ShoulderLBefore) }, { TEXT("ShoulderR"), Place(TEXT("ShoulderR"), ECanopyData::ShoulderR, ECanopyData::ShoulderRBefore) } },
			3, { { TEXT("Along"), 3 } });
		const FPin Ray = Graph.CameraRelativePosition();
		const FPin What = Graph.TexCoord(2);
		const FPin Placed = Graph.Custom(LineCode,
			{ { TEXT("What"), What }, { TEXT("Ray"), Ray }, { TEXT("Shift"), Graph.LocalToWorldVector(Graph.Sub(Moved, Rest)) }, { TEXT("Along"), Graph.LocalToWorldVector(FPin{ Moved.Expression, 1 }) },
				{ TEXT("Strip"), Strip }, { TEXT("Top"), Graph.TexCoord(3) }, { TEXT("High"), Graph.TexCoord(4) }, { TEXT("Going"), Going }, { TEXT("Home"), Graph.Sub(Graph.LocalToWorldVector(Rest), Ray) }, { TEXT("Span"), Graph.LocalToWorldVector(Graph.Mask(Graph.Color(FLinearColor(0.f, 1.f, 0.f)), true, true, true)) } }, 3, { { TEXT("Keep"), 1 } });
		Graph.Output(Placed, MP_WorldPositionOffset);
		Graph.Output(Graph.TexCoord(0), MP_CustomizedUVs0);
		// The place on the wing for its cloth; a line has none and hands on how much of its colour is left.
		Graph.Output(Graph.Custom(TEXT("return What.x < 0.5 ? At : float2(Keep, 0.0);"), { { TEXT("What"), What }, { TEXT("At"), Graph.TexCoord(1) }, { TEXT("Keep"), FPin{ Placed.Expression, 1 } } }, 2), MP_CustomizedUVs1);

		// The mask: R how light the cloth is there, G the slanting band, B the far end's block, A the pale marks.
		const FPin UV = Graph.TexCoord(0);
		const FPin At = Graph.TexCoord(1);
		const FPin Own = Graph.TextureParameter(TEXT("Mask"), Mask, UV);
		// The underside shows the top's print through: the same place on the top's part of the sheet.
		const FPin Print = Graph.TextureParameter(TEXT("Print"), Mask, Graph.Custom(TEXT("return float2((At.x + 1.0) * 0.5 * (2040.0 / 2048.0) + 4.0 / 2048.0, (3.0 + At.y * 474.0) / 1024.0);"), { { TEXT("At"), At } }, 2));
		const FPin Paint = Graph.VertexColor();
		const FVector Sun = -IronveilMapArt::SunRotation.Vector();
		const FPin Cloth = Graph.Custom(ClothCode,
			{ { TEXT("Shade"), FPin{ Own.Expression, 1 } }, { TEXT("Marks"), FPin{ Own.Expression, 4 } }, { TEXT("Print"), Graph.Append(FPin{ Print.Expression, 2 }, FPin{ Print.Expression, 3 }) },
				{ TEXT("Paint"), Paint }, { TEXT("Kind"), FPin{ Paint.Expression, 4 } }, { TEXT("Ray"), Ray }, { TEXT("At"), At }, { TEXT("Facing"), Graph.VertexNormal() },
				{ TEXT("Sun"), Graph.Mask(Graph.Color(FLinearColor(Sun.X, Sun.Y, Sun.Z)), true, true, true) }, { TEXT("Glow"), Graph.ScalarParameter(TEXT("Glow"), 0.9f) },
				{ TEXT("Livery"), Data(TEXT("Livery"), ECanopyData::Livery) }, { TEXT("Layout"), Data(TEXT("Layout"), ECanopyData::Layout) },
				{ TEXT("Packed"), Data(TEXT("Packed"), ECanopyData::Packed) } }, 3, { { TEXT("Shining"), 3 } });
		Graph.Output(Cloth, MP_BaseColor);
		Graph.Output(FPin{ Cloth.Expression, 1 }, MP_EmissiveColor);
		Graph.Output(Graph.Scalar(0.f), MP_Metallic);
		// A soft sheen on the crowns of the cells, none in the folds. Very little of it: phones add the sky's reflection to
		// whatever is seen at a slant, and a usual surface's 0.35 laid a white veil over every colour. On a line there is none.
		Graph.Output(Graph.Lerp(Graph.Scalar(0.84f), Graph.Scalar(0.52f), Graph.Saturate(FPin{ Own.Expression, 1 })), MP_Roughness);
		Graph.Output(Graph.Custom(TEXT("return Kind > 0.1 && Kind < 0.4 ? 0.0 : 0.06;"), { { TEXT("Kind"), FPin{ Paint.Expression, 4 } } }, 1), MP_Specular);
		Graph.Output(Graph.TextureParameter(TEXT("Normal"), Normal, UV, /*bNormalMap*/ true), MP_Normal);
		// Only its twin for the cloth that has been let go reads this (MakeGoing).
		Graph.Output(Graph.Custom(HoldsCode, { { TEXT("At"), At }, { TEXT("Going"), Data(TEXT("Going"), ECanopyData::Going) } }, 1), MP_OpacityMask);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/**
	 * MI_DropCloth_Going, worn by a wing once it is let go: the same cloth, which may have holes. The flying wing has none and
	 * is spared what a phone pays for cloth that could.
	 */
	bool MakeGoing(UMaterial* Cloth)
	{
		const TCHAR* const Name = TEXT("MI_DropCloth_Going");
		UPackage* const Package = Cloth ? IronveilEditorAssets::MakeFreshPackage(SheetsRoot / Name, FPackageName::GetAssetPackageExtension()) : nullptr;
		if (!Package)
		{
			return false;
		}
		UMaterialInstanceConstant* const Going = NewObject<UMaterialInstanceConstant>(Package, Name, RF_Public | RF_Standalone);
		Going->SetParentEditorOnly(Cloth);
		FMaterialInstanceBasePropertyOverrides Overrides;
		Overrides.bOverride_BlendMode = true;
		Overrides.BlendMode = BLEND_Masked;
		Going->UpdateStaticPermutation(Going->GetStaticParameters(), Overrides);
		Going->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Going);
	}

	/** Canopy.mesh; its layout is written down in Tools/BuildCanopy.py. */
	bool ReadLevels(TArray<FIronveilMeshBuilder>& Out)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *(SourceFolder() / TEXT("Canopy.mesh"))) || Bytes.Num() < 16 || FMemory::Memcmp(Bytes.GetData(), "IVCN", 4) != 0)
		{
			return false;
		}
		FMemoryReader File(Bytes);
		File.Seek(4);
		int32 Version = 0;
		int32 Floats = 0;
		int32 Levels = 0;
		File << Version << Floats << Levels;
		if (Version != 1 || Floats != FloatsAVertex || Levels != ScreenSizes.Num())
		{
			return false;
		}
		for (int32 Level = 0; Level < Levels; ++Level)
		{
			int32 Corners = 0;
			int32 Triangles = 0;
			File << Corners << Triangles;
			if (Corners <= 0 || Triangles <= 0 || Corners > 65535 || Triangles > 65535
				|| File.Tell() + Corners * int64(FloatsAVertex * sizeof(float)) + Triangles * int64(3 * sizeof(int32)) > File.TotalSize())
			{
				return false;
			}
			FIronveilMeshBuilder& Mesh = Out.Emplace_GetRef(1);
			TArray<FVector3f> Places;
			Places.Reserve(Corners);
			for (int32 Corner = 0; Corner < Corners; ++Corner)
			{
				float Values[FloatsAVertex];
				File.Serialize(Values, sizeof(Values));
				Places.Emplace(Values[0], Values[1], Values[2]);
				const FVector3f Normal = FVector3f(Values[3], Values[4], Values[5]).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
				const int32 Vertex = Mesh.AddVertex(Places.Last(), Normal, FLinearColor(Values[6], Values[7], Values[8], Values[9]), FVector2f(Values[10], Values[11]));
				// The sheet runs across the wing and from its nose to its tail, on both sides.
				const FVector3f Outward = FVector3f(0.f, Places.Last().Y, Places.Last().Z).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
				Mesh.SetTangent(Vertex, FVector3f(0.f, Outward.Z, -Outward.Y), FVector3f::DotProduct(Normal, Outward) >= 0.f ? 1.f : -1.f);
				Mesh.SetData(Vertex, FVector2f(Values[12], Values[13]));
				for (int32 Pair = 2; Pair < PairsAVertex; ++Pair)
				{
					Mesh.SetChannel(Pair, Vertex, FVector2f(Values[10 + Pair * 2], Values[11 + Pair * 2]));
				}
			}
			for (int32 Triangle = 0; Triangle < Triangles; ++Triangle)
			{
				int32 Corner[3];
				File.Serialize(Corner, sizeof(Corner));
				if (!Places.IsValidIndex(Corner[0]) || !Places.IsValidIndex(Corner[1]) || !Places.IsValidIndex(Corner[2]))
				{
					return false;
				}
				Mesh.AddTriangle(0, Corner[0], Corner[1], Corner[2], FVector3f::CrossProduct(Places[Corner[1]] - Places[Corner[0]], Places[Corner[2]] - Places[Corner[0]]));
			}
		}
		return !File.IsError();
	}
}

bool IronveilCanopyModel::Build()
{
	using namespace IronveilCanopyModelDetail;

	const FString Made = SourceFolder() / TEXT("Canopy.mesh");
	if (!IFileManager::Get().FileExists(*Made))
	{
		UE_LOG(LogIronveilContent, Display, TEXT("Canopy: no sources in %s, the saved one stays."), *SourceFolder());
		return true;
	}
	// Mesh and material are two halves of one sum: a mesh left over from an older tool under a new material was judged for ours once.
	if (IFileManager::Get().GetTimeStamp(*Made) < IFileManager::Get().GetTimeStamp(*(FPaths::ProjectDir() / TEXT("Tools/BuildCanopy.py"))))
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Canopy: Canopy.mesh is older than Tools/BuildCanopy.py. Run python Tools/BuildCanopy.py first."));
		return false;
	}
	TArray<FIronveilMeshBuilder> Levels;
	if (!ReadLevels(Levels))
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Canopy: Canopy.mesh is not a mesh this version reads."));
		return false;
	}
	UMaterial* const Cloth = MakeMaterial(SaveTexture(TEXT("Canopy_mask.png"), TEXT("T_Drop_Canopy_M"), /*bNormal*/ false), SaveTexture(TEXT("Canopy_normal.png"), TEXT("T_Drop_Canopy_N"), /*bNormal*/ true));
	if (!MakeGoing(Cloth))
	{
		return false;
	}
	TArray<const FIronveilMeshBuilder*> Meshes;
	for (const FIronveilMeshBuilder& Level : Levels)
	{
		Meshes.Add(&Level);
	}
	const bool bSaved = IronveilMeshAssets::SaveStaticMesh(ModelsRoot / TEXT("SM_Drop_Canopy"), Meshes, ScreenSizes, { Cloth }, EIronveilMeshCollision::None, FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true) != nullptr;
	UE_LOG(LogIronveilContent, Display, TEXT("Canopy: %s, %d, %d and %d triangles."), bSaved ? TEXT("saved") : TEXT("not saved"), Levels[0].NumTriangles(), Levels[1].NumTriangles(), Levels[2].NumTriangles());
	return bSaved;
}
