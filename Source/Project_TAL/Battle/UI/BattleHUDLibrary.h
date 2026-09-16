#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "BattleHUDTypes.h"
#include "BattleHUDLibrary.generated.h"

class UBattleRuntime;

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
};
