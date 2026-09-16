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
	FString ProfileError;
	if (!WeaponData.OperationProfile.Validate(ProfileError))
	{
		return Fail(*ProfileError);
	}
	return true;
}

bool FWeaponOperationProfile::Validate(FString& OutError) const
{
	OutError.Reset();
	if (!HasValidPartIds(PrimaryPartIds)
		|| MinimumRequiredPartCount < 1
		|| NormalRequiredPartCount < MinimumRequiredPartCount
		|| NormalRequiredPartCount > PrimaryPartIds.Num()
		|| !IsValidEquipmentMagnitude(MinimumDamageMultiplier)
		|| !FMath::IsFinite(MinimumAccuracyModifier))
	{
		OutError = TEXT("주 운용 부위는 None/중복 없이 최소 개수 >= 1, 최소 <= 정상 <= 부위 수여야 하며 보정값이 유효해야 합니다.");
		return false;
	}
	if (bAlternativeAllowed
		&& (!HasValidPartIds(AlternativePartIds)
			|| AlternativePartIds.Num() < MinimumRequiredPartCount
			|| !IsValidEquipmentMagnitude(AlternativeDamageMultiplier)
			|| !FMath::IsFinite(AlternativeAccuracyModifier)))
	{
		OutError = TEXT("대체 운용 부위는 None/중복 없이 최소 개수 이상이어야 하며 보정값이 유효해야 합니다.");
		return false;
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
#include "PartyEquipmentState.h"
#include "Misc/AutomationTest.h"
#include "UObject/GarbageCollection.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartyEquipmentStateTest, "ProjectTAL.P16.PartyEquipmentState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPartyEquipmentStateTest::RunTest(const FString& Parameters)
{
	UPartyEquipmentState* State = NewObject<UPartyEquipmentState>();
	State->AddToRoot();
	UUnitDefinition* StaffUnit = NewObject<UUnitDefinition>();
	StaffUnit->AllowedWeaponClassIds = {TEXT("Staff")};
	StaffUnit->AllowedArmorClassIds = {TEXT("LightArmor")};
	UUnitDefinition* SwordUnit = NewObject<UUnitDefinition>();
	SwordUnit->AllowedWeaponClassIds = {TEXT("Sword")};
	SwordUnit->AllowedArmorClassIds = {TEXT("LightArmor")};

	const auto MakeEquipment = [](const EEquipmentType Type, const EEquipmentSlot Slot, const FName ClassId)
	{
		UEquipmentDefinition* Definition = NewObject<UEquipmentDefinition>();
		Definition->EquipmentId = FName(*FString::Printf(TEXT("Test_%d_%d"), static_cast<int32>(Type), static_cast<int32>(Slot)));
		Definition->DisplayName = FText::FromString(TEXT("P16 검증 장비"));
		Definition->EquipmentType = Type;
		Definition->EquipSlot = Slot;
		if (Type == EEquipmentType::Weapon)
		{
			Definition->WeaponData.WeaponClassId = ClassId;
			Definition->WeaponData.OperationProfile.PrimaryPartIds = {TEXT("RightArm")};
		}
		else
		{
			Definition->ArmorData.ArmorClassId = ClassId;
		}
		return Definition;
	};
	const auto AddInstance = [this, State](UEquipmentDefinition* Definition, FEquipmentInstance& OutInstance)
	{
		FString Error;
		return TestTrue(TEXT("유효 장비 인스턴스 생성"),
			FEquipmentInstance::CreateEquipmentInstance(Definition, OutInstance, Error))
			&& TestTrue(TEXT("파티 인벤토리에 장비 추가"), State->AddEquipment(OutInstance));
	};

	UEquipmentDefinition* StaffDefinition = MakeEquipment(EEquipmentType::Weapon, EEquipmentSlot::MainHand, TEXT("Staff"));
	UEquipmentDefinition* SwordDefinition = MakeEquipment(EEquipmentType::Weapon, EEquipmentSlot::MainHand, TEXT("Sword"));
	FEquipmentInstance FirstStaff, SecondStaff, Sword;
	TestTrue(TEXT("공개 API가 P15 생성 후 장비 추가"), State->CreateAndAddEquipment(StaffDefinition, FirstStaff));
	AddInstance(StaffDefinition, SecondStaff);
	AddInstance(SwordDefinition, Sword);
	TestTrue(TEXT("동일 정의 복수 GUID"), FirstStaff.EquipmentInstanceId != SecondStaff.EquipmentInstanceId
		&& FirstStaff.Definition == SecondStaff.Definition);

	TArray<FEquipmentInstance> ArmorInstances;
	for (int32 SlotIndex = static_cast<int32>(EEquipmentSlot::Head);
		SlotIndex <= static_cast<int32>(EEquipmentSlot::RightLeg); ++SlotIndex)
	{
		FEquipmentInstance& Armor = ArmorInstances.AddDefaulted_GetRef();
		AddInstance(MakeEquipment(EEquipmentType::Armor, static_cast<EEquipmentSlot>(SlotIndex), TEXT("LightArmor")), Armor);
	}
	const int32 OwnedCount = State->GetInventory().Equipment.Num();
	FEquipmentInstance InvalidInstance;
	TestFalse(TEXT("공개 API가 무효 정의 거절"), State->CreateAndAddEquipment(nullptr, InvalidInstance));
	InvalidInstance.Definition = StaffDefinition;
	TestFalse(TEXT("무효 GUID 장비 추가 거절"), State->AddEquipment(InvalidInstance));
	TestFalse(TEXT("중복 GUID 장비 추가 거절"), State->AddEquipment(FirstStaff));
	UEquipmentDefinition* InvalidDefinition = MakeEquipment(EEquipmentType::Armor, EEquipmentSlot::MainHand, TEXT("LightArmor"));
	InvalidInstance.EquipmentInstanceId = FGuid::NewGuid();
	InvalidInstance.Definition = InvalidDefinition;
	TestFalse(TEXT("잘못된 클래스/슬롯 정의 장비 추가 거절"), State->AddEquipment(InvalidInstance));
	TestEqual(TEXT("장비 추가 실패 상태 보존"), State->GetInventory().Equipment.Num(), OwnedCount);

	const FGuid FirstCharacter = FGuid::NewGuid();
	const FGuid SecondCharacter = FGuid::NewGuid();
	TestTrue(TEXT("첫 캐릭터 등록"), State->RegisterCharacter(FirstCharacter, StaffUnit));
	TestTrue(TEXT("둘째 캐릭터 등록"), State->RegisterCharacter(SecondCharacter, SwordUnit));
	TestFalse(TEXT("중복 캐릭터 등록 거절"), State->RegisterCharacter(FirstCharacter, SwordUnit));
	TestFalse(TEXT("무효 캐릭터 GUID 등록 거절"), State->RegisterCharacter(FGuid(), StaffUnit));
	TestFalse(TEXT("무효 유닛 정의 등록 거절"), State->RegisterCharacter(FGuid::NewGuid(), nullptr));
	FCharacterEquipmentState RegisteredState;
	TestTrue(TEXT("등록 정의 고정"), State->GetCharacterState(FirstCharacter, RegisteredState)
		&& RegisteredState.UnitDefinition == StaffUnit);

	TestTrue(TEXT("주무기 장착"), State->TryEquip(FirstCharacter, EEquipmentSlot::MainHand,
		FirstStaff.EquipmentInstanceId).bSuccess);
	for (int32 Index = 0; Index < ArmorInstances.Num(); ++Index)
	{
		TestTrue(TEXT("방어구 슬롯 장착"), State->TryEquip(FirstCharacter,
			static_cast<EEquipmentSlot>(Index + 1), ArmorInstances[Index].EquipmentInstanceId).bSuccess);
	}
	FCharacterEquipmentState BeforeFailures;
	State->GetCharacterState(FirstCharacter, BeforeFailures);
	TestEqual(TEXT("7개 슬롯 보관"), BeforeFailures.EquippedInstanceIds.Num(), 7);
	TestEqual(TEXT("미등록 캐릭터"), State->TryEquip(FGuid::NewGuid(), EEquipmentSlot::MainHand,
		SecondStaff.EquipmentInstanceId).Failure, EEquipmentEquipFailure::UnknownCharacter);
	TestEqual(TEXT("무효 캐릭터 GUID"), State->TryEquip(FGuid(), EEquipmentSlot::MainHand,
		SecondStaff.EquipmentInstanceId).Failure, EEquipmentEquipFailure::InvalidCharacterId);
	TestEqual(TEXT("무효 장비 GUID"), State->TryEquip(FirstCharacter, EEquipmentSlot::MainHand,
		FGuid()).Failure, EEquipmentEquipFailure::InvalidEquipmentInstanceId);
	TestEqual(TEXT("미소유 장비"), State->TryEquip(FirstCharacter, EEquipmentSlot::MainHand,
		FGuid::NewGuid()).Failure, EEquipmentEquipFailure::EquipmentNotOwned);
	TestEqual(TEXT("무효 슬롯"), State->TryEquip(FirstCharacter, static_cast<EEquipmentSlot>(255),
		SecondStaff.EquipmentInstanceId).Failure, EEquipmentEquipFailure::InvalidSlot);
	TestEqual(TEXT("슬롯 불일치"), State->TryEquip(FirstCharacter, EEquipmentSlot::Head,
		SecondStaff.EquipmentInstanceId).Failure, EEquipmentEquipFailure::SlotMismatch);
	TestEqual(TEXT("같은 캐릭터 중복 요청"), State->TryEquip(FirstCharacter, EEquipmentSlot::MainHand,
		FirstStaff.EquipmentInstanceId).Failure, EEquipmentEquipFailure::AlreadyEquipped);
	TestEqual(TEXT("다른 캐릭터 선점 요청"), State->TryEquip(SecondCharacter, EEquipmentSlot::MainHand,
		FirstStaff.EquipmentInstanceId).Failure, EEquipmentEquipFailure::EquippedByOtherCharacter);
	TestEqual(TEXT("허용하지 않은 클래스"), State->TryEquip(FirstCharacter, EEquipmentSlot::MainHand,
		Sword.EquipmentInstanceId).Failure, EEquipmentEquipFailure::ClassNotAllowed);
	FCharacterEquipmentState AfterFailures;
	State->GetCharacterState(FirstCharacter, AfterFailures);
	TestTrue(TEXT("장착 실패 상태 보존"), BeforeFailures.EquippedInstanceIds.OrderIndependentCompareEqual(
		AfterFailures.EquippedInstanceIds));

	TestTrue(TEXT("슬롯 교체"), State->TryEquip(FirstCharacter, EEquipmentSlot::MainHand,
		SecondStaff.EquipmentInstanceId).bSuccess);
	State->GetCharacterState(FirstCharacter, AfterFailures);
	TestEqual(TEXT("교체한 GUID"), AfterFailures.EquippedInstanceIds[EEquipmentSlot::MainHand],
		SecondStaff.EquipmentInstanceId);
	TestTrue(TEXT("슬롯 해제"), State->TryUnequip(FirstCharacter, EEquipmentSlot::MainHand).bSuccess);
	TestEqual(TEXT("빈 슬롯 해제"), State->TryUnequip(FirstCharacter, EEquipmentSlot::MainHand).Failure,
		EEquipmentEquipFailure::EmptySlot);
	TestEqual(TEXT("미등록 캐릭터 해제"), State->TryUnequip(FGuid::NewGuid(), EEquipmentSlot::MainHand).Failure,
		EEquipmentEquipFailure::UnknownCharacter);
	TestEqual(TEXT("교체/해제 후 소유 수 보존"), State->GetInventory().Equipment.Num(), OwnedCount);
	TestTrue(TEXT("둘째 캐릭터 허용 무기 장착"), State->TryEquip(SecondCharacter,
		EEquipmentSlot::MainHand, Sword.EquipmentInstanceId).bSuccess);

	FCharacterEquipmentState Copy;
	State->GetCharacterState(FirstCharacter, Copy);
	Copy.EquippedInstanceIds.Reset();
	State->GetCharacterState(FirstCharacter, AfterFailures);
	TestEqual(TEXT("조회 복사본 독립"), AfterFailures.EquippedInstanceIds.Num(), 6);
	FCharacterEquipmentState SecondState;
	TestTrue(TEXT("두 캐릭터 독립 상태"), State->GetCharacterState(SecondCharacter, SecondState)
		&& SecondState.EquippedInstanceIds.Num() == 1 && AfterFailures.EquippedInstanceIds.Num() == 6);
	for (int32 SlotIndex = static_cast<int32>(EEquipmentSlot::Head);
		SlotIndex <= static_cast<int32>(EEquipmentSlot::RightLeg); ++SlotIndex)
	{
		TestTrue(TEXT("방어구 슬롯 해제"), State->TryUnequip(FirstCharacter,
			static_cast<EEquipmentSlot>(SlotIndex)).bSuccess);
	}
	State->GetCharacterState(FirstCharacter, AfterFailures);
	TestTrue(TEXT("첫 캐릭터 7개 슬롯 해제 완료"), AfterFailures.EquippedInstanceIds.IsEmpty());
	TestEqual(TEXT("전체 해제 뒤 소유 수 보존"), State->GetInventory().Equipment.Num(), OwnedCount);

	const TWeakObjectPtr<UUnitDefinition> WeakUnit = StaffUnit;
	const TWeakObjectPtr<UEquipmentDefinition> WeakEquipment = StaffDefinition;
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestTrue(TEXT("상태의 UPROPERTY가 유닛 정의 GC 참조 유지"), WeakUnit.IsValid());
	TestTrue(TEXT("인벤토리의 UPROPERTY가 장비 정의 GC 참조 유지"), WeakEquipment.IsValid());
	State->RemoveFromRoot();
	return true;
}
#endif
