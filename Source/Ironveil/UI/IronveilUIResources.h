#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Subsystems/EngineSubsystem.h"
#include "IronveilUIResources.generated.h"

class UTexture2D;
struct FCompositeFont;

enum class EIronveilFont : uint8
{
	DisplaySemiBold,
	DisplayBold,
	Body,
	BodyMedium,
	BodySemiBold,
	Icon
};

/** White (tintable) or baked textures generated in code, so the UI needs no binary art assets. */
enum class EIronveilUITexture : uint8
{
	SoftDisc,
	Ring,
	Glow,
	RadialVignette,
	HorizontalFade,
	VerticalFade,
	SpinnerArc,
	DamageArc,
	/** Touch button: a translucent dark disc with a thin bright rim. */
	TouchDisc,
	/** The same, held down: brighter fill and rim. */
	TouchDiscPressed,
	TouchStickBase,
	TouchStickThumb,
	/** A scope seen from behind: clear lens with a duplex reticle, black all around it. */
	ScopeLens,
	/** A red-dot sight's glowing dot. */
	RedDot,
	// Nine-slice panels and buttons (drawn as boxes, corners kept): a top-lit gradient, a bright top edge, a fine
	// outline and two cut corners (top left, bottom right), the octagon controls' tactical language.
	PanelGlass,
	PanelGlassRaised,
	ButtonPrimary,
	ButtonPrimaryPressed,
	ButtonSecondary,
	ButtonSecondaryPressed,
	Count
};

/**
 * Icon glyphs, drawn with EIronveilFont::Icon. Two fonts share it:
 * - game actions and weapons (U+F300 up) are game-icons.net drawings built into Content/UI/Fonts/GameIcons.ttf by
 *   Tools/BuildGameIconFont.py; their codepoints are listed in GameIcons.codepoints;
 * - everything else (menus, system buttons) is Material Icons; codepoints in MaterialIcons-Regular.codepoints.
 */
namespace IronveilIcons
{
	// Game actions and weapons (GameIcons.ttf, drawn by Tools/BuildGameIconFont.py).
	inline constexpr TCHAR Fire = 0xF300;        // a cartridge
	inline constexpr TCHAR Scope = 0xF301;       // a crosshair
	inline constexpr TCHAR Crouch = 0xF302;      // a soldier on one knee, rifle shouldered
	inline constexpr TCHAR Jump = 0xF303;        // a leap over the ground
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
	inline constexpr TCHAR FirstAid = 0xF32F;    // a first aid pouch
	inline constexpr TCHAR EnergyDrink = 0xF330; // a can with a lightning bolt
	inline constexpr TCHAR Ammo = 0xF331;        // three cartridges
	inline constexpr TCHAR RedDot = 0xF332;      // a reflex sight
	inline constexpr TCHAR ScopeSight = 0xF333;  // a telescopic sight
	inline constexpr TCHAR Suppressor = 0xF334;  // a suppressor
	inline constexpr TCHAR Grip = 0xF335;        // a vertical foregrip
	inline constexpr TCHAR Magazine = 0xF336;    // a curved magazine
	inline constexpr TCHAR Stock = 0xF337;       // a buttstock

	/** A weapon's silhouette for the HUD (FWeaponPresentation::HudIcon); the rifle for one it does not know. */
	TCHAR ForWeapon(FName HudIcon);

	// Menus and system buttons (Material Icons).
	inline constexpr TCHAR Aim = 0xE3B4;         // center_focus_strong
	inline constexpr TCHAR Pause = 0xE034;       // pause
	inline constexpr TCHAR Play = 0xE037;        // play_arrow
	inline constexpr TCHAR Replay = 0xE042;      // replay
	inline constexpr TCHAR Home = 0xE88A;        // home
	inline constexpr TCHAR Power = 0xE8AC;       // power_settings_new
	inline constexpr TCHAR Group = 0xE7EF;       // group
	inline constexpr TCHAR Person = 0xE7FD;      // person
	inline constexpr TCHAR Trophy = 0xEA23;      // emoji_events
	inline constexpr TCHAR Medal = 0xEA3F;       // military_tech
	inline constexpr TCHAR Hourglass = 0xEA5B;   // hourglass_top
	inline constexpr TCHAR Touch = 0xE913;       // touch_app
	inline constexpr TCHAR Mouse = 0xE323;       // mouse
	inline constexpr TCHAR Keyboard = 0xE312;    // keyboard
	inline constexpr TCHAR Leaderboard = 0xF20C; // leaderboard
	inline constexpr TCHAR Spectate = 0xE8F4;    // visibility
	inline constexpr TCHAR Timer = 0xE425;       // timer
	inline constexpr TCHAR Previous = 0xE5CB;    // chevron_left
	inline constexpr TCHAR Next = 0xE5CC;        // chevron_right
	inline constexpr TCHAR Flag = 0xE153;        // flag
	inline constexpr TCHAR ZoomIn = 0xE8FF;      // zoom_in
	inline constexpr TCHAR Settings = 0xE8B8;    // settings
	inline constexpr TCHAR SprintLock = 0xE897;  // lock
	inline constexpr TCHAR ArrowUp = 0xE5C7;     // arrow_drop_up
	inline constexpr TCHAR ArrowDown = 0xE5C5;   // arrow_drop_down
	inline constexpr TCHAR ArrowLeft = 0xE5DE;   // arrow_left
	inline constexpr TCHAR ArrowRight = 0xE5DF;  // arrow_right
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

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;

private:
	static UIronveilUIResources* Get();

	const TSharedPtr<const FCompositeFont>& GetFamily(EIronveilFont Font);
	UTexture2D* FindOrCreateTexture(EIronveilUITexture Texture);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTexture2D>> Textures;

	TSharedPtr<const FCompositeFont> DisplayFamily;
	TSharedPtr<const FCompositeFont> BodyFamily;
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
	inline constexpr TCHAR EmoteSpar = 0xF323;   // a fist
	inline constexpr TCHAR Invite = 0xF324;      // a person with a plus
	inline constexpr TCHAR Chat = 0xF325;        // a speech bubble
	inline constexpr TCHAR Manual = 0xF326;      // a field manual

	// Menus (Material Icons).
	inline constexpr TCHAR Add = 0xE145;         // add
	inline constexpr TCHAR Close = 0xE5CD;       // close
	inline constexpr TCHAR Check = 0xE5CA;       // check
	inline constexpr TCHAR Leave = 0xE879;       // exit_to_app
	inline constexpr TCHAR Distance = 0xE41C;    // straighten (a ruler)
	inline constexpr TCHAR World = 0xE564;       // terrain (a mountain): the world itself, for falls
}
