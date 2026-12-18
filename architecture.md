# Project TAL 코드 구조 안내

이 문서는 **지금 코드의 구조**만 설명한다. 에이전트가 작업 전에 읽는 안내서다.

- 업무별 구현 경위, 검증 기록, 날짜별 변경 이력은 쓰지 않는다. 그런 기록은 노션 업무 페이지에 있다.
- 구조가 바뀌면 해당 절만 고친다. 새 절을 계속 덧붙이지 않는다.
- 기획 수치(피해 공식, 확률 등)의 기준은 노션 기획서다. 이 문서의 수치는 코드 이해를 돕는 참고값이다.

## 1. 폴더 구조

`Source/Project_TAL/`

| 폴더 | 역할 |
| --- | --- |
| `Battle/Runtime` | 전투 상태의 단독 소유자 `UBattleRuntime`, 유닛 정의 `UUnitDefinition`, 전투·세션 값 타입 |
| `Battle/Parts` | 부위 값 타입, 부위 상태 계산 `FPartStateResolver` |
| `Battle/Turns` | 라운드·행동 순서 값 타입 |
| `Battle/Actions` | 행동 요청·결과·실패 이유, 방어 정의 |
| `Battle/Skills` | 스킬 정의 `USkillDefinition`, 스킬 실행 요청·결과 타입 |
| `Battle/Damage` | 직접·2차 피해 계산기 `FBattleDamageCalculator` (상태 없음) |
| `Battle/AI` | 적 행동 정의 `FAIActionDefinition` |
| `Battle/Equipment` | 전투 진입 장비 Snapshot 생성, 무기 운용 계산 |
| `Battle/Placement` | 슬롯 ID, 레벨 앵커 `ABattleSlotAnchor`, 슬롯·유닛 배치 DataAsset |
| `Battle/Encounter` | 전투 구성 `UBattleEncounterDefinition`, 에디터 배치 미리보기 |
| `Battle/View` | 화면 표현 관리 `UBattlePresentation`, 2.5D 유닛 `ABattleUnitViewActor`, 외형 정의 |
| `Battle/Camera` | 전투 카메라 `ABattleCameraActor`, 카메라 프리셋 |
| `Battle/Targeting` | 대상 선택 `UBattleTargetingController` |
| `Battle/UI` | 전투 HUD `UBattleHUDWidget`, 표시 값 변환 `UBattleHUDLibrary` |
| `Equipment` | 장비 정의 `UEquipmentDefinition`, 파티 인벤토리·장착 상태 `UPartyEquipmentState` |
| `Gaji` | 목중 가지 노드 표와 습득 상태 `UGajiSubsystem`(GameInstance 서브시스템, 저장 없음) |
| `Variant_*`, `Project_TAL*` | 언리얼 템플릿 코드. TAL 전투와 무관 |

## 2. 가장 중요한 원칙

1. **전투 상태의 주인은 `UBattleRuntime` 하나다.** 참가자, 부위, 라운드, 행동력, 상태이상, 승패를 모두 소유한다. 외부는 `UBattleRuntime`의 함수로만 변경을 요청한다.
2. **화면은 상태를 바꾸지 않는다.** View·HUD·카메라·Targeting은 Runtime을 읽기만 하고, Runtime의 Delegate 알림을 받아 표현한다.
3. **유닛은 `UnitInstanceId`(GUID)로 구분한다.** 같은 정의(예: 장산범 2마리)도 Runtime·View가 각각 따로 있다. 배열 순서를 ID처럼 쓰지 않는다.
4. **정의(DataAsset)와 실행 상태를 분리한다.** 정의는 읽기 전용이고, 실행 상태는 전투마다 새로 만든다.
5. **잘못된 데이터는 자동으로 고치지 않고 거절한다.** 정의 검증과 에디터 Data Validation은 같은 `ValidateDefinition()`을 쓴다.
6. **계산기는 상태를 갖지 않는다.** 피해 계산, 부위 상태, 무기 운용, Snapshot 생성은 값을 받아 값을 돌려준다.

## 3. 전투 흐름

### 전투 시작과 끝

