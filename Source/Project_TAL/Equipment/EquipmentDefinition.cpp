#include "EquipmentDefinition.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace
{
	bool IsValidEquipmentMagnitude(const float Value)
	{
		return FMath::IsFinite(Value) && Value >= 0.0f;
	}

	bool HasValidPartIds(const TArray<FName>& Ids)
	{
		TSet<FName> Seen;
		for (const FName Id : Ids)
		{
			if (Id.IsNone() || Seen.Contains(Id))
			{
				return false;
			}
			Seen.Add(Id);
		}
		return true;
	}
}

bool UEquipmentDefinition::ValidateDefinition(FString& OutError) const
{
	OutError.Reset();
	const auto Fail = [this, &OutError](const TCHAR* Message)
	{
		OutError = FString::Printf(TEXT("%s: %s"), *GetPathName(), Message);
		return false;
	};
	if (EquipmentId.IsNone() || DisplayName.IsEmpty())
	{
		return Fail(TEXT("EquipmentId와 DisplayName은 필수입니다."));
	}
	if (EquipmentType != EEquipmentType::Weapon && EquipmentType != EEquipmentType::Armor)
	{
		return Fail(TEXT("EquipmentType은 Weapon 또는 Armor여야 합니다."));
	}
	if (EquipSlot < EEquipmentSlot::MainHand || EquipSlot > EEquipmentSlot::RightLeg)
	{
		return Fail(TEXT("EquipSlot이 유효하지 않습니다."));
	}
	if (EquipmentType == EEquipmentType::Armor)
	{
		if (EquipSlot == EEquipmentSlot::MainHand || ArmorData.ArmorClassId.IsNone()
			|| !IsValidEquipmentMagnitude(ArmorData.DefenseModifier))
		{
			return Fail(TEXT("방어구는 신체 슬롯과 ArmorClassId, 유한한 비음수 DefenseModifier가 필요합니다."));
		}
		return true;
	}
	if (EquipSlot != EEquipmentSlot::MainHand || WeaponData.WeaponClassId.IsNone()
		|| (WeaponData.AttackType != EAttackType::Blunt && WeaponData.AttackType != EAttackType::Slash)
		|| !IsValidEquipmentMagnitude(WeaponData.DamageMultiplier) || !FMath::IsFinite(WeaponData.AccuracyModifier))
	{
		return Fail(TEXT("무기는 MainHand와 WeaponClassId, 유효한 AttackType과 보정값이 필요합니다."));
	}
	const FWeaponOperationProfile& Profile = WeaponData.OperationProfile;
	if (!HasValidPartIds(Profile.PrimaryPartIds)
		|| Profile.MinimumRequiredPartCount < 1
		|| Profile.NormalRequiredPartCount < Profile.MinimumRequiredPartCount
		|| Profile.NormalRequiredPartCount > Profile.PrimaryPartIds.Num()
		|| !IsValidEquipmentMagnitude(Profile.MinimumDamageMultiplier)
		|| !FMath::IsFinite(Profile.MinimumAccuracyModifier))
	{
		return Fail(TEXT("주 운용 부위는 None/중복 없이 최소 개수 >= 1, 최소 <= 정상 <= 부위 수여야 하며 보정값이 유효해야 합니다."));
	}
	if (Profile.bAlternativeAllowed
		&& (!HasValidPartIds(Profile.AlternativePartIds)
			|| Profile.AlternativePartIds.Num() < Profile.MinimumRequiredPartCount
			|| !IsValidEquipmentMagnitude(Profile.AlternativeDamageMultiplier)
			|| !FMath::IsFinite(Profile.AlternativeAccuracyModifier)))
	{
		return Fail(TEXT("대체 운용 부위는 None/중복 없이 최소 개수 이상이어야 하며 보정값이 유효해야 합니다."));
	}
	return true;
}

bool FEquipmentInstance::CreateEquipmentInstance(UEquipmentDefinition* Definition,
	FEquipmentInstance& OutInstance, FString& OutError)
{
	OutInstance = FEquipmentInstance();
	OutError.Reset();
	if (!IsValid(Definition))
	{
		OutError = TEXT("유효한 Equipment Definition이 필요합니다.");
		return false;
	}
	if (!Definition->ValidateDefinition(OutError))
	{
		return false;
	}
	OutInstance.Definition = Definition;
	OutInstance.EquipmentInstanceId = FGuid::NewGuid();
	return true;
}

#if WITH_EDITOR
EDataValidationResult UEquipmentDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult SuperResult = Super::IsDataValid(Context);
	FString Error;
	if (!ValidateDefinition(Error))
	{
		Context.AddError(FText::FromString(Error));
		return EDataValidationResult::Invalid;
	}
	return SuperResult == EDataValidationResult::Invalid ? SuperResult : EDataValidationResult::Valid;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "Battle/Runtime/UnitDefinition.h"
