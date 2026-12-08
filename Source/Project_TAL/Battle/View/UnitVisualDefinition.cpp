#include "UnitVisualDefinition.h"

#include "Battle/Runtime/UnitDefinition.h"
#include "PaperFlipbook.h"
#include "PaperSprite.h"
#include "Materials/MaterialInterface.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "UObject/ObjectSaveContext.h"
#endif

bool FVisualSpriteAlphaMask::IsValid() const
{
	return Sprite && Size.X > 0 && Size.Y > 0 && int64(Size.X) * Size.Y == Alpha.Num()
		&& !PixelOrigin.ContainsNaN() && !PixelAxisX.ContainsNaN() && !PixelAxisZ.ContainsNaN()
		&& !FMath::IsNearlyZero(PixelAxisX.X * PixelAxisZ.Y - PixelAxisX.Y * PixelAxisZ.X);
}

const FVisualSpriteAlphaMask* UUnitVisualDefinition::FindPickingMask(const UPaperSprite* Sprite) const
{
	return Sprite ? PickingMasks.FindByPredicate([Sprite](const FVisualSpriteAlphaMask& Mask)
	{
		return Mask.Sprite == Sprite;
	}) : nullptr;
}

bool UUnitVisualDefinition::ValidatePickingMasks(FString& OutError) const
{
	OutError.Reset();
	for (const FVisualPartDefinition& Part : Parts)
	{
		for (const UPaperFlipbook* Flipbook : {Part.NormalFlipbook.Get(), Part.DisabledFlipbook.Get(),
			Part.DamagedFlipbook.Get(), Part.ActionFlipbook.Get(), Part.HitFlipbook.Get(), Part.DeathFlipbook.Get(),
			Part.BackNormalFlipbook.Get(), Part.BackDisabledFlipbook.Get(), Part.BackDamagedFlipbook.Get(),
			Part.BackActionFlipbook.Get(), Part.BackHitFlipbook.Get(), Part.BackDeathFlipbook.Get()})
		{
			if (!Flipbook) continue; // 정의 자체의 필수 참조는 ValidateDefinition에서 검사한다.
			for (int32 Index = 0; Index < Flipbook->GetNumKeyFrames(); ++Index)
			{
				const FVisualSpriteAlphaMask* Mask = FindPickingMask(Flipbook->GetSpriteAtFrame(Index));
				if (!Mask || !Mask->IsValid() || !Flipbook->GetDefaultMaterial())
				{
					OutError = FString::Printf(TEXT("%s: %s 프레임 %d의 선택 마스크 또는 기본 재질이 없습니다. 시각 정의 자산을 다시 저장하세요."),
						*GetPathName(), *Flipbook->GetPathName(), Index);
					return false;
				}
			}
		}
	}
	return true;
}

const FVisualPartDefinition* UUnitVisualDefinition::FindVisualPart(const FName VisualPartId) const
{
	return VisualPartId.IsNone() ? nullptr : Parts.FindByPredicate([VisualPartId](const FVisualPartDefinition& Part)
	{
		return Part.VisualPartId == VisualPartId;
	});
}

