#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Subsystems/EngineSubsystem.h"
#include "IronveilUIResources.generated.h"

class UItemDefinition;
class UTexture2D;
struct FCompositeFont;

enum class EIronveilFont : uint8
{
	/** Barlow: names, titles, buttons and sentences. */
	Body,
	BodyMedium,
	BodySemiBold,
	/** Barlow Semi Condensed: captions and labels in narrow places. */
	NarrowMedium,
	NarrowSemiBold,
	/** Ironveil Figures: numbers, every digit the same width so a counter does not jitter; words fall to Barlow Semi Condensed. */
	FiguresMedium,
	FiguresSemiBold,
	FiguresBold,
	/** GameIcons: the line icons and the wordmark's letters. */
	Icon
};

/** White (tintable) or baked textures generated in code, so the UI needs no binary art assets. */
enum class EIronveilUITexture : uint8
{
	SoftDisc,
	Ring,
	Glow,
	/** An even octagon, the plate of a teammate's number and tag. */
	SoftShade,
	RadialVignette,
	HorizontalFade,
	VerticalFade,
	SpinnerArc,
	DamageArc,
	/** A fine round line at SoftDisc's edge, for a plate of the touch buttons' family about as large as the fire button. */
	RoundLine,
	/**
	 * A touch button at rest: dark glass in a fine whole ring, clearer in its middle, so an icon reads on cloud and on dry
	 * grass and the scene still shows through.
	 */
	TouchFace,
	/** The same, held down: white in the glass and the whole line at full strength. */
	TouchFacePressed,
	/** The same, on or warning: a bolder line and its glow along the rim, both to tint; the glass stays dark under any tint. */
	TouchFaceLit,
	/** The same while a press would do nothing: hardly a line. */
	TouchFaceDimmed,
	/** A button whose press is wanted now: a solid face to tint, with a fine dark line just inside its edge. */
	TouchFaceFilled,
	/** The system's small buttons (map, menu, scoreboard): a breath of shade with no line, so they stand behind the fight's. */
	TouchFaceBare,
	/**
	 * The first five again for the large buttons (fire, the drop's): the line stays as fine on a button twice as wide. Their
	 * ring is cut twice, as the O of the wordmark is; on the small ones the cuts would only look like faults.
	 */
	TouchFaceLarge,
	TouchFaceLargePressed,
	TouchFaceLargeLit,
	TouchFaceLargeDimmed,
	TouchFaceLargeFilled,
	/** The stick's ring, cut like the large buttons', and hardly any glass in it. */
	TouchStickBase,
	/** The same under a finger: a bolder line on a darker face. */
	TouchStickBaseHeld,
	/** A piece of the base's line at the top, brightest in its middle, to turn to where the stick is pushed. */
	TouchStickArc,
	TouchStickThumb,
	/** The same under a finger. */
	TouchStickThumbHeld,
	/** A telescopic sight from behind, on its base: a turned ring round clear glass with its reticle, open all round (IronveilScopeArt). */
	ScopeLens,
	/** A red-dot sight's glowing dot. */
	RedDot,
	/** The red-dot sight itself from behind, on the weapon's rail (IronveilSightArt says how large it is drawn). */
	RedDotSight,
	/** A nine-slice frame: a hairline with softened corners round a much fainter fill, one tint for both (MakeFrameBrush). */
	Frame,
	/** A nine-slice plate with its corners cut off: dark, with a fine light line along the inside of its edge (MakeCutPlateBrush). */
	CutPlate,
	Count
};

/** EIronveilUITexture::RedDotSight in layout units: its size, and how far under its top edge the dot stands. */
namespace IronveilSightArt
{
	constexpr float Width = 440.f;
	constexpr float Height = 770.f;
	constexpr float DotFromTop = 220.f;
}

/**
 * EIronveilUITexture::ScopeLens, likewise, on a screen this high: the glass takes 74% of it, so that the player sees who comes
 * from either side.
 */
namespace IronveilScopeArt
{
	constexpr float ScreenHeight = 1080.f;
	constexpr float Width = 1000.f;
	constexpr float Height = 1040.f;
	constexpr float CentreFromTop = 496.f;
	constexpr float GlassRadius = 400.f;
	constexpr float RingRadius = 452.f;
}