#include "Battle/Skills/SkillDefinition.h"
#include "Misc/AutomationTest.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentDefinitionTest, "ProjectTAL.P15.EquipmentDefinition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentDefinitionTest::RunTest(const FString& Parameters)
{
	UEquipmentDefinition* Equipment = NewObject<UEquipmentDefinition>();
	Equipment->EquipmentId = TEXT("TestStaff");
	Equipment->DisplayName = FText::FromString(TEXT("검증용 봉"));
	Equipment->WeaponData.WeaponClassId = TEXT("Staff");
	FWeaponOperationProfile& Profile = Equipment->WeaponData.OperationProfile;
	Profile.PrimaryPartIds = {TEXT("RightArm")};
	Profile.bAlternativeAllowed = true;
	Profile.AlternativePartIds = {TEXT("LeftArm")};
	Profile.AlternativeDamageMultiplier = 0.6f;
	Profile.AlternativeAccuracyModifier = -15.0f;
	FString Error;
	TestTrue(TEXT("봉 대체 운용 정의"), Equipment->ValidateDefinition(Error));
	FEquipmentInstance First, Second;
	TestTrue(TEXT("첫 장비 생성"), FEquipmentInstance::CreateEquipmentInstance(Equipment, First, Error));
	TestTrue(TEXT("둘째 장비 생성"), FEquipmentInstance::CreateEquipmentInstance(Equipment, Second, Error));
	TestTrue(TEXT("같은 정의와 서로 다른 유효 GUID"), First.Definition == Second.Definition
		&& First.EquipmentInstanceId.IsValid() && Second.EquipmentInstanceId.IsValid()
		&& First.EquipmentInstanceId != Second.EquipmentInstanceId);
	TestFalse(TEXT("null 정의 거절"), FEquipmentInstance::CreateEquipmentInstance(nullptr, First, Error));
	TestTrue(TEXT("실패 출력 초기화"), !First.Definition && !First.EquipmentInstanceId.IsValid() && !Error.IsEmpty());

	Profile.AlternativePartIds.Reset();
	TestFalse(TEXT("대체 부위 부족 거절"), Equipment->ValidateDefinition(Error));
	Profile.bAlternativeAllowed = false;
	TestTrue(TEXT("비활성 대체 데이터 제외"), Equipment->ValidateDefinition(Error));
	Profile.PrimaryPartIds.Add(TEXT("LeftArm"));
	Profile.NormalRequiredPartCount = 2;
	Profile.MinimumDamageMultiplier = 0.6f;
	Profile.MinimumAccuracyModifier = -10.0f;
	Equipment->WeaponData.WeaponClassId = TEXT("Sword");
	Equipment->WeaponData.AttackType = EAttackType::Slash;
	TestTrue(TEXT("칼 양팔/한팔 정의"), Equipment->ValidateDefinition(Error));
	Profile.MinimumRequiredPartCount = 3;
	TestFalse(TEXT("최소 개수 범위 거절"), Equipment->ValidateDefinition(Error));
	Profile.MinimumRequiredPartCount = 0;
	TestFalse(TEXT("최소 개수 0 거절"), Equipment->ValidateDefinition(Error));
	Profile.MinimumRequiredPartCount = 1;
	Profile.NormalRequiredPartCount = 3;
	TestFalse(TEXT("정상 개수 부족 거절"), Equipment->ValidateDefinition(Error));
	Profile.NormalRequiredPartCount = 2;
	Profile.PrimaryPartIds[1] = TEXT("RightArm");
	TestFalse(TEXT("중복 부위 거절"), Equipment->ValidateDefinition(Error));
	Profile.PrimaryPartIds[1] = NAME_None;
	TestFalse(TEXT("None 부위 거절"), Equipment->ValidateDefinition(Error));
	Profile.PrimaryPartIds[1] = TEXT("LeftArm");
	Profile.bAlternativeAllowed = true;
	Profile.AlternativePartIds = {NAME_None};
	TestFalse(TEXT("대체 None 거절"), Equipment->ValidateDefinition(Error));
	Profile.AlternativePartIds = {TEXT("LeftArm"), TEXT("LeftArm")};
	TestFalse(TEXT("대체 중복 거절"), Equipment->ValidateDefinition(Error));
	Profile.AlternativePartIds = {TEXT("LeftArm")};

	for (float* Value : {&Equipment->WeaponData.DamageMultiplier, &Equipment->WeaponData.AccuracyModifier,
		&Profile.MinimumDamageMultiplier, &Profile.MinimumAccuracyModifier,
		&Profile.AlternativeDamageMultiplier, &Profile.AlternativeAccuracyModifier})
	{
		const float Saved = *Value;
		*Value = std::numeric_limits<float>::quiet_NaN();
		TestFalse(TEXT("NaN 보정 거절"), Equipment->ValidateDefinition(Error));
		*Value = std::numeric_limits<float>::infinity();
		TestFalse(TEXT("무한 보정 거절"), Equipment->ValidateDefinition(Error));
		*Value = Saved;
	}
	Equipment->WeaponData.DamageMultiplier = -1.0f;
	TestFalse(TEXT("음수 피해 배율 거절"), Equipment->ValidateDefinition(Error));
	Equipment->WeaponData.DamageMultiplier = 1.0f;
	Equipment->WeaponData.AttackType = static_cast<EAttackType>(255);
	TestFalse(TEXT("알 수 없는 공격 타입 거절"), Equipment->ValidateDefinition(Error));
	Equipment->WeaponData.AttackType = EAttackType::Slash;
	Equipment->WeaponData.WeaponClassId = NAME_None;
	TestFalse(TEXT("잘못된 정의 인스턴스 생성 거절"), FEquipmentInstance::CreateEquipmentInstance(Equipment, Second, Error));
	TestTrue(TEXT("잘못된 정의 출력 초기화"), !Second.Definition && !Second.EquipmentInstanceId.IsValid());
	Equipment->WeaponData.WeaponClassId = TEXT("Sword");
	Equipment->ArmorData.ArmorClassId = TEXT("LightArmor");
	for (int32 Slot = 0; Slot <= static_cast<int32>(EEquipmentSlot::RightLeg); ++Slot)
	{
		Equipment->EquipSlot = static_cast<EEquipmentSlot>(Slot);
		Equipment->EquipmentType = EEquipmentType::Weapon;
		TestEqual(TEXT("무기는 MainHand만 허용"), Equipment->ValidateDefinition(Error), Slot == 0);
		Equipment->EquipmentType = EEquipmentType::Armor;
		TestEqual(TEXT("방어구는 6개 신체 슬롯만 허용"), Equipment->ValidateDefinition(Error), Slot != 0);
	}
	Equipment->WeaponData.DamageMultiplier = -1.0f;
	TestTrue(TEXT("비활성 무기 데이터 제외"), Equipment->ValidateDefinition(Error));
	for (const float Invalid : {-1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
	{
		Equipment->ArmorData.DefenseModifier = Invalid;
		TestFalse(TEXT("방어 보정 오류 거절"), Equipment->ValidateDefinition(Error));
	}
	Equipment->ArmorData.DefenseModifier = 0.0f;
	Equipment->ArmorData.ArmorClassId = NAME_None;
	TestFalse(TEXT("None 방어구 클래스 거절"), Equipment->ValidateDefinition(Error));
	Equipment->ArmorData.ArmorClassId = TEXT("LightArmor");
	Equipment->EquipSlot = static_cast<EEquipmentSlot>(255);
	TestFalse(TEXT("알 수 없는 슬롯 거절"), Equipment->ValidateDefinition(Error));
	Equipment->EquipSlot = EEquipmentSlot::Head;
	Equipment->EquipmentType = static_cast<EEquipmentType>(255);
	TestFalse(TEXT("알 수 없는 장비 타입 거절"), Equipment->ValidateDefinition(Error));
	Equipment->EquipmentType = EEquipmentType::Armor;
	Equipment->EquipmentId = NAME_None;
	TestFalse(TEXT("None 장비 ID 거절"), Equipment->ValidateDefinition(Error));
	Equipment->EquipmentId = TEXT("TestArmor");
	Equipment->DisplayName = FText::GetEmpty();
	TestFalse(TEXT("빈 표시 이름 거절"), Equipment->ValidateDefinition(Error));

	UUnitDefinition* Unit = NewObject<UUnitDefinition>();
	TestTrue(TEXT("기존 빈 허용 목록 유효"), Unit->ValidateDefinition(Error));
	for (TArray<FName>* Ids : {&Unit->AllowedWeaponClassIds, &Unit->AllowedArmorClassIds})
	{
		*Ids = {TEXT("ClassA"), TEXT("ClassB")};
		TestTrue(TEXT("서로 다른 클래스 허용"), Unit->ValidateDefinition(Error));
		Ids->Add(TEXT("ClassA"));
		TestFalse(TEXT("중복 클래스 거절"), Unit->ValidateDefinition(Error));
		Ids->Last() = NAME_None;
		TestFalse(TEXT("None 클래스 거절"), Unit->ValidateDefinition(Error));
		Ids->Pop();
	}
	USkillDefinition* Skill = NewObject<USkillDefinition>();
	TestTrue(TEXT("조건 없음, 입력 None"), Skill->IsWeaponClassAllowed(NAME_None));
	TestTrue(TEXT("조건 없음, 무기 입력"), Skill->IsWeaponClassAllowed(TEXT("Staff")));
	Skill->RequiredWeaponClassId = TEXT("Staff");
	TestTrue(TEXT("필요 클래스 일치"), Skill->IsWeaponClassAllowed(TEXT("Staff")));
	TestFalse(TEXT("필요 클래스 불일치"), Skill->IsWeaponClassAllowed(TEXT("Sword")));
	TestFalse(TEXT("필요 클래스 있으나 입력 None"), Skill->IsWeaponClassAllowed(NAME_None));
	return true;
}
#endif
