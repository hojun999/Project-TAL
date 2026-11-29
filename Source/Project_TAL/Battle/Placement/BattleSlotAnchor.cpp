#include "BattleSlotAnchor.h"

#if WITH_EDITOR
#include "EngineUtils.h"
#include "Logging/MessageLog.h"
#include "Misc/UObjectToken.h"

void ABattleSlotAnchor::CheckForErrors()
{
	Super::CheckForErrors();
	if (HasAnyFlags(RF_Transient)) return;

	if (!SlotId.IsValid())
	{
		FMessageLog("MapCheck").Error(FText::Format(
			NSLOCTEXT("BattleSlot", "InvalidId", "Battle slot anchor has invalid Slot ID (Side={0}, Index={1})."),
			FText::AsNumber(static_cast<uint8>(SlotId.Side)), FText::AsNumber(SlotId.Index)))
			->AddToken(FUObjectToken::Create(this));
		return;
	}

	// ponytail: Map Check 전체는 O(N²). Anchor가 많아지면 월드 단위 일괄 검사로 변경한다.
	for (TActorIterator<ABattleSlotAnchor> It(GetWorld()); It; ++It)
	{
		if (*It != this && !It->HasAnyFlags(RF_Transient) && It->SlotId == SlotId)
		{
			FMessageLog("MapCheck").Error(FText::Format(
				NSLOCTEXT("BattleSlot", "DuplicateId", "Battle slot anchors have duplicate Slot ID (Side={0}, Index={1})."),
				FText::AsNumber(static_cast<uint8>(SlotId.Side)), FText::AsNumber(SlotId.Index)))
				->AddToken(FUObjectToken::Create(this))
				->AddToken(FUObjectToken::Create(*It));
			return;
		}
	}
}
#endif