```
FBattleParticipantInput[] (아군은 PartyEquipmentState + CharacterId 포함)
→ UBattleRuntime::StartBattle()
   - 정의 검증, 아군 장비 Snapshot 생성, 슬롯 배정, 1라운드 준비
   - 하나라도 실패하면 전체 초기화 취소
→ 차례 진행 (아래)
→ EvaluateBattleResult() → Victory / Defeat / Invalid
→ FinishBattle() → 다음 스테이지로 넘길 유닛 상태(FStageUnitState)만 내보냄
```

- 스테이지 사이에 남는 것: 부위 HP·상태·누적치, 보유 행동력.
- 남지 않는 것: 방어, 차례, 상태이상(골절·출혈), 보호, 모방 기록, 가지 스택·집중 대상·직전 표적·발동 횟수.

### 차례 진행

```
제어 코드: BeginCurrentActivation()   (출혈 피해 → 승패 확인)
→ 아군: 스킬·기본 행동 요청 / 적: RunEnemyActivation()
→ 행동 정산 (AP, 승패)
→ 필요하면 Runtime이 차례 완료
→ 제어 코드가 다시 BeginCurrentActivation() (순서를 다 쓰면 새 라운드)
```

- 행동 순서: `기본 속도 + 1~8 난수` 내림차순 → 기본 속도 → 아군 우선 → 슬롯 번호. 기본 속도 = 정의 `Speed` + 가지 `SwitchSpeedBonus`.
- 다음 차례를 Runtime이 자동으로 시작하지 않는다. 항상 제어 코드가 요청한다.
- 사망한 유닛은 즉시 행동 순서에서 빠지지만 배열에는 남는다.

### 스킬 실행 파이프라인

`CanExecuteSkill()`과 `ExecuteSkill()`은 같은 검증을 쓴다. 기본 공격도 같은 진입점이다.

```
검증 (행동 가능, 사용 부위, 대상 부위, 무기 클래스)
→ 몸 상태 보정 계산 (사용 부위의 최악 상태 + 골절)
→ BuildSkillExecutionPlan(): 가지 행동 계획 고정(PlanGajiAction) 후 임시 Runtime 복사본으로 전체 결과를 미리 계산
→ 실제 적용 (타격 번호 순서: A1 → B1 → A2 → B2)
   각 타격: 명중 판정 → 직접 피해 → 부위 상태 전이·절단 → 상태이상
            → 연결(Connected) 피해 → 무력화·손상 분산 피해
→ 가지 행동 종료 규칙(FinishGajiAction) → 집중 대상 소멸 정리
→ AP 정산 1회 → 승패 확인
→ FSkillExecutionResult 반환
```

- 대상 모드: Single, Connected, Horizontal(같은 Layer), All.
- 미리 계산에서 오류가 나면 원본 상태를 바꾸기 전에 거절한다.
- 결과는 `DirectResults`(타격별)와 `SecondaryResults`(2차 피해) 배열로 제공한다.

## 4. 시스템별 요약

