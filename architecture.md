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
- 남지 않는 것: 방어, 차례, 상태이상(골절·출혈), 보호, 모방 기록.

### 차례 진행

```
제어 코드: BeginCurrentActivation()   (출혈 피해 → 승패 확인)
→ 아군: 스킬·기본 행동 요청 / 적: RunEnemyActivation()
→ 행동 정산 (AP, 승패)
→ 필요하면 Runtime이 차례 완료
→ 제어 코드가 다시 BeginCurrentActivation() (순서를 다 쓰면 새 라운드)
```

- 행동 순서: `Speed + 1~8 난수` 내림차순 → 기본 속도 → 아군 우선 → 슬롯 번호.
- 다음 차례를 Runtime이 자동으로 시작하지 않는다. 항상 제어 코드가 요청한다.
- 사망한 유닛은 즉시 행동 순서에서 빠지지만 배열에는 남는다.

### 스킬 실행 파이프라인

`CanExecuteSkill()`과 `ExecuteSkill()`은 같은 검증을 쓴다. 기본 공격도 같은 진입점이다.

```
검증 (행동 가능, 사용 부위, 대상 부위, 무기 클래스)
→ 몸 상태 보정 계산 (사용 부위의 최악 상태 + 골절)
→ BuildSkillExecutionPlan(): 임시 Runtime 복사본으로 전체 결과를 미리 계산
→ 실제 적용 (타격 번호 순서: A1 → B1 → A2 → B2)
   각 타격: 명중 판정 → 직접 피해 → 부위 상태 전이·절단 → 상태이상
            → 연결(Connected) 피해 → 무력화·손상 분산 피해
→ AP 정산 1회 → 승패 확인
→ FSkillExecutionResult 반환
```

- 대상 모드: Single, Connected, Horizontal(같은 Layer), All.
- 미리 계산에서 오류가 나면 원본 상태를 바꾸기 전에 거절한다.
- 결과는 `DirectResults`(타격별)와 `SecondaryResults`(2차 피해) 배열로 제공한다.

## 4. 시스템별 요약