bool UUnitVisualDefinition::ValidateDefinition(FString& OutError) const
{
	OutError.Reset();
	const auto Fail = [this, &OutError](const FString& Message)
	{
		OutError = FString::Printf(TEXT("%s: %s"), *GetPathName(), *Message);
		return false;
	};

	FString UnitError;
	if (!UnitDefinition || !UnitDefinition->ValidateDefinition(UnitError))
	{
		return Fail(UnitDefinition ? UnitError : TEXT("UnitDefinition is required."));
	}
	if (Parts.IsEmpty())
	{
		return Fail(TEXT("Parts must not be empty."));
	}
	if (!UnitFocusLocalTransform.IsValid())
	{
		return Fail(TEXT("UnitFocusLocalTransform must be finite."));
	}
	for (const FLinearColor& Tint : {DisabledTint, DamagedTint})
	{
		if (!FMath::IsFinite(Tint.R) || !FMath::IsFinite(Tint.G) || !FMath::IsFinite(Tint.B)
			|| Tint.R < 0.0f || Tint.R > 1.0f || Tint.G < 0.0f || Tint.G > 1.0f
			|| Tint.B < 0.0f || Tint.B > 1.0f || Tint.A != 1.0f
			|| (Tint.R == 0.0f && Tint.G == 0.0f && Tint.B == 0.0f))
		{
			return Fail(TEXT("DisabledTint/DamagedTint: RGB는 유한한 0~1 값이며 완전 검정이 아니어야 하고 Alpha는 1이어야 합니다."));
		}
	}

	TSet<FName> VisualIds;
	for (const FVisualPartDefinition& Part : Parts)
	{
		if (Part.VisualPartId.IsNone() || VisualIds.Contains(Part.VisualPartId))
		{
			return Fail(FString::Printf(TEXT("VisualPartId=%s is None or duplicated."), *Part.VisualPartId.ToString()));
		}
		VisualIds.Add(Part.VisualPartId);
	}

	TMap<FName, TSet<FName>> VisualIdsByGameplayPart;
	TMap<FName, int32> FocusCountByGameplayPart;
	for (const FVisualPartDefinition& Part : Parts)
	{
		const FString Label = FString::Printf(TEXT("VisualPart=%s"), *Part.VisualPartId.ToString());
		if (!UnitDefinition->FindPartDefinition(Part.GameplayPartId))
		{
			return Fail(Label + TEXT(": GameplayPartId is missing."));
		}
		if (!Part.ParentVisualPartId.IsNone()
			&& (Part.ParentVisualPartId == Part.VisualPartId || !VisualIds.Contains(Part.ParentVisualPartId)))
		{
			return Fail(Label + TEXT(": ParentVisualPartId is missing or references itself."));
		}
		if (!Part.RelativeTransform.IsValid() || !Part.FocusLocalTransform.IsValid())
		{
			return Fail(Label + TEXT(": transforms must be finite."));
		}
		if (!Part.NormalFlipbook || !Part.DisabledFlipbook || !Part.DamagedFlipbook
			|| !Part.ActionFlipbook || !Part.HitFlipbook || !Part.DeathFlipbook)
		{
			return Fail(Label + TEXT(": all six flipbooks are required."));
		}
		for (const UPaperFlipbook* Flipbook : {Part.NormalFlipbook.Get(), Part.DisabledFlipbook.Get(),
			Part.DamagedFlipbook.Get(), Part.ActionFlipbook.Get(), Part.HitFlipbook.Get(), Part.DeathFlipbook.Get()})
		{
			if (Flipbook->GetNumFrames() < 1 || !FMath::IsFinite(Flipbook->GetFramesPerSecond())
				|| Flipbook->GetFramesPerSecond() <= 0.0f || !FMath::IsFinite(Flipbook->GetTotalDuration())
				|| Flipbook->GetTotalDuration() <= 0.0f)
			{
				return Fail(Label + TEXT(": flipbooks require frames and finite positive FPS/duration."));
			}
		}
		VisualIdsByGameplayPart.FindOrAdd(Part.GameplayPartId).Add(Part.VisualPartId);
		FocusCountByGameplayPart.FindOrAdd(Part.GameplayPartId) += Part.bGameplayPartFocus ? 1 : 0;
	}

	for (const FPartDefinition& GameplayPart : UnitDefinition->Parts)
	{
		const TSet<FName>* MappedIds = VisualIdsByGameplayPart.Find(GameplayPart.PartId);
		if (!MappedIds || MappedIds->Num() != GameplayPart.VisualPartIds.Num())
		{
			return Fail(FString::Printf(TEXT("GameplayPart=%s: VisualPartIds mapping does not match."), *GameplayPart.PartId.ToString()));
		}
		for (const FName VisualId : GameplayPart.VisualPartIds)
		{
			if (!MappedIds->Contains(VisualId))
			{
				return Fail(FString::Printf(TEXT("GameplayPart=%s: VisualPartId=%s is missing from visual definition."),
					*GameplayPart.PartId.ToString(), *VisualId.ToString()));
			}
		}
		if (FocusCountByGameplayPart.FindRef(GameplayPart.PartId) != 1)
		{
			return Fail(FString::Printf(TEXT("GameplayPart=%s requires exactly one focus visual part."), *GameplayPart.PartId.ToString()));
		}
	}

	// ponytail: 검증 대상은 작은 파츠 배열이다. 대규모 그래프가 필요해지면 단일 DFS로 바꾼다.
	for (const FVisualPartDefinition& Part : Parts)
	{
		TSet<FName> Parents;
		for (const FVisualPartDefinition* Parent = &Part; Parent; Parent = FindVisualPart(Parent->ParentVisualPartId))
		{
			if (Parents.Contains(Parent->VisualPartId))
			{
				return Fail(FString::Printf(TEXT("VisualPart=%s: ParentVisualPartId cycle."), *Part.VisualPartId.ToString()));
			}
			Parents.Add(Parent->VisualPartId);
		}
	}
	return true;
}

