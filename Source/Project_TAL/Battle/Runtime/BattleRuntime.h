#pragma once

#include "CoreMinimal.h"
#include "Battle/AI/BattleAITypes.h"
#include "Battle/Actions/BattleActionTypes.h"
#include "BattleRuntimeTypes.h"
#include "BattleSessionTypes.h"
#include "Battle/Skills/SkillExecutionTypes.h"
#include "Battle/Turns/BattleTurnTypes.h"
#include "UObject/Object.h"
#include "BattleRuntime.generated.h"

class UUnitDefinition;
struct FPartStateTransitionResult;
struct FSkillExecutionContext;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnBattleActionPrepared, FGuid, FGuid, FName);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnBattleUnitHit, FGuid, FName);
// 가지 꽃 보정이 적용된 주 부위 직접 명중 1회마다 보낸다(대상 유닛, 부위, 꽃 종류).
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnBattleGajiBloomHit, FGuid, FName, EGajiBloomKind);
DECLARE_MULTICAST_DELEGATE_FourParams(FOnBattleDamageReported, FGuid, FName, int32, EBattleDamageKind);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnBattlePartStateChanged, FGuid, FName, EPartState);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnBattleUnitDied, FGuid);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnBattleEnded, EBattleResult);

UCLASS(BlueprintType)
class PROJECT_TAL_API UBattleRuntime : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool StartBattle(const TArray<FBattleParticipantInput>& AllyParticipants,
		const TArray<FBattleParticipantInput>& EnemyParticipants, int32 RandomSeed);

	UFUNCTION(BlueprintCallable, Category = "Battle Turn")
	bool BeginCurrentActivation(FGuid& OutUnitInstanceId, int32& OutRoundNumber);

	UFUNCTION(BlueprintPure, Category = "Battle Action")
	EBattleActionFailure CanExecuteAction(const FBattleActionRequest& Request) const;

	UFUNCTION(BlueprintCallable, Category = "Battle Action")
	bool ExecuteBasicAction(const FBattleActionRequest& Request, FActionCommitResult& OutResult);

	UFUNCTION(BlueprintPure, Category = "Skill Execution")
	ESkillExecutionFailure CanExecuteSkill(const FSkillExecutionRequest& Request) const;

	UFUNCTION(BlueprintPure, Category = "Skill Execution")
	ESkillExecutionFailure QuerySkillAvailability(const FSkillExecutionRequest& Request,
		EBattleActionFailure& OutActionFailure) const;

	// 실행 가능 여부와 독립적이다. 모방은 실제 선택한 기록을 전달한 경우에만 조회한다.
	bool GetSkillAttackType(const FGuid& UnitInstanceId, const USkillDefinition* Skill,
		EAttackType& OutType, const FRecordedPlayerAttack* MimicRecord = nullptr) const;

	UFUNCTION(BlueprintCallable, Category = "Skill Execution")
	bool ExecuteSkill(const FSkillExecutionRequest& Request, FSkillExecutionResult& OutResult);

	UFUNCTION(BlueprintCallable, Category = "Battle AI")
	bool RunEnemyActivation(const FGuid& UnitInstanceId, int32 ExpectedRoundNumber, FAIActionDecision& OutDecision);

	// P07이 모든 요청 검증을 끝낸 뒤 동기 실행 안에서 준비와 정산을 짝지어 호출한다.
	EBattleActionFailure PrepareAction(const FBattleActionRequest& Request, FGuid& OutActionId,
		FGuid TargetUnitInstanceId = FGuid(), FName TargetPartId = NAME_None);
	bool CommitPreparedAction(const FGuid& ActionId, FActionCommitResult& OutResult);

	UFUNCTION(BlueprintPure, Category = "Battle Turn")
	bool GetCurrentRoundView(FBattleRoundState& OutView, FGuid& OutCurrentUnitInstanceId) const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	EBattlePhase GetBattlePhase() const { return Phase; }

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool CanAcceptAction() const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool CanUnitAct(const FGuid& UnitInstanceId) const;

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	EBattleResult EvaluateBattleResult();

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool FinishBattle(FBattleEndResult& OutResult);

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	EBattleResult GetBattleResult() const { return Result; }

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool GetUnitRuntime(const FGuid& UnitInstanceId, FBattleUnitRuntime& OutRuntime) const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool GetPartRuntime(const FGuid& UnitInstanceId, FName PartId, FPartRuntime& OutPart) const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool GetSlotId(const FGuid& UnitInstanceId, FBattleSlotId& OutSlotId) const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	void GetUnitInstanceIds(EBattleSide Side, TArray<FGuid>& OutUnitInstanceIds) const;

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool ChangeTotalHP(const FGuid& UnitInstanceId, int32 Delta);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool ChangePartHP(const FGuid& UnitInstanceId, FName PartId, int32 Delta);

	bool SetPartTypeAccumulation(const FGuid& UnitInstanceId, FName PartId, EAttackType AttackType, int32 Value);
	bool SetPartState(const FGuid& UnitInstanceId, FName PartId, EPartState State);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool SetPartProtected(const FGuid& UnitInstanceId, FName PartId, bool bProtected);
	bool ApplySecondaryDamage(const FGuid& UnitInstanceId,
		const TArray<FSecondaryDamageAllocation>& Allocations, TArray<FSecondaryDamageResult>& OutResults);

	UFUNCTION(BlueprintCallable, Category = "Battle Runtime")
	bool ChangeActionPoints(const FGuid& UnitInstanceId, int32 Delta);

	UFUNCTION(BlueprintPure, Category = "Battle Action")
	bool GetGuardReduction(const FGuid& UnitInstanceId, float& OutReduction) const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool IsUnitDead(const FGuid& UnitInstanceId) const;

	UFUNCTION(BlueprintPure, Category = "Battle Runtime")
	bool BuildStageUnitState(const FGuid& UnitInstanceId, FStageUnitState& OutStageState) const;

	// 스킬 실행과 HUD 범위 표시가 함께 쓰는 공격 범위 규칙. 주 부위가 없거나 절단이면 빈 목록, 결과는 이름순.
	static void CollectTargetPartIds(const FBattleUnitRuntime& Target, FName TargetPartId, ESkillTargetMode Mode,
		TArray<FName>& OutPartIds);

	const FBattleUnitRuntime* FindUnitRuntime(const FGuid& UnitInstanceId) const;
	const TArray<FBattleUnitRuntime>& GetAllies() const { return Allies; }
	const TArray<FBattleUnitRuntime>& GetEnemies() const { return Enemies; }
	const TArray<FRecordedPlayerAttack>& GetRecordedPlayerAttacks() const { return RecordedPlayerAttacks; }

	FOnBattleActionPrepared OnActionPrepared;
	FOnBattleUnitHit OnUnitHit;
	FOnBattleGajiBloomHit OnGajiBloomHit;
	FOnBattleDamageReported OnDamageReported;
	FOnBattlePartStateChanged OnPartStateChanged;
	FOnBattleUnitDied OnUnitDied;
	FOnBattleEnded OnBattleEnded;