| 시스템 | 주요 타입·파일 | 핵심 |
| --- | --- | --- |
| 부위 | `FPartDefinition`, `FPartRuntime`, `FPartStateResolver` | 정수 HP, 상태(정상→무력화→손상→절단, 되돌아가지 않음), 타격·참격 누적치. 절단은 종속 부위 목록만 처리(재귀 없음). WASD 선택 계층 `UUnitDefinition::PartSelectionLayers`(행 = 계층, 행 안은 좌→우)는 가로 공격용 `HorizontalLayer`와 별개 |
| 명중 | `BattleRuntime.cpp` 내부 | 회피값 = 회피 + 대상 기본 속도(정의 `Speed` + 가지 `SwitchSpeedBonus`)×0.5 + 부위 보정. 적중률 = 명중 합(+`ConditionalAccuracyBonus` + 가지 열매) − 회피값 → 5~95% → 소수 둘째 자리 이하 버림(소수 첫째 자리까지 남김). 필중 100%. 직접 타격마다 `RandRange(1,1000)` 1회, Roll ≤ 적중률×10이면 적중. `ConditionalAccuracyBonus`는 요청이 넘기는 모든 타격 보정, 가지 열매는 Runtime이 주 부위 직접 타격에만 내부 계산 |
| 피해 | `FBattleDamageCalculator` | 직접 피해는 방어·타입 배율·Guard 적용 후 최소 1. 2차 피해(연결·분산)는 방어·최소값·누적·상태이상 미적용 |
| 상태이상 | `FFractureRuntime`, `FBleedRuntime` | 타격→골절, 참격+`bCanBleed`→출혈. 차례 종료마다 횟수 감소 |
| 행동력 | `UUnitDefinition`, `FBattleUnitRuntime` | 기본 공격 AP+2, 차례당 1회. 방어·대기·직접 종료 |
| 적 AI | `FAIActionDefinition`, `RunEnemyActivation()` | Weight로 행동 선택 → 모방이면 기록 중 균등 선택 → 대상·부위 선택. 후보 없으면 대기. 별도 AI 객체 없음 |
| 모방 | `UBattleRuntime::RecordedPlayerAttacks` | 아군 공격 성공 시 실제 실행값을 기록. 모방은 피해×0.8 |
| 장비 | `UEquipmentDefinition`, `UPartyEquipmentState` | 장비 정의와 파티 소유·장착 상태. 전투와 별개 객체 |
| 가지 | `UGajiSubsystem`, `FGajiNodeDefinition` | 노드 7개(뿌리 + 집중·전환 잎·열매·꽃) C++ 상수 표. 습득 목록 `LearnedNodeIds`만 가진다. `TryLearn`·`ResetAll`로만 바뀌고 거절 사유 `EGajiFailure`를 돌려준다(검증 순서 UnknownNode → NotLearnable → InBattle → AlreadyLearned → PathLocked → PrerequisiteMissing). 다른 경로 노드를 가지면 잠긴다. 전투 중 여부는 등록된 Runtime의 `Phase == InProgress`. `GetCombatEffects()`(BlueprintPure)가 습득 목록을 전투 입력 `FGajiCombatEffects`로 바꾼다(대입만, `RoundToInt`, 꽃 배율 ×100). 적용은 Runtime이 한다 |
| 가지 전투 판정 | `FGajiCombatEffects`, `FGajiCombatState`, `BattleRuntime.cpp` 내부 | 효과는 `FBattleParticipantInput.GajiEffects`(정수, 0 = 꺼짐, 배율은 백분율)로 받아 유닛에 복사한다. 원본 `UUnitDefinition`은 바꾸지 않는다. 잎: `FocusDefenseBonus`는 맨손이 아닌 직접 피해의 유효 방어(모든 부위)에, `SwitchSpeedBonus`는 행동 순서·회피의 기본 속도에 더한다. 음수·배율 1~99·꽃+발동 횟수 0·집중(방어·열매·꽃)과 전환(속도·열매·꽃) 동시 켜짐이면 `StartBattle` 거절. 주 부위 = 요청의 `TargetPartId`. 행동 시작에 `PlanGajiAction`이 발동·전환 여부와 명중 보정·누적/분산 배율을 고정하고, 행동 종료에 `FinishGajiAction`이 스택·열매 조건·직전 표적·발동 횟수를 갱신한다. 꽃 누적 배율은 타격(Blunt) 행동에만, 분산 배율은 나눈 몫마다 적용 → 버림 → 받는 HP 상한. 결과 표시: 행동당 `FSkillExecutionResult.GajiBloom`, 타격마다 `bGajiBloomApplied`. 보정 명중(`bGajiBloomApplied`)마다 `ApplyDirectDamage` 직전에 `OnGajiBloomHit`(대상, 부위, 꽃 종류)를 보낸다(미리 계산에는 없음). 집중 대상 사망·집중 부위 절단 시 `ClearLostGajiFocus`가 집중 상태만 비운다 |
| 장비 Snapshot | `FEquipmentSnapshotBuilder`, `FEquipmentSnapshot` | 전투 진입 시 한 번 복사. 전투 중 인벤토리 재조회 없음 |
| 무기 운용 | `FWeaponOperationResolver` | 팔 상태로 Normal → Minimum → Alternative 판정. 양팔 절단은 Unavailable |
| 배치 | `FBattleSlotId`, `ABattleSlotAnchor`, Slot/UnitLayout | Runtime은 논리 슬롯만 가진다. 월드 위치는 레벨 Anchor와 Layout DataAsset이 가진다(월드 위치 = UnitLayout 상대 Transform × SlotPosition). 뒤에서 보는 시점의 마주 보는 가로 두 줄(앞줄 아군, 뒷줄 적). 유닛은 전투 중 움직이지 않는다. 좌표 수치는 Layout 자산이 기준 |
| Encounter | `UBattleEncounterDefinition`, `ABattleEncounterPreviewActor` | 스테이지 맵 + 슬롯·유닛 배치 + 전체 구도(`OverallCamera`)·적 슬롯 번호별 포커스 구도(`FocusCameras`) + 적 외형 묶음 + 적 선택 방향 연결(`EnemyLinks`: 적 슬롯별 상하좌우 이웃 슬롯, -1 = 없음). 카메라 구도는 작업자가 수동으로 정한다. `ValidateDefinition`은 포커스 구도 수 = 적 외형 수와 `EnemyLinks`(비었거나 적 수와 같은 길이, 범위 안, 자기 연결 없음)를 검사한다. 미리보기 액터(에디터 전용)는 구도(Preview Shot)·배치·Part Config(부위별 RenderLayer·선택 계층/순번·Focus 기준점)를 뷰포트에서 고쳐 원본 자산에 역기록한다(Undo 1회) |
| View | `UBattlePresentation`, `ABattleUnitViewActor`, `UUnitVisualDefinition` | GUID별 View 등록. Paper2D Flipbook 파츠. 상태 그림·색, 절단 시 숨김. 재생 우선순위: 사망 > 피격 > 공격. RenderLayer 차이만큼 파츠를 카메라 쪽으로 옮겨 겹침 순서를 정한다(역기록 시 제외). 아군은 뒷모습(`Back*Flipbook`, 비면 정면 그림) 사용. 현재 차례 아군 지정(`SetTurnMarker`, 화면 표시는 HUD 화살표). 머리 위 기준점은 `GetSpriteTopLocation`. 부위 강조: `HighlightTargetRange`가 주 부위(`SelectedPartMaterial`, 범위 안이면 `MainRangePartMaterial`)와 전체 공격 범위(`RangePartMaterial`)에 재질을 넣고, 깜빡임은 재질이 Time으로 한다. 행동 직전 `ReleaseFocus()`로 전체 구도로 돌아가고, 한 행동의 재생(공격·피격·사망)을 대기 목록으로 관리해 모두 끝나야 HUD 입력을 연다(`FocusRevision`으로 늦은 알림 무시). 꽃 연출: `OnGajiBloomHit`마다 부위 범위 가운데에 `FocusBloomCue`(누적·분산)·`SwitchBloomCue`(이펙트 색·크기, 임시값. 효과음 칸은 비워 둠 — 사운드는 별도 업무)를 재생하고, 같은 행동의 n번째는 n × `GajiBloomCueInterval` 뒤에 재생한다(입력 대기 목록에는 넣지 않음, 전투가 끝나도 예약분은 재생). 피격 표시 알림: 적 행동 시작(`HandleActionPrepared`)에 대상 아군으로 `HUD->BeginHitView`, 아군이 맞으면(`HandleUnitHit`) `HUD->AddHitAlly`. `SortUnitsLeftToRight`는 View 위치를 구도 1(`OverallCamera`) 오른쪽 방향에 투영해 화면 왼쪽→오른쪽으로 안정 정렬한다(구도 값 없으면 그대로, View 없는 유닛은 뒤) |
| 카메라 | `ABattleCameraActor`, `FBattleCameraState` | Encounter에 저장된 구도만 적용한다(자동 구도 계산 없음). `UBattlePresentation::AttachCamera(Camera, Encounter)`가 전체 구도를 즉시 적용하고, `FocusEnemy`는 적 슬롯 번호의 포커스 구도로, `ReleaseFocus`는 전체 구도로 보간한다(위치·회전·FOV). 직교 카메라와 미리보기 액터만 `InitializeFraming`을 쓴다. `UBattleCameraPreset` 클래스는 `FBattleCameraState` 선언 때문에 남아 있고 전투에는 쓰지 않는다. 피격 카메라는 없다: 아군이 맞아도·차례가 바뀌어도 구도 1을 유지한다(GDD-014 03·04, 2026-12-14 결정) |
| 대상 선택 | `UBattleTargetingController` | 선택 GUID·부위와 유닛별 마지막 선택 기억. `MovePart`(순수 함수 `ResolvePartMove`)로 W/S 계층·A/D 배열 이동(경계 유지·절단 건너뛰기). 적 선택 방향 이동은 순수 함수 `ResolveEnemyLink`(사망 적 건너뛰기, 고리 방지)와 `FindFirstSelectableSlot`, GUID 변환은 Presentation(`ResolveEnemyByDirection`·`FindFirstLivingEnemy`). 언제 입력을 받는지는 HUD 단계가 정한다. 공격 범위 규칙은 `UBattleRuntime::CollectTargetPartIds` 하나를 스킬 실행과 HUD 범위 표시가 같이 쓴다 |
| HUD | `UBattleHUDWidget`, `UBattleHUDLibrary`, `BattleHUDTypes.h` | Runtime 값을 표시용 복사본으로 변환한다. 하단 막대 3칸(왼쪽 6부위 도식·현재 아군 상태 / 가운데 안내·사유 문구·행동 버튼 또는 스킬 목록 / 오른쪽 선택 대상). 버튼 내용은 `BuildMenuButtons`가 데이터로 만든다. 대상 지정 단계: 행동 메뉴 → 적 선택(생존 적 2명 이상, 전체 구도 고정, 후보 적을 W/A/S/D·A◀/D▶ 버튼·클릭으로 이동하고 재클릭·F로 확정하면 `FocusEnemy`) → 부위 선택 → 확정(선택 부위 재클릭·F), 우클릭·Esc는 한 단계 뒤로. 후보 적과 현재 차례 아군 머리 위에 같은 아래 화살표(`DrawMarkerArrow`)를 그린다. 카메라 이동 중(`IsCameraMoving`)에는 방향·F 입력을 무시한다. 행동 재생 중에는 입력을 받지 않는다(`bTurnReady`). 실행 가능 여부는 Runtime이 판정하고 HUD는 결과·사유만 표시한다. 6부위 도식 `SBattleBodyDiagram`(Slate)은 `NativeTick`마다 Runtime을 읽어(`BuildHUDUnit`) 갱신하므로 피해·차례 변경이 BP의 `SetHUDFrame`을 기다리지 않는다. 표시 아군은 현재 차례 아군 → 직전 표시 아군 → 첫 아군. 칸은 `UUnitDefinition::EquipmentSlotPartIds`로 부위에 연결하고, 호버한 부위의 이름·HP·바를 하단 막대 위 왼쪽에 보인다. 공격·스킬 툴팁 끝에 행동 유닛 `GajiEffects`로 고른 꽃 고정 문구(`FBattleHUDAction.BloomText`, 가지 노드 표 문구)를 붙이므로 `Battle/UI`가 `Gaji`를 포함한다. 부위 선택 중 전체 공격(`FBattleHUDAction.TargetMode`)이면 범위 부위를 강조한다(`BuildRangePartIds`). 대상 지정 중에는 집중 꽃 스택을 부위 위 숫자 배지로 그리고(`BuildPartEffects`·`UpdatePartEffectBadges`), 배지에 마우스를 올리면 현재 스택·남은 횟수·효과 툴팁을 띄운다. 피격 표시(TASK-82): 적 행동의 피격 아군(`HitAllyIds`)이 1명이면 큰 도식을 그 아군으로, 2명 이상이면 큰 도식 층 대신 작은 도식 행(`HitDiagramRow`, 구도 1 왼쪽→오른쪽)을 보이고, 피격 중에는 행동 버튼·HP·행동력을 숨기고 입력을 무시한다. 아군 차례 입력이 열리면(`bTurnReady` + 아군 행동 중) `NativeTick`이 기본 표시로 되돌린다. 부위 툴팁은 보이는 도식의 호버 부위를 읽고(`ReadHoveredPart`, 첫 줄 인물명), `NativeTick`마다 커서 좌표로 호버를 다시 정한다(`UpdateDiagramHover`). 세부 입력 규칙은 노션 업무와 `P56.TargetingFlow`·`P81.UnitNavigation`·`P85.HUDLayout`·`P82.HitView` 테스트가 기준 |

