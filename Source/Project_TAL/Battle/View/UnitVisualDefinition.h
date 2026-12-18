#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UnitVisualTypes.h"
#include "UnitVisualDefinition.generated.h"

class UUnitDefinition;
class UMaterialInterface;
class UPaperSprite;

USTRUCT()
struct FVisualSpriteAlphaMask
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UPaperSprite> Sprite;
	UPROPERTY()
	FIntPoint Size = FIntPoint::ZeroValue;
	UPROPERTY()
	FVector2D PixelOrigin = FVector2D::ZeroVector;
	UPROPERTY()
	FVector2D PixelAxisX = FVector2D::ZeroVector;
	UPROPERTY()
	FVector2D PixelAxisZ = FVector2D::ZeroVector;
	UPROPERTY()
	TArray<uint8> Alpha;

	bool IsValid() const;
};

UCLASS(BlueprintType)
class PROJECT_TAL_API UUnitVisualDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Unit")
	TObjectPtr<UUnitDefinition> UnitDefinition;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Parts")
	TObjectPtr<UMaterialInterface> SelectedPartMaterial;

	// 전체 공격 범위의 부위(주 부위 제외). 비어 있으면 범위 강조를 하지 않는다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Parts")
	TObjectPtr<UMaterialInterface> RangePartMaterial;

	// 전체 공격 범위 안의 주 부위(고정 테두리 + 범위 깜빡임).
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Parts")
	TObjectPtr<UMaterialInterface> MainRangePartMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Parts")
	FLinearColor DisabledTint = FLinearColor::White;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Parts")
	FLinearColor DamagedTint = FLinearColor::White;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Unit")
	FTransform UnitFocusLocalTransform;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Parts", meta = (TitleProperty = "VisualPartId"))
	TArray<FVisualPartDefinition> Parts;

	const FVisualPartDefinition* FindVisualPart(FName VisualPartId) const;
	bool ValidateDefinition(FString& OutError) const;
	bool ValidatePickingMasks(FString& OutError) const;
	const FVisualSpriteAlphaMask* FindPickingMask(const UPaperSprite* Sprite) const;

#if WITH_EDITOR
	virtual void PreSave(FObjectPreSaveContext SaveContext) override;
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

private:
	UPROPERTY()
	TArray<FVisualSpriteAlphaMask> PickingMasks;
};