private:
	UPROPERTY()
	EBattlePhase Phase = EBattlePhase::NotStarted;

	UPROPERTY()
	EBattleResult Result = EBattleResult::None;

	UPROPERTY()
	FBattleEndResult CachedEndResult;

	UPROPERTY()
	TArray<FBattleUnitRuntime> Allies;

	UPROPERTY()
	TArray<FBattleUnitRuntime> Enemies;

	UPROPERTY()
	TArray<FRecordedPlayerAttack> RecordedPlayerAttacks;

	UPROPERTY()
	FBattleRoundState RoundState;

	FRandomStream RandomStream;

	// 한 번의 동기 효과 실행 동안만 유지한다. 행동자 사망 후에도 정산할 수 있어야 한다.
	FGuid PendingActionId;
	FBattleActionRequest PendingAction;

	EBattleActionFailure PrepareValidatedAction(const FBattleActionRequest& Request, FGuid& OutActionId);
	bool CompleteCurrentActivation(const FGuid& ExpectedUnitInstanceId, int32 ExpectedRoundNumber);
	ESkillExecutionFailure BuildSkillExecutionPlan(const FSkillExecutionRequest& Request,
		FSkillExecutionContext& OutContext, FActionCommitResult& OutCommitResult,
		const FRecordedPlayerAttack* MimicRecord = nullptr) const;
	bool ExecuteMimickedSkill(const FSkillExecutionRequest& Request, const FRecordedPlayerAttack& Record,
		FSkillExecutionResult& OutResult);
	bool ExecuteSkillInternal(const FSkillExecutionRequest& Request, FSkillExecutionResult& OutResult,
		const FRecordedPlayerAttack* MimicRecord);
	void RecordPlayerAttack(USkillDefinition* Skill, const FSkillExecutionContext& Context);
	void ApplyDirectDamage(const FDirectDamageResult& Damage, bool bAccumulatesType,
		int32 TypeAccumulationAfterDamage, FPartStateTransitionResult& OutTransition);
	void EvaluatePartStateAfterDirectDamage(const FGuid& UnitInstanceId, FName PartId,
		int32 PartHPBeforeDirectDamage, FPartStateTransitionResult& OutTransition);
	int32 ApplySevering(const FGuid& UnitInstanceId, FName PartId);
	void ApplyStatusEffects(const FGuid& UnitInstanceId, const TArray<FStatusEffectApplyResult>& Effects);
	void ApplyBleedingAtActivationStart(const FGuid& UnitInstanceId);
	void ExpireStatusEffects(const FGuid& UnitInstanceId);
	// 집중 대상이 사망했거나 집중 부위가 절단된 유닛의 집중 상태를 비운다. 대상을 못 찾으면 건너뛴다.
	void ClearLostGajiFocus();

	void Reset();
	FGuid CreateAllyRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
		const FEquipmentSnapshot& EquipmentSnapshot, const FGuid& CharacterId);
	FGuid CreateEnemyRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
		const FEquipmentSnapshot& EquipmentSnapshot);
	FGuid CreateUnitRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
		const FEquipmentSnapshot& EquipmentSnapshot, EBattleSide Side, TArray<FBattleUnitRuntime>& TargetUnits,
		const FGuid& FixedUnitInstanceId = FGuid());
	bool StartNextRound();
	void RemoveDeadUnitsFromRound();
	FBattleUnitRuntime* FindMutableUnitRuntime(const FGuid& UnitInstanceId);
};