## 5. 콘텐츠 자산 위치

| 경로 | 내용 |
| --- | --- |
| `/Game/TAL/Maps/` | `Lvl_TAL_Stage1`(아군2 vs 적1), `Lvl_TAL_Stage2`(아군2 vs 적2), `L_For_Debug` |
| `/Game/DataAssets/UnitDefinition/` | `Ally/UDA_Mokjung`(목중), `Ally/UDA_BakMusa`(박무사), `Enemy/UDA_Jangsan`(장산범) |
| `/Game/DataAssets/SkillDefinition/Active/` | 기본 공격(봉·칼), 아군 스킬, 장산범 스킬(할퀴기·깨물기·모방) |
| `/Game/DataAssets/EquipmentDefinition/` | `Weapon/`(봉·칼), `Armor/`(신체 6부위 방어구) |
| `/Game/DataAssets/Encounter/`, `Layout/`, `Camera/` | Stage2 Encounter, 슬롯·유닛 배치, 카메라 프리셋 |
| `/Game/TAL/Debug/UnitView/` | 유닛 외형 정의, 임시 Sprite·Flipbook |
| `/Game/Debug/BP/BP_EquipmentStateDebug` | 현재 전투 조립·실행 블루프린트 (아래 6절) |

## 6. 현재 전투 실행 방식 (임시)