/** EIronveilUITexture::CutPlate in layout units: what is cut off each corner along either side. */
namespace IronveilPlateArt
{
	constexpr float CutCorner = 12.f;
}

/**
 * Icon glyphs, drawn with EIronveilFont::Icon: one line-icon family and the weapons' silhouettes, all drawn by
 * Tools/BuildGameIconFont.py into Content/UI/Fonts/GameIcons.ttf (its codepoints are listed in GameIcons.codepoints).
 */
namespace IronveilIcons
{
	// Game actions and weapons (GameIcons.ttf, drawn by Tools/BuildGameIconFont.py).
	inline constexpr TCHAR Fire = 0xF300;        // a cartridge
	inline constexpr TCHAR Scope = 0xF301;       // a crosshair
	inline constexpr TCHAR Crouch = 0xF302;      // a soldier on one knee, rifle shouldered
	inline constexpr TCHAR Jump = 0xF303;        // a leap, both arms high, an arrow head under it
	inline constexpr TCHAR Reload = 0xF304;      // a magazine in a turning arrow
	inline constexpr TCHAR Medkit = 0xF305;      // a first-aid case
	inline constexpr TCHAR PickUp = 0xF306;      // a hand reaching down
	inline constexpr TCHAR Swap = 0xF307;        // two turning arrows
	inline constexpr TCHAR Health = 0xF308;      // a heart
	inline constexpr TCHAR Shield = 0xF309;      // a vest (armour)
	inline constexpr TCHAR Sprint = 0xF30A;      // a running figure
	inline constexpr TCHAR Rifle = 0xF30B;       // an assault rifle, side on
	inline constexpr TCHAR Pistol = 0xF30C;      // a pistol, side on
	inline constexpr TCHAR SMG = 0xF30D;         // a submachine gun, side on
	inline constexpr TCHAR Headshot = 0xF30E;    // a target
	inline constexpr TCHAR Kill = 0xF30F;        // a skull
	inline constexpr TCHAR Prone = 0xF310;       // a soldier lying behind a rifle
	inline constexpr TCHAR Grenade = 0xF311;     // a frag grenade
	inline constexpr TCHAR Backpack = 0xF312;    // a backpack
	// Gear (after the lobby's icons in the font): the helmet, the other weapons, each throwable and healing item,
	// ammunition and the attachments.
	inline constexpr TCHAR Helmet = 0xF327;      // a combat helmet, side on
	inline constexpr TCHAR Shotgun = 0xF328;     // a pump shotgun, side on
	inline constexpr TCHAR DMR = 0xF329;         // a scoped marksman rifle
	inline constexpr TCHAR Sniper = 0xF32A;      // a bolt-action rifle on its bipod
	inline constexpr TCHAR Smoke = 0xF32B;       // a smoke canister, smoke billowing
	inline constexpr TCHAR Flash = 0xF32C;       // a stun grenade, rays bursting
	inline constexpr TCHAR Incendiary = 0xF32D;  // a fire bottle with its burning rag
	inline constexpr TCHAR Bandage = 0xF32E;     // a roll of bandage
	inline constexpr TCHAR FirstAid = 0xF32F;    // a flat first aid box
	inline constexpr TCHAR EnergyDrink = 0xF330; // a can with a lightning bolt
	inline constexpr TCHAR Ammo = 0xF331;        // three cartridges
	inline constexpr TCHAR RedDot = 0xF332;      // a reflex sight
	inline constexpr TCHAR ScopeSight = 0xF333;  // a telescopic sight
	inline constexpr TCHAR Suppressor = 0xF334;  // a suppressor
	inline constexpr TCHAR Grip = 0xF335;        // a vertical foregrip
	inline constexpr TCHAR Magazine = 0xF336;    // a curved magazine
	inline constexpr TCHAR Stock = 0xF337;       // a buttstock

	/** Weapons are wide silhouettes that fill only a band of their square glyph: they are drawn larger than a pictogram. */
	constexpr bool IsWeapon(TCHAR Glyph)
	{
		return Glyph == Rifle || Glyph == Pistol || Glyph == SMG || Glyph == Shotgun || Glyph == DMR || Glyph == Sniper;
	}