| 시스템 | 주요 타입·파일 | 핵심 |
| --- | --- | --- |
| 부위 | `FPartDefinition`, `FPartRuntime`, `FPartStateResolver` | 정수 HP, 상태(정상→무력화→손상→절단, 내려가지 않음), 타격·참격 누적치. 절단은 종속 부위 목록만 처리, 재귀 없음. WASD 선택 계층은 `UUnitDefinition::PartSelectionLayers`(행 = 계층, 행 안은 좌→우, 비면 미사용)로 가로 공격용 `HorizontalLayer`와 별개 |
| 명중 | `BattleRuntime.cpp` 내부 | 회피값 = 회피 + 대상 기본 속도×0.5 + 부위 보정. 적중률 = 명중 합(+`ConditionalAccuracyBonus`) − 회피값 → 5~95% → 소수 둘째 자리 이하 버림(소수 첫째 자리까지 남김). 필중 100%. 직접 타격마다 `RandRange(1,1000)` 1회, Roll ≤ 적중률×10이면 적중 |
| 피해 | `FBattleDamageCalculator` | 직접 피해는 방어·타입 배율·Guard 적용 후 최소 1. 2차 피해(연결·분산)는 방어·최소값·누적·상태이상 미적용 |
| 상태이상 | `FFractureRuntime`, `FBleedRuntime` | 타격→골절, 참격+`bCanBleed`→출혈. 차례 종료마다 횟수 감소 |
| 행동력 | `UUnitDefinition`, `FBattleUnitRuntime` | 기본 공격 AP+2, 차례당 1회. 방어·대기·직접 종료 |
| 적 AI | `FAIActionDefinition`, `RunEnemyActivation()` | Weight로 행동 선택 → 모방이면 기록 중 균등 선택 → 대상·부위 선택. 후보 없으면 대기. 별도 AI 객체 없음 |
| 모방 | `UBattleRuntime::RecordedPlayerAttacks` | 아군 공격 성공 시 실제 실행값을 기록. 모방은 피해×0.8 |
| 장비 | `UEquipmentDefinition`, `UPartyEquipmentState` | 장비 정의와 파티 소유·장착 상태. 전투와 별개 객체 |
| 장비 Snapshot | `FEquipmentSnapshotBuilder`, `FEquipmentSnapshot` | 전투 진입 시 한 번 복사. 전투 중 인벤토리 재조회 없음 |
| 무기 운용 | `FWeaponOperationResolver` | 팔 상태로 Normal → Minimum → Alternative 판정. 양팔 절단은 Unavailable |
| 배치 | `FBattleSlotId`, `ABattleSlotAnchor`, Slot/UnitLayout | Runtime은 논리 슬롯만, 레벨·DataAsset이 월드 위치를 가짐. 뒤에서 보는 시점의 마주 보는 가로 두 줄: 앞줄 아군 y +190(간격 260, 축척 0.6, yaw 0), 뒷줄 적 y -190(간격 400, 축척 1.0, yaw 180), 줄 간격 380. Stage1 아군 x -20·-280, 적 x -150. Stage2 아군 x -20·-280, 적 x -350·50(월드 위치 = UnitLayout 상대 Transform × SlotPosition). 유닛은 전투 중 움직이지 않는다 |
| Encounter | `UBattleEncounterDefinition`, `ABattleEncounterPreviewActor` | 스테이지 맵 + 슬롯·유닛 배치 + **전체 구도(OverallCamera)·적 슬롯 번호별 포커스 구도(FocusCameras)** + 적 외형 묶음(수동 지정) + 적 선택 방향 연결 `EnemyLinks`(적 슬롯 번호별 `FBattleEnemyLinks{Up,Down,Left,Right}`, 값은 적 슬롯 번호, -1 = 연결 없음, 세부 정보 패널에서 숫자로 입력). `ValidateDefinition`은 FocusCameras.Num() == EnemyVisuals.Num()과 각 Camera State의 IsValid, EnemyLinks가 비었거나 EnemyVisuals와 길이가 같고 값이 -1 또는 자기 자신이 아닌 적 슬롯 범위 안인지를 검사한다. 미리보기 액터(에디터 전용)는 Preview Shot 드롭다운(Overall / Focus N)으로 구도를 바꿔 가며 뷰포트에서 PreviewActor를 옮기면 그 구도에 Transform을 역기록한다. 배치·Part Config(Part Config Mode에서 뷰포트 클릭·드롭다운으로 부위 선택 → RenderLayer·선택 계층/순번·기준점(Focus 위치 X/Z)을 원본 자산에 기록, Undo 1회, 기준점 위 `L계층 #순번` 라벨, HorizontalLayer로 초기 행 채우기)도 제공 |
| View | `UBattlePresentation`, `ABattleUnitViewActor`, `UUnitVisualDefinition` | GUID별 View 등록. Paper2D Flipbook 파츠. 상태 그림·색, 절단 시 숨김. 재생 우선순위: 사망 > 피격 > 공격. RenderLayer는 부모와의 Layer 차이 × 1cm만큼 스프라이트 법선의 카메라(+Y) 쪽으로 파츠를 옮겨 겹침을 정한다(미리보기 역기록 시 제외). 아군 뒷모습 지원: `FVisualPartDefinition`에 Back*Flipbook 6개(Normal/Disabled/Damaged/Action/Hit/Death)를 두고, `ABattleUnitViewActor::SetUseBackView(true)`일 때 Back* 값이 있는 상태·재생만 쓴다. 비면 정면 Flipbook을 그대로 쓴다. Presentation은 아군 Spawn 직후 `SetUseBackView(true)`를 호출. 현재 차례 아군은 `SetTurnMarker`로 차례 표시 대상(상태 값)이 되고, 화면 표시는 HUD가 그 유닛 머리 위에 그리는 아래 화살표다(메시 없음). 머리 위 기준점은 `GetSpriteTopLocation`(파츠 경계 위 끝, 가로 가운데). 행동 재생: 아군·적 모두 `HandleActionPrepared` 직전에 `ReleaseFocus()`로 전체 구도로 복귀한 뒤, 공격자 공격·같은 행동의 피격 재생·그 행동 중 시작된 사망 재생(피격 재생을 교체해도 끊기지 않게 `bAddingPlayback`으로 보호)을 대기 목록에 넣고, 모두 끝나면 HUD 입력을 연다(`FocusRevision`으로 늦은 알림 무시, 재생 끝난 뒤에는 전체 구도 유지). `BeginTurnView`는 머리 위 표식을 옮기고 대기 중인 재생이 없을 때만 포커스 해제·입력 열기 |
| 카메라 | `ABattleCameraActor`(+`FBattleCameraState`) | Encounter 자산에 작업자가 수동으로 저장한 '전체 구도' 1개와 적 슬롯 번호별 '포커스 구도' N개를 적용한다. `UBattlePresentation::AttachCamera(Camera, Encounter)`가 `Encounter.OverallCamera`를 `ApplyOverall(..., 0.0f)`로 즉시 적용하고 `Encounter.FocusCameras`를 캐시한다. `FocusEnemy(EnemyId)`는 그 적의 슬롯 번호로 `FocusCameras[Index]`를 꺼내 `ApplyFocus(..., FocusSeconds)`(0.25초). `ReleaseFocus()`는 `ApplyOverall(..., ReturnSeconds)`(0.25초). 위치·회전·FOV smoothstep 보간(Quat Slerp). 직교 카메라와 미리보기 액터는 기존 `InitializeFraming`을 미리보기 전용으로 유지한다(모든 범위를 합친 상자 + 하단 HUD 영역 `UBattleHUDWidget::GetBottomBarHeightFraction`). 자동 FillScreen·고정 피치·보호 한도 회전은 폐기. `UBattleCameraPreset` 클래스는 `FBattleCameraState` 선언을 위해 남겨 두지만 전투에는 쓰이지 않는다(Phase 2에서 자산 삭제 후 클래스도 정리 예정) |
| 대상 선택 | `UBattleTargetingController` | 선택 GUID·부위와 유닛별 마지막 선택 기억. `MovePart`(순수 함수 `ResolvePartMove`)로 W/S 계층·A/D 배열 이동, 경계 유지·절단 건너뛰기. 적 선택 방향 탐색은 순수 함수 `ResolveEnemyLink`(EnemyLinks를 따라 사망 적 건너뛰기, 적 수만큼만 따라가 고리 방지, 연결 없음은 INDEX_NONE)와 `FindFirstSelectableSlot`(가장 작은 선택 가능 슬롯). Presentation이 `ResolveEnemyByDirection`·`FindFirstLivingEnemy`로 GUID와 슬롯을 변환한다. 언제 선택을 받는지는 HUD 단계가 정한다 |
| HUD | `UBattleHUDWidget`, `UBattleHUDLibrary`, `BattleHUDTypes.h` | Runtime 값을 표시용 복사본으로 변환. 하단 막대(화면 높이 25%, 반투명 바탕) 좌·중·우 3칸(0.28/0.44/0.28): 왼쪽 현재 아군 이름·HP·행동력과 6부위 도식 빈자리, 가운데 안내 줄·사유 문구 줄·버튼(공격=첫 기본공격, 스킬, 방어, 대기, 차례 종료), 오른쪽 선택 대상 이름·HP(비선택 시 '—'). '스킬'은 가운데를 현재 아군 스킬 목록+'뒤로'로 바꾸고, 사용 불가 스킬은 회색, 툴팁은 설명(`USkillDefinition::Description`)+불가 사유. 스킬 대상 지정을 끝까지 취소하면 스킬 목록으로 돌아간다. 사유 문구는 차례 변경·대상 지정 시작 때 비운다. 버튼 내용은 `BuildMenuButtons`가 데이터로 만든다. 행동 순서는 표시하지 않고, 기존 디버그 요약은 `bShowDebugSummary`(기본 꺼짐)일 때만 왼쪽 위에 보인다. 하단 막대 위 클릭은 월드 선택으로 치지 않는다. 대상 지정 단계 행동 메뉴 → 적 선택(생존 적 2명 이상) → 부위 선택(1명이면 공격·스킬을 누르는 즉시 자동 지정·포커스). 적 선택 단계는 구도 1(전체 구도) 고정이고 HUD의 '후보 적'(`CandidateEnemyId`, 처음과 후보 사망 시 가장 작은 생존 슬롯 적)을 W/A/S/D·A◀·D▶ 버튼(`HandleDirection` → Encounter `EnemyLinks`)·다른 적 클릭으로 옮긴다(카메라·Runtime 불변). 후보 재클릭(맞힌 부위까지 선택) 또는 F(적별 기억 부위)로 확정하면 `FocusEnemy`로 구도 2 이동 후 부위 선택. 후보는 하단 '선택 대상' 칸(이름·전체 HP)과 `NativePaint`가 `MakeLines`로 그리는 머리 위 아래 화살표(`Presentation::GetUnitTopLocation` → View `GetSpriteTopLocation`)로 보이며 적 선택 단계에서만 그린다. 현재 차례 아군(`Presentation::GetTurnMarkerUnitId`)에도 같은 화살표를 단계와 무관하게 그린다. 두 화살표는 함수 하나(`DrawMarkerArrow`)와 HUD 공개 값 한 벌(`MarkerArrowHeight/Width/Thickness/Gap` = 48/32/5/14px, 흰색·검정 그림자)을 쓰고, 투영 실패·화면 밖이면 그리지 않는다. A◀·D▶는 하단 HUD 위 영역 좌우 끝 세로 가운데, 적 선택 단계이고 `bTurnReady`일 때만 보이고 포커스를 받지 않는다. 부위 클릭(선택한 적만 광선 검사)·WASD 부위 이동은 부위 선택 단계에서만, 확정은 선택된 부위 재클릭 또는 F(다른 부위 클릭은 선택만 변경, Space는 동작 없음; Runtime이 행동을 받아들이면 행동 메뉴로, 거절되면 부위 선택 유지). 키는 모두 `IE_Pressed`로만 바인딩(길게 눌러도 1회). 카메라 이동 중(`Presentation::IsCameraMoving`)에는 W/A/S/D·◀▶·F를 무시하고 클릭·취소는 막지 않는다. 우클릭·Esc 취소(복수 적 부위→적 선택·`ReleaseFocus`로 구도 1 복귀·그 적을 후보로 유지, 그 외→행동 메뉴+`ReleaseFocus`·후보 비움, Runtime 호출 없음). 행동 재생(공격·피격) 대기 중에는 행동 줄 숨김·입력 무시(`bTurnReady`). 공격·스킬 버튼은 행동 유닛 쪽 사유(AP 부족·기본공격 사용)일 때만 비활성(대상 쪽 사유는 대상 지정 중 확정 시 표시). 확정 실패는 모든 경로에서 사유 표시. 호버 강조 없음. 상단 중앙 부위명·부위 HP 텍스트, 피해 숫자(투영 좌표를 HUD 로컬로 바로 사용) 표시. 하단 HUD 위 중앙 어나운스 문구를 `UBattleHUDWidget::ShowAnnounce(FText, Seconds<0이면 AnnounceSeconds)`로 표시하고 수명 만료 시 접힌다(마지막 호출이 덮어쓰며 수명 리셋, 큐 없음; 디버그 콘솔 `TAL.BattleAnnounce "<문구>" [seconds]`) |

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
  - 장비 상태 생성 → 참가자 입력 → Runtime 생성 → View 생성 → 선택·카메라·HUD 연결 → 차례 진행
  - Stage1·Stage2 맵에 이 BP가 배치되어 있다. 두 인스턴스 모두 `UsePerspectiveBattleCamera`로 원근 FOV 50을 쓴다. `AttachCamera`는 Encounter 하나만 받고 Encounter의 OverallCamera를 즉시 적용한다. 아군은 목중·박무사 2명 고정이다.
