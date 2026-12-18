#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "BattleHUDTypes.h"
#include "BattleHUDLibrary.generated.h"

class UBattleRuntime;
struct FBattleUnitRuntime;

UCLASS()
class PROJECT_TAL_API UBattleHUDLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	// 상태나 선택이 바뀐 뒤 한 번 호출한다. SelectedSkill=nullptr은 비공격/미선택이다.
	UFUNCTION(BlueprintCallable, Category = "Battle HUD")
	static FBattleHUDFrame BuildHUDFrame(const UBattleRuntime* Runtime, FGuid ActingUnitId,
		FGuid SelectedEnemyId, FName SelectedPartId, const TArray<USkillDefinition*>& CandidateSkills,
		USkillDefinition* SelectedSkill);

	UFUNCTION(BlueprintPure, Category = "Battle HUD")
	static FText BuildSkillFeedback(const FSkillExecutionResult& Result);

	UFUNCTION(BlueprintPure, Category = "Battle HUD")
	static FText BuildActionFeedback(const FActionCommitResult& Result);

	static FText GetFailureText(ESkillExecutionFailure SkillFailure, EBattleActionFailure ActionFailure);

	// 유닛 하나의 표시 복사본(BuildHUDFrame의 아군·적 항목과 같은 값). 없으면 빈 값.
	static FBattleHUDUnit BuildHUDUnit(const UBattleRuntime* Runtime, FGuid UnitId);

	// 절단 → Severed, 무력화·손상 → Disabled, 그 밖은 HP 비율(80% 초과 / 20% 초과 / 0 초과 / 0).
	static EBattleHUDPartCondition GetPartCondition(const FBattleHUDPart& Part);
	static FLinearColor GetConditionColor(EBattleHUDPartCondition Condition);
	// 6부위 도식 툴팁 내용: 부위명, "HP 현재/최대", 바 비율(0~1).
	static void BuildPartToolTip(const FBattleHUDPart& Part, FText& OutName, FText& OutHP, float& OutFraction);
	// 행동하는 유닛의 부위 효과 배지. 집중 꽃이 있고 스택이 1 이상일 때만 집중 표적 부위 1개.
	static TArray<FBattleHUDPartEffect> BuildPartEffects(const FBattleUnitRuntime& Actor);
};