	/** A weapon's silhouette for the HUD (FWeaponPresentation::HudIcon); the rifle for one it does not know. */
	TCHAR ForWeapon(FName HudIcon);

	// Menus and system buttons.
	inline constexpr TCHAR Pause = 0xF338;       // two bars
	inline constexpr TCHAR Play = 0xF339;        // a triangle
	inline constexpr TCHAR Replay = 0xF33A;      // an arrow turning back
	inline constexpr TCHAR Home = 0xF33B;        // a house
	inline constexpr TCHAR Power = 0xF33C;       // the power mark
	inline constexpr TCHAR Group = 0xF33D;       // three people
	inline constexpr TCHAR Person = 0xF33E;      // one person
	inline constexpr TCHAR Trophy = 0xF33F;      // a cup
	inline constexpr TCHAR Medal = 0xF340;       // a medal on its ribbon
	inline constexpr TCHAR Hourglass = 0xF341;   // an hourglass
	inline constexpr TCHAR Touch = 0xF342;       // a fingertip tapping
	inline constexpr TCHAR Mouse = 0xF343;       // a mouse
	inline constexpr TCHAR Keyboard = 0xF344;    // a keyboard
	inline constexpr TCHAR Leaderboard = 0xF345; // three steps
	inline constexpr TCHAR Spectate = 0xF346;    // an eye
	inline constexpr TCHAR Timer = 0xF347;       // a stopwatch
	inline constexpr TCHAR Previous = 0xF348;    // a chevron, left
	inline constexpr TCHAR Next = 0xF349;        // a chevron, right
	inline constexpr TCHAR Flag = 0xF34A;        // a flag
	inline constexpr TCHAR ZoomIn = 0xF34B;      // a magnifier with a plus
	inline constexpr TCHAR Settings = 0xF34C;    // three sliders
	inline constexpr TCHAR SprintLock = 0xF34D;  // a padlock
	inline constexpr TCHAR ArrowUp = 0xF34E;     // solid pointers
	inline constexpr TCHAR ArrowDown = 0xF34F;
	inline constexpr TCHAR ArrowLeft = 0xF350;
	inline constexpr TCHAR ArrowRight = 0xF351;
	inline constexpr TCHAR Add = 0xF352;         // a plus
	inline constexpr TCHAR Close = 0xF353;       // a cross
	inline constexpr TCHAR Check = 0xF354;       // a tick
	inline constexpr TCHAR Leave = 0xF355;       // a door and an arrow out of it
	inline constexpr TCHAR Distance = 0xF356;    // a ruler
	inline constexpr TCHAR World = 0xF357;       // a mountain: the world itself, for falls
	inline constexpr TCHAR Map = 0xF358;         // a folded map
	inline constexpr TCHAR Heading = 0xF359;     // a blade pointing the way you face, for the maps
	inline constexpr TCHAR Pin = 0xF35A;         // a place
	inline constexpr TCHAR KnockedDown = 0xF35B; // a figure on the ground, leaning on one hand
	inline constexpr TCHAR Bolt = 0xF35C;        // a lightning bolt
	inline constexpr TCHAR Revive = 0xF35D;      // the health heart with a plus: a teammate on the ground needs you
	inline constexpr TCHAR Sound = 0xF35E;       // a speaker
	inline constexpr TCHAR Display = 0xF35F;     // a screen
	inline constexpr TCHAR Layout = 0xF360;      // a control between the screen's corners
	inline constexpr TCHAR Canopy = 0xF361;      // an open parachute and its player
	inline constexpr TCHAR Descend = 0xF362;     // two chevrons, down
	inline constexpr TCHAR Aircraft = 0xF363;    // the transport from above, nose up
	inline constexpr TCHAR Warning = 0xF364;     // a solid triangle, its mark cut out
	inline constexpr TCHAR Skydive = 0xF365;     // a body falling flat on the air, arms and legs apart
	inline constexpr TCHAR WayTo = 0xF366;       // a solid arrow, up: turned to where the way goes
	inline constexpr TCHAR Landing = 0xF367;     // a ring with its middle marked: where the player will come down
	inline constexpr TCHAR Vault = 0xF368;       // a figure over a wall, one hand on it
	inline constexpr TCHAR Stand = 0xF369;       // an upright figure beside an arrow up: getting to one's feet
	inline constexpr TCHAR OpenCrate = 0xF36A;   // a crate with its lid raised