- 이 BP는 임시 조립 지점이다. 새 기능을 이 BP에 계속 붙일지는 설계 보고에서 정한다.

## 7. 자동 테스트

- 테스트는 기능 cpp 파일 안에 있다. 이름은 `ProjectTAL.`로 시작한다.
- 이름의 `P10`, `P23` 같은 숫자는 옛 업무 번호다. 테스트 단계(P0/P1)와 관계없다.
- 단계별 목록과 실행 방법: `.claude/templates/test-tiers.md`

| 테스트 | 위치 |
| --- | --- |
| `ProjectTAL.P01.BattleRuntimeDataBoundary` | `Battle/Runtime/BattleRuntimeTypes.cpp` (복수 유닛 독립·Definition/Stage/Runtime 경계·Snapshot 중립값·종료 반환과 복원) |
| `ProjectTAL.P02.BattleSessionFlow` | `Battle/Runtime/BattleRuntime.cpp` (패배·승리·동시 전멸 Invalid·종료 멱등성·종료 후 행동 차단·유닛별 사망 조건) |
| `ProjectTAL.P03.BattleSlotPlacement` | `Battle/View/BattlePresentation.cpp` (1vs1~4vs4 진영별 SlotId 순번·중복 없음·없는 GUID 조회 실패·사망 후 SlotId 불변·Anchor 위치와 SlotId 분리) |
| `ProjectTAL.P05.RoundTurnOrder` | `Battle/Runtime/BattleRuntime.cpp` (고정 Seed 3라운드 재계산·재현성·Roll 1~8과 최종 속도·라운드당 생존 유닛 한 번씩·미행동/행동함/진행 중 유닛 사망 제거와 위치 보정·Seed 1~200 동률 규칙·라운드 조회 복사본 경계) |
| `ProjectTAL.P10.PartStateResolver` | `Battle/Parts/PartStateResolver.cpp` (부위·피해·상태이상·AI·Snapshot 회귀 포함) |
| `ProjectTAL.P15.EquipmentDefinition`, `ProjectTAL.P16.PartyEquipmentState` | `Equipment/EquipmentDefinition.cpp` |
| `ProjectTAL.P19.UnitView` | `Battle/View/BattleUnitViewActor.cpp` |
| `ProjectTAL.P20.BattlePresentation` | `Battle/View/BattlePresentation.cpp` (수동 카메라: AttachCamera(Camera, Encounter)가 OverallCamera 즉시 적용, FocusEnemy가 FocusCameras[슬롯]로 보간, HandleActionPrepared가 무조건 ReleaseFocus 호출해 전체 구도로 복귀, 공격·피격 재생이 모두 끝나면 입력 열림·전체 유지, 적 행동도 포커스 없음·재생 종료까지 차례가 바뀌어도 입력 대기, 늦은 알림 무시, 카메라 위치·유닛 Transform·SlotId 불변, 사망 재생이 피격 재생을 교체해도 사망 재생이 끝날 때까지 입력 대기, FocusCameras 수 불일치 Encounter는 AttachCamera 거부) |
| `ProjectTAL.P23.AttackSelection`, `ProjectTAL.P23.SavedPartPicking` | `Battle/UI/BattleHUDWidget.cpp` |
| `ProjectTAL.P24.JangsanContent` | `Battle/AI/JangsanContentTest.cpp` (실제 자산을 읽어 검사) |
| `ProjectTAL.P50.SpeedHitChance` | `Battle/Runtime/BattleRuntime.cpp` (속도 반영 회피·소수 버림·상하한·필중·명중 보정·1~1000 Roll 판정·Seed 재현성·타격별 판정·분산 무판정·잘못된 보정 거절) |
| `ProjectTAL.P55.PartSelectionNavigation` | `Battle/Targeting/BattleTargetingController.cpp` (합성 5계층 WASD 탐색: 경계 유지·빈 계층 건너뛰기·유효 계층 하나면 유지·동률 배열 앞쪽·A/D 절단 건너뛰기·무효 현재 부위 무동작) |
| `ProjectTAL.P55.PartSelectionData` | `Battle/AI/JangsanContentTest.cpp` (선택 계층 행 검증 거절·빈 배열 허용·저장된 `UDA_Jangsan` 행 3개·순서·검증 통과·장산범 복제본 전투에서 왼앞발 절단 건너뛰기·꼬리 절단 시 오른쪽 끝 유지·기억 갱신·가로 공격 대상 불변·`MovePartInSelectionLayers` 계층/순번 이동·범위 밖·빈 행 제거·새 행) |
| `ProjectTAL.P56.TargetingFlow` | `Battle/UI/BattleHUDWidget.cpp` (적 수별 시작 단계·적 후보 클릭 후 재클릭→부위 선택·다른 적 클릭 무시·취소 표·단일 적 취소 후 재진입 없음·스킬 선택 유지·실행 불가 확정 시 단계 유지·준비 전 입력 무시·차례 변경 초기화·취소 3회 Runtime 변화 없음·상단/우하단 텍스트·presentation 연결 시 적 선택 단계 포커스 없음·적 확정 클릭 포커스·부위→적 선택 취소는 구도 1 복귀(포커스 해제)·후보 유지·행동 메뉴로 취소는 해제·적 1명이면 즉시 포커스) |
| `ProjectTAL.P81.UnitNavigation` | `Battle/UI/BattleHUDWidget.cpp` (`ResolveEnemyLink`·`FindFirstSelectableSlot`: 가장 작은 생존 슬롯·연결 이동·연결 없음/범위 밖 무동작·사망 건너뛰기·고리 방지 / Encounter `EnemyLinks` 검증: 빈 배열 허용·길이 불일치·범위 밖·자기 연결 거절 / HUD 통합(아군 1·적 3, E2는 구도 1 시야 밖): 진입 후보 E0·구도 1·화살표·'선택 대상' 칸, D로 후보 이동·카메라 불변, 시야 밖 후보, A◀·D▶ 버튼 표시·클릭 = 키 결과, W/A/S/D `IE_Pressed`만, 다른 적 클릭 = 후보 변경·후보 재클릭 = 확정(맞힌 부위), F 확정 → 구도 2 이동·이동 중 방향·F 무시·도착 후 허용, 취소 → 구도 1·후보 유지, 재생 대기 중 무시, 후보 사망 재지정·사망 적 건너뛰기, AP·차례·라운드 불변·행동 요청 0회 / 차례 화살표: 아군 차례 = 현재 아군, 적 BeginTurnView 거절·표시 끔·종료 후 없음, 부위 선택에도 유지, 후보·차례 화살표 같은 크기 값, 기본값 48/32/5/14) |
| `ProjectTAL.P85.HUDLayout` | `Battle/UI/BattleHUDWidget.cpp` (왼쪽 아군 이름·HP·행동력·오른쪽 '—'·행동 순서 없음·버튼 5개 이름·순서·연결·AP 갱신·사유 문구 표시와 대상 지정/차례 변경 시 초기화·스킬 목록(스킬만)·회색·툴팁 설명+사유/설명 없으면 사유만·회색 스킬 실행 막음·스킬 취소 → 스킬 목록·뒤로·비아군 차례 공격 비활성·사유 문구 A안(행동·스킬 성공이면 빈 문구, 실패면 사유만, BP 순서 SetHUDFrame → SetFeedback(성공) 재현 시 노란 줄 빔)·1280×720 Slate 배치에서 디버그 요약 켬/끔 모두 하단 막대가 아래 25%) |
| `ProjectTAL.P85.ManualCameraShots` | `Battle/Camera/BattleCameraActor.cpp` (ApplyOverall 즉시/보간 적용·FOV 포함, ApplyFocus 0.2초 보간 뒤 Camera Transform·FOV 도착, ReturnToDefault는 마지막 ApplyOverall 대상으로 복귀, 잘못된 State(음수 FOV)는 거절) |
| `ProjectTAL.P56.PointerPartTrace` | `Battle/View/BattlePresentation.cpp` (앞 적에 가린 지점도 선택 적만 검사하면 그 적의 부위·검사 대상 밖 결과 없음) |
| `ProjectTAL.P83.BattleAnnounce.Lifetime` | `Battle/UI/BattleHUDWidget.cpp` (ShowAnnounce 수명 설정·덮어쓰기·음수 Seconds 기본값·하한 0.01·ClearAnnounce 0) |
| `ProjectTAL.P55.PartRenderOrder` | `Battle/View/BattleUnitViewActor.cpp` (Layer 차이 → 적·아군 회전 모두 카메라 쪽 깊이 차이·부모·자식 누적 없음·Layer 0 위치 불변·미리보기 재적용·역기록 오프셋 제외·저장된 장산범 시각 파츠 로컬 Y 0·장산범 복제본에서 마스크 픽셀 경계점을 뺀 뒤 겹친 위치 클릭 시 Layer 큰 파츠 선택·가려진 파츠 Layer를 올리면 선택·회전/축척 부모와 좌우 반전 자식의 깊이와 역기록 회전·축척 보존) |

## 8. 작업할 때 주의

- 새 관리자 객체·Subsystem을 만들기 전에, 이 문서의 기존 소유자가 맡을 수 있는지 먼저 확인한다.
- 화면 쪽 코드에서 Runtime 상태를 바꾸는 경로를 만들지 않는다.
- `UnrealEd` 의존성은 에디터 빌드에만 있다. 게임 코드에서 에디터 전용 기능을 쓰지 않는다.
- 장산범 Sprite 부위 판정은 윤곽 충돌 + 알파 마스크 방식이다. 투명 구멍까지 픽셀 단위로 맞지는 않는다.
