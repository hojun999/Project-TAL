#include "BattleCameraPreset.h"
#include "Misc/DataValidation.h"

bool FBattleCameraState::IsValid() const
{
	return !Location.ContainsNaN() && !Rotation.ContainsNaN()
		&& (Projection == ECameraProjectionMode::Perspective || Projection == ECameraProjectionMode::Orthographic)
		&& FMath::IsFinite(FOV) && FOV > 0.0f && FOV < 180.0f
		&& FMath::IsFinite(OrthoWidth) && OrthoWidth > 0.0f;
}

#if WITH_EDITOR
EDataValidationResult UBattleCameraPreset::IsDataValid(FDataValidationContext& Context) const
{
	if (Camera.IsValid()) return EDataValidationResult::Valid;
	Context.AddError(FText::FromString(TEXT("카메라 위치, 회전 또는 렌즈 값이 유효하지 않습니다.")));
	return EDataValidationResult::Invalid;
}
#endif