	/** The wordmark: IRONVEIL in the font's own letters. */
	inline const TCHAR Wordmark[] = { 0xF3E0, 0xF3E1, 0xF3E2, 0xF3E3, 0xF3E4, 0xF3E5, 0xF3E0, 0xF3E6, 0 };
}

/**
 * Fonts and generated textures for the code-built UI.
 *
 * Fonts load at runtime from the TTF files in Content/UI/Fonts (staged with the game, see DefaultGame.ini), the same
 * way the engine loads its own Roboto. If a file is missing, text falls back to the engine font and a warning is
 * logged. Not created on dedicated servers, which have no UI.
 */
UCLASS()
class IRONVEIL_API UIronveilUIResources : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	static FSlateFontInfo GetFont(EIronveilFont Font, float Size);

	/** A single icon glyph as text, for a text block using EIronveilFont::Icon. */
	static FText GetIconText(TCHAR Glyph);

	/** Null only where the subsystem does not exist (dedicated servers, commandlets). */
	static UTexture2D* GetTexture(EIronveilUITexture Texture);

	/** Where the item pictures are (IronveilItemPresentation::GetPicturePath). */
	static constexpr const TCHAR* ItemPictureFolder = TEXT("/Game/Items/Pictures");
	/**
	 * An item's picture. Asking for one the first time starts loading it in the background, so a list never waits for the
	 * disk in the middle of a match: null until it is in, and always when the item has none. Draw the pictogram then.
	 */
	static UTexture2D* GetItemPicture(const UItemDefinition& Item);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;

private:
	static UIronveilUIResources* Get();

	const TSharedPtr<const FCompositeFont>& GetFamily(EIronveilFont Font);
	UTexture2D* FindOrCreateTexture(EIronveilUITexture Texture);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTexture2D>> Textures;

	/** By item; an entry is null until its picture has loaded, and stays so when there is none. */
	UPROPERTY(Transient)
	TMap<TObjectPtr<UClass>, TObjectPtr<UTexture2D>> ItemPictures;

	TSharedPtr<const FCompositeFont> BodyFamily;
	TSharedPtr<const FCompositeFont> NarrowFamily;
	TSharedPtr<const FCompositeFont> FiguresFamily;
	TSharedPtr<const FCompositeFont> IconFamily;
	bool bFontsLoaded = false;
};

namespace IronveilIcons
{
	// The lobby's icons (GameIcons.ttf, U+F313 up, drawn by Tools/BuildGameIconFont.py).
	inline constexpr TCHAR Iron = 0xF313;        // a hex nut: the everyday currency
	inline constexpr TCHAR Veil = 0xF314;        // a cut shard: the premium currency
	inline constexpr TCHAR Mail = 0xF315;        // an envelope
	inline constexpr TCHAR Friends = 0xF316;     // two people
	inline constexpr TCHAR Store = 0xF317;       // a shopping bag
	inline constexpr TCHAR Armory = 0xF318;      // a rifle over an ammunition case
	inline constexpr TCHAR Operator = 0xF319;    // a soldier's bust in a helmet
	inline constexpr TCHAR VeilPass = 0xF31A;    // a pennant with chevrons
	inline constexpr TCHAR Missions = 0xF31B;    // a clipboard of orders
	inline constexpr TCHAR Event = 0xF31C;       // a calendar with a star
	inline constexpr TCHAR Rank = 0xF31D;        // three chevrons
	inline constexpr TCHAR Clan = 0xF31E;        // a shield with a star
	inline constexpr TCHAR Turntable = 0xF31F;   // a figure with an arrow circling it
	inline constexpr TCHAR EmoteWave = 0xF320;   // a raised open hand
	inline constexpr TCHAR EmoteSalute = 0xF321; // a soldier saluting
	inline constexpr TCHAR EmoteCheer = 0xF322;  // arms up in a V
	inline constexpr TCHAR EmoteGearUp = 0xF323; // a fist
	inline constexpr TCHAR Invite = 0xF324;      // a person with a plus
	inline constexpr TCHAR Chat = 0xF325;        // a speech bubble
	inline constexpr TCHAR Manual = 0xF326;      // a field manual
}