- 정식 스테이지 진입 시스템은 아직 없다. **`BP_EquipmentStateDebug`가 전투를 조립하고 실행한다.**
  - 장비 상태 생성 → 참가자 입력 → Runtime 생성 → Runtime `StartBattle` 직후 `UGajiSubsystem::SetActiveBattle(Runtime)` 등록(성공 여부와 관계없이) → View 생성 → 선택·카메라·HUD 연결 → 차례 진행
  - 가지 서브시스템은 등록된 Runtime의 실제 `Phase`만 본다.
  - 가지 효과 착용자는 목중 고정(탈 장착 관계 없음): `GetCombatEffects` 출력은 목중 참가자 입력의 `GajiEffects`에만 연결한다. 박무사·적 입력은 기본값(0). Runtime은 착용자를 모른다.
  - Stage1·Stage2 맵에 이 BP가 배치되어 있다. 두 인스턴스 모두 원근 FOV 50을 쓴다. 아군은 목중·박무사 2명 고정이다.
- 이 BP는 임시 조립 지점이다. 새 기능을 이 BP에 계속 붙일지는 업무의 `## 설계`에서 정한다.

## 7. 자동 테스트

- 테스트는 기능 cpp 파일 안에 있다. 이름은 `ProjectTAL.`로 시작한다.
- 이름의 `P10`, `P23` 같은 숫자는 옛 업무 번호다. 테스트 단계(P0/P1)와 관계없다.
- 테스트 목록·위치·실행 방법은 `.claude/templates/test-tiers.md` 한 곳에만 쓴다.

## 8. 작업할 때 주의

- 새 관리자 객체·Subsystem을 만들기 전에, 이 문서의 기존 소유자가 맡을 수 있는지 먼저 확인한다.
- 화면 쪽 코드에서 Runtime 상태를 바꾸는 경로를 만들지 않는다.
- `UnrealEd` 의존성은 에디터 빌드에만 있다. 게임 코드에서 에디터 전용 기능을 쓰지 않는다.
- 장산범 Sprite 부위 판정은 윤곽 충돌 + 알파 마스크 방식이다. 투명 구멍까지 픽셀 단위로 맞지는 않는다.
