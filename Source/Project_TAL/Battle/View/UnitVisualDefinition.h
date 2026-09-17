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
