#pragma once

#include "CoreMinimal.h"

class AIronveilCharacter;
class UItemDefinition;
struct FItemGrant;

/**
 * How every item reads on screen, the same in the world labels, the nearby list, the pickup toasts, the bag and the
 * loot box: a glyph and an accent colour per category (weapons amber, ammunition its calibre's colour, armour blue,
 * healing green, throwables orange, attachments violet, backpacks tan), and a short detail line.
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
	FText GetCategoryName(ECategory Category);
	TCHAR GetGlyph(const UItemDefinition& Item);
	FLinearColor GetAccent(const UItemDefinition& Item);

	/** "Assault Rifle", "5.56 mm x30", "Vest Lv2". */
	FText GetName(const FItemGrant& Grant);

	/**
	 * What a player would want to know before taking it: what ammunition a weapon takes, what an attachment fits
	 * ("Fits your SMG", "No weapon for it"), what is left of a piece of armour, what a healing item does.
	 * Character may be null (no comparison then).
	 */
	FText GetDetail(const FItemGrant& Grant, const AIronveilCharacter* Character);
}
