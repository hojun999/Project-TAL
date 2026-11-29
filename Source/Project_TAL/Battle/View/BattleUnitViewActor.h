#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UnitVisualTypes.h"
#include "BattleUnitViewActor.generated.h"

class UPaperFlipbook;
class USceneComponent;
class UUnitVisualDefinition;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnUnitVisualPlaybackFinished, bool);

UCLASS(BlueprintType)
class PROJECT_TAL_API ABattleUnitViewActor : public AActor
{
	GENERATED_BODY()

public:
	ABattleUnitViewActor();

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool InitializeView(FGuid InUnitInstanceId, UUnitVisualDefinition* InDefinition, const FTransform& SlotTransform);

	UFUNCTION(BlueprintPure, Category = "Unit View")
	FGuid GetUnitInstanceId() const { return UnitInstanceId; }

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool SetGameplayPartState(FName GameplayPartId, EPartState State);

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool SeverGameplayPart(FName GameplayPartId);

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	void SetSelectedGameplayPart(FName GameplayPartId);

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool PlayAction();

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool PlayHit(FName GameplayPartId);

	UFUNCTION(BlueprintCallable, Category = "Unit View")
	bool PlayDeath();

	UFUNCTION(BlueprintPure, Category = "Unit View")
	bool GetGameplayPartFocusTransform(FName GameplayPartId, FTransform& OutWorldTransform) const;

	UFUNCTION(BlueprintPure, Category = "Unit View")
	bool GetUnitFocusTransform(FTransform& OutWorldTransform) const;

	bool TraceGameplayPart(const FVector& Start, const FVector& End, FName& OutPartId, double& OutDistance) const;
	bool GetGameplayPartDamageLocation(FName GameplayPartId, FVector& OutLocation) const;

#if WITH_EDITOR
	FName FindPreviewVisualPartId(const USceneComponent* Component) const;
	void ApplyPreviewPartTransforms();
#endif

	FOnUnitVisualPlaybackFinished OnPlaybackFinished;

private:
	enum class EPlayback : uint8
	{
		None,
		Action,
		Hit,
		Death
	};

	UPROPERTY(VisibleAnywhere, Category = "Unit View")
	TObjectPtr<USceneComponent> ViewRoot;

	UPROPERTY(Transient)
	TObjectPtr<UUnitVisualDefinition> Definition;

	UPROPERTY(Transient)
	FGuid UnitInstanceId;

	UPROPERTY(Transient)
	TMap<FName, FVisualPartRuntime> RuntimeParts;

	EPlayback ActivePlayback = EPlayback::None;
	TSet<FName> ActiveParticipants;
	bool bDeathAccepted = false;
	bool bInitialized = false;
	bool bReplacingPlayback = false;
	bool bEndingPlay = false;

	void ClearView();
	UPaperFlipbook* GetStateFlipbook(const FVisualPartDefinition& Part, EPartState State) const;
	bool RequestPlayback(EPlayback Playback, FName GameplayPartId);
	void FinishPlayback(bool bCompleted);
	void RestoreVisualPart(FName VisualPartId);

	UFUNCTION()
	void HandleFlipbookFinished();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FUnitViewTest;
	friend class FBattlePresentationTest;
#endif
};
