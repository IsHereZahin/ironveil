#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPath.h"

class AIronveilCharacter;
class UItemDefinition;
class UWeaponDefinition;
struct FItemGrant;

/**
 * How every item reads on screen, the same in the world labels, the nearby list, the pickup toasts, the bag and the
 * loot box: a glyph, a colour (ink; ammunition its calibre's own, levels theirs) and a short detail line.
 */
namespace IronveilItemPresentation
{
	enum class ECategory : uint8
	{
		Weapon,
		Ammo,
		Armor,
		Healing,
		Throwable,
		Attachment,
		Backpack,
		Other
	};

	ECategory GetCategory(const UItemDefinition& Item);
	/** Its own pictogram: each weapon's silhouette, helmet or vest, each healing item and throwable, each attachment. */
	TCHAR GetGlyph(const UItemDefinition& Item);
	FLinearColor GetAccent(const UItemDefinition& Item);

	/**
	 * Its grade, 0 for none: armour and backpacks by level, sights by magnification (red dot 1, 2x 2, 4x and up 3),
	 * other attachments 2, healing by how much it does (bandage 1, first aid and drink 2, med kit 3).
	 */
	int32 GetTier(const UItemDefinition& Item);
	/** The colour a grade is drawn in everywhere (1 ink, 2 blue, 3 violet; anything else muted). */
	FLinearColor GetLevelColor(int32 Level);
	/** The colour of the item's tier, or its category's accent when it has none. */
	FLinearColor GetTierColor(const UItemDefinition& Item);

	/** Taking it would improve on what is worn: better armour for its slot, a bigger backpack. Character may be null. */
	bool IsUpgrade(const FItemGrant& Grant, const AIronveilCharacter* Character);

	/**
	 * How many rounds taking the weapon again gives a player who carries it, after the server's own rule
	 * (AIronveilItemPickup::GiveItem): a magazine, or what they still have room for, and with no room it stays where it is.
	 * Unset for a weapon they do not carry, and for everything else.
	 */
	TOptional<int32> GetRoundsFrom(const FItemGrant& Grant, const AIronveilCharacter* Character);

	/** There is any point in taking it: something carried uses it, it is better than what is worn, or its rounds still fit. */
	bool IsUseful(const FItemGrant& Grant, const AIronveilCharacter& Character);

	/**
	 * Its picture, photographed from the model it has in the world by the IronveilItemPictures commandlet. Empty without a
	 * model; the picture itself may not have been made yet, so a pictogram always stands by.
	 */
	IRONVEIL_API FSoftObjectPath GetPicturePath(const UItemDefinition& Item);

	/** A throwable's one-word name for the grenade slot: "Frag", "Smoke", "Flash", "Fire". */
	FText GetShortName(const UItemDefinition& Item);

	/** How a weapon fires, for the HUD: "Auto", "Burst" or "Single". */
	FText GetFireModeName(const UWeaponDefinition& Weapon);

	/** "Assault Rifle", "5.56 mm ×30", "Vest Lv2". */
	FText GetName(const FItemGrant& Grant);

	/**
	 * What a player would want to know before taking it: what ammunition a weapon takes, or how many rounds the one they
	 * already carry would give them, what an attachment fits ("Fits your SMG", "No weapon for it"), what is left of a piece of
	 * armour, what a healing item does.
	 * Character may be null (no comparison then).
	 */
	FText GetDetail(const FItemGrant& Grant, const AIronveilCharacter* Character);
}