#if WITH_EDITOR
void UUnitVisualDefinition::PreSave(FObjectPreSaveContext SaveContext)
{
	PickingMasks.Reset();
	TSet<UPaperSprite*> Sprites;
	for (const FVisualPartDefinition& Part : Parts)
	{
		for (const UPaperFlipbook* Flipbook : {Part.NormalFlipbook.Get(), Part.DisabledFlipbook.Get(),
			Part.DamagedFlipbook.Get(), Part.ActionFlipbook.Get(), Part.HitFlipbook.Get(), Part.DeathFlipbook.Get(),
			Part.BackNormalFlipbook.Get(), Part.BackDisabledFlipbook.Get(), Part.BackDamagedFlipbook.Get(),
			Part.BackActionFlipbook.Get(), Part.BackHitFlipbook.Get(), Part.BackDeathFlipbook.Get()})
		{
			if (!Flipbook) continue;
			for (int32 Index = 0; Index < Flipbook->GetNumKeyFrames(); ++Index)
			{
				if (UPaperSprite* Sprite = Flipbook->GetSpriteAtFrame(Index)) Sprites.Add(Sprite);
			}
		}
	}
	for (UPaperSprite* Sprite : Sprites)
	{
		UTexture2D* Texture = Sprite->GetSourceTexture();
		FImage Source;
		if (!Texture || !Texture->Source.GetMipImage(Source, 0)) continue;
		const FVector2D UV = Sprite->GetSourceUV();
		const FVector2D Dimensions = Sprite->GetSourceSize();
		if (UV.ContainsNaN() || Dimensions.ContainsNaN() || UV.X < 0 || UV.Y < 0
			|| Dimensions.X < 1 || Dimensions.Y < 1
			|| UV.X + Dimensions.X > Source.SizeX || UV.Y + Dimensions.Y > Source.SizeY) continue;
		const FIntPoint Origin(FMath::RoundToInt(UV.X), FMath::RoundToInt(UV.Y));
		const FIntPoint Size(FMath::RoundToInt(Dimensions.X), FMath::RoundToInt(Dimensions.Y));
		if (int64(Size.X) * Size.Y > MAX_int32 || Origin.X + Size.X > Source.SizeX
			|| Origin.Y + Size.Y > Source.SizeY) continue;
		FImage Pixels;
		Source.CopyTo(Pixels, ERawImageFormat::BGRA8, Source.GammaSpace);
		FVisualSpriteAlphaMask& Mask = PickingMasks.AddDefaulted_GetRef();
		Mask.Sprite = Sprite;
		Mask.Size = Size;
		const FVector2D PivotPixel = Sprite->ConvertPivotSpaceToTextureSpace(FVector2D::ZeroVector);
		const double PixelsPerUnit = Sprite->GetPixelsPerUnrealUnit();
		Mask.PixelOrigin = PivotPixel - FVector2D(Origin.X, Origin.Y);
		Mask.PixelAxisX = Sprite->ConvertPivotSpaceToTextureSpace(FVector2D(PixelsPerUnit, 0)) - PivotPixel;
		Mask.PixelAxisZ = Sprite->ConvertPivotSpaceToTextureSpace(FVector2D(0, PixelsPerUnit)) - PivotPixel;
		Mask.Alpha.SetNumUninitialized(Size.X * Size.Y);
		const TArrayView64<FColor> Colors = Pixels.AsBGRA8();
		for (int32 Y = 0; Y < Size.Y; ++Y)
		{
			for (int32 X = 0; X < Size.X; ++X)
			{
				Mask.Alpha[Y * Size.X + X] = Colors[int64(Y + Origin.Y) * Pixels.SizeX + X + Origin.X].A;
			}
		}
	}
	FString Error;
	if (!ValidatePickingMasks(Error)) UE_LOG(LogTemp, Error, TEXT("%s"), *Error);
	Super::PreSave(SaveContext);
}

EDataValidationResult UUnitVisualDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult SuperResult = Super::IsDataValid(Context);
	FString Error;
	if (!ValidateDefinition(Error) || !ValidatePickingMasks(Error))
	{
		Context.AddError(FText::FromString(Error));
		return EDataValidationResult::Invalid;
	}
	return SuperResult == EDataValidationResult::Invalid ? SuperResult : EDataValidationResult::Valid;
}
#endif
