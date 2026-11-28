# 모듈식 Encounter와 에디터 배치 미리보기

작성일: 2026-09-20, 최종 갱신: 2026-09-28. 네 모듈/Encounter 자산, Stage2 Preview, BP 그래프와 Stage2 인스턴스의 Encounter 참조까지 설정·저장·재조회했다. 이전 Development Editor 빌드와 BP Compile·Save는 작업자가 완료했다. 이후 수동 편집 실패로 확인한 Preview 수명 관리·카메라 편집 경로 결함을 수정했다. 이번 Details 드래그 수정 반영을 위한 Editor 빌드와 편집·Undo 재확인, 아직 수행하지 않은 PIE 확인이 남아 있다.

## 확정 요구와 근거

- 작업자는 구조물 포함 Stage, Slot 배치, Unit 표시 배치, Camera 배치를 각각 재사용하고 Encounter가 참조하여 조합하도록 확정했다. 모듈을 고치면 최종 Encounter 미리보기에 즉시 반영한다.
- [P03 슬롯 기획](https://app.notion.com/p/3b57cdeaf1ce81988e59d96571a9860b)의 참가 배열 순서 → 진영별 Slot Index를 재사용한다.
- [P22 카메라](https://app.notion.com/p/3b57cdeaf1ce813b987ece096c8bea3a)와 [전투 기획](https://app.notion.com/p/3b37cdeaf1ce81c1ac29e5edc5425bc7)의 기본 시점 → 선택 포커스 → 기본 시점 복귀를 유지한다. 저장 카메라와 모듈 분리는 이번 사용자 요구다.
- Ponytail full 원칙으로 기존 World·DataAsset·Details·카메라·UnitView·Runtime을 재사용했다. 새 전용 에디터, StageRoot, Subsystem, 배치 Provider는 없다.

## 실제 클래스와 데이터 소유권

| 클래스 | 책임 |
|---|---|
| 기존 UWorld | 구조물·바닥·조명이 있는 Stage |
| UBattleSlotLayoutDefinition, 신규 | Slots 배열의 SlotId·기준 Position |
| UBattleUnitLayoutDefinition, 신규 | Units 배열의 SlotId·RelativeTransform |
| UBattleCameraPreset, 신규 | Camera 구조체의 Location·Rotation·Projection·FOV·OrthoWidth |
| UBattleEncounterDefinition, 신규 | StageMap·SlotLayout·UnitLayout·CameraPreset 참조와 EnemyVisuals 배열 |
| ABattleEncounterPreviewActor, 신규 | Encounter 조합 표시, 원본 모듈 편집과 갱신·Undo·수명 관리 |
| ABattleCameraActor, 수정 | 저장 카메라 초기화·복귀, 기존 포커스·자동 맞춤 재사용 |
| UBattlePresentation, 수정 | 모듈 배치 진입과 기존 앵커 진입의 공통 View 생성 |
| ABattleSlotAnchor, 수정 | 기존 배치와 임시 handle에 사용, MapCheck에서 transient handle 제외 |
| ABattleUnitViewActor, 기존 재사용 | 실제 외형 생성·파츠 Transform 적용 |

좌표계는 맵 원점 기준 월드 좌표/cm다. 최종 위치는 Slot.Position + Unit.RelativeTransform.Location, 최종 회전·크기는 Unit 값이다. UE 표현은 `UnitRelative * TranslationOnlySlot`이다. Slot에는 별도 회전·크기를 두지 않는다. 유닛 내부 파츠는 기존 VisualDefinition에 남긴다.

UnitLayout은 SlotId별 표시 자세 묶음이며 유닛 종류를 저장하지 않는다. 적 종류는 EnemyVisuals와 그 UnitDefinition에서 읽는다. 실제 아군 파티·GUID·HP·장비는 기존 Runtime 시작 입력에 남긴다. 프리뷰용 AllyVisuals는 실제 파티를 강제하지 않는다.

점유 Slot의 항목 누락, 중복 SlotId, 무효 Transform, 영 크기, 잘못된 카메라, Stage 불일치를 거절한다. 미사용 추가 슬롯은 허용한다. 누락값을 맵 앵커나 identity로 보충하지 않는다.

```text
Source/Project_TAL/Battle/
  Encounter/BattleEncounterDefinition.h, .cpp
  Encounter/BattleEncounterPreviewActor.h, .cpp
  Placement/BattleSlotLayoutDefinition.h, .cpp
  Placement/BattleUnitLayoutDefinition.h, .cpp
  Placement/BattleSlotAnchor.cpp
  Camera/BattleCameraPreset.h, .cpp
  Camera/BattleCameraActor.h, .cpp
  View/BattlePresentation.h, .cpp
Source/Project_TAL/Project_TAL.Build.cs
Docs/Design/TAL-Modular-Encounter-Preview.md
architecture.md
```

추가 소스 폴더는 Encounter다. 기존 Placement·Camera 폴더를 재사용한다. 아래 네 Content 자산은 작업자가 승인한 경로에 생성하고 저장했다.

| 종류 | 확정 경로 |
|---|---|
| Encounter | /Game/DataAssets/Encounter/DA_Encounter_Stage2 |
| SlotLayout | /Game/DataAssets/Layout/DA_SlotLayout_Stage2 |
| UnitLayout | /Game/DataAssets/Layout/DA_UnitLayout_Stage2 |
| CameraPreset | /Game/DataAssets/Camera/DA_CameraPreset_Stage2 |

## 런타임 연결 계약

1. `Encounter.ValidateForBattle(WorldContextObject, AllyCount, Error)` 성공을 확인한다.
2. `Encounter.BuildEnemyParticipants(Participants, Error)`로 적 입력을 얻는다.
3. 기존 Runtime.StartBattle에 실제 아군 입력과 새 적 입력을 전달한다. 기존 RandomSeed 정책은 그대로 둔다.
4. Runtime GUID별 SpawnRequests를 만든다. 적 Visual은 `Encounter.EnemyVisuals[Slot.Index]`를 사용한다.
5. `Presentation.InitializeEncounter(WorldContextObject, Runtime, SpawnRequests, Encounter, OutResult)` 성공을 확인한다.
6. 초기 선택·HUD·강조를 설정한다.
7. `Presentation.AttachCameraPreset(Camera, Encounter.CameraPreset, AspectRatio, HUDHeightFraction)` 성공 뒤 기존 ViewTarget·입력을 연결한다.

BP_EquipmentStateDebug의 새 Encounter 그래프는 위 6→7 순서로 수정·저장했다. 초기 선택이 저장 구도를 즉시 확대하지 않도록 카메라 생성/연결 전에 선택·HUD를 갱신한다. 작업자가 BP Compile·Save를 확인했고 Stage2 인스턴스 참조 지정·맵 저장도 완료했다. 기존 경로의 선택 순서와 사용자 선택·공격 포커스는 유지한다. 실제 동작은 아래 수동 항목으로 확인한다.

기존 Initialize/AttachCamera 진입은 유지한다. Encounter 경로는 모듈만 읽으며 실패 때 기존 경로로 자동 전환하지 않는다. 실제 맵 전환·탐험 Trigger·결과 복귀는 후속 업무다.

카메라 시작·복귀 원본은 CameraPreset이다. 원근 포커스용 기준 폭만 `2 × 초기 Bounds 중심까지 전방 깊이 × tan(FOV/2)`로 계산하며 유한·양수 여부를 검사한다. 저장 위치는 움직이지 않는다. 직교 기준 폭은 저장 OrthoWidth다. 가변 화면비는 유지하므로 같은 화면비에서 구도를 비교한다.

## 에디터 편집 계약

Stage당 PreviewActor 하나를 두고 Encounter를 고른다. 분류는 `Encounter Preview`다.

| 필드/버튼 | 의미 |
|---|---|
| Encounter | 확인할 조합 |
| Ally Visuals | 아군 슬롯 순서의 미리보기 외형 |
| Preview Status | 안내 또는 오류 |
| Preview Aspect Ratio | 비교할 화면비 |
| Preview HUD Height Fraction | 자동 맞춤에서 제외할 화면 하단 비율 |
| Refresh Preview | 원본을 다시 읽어 표시 |
| Frame All Units | 기존 Bounds 계산으로 카메라를 맞추고 CameraPreset 수정 |

Slot 편집은 `Preview Slot Ally 0` 같은 handle을 이동한다. Unit 편집은 `Preview Unit Enemy 0` 같은 전체 유닛을 이동·회전·확대한다. Camera 편집은 PreviewActor 자체와 CameraComponent의 렌즈를 조절한다. Unit 위치는 View 위치에서 Slot 기준 위치를 빼서 원본 offset으로 저장한다.

기즈모/Details 수정은 DataAsset 원본을 Modify → 변경 → 프로퍼티 변경 통지 → dirty 처리한다. 디스크 자동 저장은 하지 않는다. Save/Save All을 사용한다. 공유 모듈 변경은 이를 참조하는 다른 Encounter에도 적용된다.

원본 프로퍼티·기즈모 이동·참조 Visual/Flipbook/Sprite 변경·Undo/Redo를 반영한다. 위치 변경은 기존 View만 움직이며 외형 변경은 해당 View를 재생성한다. 피드백 재진입은 막는다. 임시 handle은 Transaction에 보관하지 않고 원본을 되돌린 뒤 표시를 재생성한다.

프리뷰는 Editor World에서만 작동한다. EditorOnly·Transient·복제 제외 처리와 PIE 시작 전 정리/종료 후 복구를 사용한다. Flipbook은 정지한 0프레임이다. Preview 삭제·등록 해제·맵 변경 때 자신의 객체와 delegate를 정리한다. 실제 HUD·공격·피해 상태는 이 정적 표시의 검증 범위가 아니다.

보장하려는 편집 경로는 기즈모·Details와 기본 Camera Preview다. Pilot 조종의 자동 저장·Undo는 이번 지원 범위가 아니다.

## MCP로 완료한 설정과 저장 확인

23:20 신규 native 클래스 다섯 개를 조회했다. 에디터 재시작 직후 맵은 TopDown이었으며 dirty 상태를 보호한 뒤 확정 대상 Stage2를 열었다. PIE는 실행하지 않았다. 실제 도구 스키마·대상 프로퍼티와 기존 값을 먼저 확인하고 승인된 네 자산을 생성했다.

아래 네 자산과 `/Game/TAL/Maps/Lvl_TAL_Stage2`, `/Game/Debug/BP/BP_EquipmentStateDebug` 총 여섯 패키지는 Save 성공 뒤 dirty=false를 재조회했다. Stage1 맵과 기존 영구 앵커는 변경하지 않았다. 별도 공유 검증용 자산은 생성하지 않았다.

### 배치와 참조

최신 Stage2 앵커 전체 Transform은 기존 문서와 일치했다. Location을 SlotLayout, Rotation/Scale을 UnitLayout으로 나누고 상대 Location은 0으로 저장했다.

| Slots/Units 배열 번호 | SlotId | Slot Position | Unit Rotation | Unit Scale |
|---|---|---|---|---|
| 0 | Ally 0 | (-528.530,-141.413,-32) | (0,0,0) | (1,1,1) |
| 1 | Ally 1 | (-191.470,141.413,-32) | (0,0,0) | (1,1,1) |
| 2 | Enemy 0 | (191.470,-141.413,0) | (0,180,0) | (0.85,0.85,0.85) |
| 3 | Enemy 1 | (528.530,141.413,0) | (0,180,0) | (0.85,0.85,0.85) |

Unit 상대 Location은 모두 (0,0,0)이다. SlotId의 진영/번호가 연결 기준이며 배열 번호 자체가 SlotId는 아니다. 적 EnemyVisuals와 프리뷰 AllyVisuals는 배열 0/1이 해당 진영 Slot 0/1이다.

- Encounter.StageMap: `/Game/TAL/Maps/Lvl_TAL_Stage2.Lvl_TAL_Stage2`.
- Encounter.SlotLayout/UnitLayout/CameraPreset: 위 승인된 각 자산 참조.
- EnemyVisuals[0]/[1]: `/Game/TAL/Debug/UnitView/Definitions/DA_P19_JangsanVisual.DA_P19_JangsanVisual`.
- PreviewActor: `/Game/TAL/Maps/Lvl_TAL_Stage2.Lvl_TAL_Stage2:PersistentLevel.BattleEncounterPreviewActor_0`.
- Preview.Encounter: `/Game/DataAssets/Encounter/DA_Encounter_Stage2.DA_Encounter_Stage2`.
- AllyVisuals[0]: `/Game/TAL/Debug/UnitView/Definitions/DA_P19_DolsoeVisual.DA_P19_DolsoeVisual`.
- AllyVisuals[1]: `/Game/TAL/Debug/UnitView/Definitions/DA_P19_MusaVisual.DA_P19_MusaVisual`.
- PreviewAspectRatio=1.7777777910232544. 실제 Play 설정1280×720에서 가져왔다.
- PreviewHUDHeightFraction=0.30000001192092896. 기존 카메라 입력0.3과 대조했다.
- PreviewStatus는 원본 모듈 편집·Save All 안내를 반환했다. 이는 화면 동작 검증 통과가 아니다.

### 카메라

Projection=Perspective, FOV=50, Rotation=(Pitch -20,Yaw -50,Roll 0), OrthoWidth=1200을 저장했다. Location=(-1610.6325393253492,1929.815790214609,822.904421004305)이다. 위치는 임의값이 아니라 실제 PreviewActor의 Frame All Units 편집 버튼을 Slate semantic 도구로 눌러 계산했다. 화면 캡처나 조작 검증은 하지 않았다.

### BP 그래프 저장 근거

- StageEncounter 오브젝트 변수 정의와 Instance Editable을 저장했다. 2026-09-21 재조회에서 CDO/Stage2 인스턴스 프로퍼티 반영을 확인했다. Class Defaults는 None을 유지하고 Stage2 인스턴스만 DA_Encounter_Stage2를 지정했다.
- P18RunBattleDebug: 기존24노드를 모두 보존하고13개를 추가했다. 기존 seed=1, 파티 Definition/EquipmentState/CharacterId, Runtime 보관과 후속 연결을 유지했다. StageEncounter 없음 또는 기존 적0 디버그 분기는 기존 경로다. 새 경로는 ValidateForBattle(AllyCount=2) → 성공 → BuildEnemyParticipants → 성공 → EnemyParticipants 저장 → 기존 StartBattle이다. 실패는 PrintString으로 끝나며 구형 경로로 넘어가지 않는다.
- P20InitializePresentation: 적 GUID 반복의 Array Index로 EnemyVisuals[index]를 읽어 기존 GUID와 SpawnRequest를 만든다. 반복 완료 후 Encounter 경로는 InitializeEncounter, 기존 경로는 Initialize를 호출한다. 새 경로 실패에서 기존 경로로 fallback하지 않는다.
- P22InitializeInput: 새 경로는 초기 SelectUnit → P22RefreshHUD → Camera Spawn/Configure → AttachCameraPreset(Encounter.CameraPreset, 기존 화면비 계산, HUD0.3) → 성공 시 기존 ViewTarget 전환이다. 전환 뒤 초기 선택을 다시 실행하지 않는다. 기존 경로의 AttachCamera와 선택 순서는 유지했다.
- 실제 세 그래프를 저장 후 재조회했다. P18의 기존 노드24개·데이터핀 보존과 의도한 실행 분기만 바뀐 것을 대조했다. 실패 DSL의 잔여 노드나 임시 로컬 AllyParticipants는 남아 있지 않다.

### 도구 제한과 최종 연결 완료

한국어 에디터에서 write_graph_dsl이 `Variables|Getareferencetoself does not exist`로 실패했다. 같은 검토자가 설치된 UE5.8의 EditorToolset Python 구현을 확인한 결과 self 노드명과 실행핀 타입 Exec를 영어로 고정하고 실제 타입은 `실행`이었다. 노드명 치환 재시도도 기존 노드 유지/삭제를 잘못 판단할 수 있어 중단했다. 이후 등록된 개별 노드·핀 도구로 편집·저장했다.

개별 편집/Save는 자동 Compile하지 않는다. 에이전트는 별도 Compile을 실행하지 않았고 당시 새 StageEncounter 프로퍼티가 없어 참조 설정을 보류했다. 이후 작업자가 이미 Compile·Save됐다고 확인하여 2026-09-21 08:51에 실제 프로퍼티를 다시 조회한 뒤 다음 설정을 완료했다.

1. BP CDO의 stageEncounter는 변경 전후 모두 None이었다. Class Defaults는 수정하지 않았다.
2. 대상은 `/Game/TAL/Maps/Lvl_TAL_Stage2.Lvl_TAL_Stage2:PersistentLevel.BP_EquipmentStateDebug_C_0`이며 실제 프로퍼티명은 stageEncounter다.
3. 해당 인스턴스 값을 None에서 `/Game/DataAssets/Encounter/DA_Encounter_Stage2.DA_Encounter_Stage2`로 바꿨다. 설정=true, Stage2 Save=true, 저장 후 같은 참조와 dirty=false를 확인했다.
4. 시작 시 TopDown 맵의 dirty=false를 확인한 뒤 Stage2로 전환했다. Project_TAL 연결과 PIE=false를 확인했으며 Stage1 파일은 변경하지 않았다.

Stage2 런타임 참조 연결과 저장 확인은 완료했다. 실행 성공까지 확인한 것은 아니다. 이미 저장한 네 자산·Preview·배치·카메라·StageEncounter를 다시 입력하거나 BP Compile을 반복할 필요 없다.

## 작업자의 수동 작업과 검증

### 1. 검증 시작 전 확인

이전 Development Editor 빌드와 BP Compile·Save는 완료됐다. 이번 Preview C++ 수정 반영을 위해 변경 자산을 Save All한 뒤 에디터를 닫고, 기존 솔루션에서 Development Editor / Win64 / Project_TAL을 빌드한 후 프로젝트를 다시 연다. 새 Blueprint 공개 API는 없으므로 별도 BP 재배선·검증용 Compile은 요구하지 않는다. 저장한 Stage2 참조도 다시 입력하지 않는다.

1. Project_TAL에서 Content Browser → `/Game/TAL/Maps/Lvl_TAL_Stage2`를 연다.
2. 아래 플레이 없는 편집부터 확인하고 이어서 실제 전투를 비교한다. 기존 Class Defaults의 Stage Encounter=None은 그대로 둔다.
3. 정상 결과 또는 문제가 난 항목·자산·조작 순서를 전달한다. 새 결함이 없는 항목을 다시 검증할 필요는 없다.

### 2. 플레이 없는 배치 확인

1. Project_TAL에서 Content Browser → `/Game/TAL/Maps/Lvl_TAL_Stage2`를 연다. PIE는 실행하지 않는다.
2. World Outliner에서 `BattleEncounterPreviewActor_0`을 선택한다. Details → Encounter Preview에서 Encounter·Ally Visuals와 Preview Status를 확인한다. 이미 MCP로 저장한 참조는 다시 입력하지 않는다.
3. Preview Aspect Ratio는 비교할 PIE 창의 가로÷세로, Preview HUD Height Fraction은 비교할 실제 HUD 비율이다. 초기 Stage2 설정은 0.3이었으나 2026-09-21 조회에서 사용자 값 0.390603989를 확인했다. 현재 값을 임의로 초기화하지 않는다. 실제 전투 비교 전에는 런타임 HUD와 같은 값인지 확인한다.
4. PreviewActor를 선택해 Unreal 기본 Camera Preview를 띄우고 핀 고정한다. 창이 안 보이면 뷰포트의 카메라 미리보기 표시 설정을 확인한다. 버전에 따라 메뉴 위치는 `확인 필요`다.
5. PreviewActor Details에는 Slots/Units 배열이 없다. Outliner에서 `Preview Slot Ally 0`을 선택한다. W 이동 기즈모 또는 Details → Transform → Location으로 위치를 조금 바꾼다. 유닛과 카메라 화면이 즉시 갱신되고 SlotLayout의 해당 Position만 바뀌어야 한다. Slot 회전/크기는 편집 값으로 저장되지 않는다. Edit Target 전환은 필요 없으며 해당 필드는 제거됐다.
6. `Preview Unit Enemy 0` 선택 → W/E/R 또는 Transform으로 이동/회전/크기를 바꾼다. UnitLayout의 Enemy 0 RelativeTransform만 바뀌고 Slot 기준 위치는 유지되어야 한다.
7. PreviewActor 선택 → Transform의 Location/Rotation을 바꾼다. CameraComponent의 Camera Settings에서 Projection Mode/Field Of View/Ortho Width를 변경한다. 해당 CameraPreset만 바뀌어야 한다. 상속된 Battle Rotation은 원본이 아니므로 수정 불가가 정상이다. 카메라 Scale 조절이나 Pilot을 사용해 검증하지 않는다.
8. 각 단계에서 Ctrl+Z 한 번 → Ctrl+Y 한 번으로 원본 모듈과 최종 화면이 함께 되돌아오고 다시 적용되는지 확인한다. 실패하면 편집 대상·필드·드래그 횟수를 기록한다.
9. Actor 선택 대신 원본 숫자를 직접 편집하려면 Content Browser에서 `/Game/DataAssets/Layout/DA_SlotLayout_Stage2`의 Slots 또는 `/Game/DataAssets/Layout/DA_UnitLayout_Stage2`의 Units를 펼친다. 현재 배열은 [0]=Ally 0, [1]=Ally 1, [2]=Enemy 0, [3]=Enemy 1이며 SlotId를 먼저 대조한다. Position 또는 Relative Transform을 고치면 최종 Preview에 반영되어야 한다. 배열 분류 표시명은 자산 Details에서 확인한다.
10. Preview 설정 변경 전후 Outliner의 슬롯4개·유닛4개가 불필요하게 교체·증가하지 않는지 확인한다. 개별 Actor를 선택했는데도 Details가 비면 선택한 Actor 이름과 안 보이거나 되돌아가는 정확한 필드 이름을 알려준다. 현재 읽기 근거만으로 이 현상까지 해결됐다고 판단하지 않는다.

### 3. 공유·저장·오류 처리 확인

1. 승인되어 생성된 두 Encounter를 PreviewActor의 Encounter 필드에서 번갈아 선택한다. 정확한 자산 경로는 생성 후 확인한다. 공유 SlotLayout 수정이 두 조합에 보이고, UnitLayout/CameraPreset 교체가 다른 모듈 값을 바꾸지 않아야 한다.
2. File → Save All을 누르고 맵을 다시 연다. 모듈 값과 프리뷰가 유지되는지 확인한다. 확인용 변경은 Undo 또는 원래 값 복구 후 다시 저장한다.
3. `/Game/TAL/Debug/UnitView/Definitions/`의 사용 중인 VisualDefinition에서 파츠 RelativeTransform을 일시 수정해 외형 갱신을 확인한 뒤 Undo한다. Encounter.EnemyVisuals 또는 Preview.AllyVisuals의 돋보기 버튼으로 해당 자산을 찾을 수 있다.
4. PreviewActor 삭제 후 Ctrl+Z로 복원하거나 맵을 다시 연다. 유령 유닛·중복 handle이 없어야 한다.
5. 모듈 필수 참조를 일시 비우거나 점유 SlotId를 중복시키면 Preview Status에 이유가 나오고 부분 프리뷰가 남지 않아야 한다. Ctrl+Z로 즉시 복원한다. StageMap 불일치도 같은 방식으로 확인한다. 임의 fallback 화면이 나오면 실패다.

### 4. 실제 전투 비교

1. Stage2에서 Play 옆 화살표 → New Editor Window (PIE)를 선택하고 미리보기와 같은 화면비로 실행한다.
2. 프리뷰 유닛/handle이 중복되지 않고 실제 유닛만 나타나는지, 첫 적 자동 확대 없이 저장 기본 카메라로 시작하는지 확인한다.
3. 기존 HUD로 적 부위를 선택/공격한다. 기존 포커스가 작동하고 끝나면 저장 위치·회전·렌즈의 기본 구도로 돌아와야 한다.
4. Stop → 이행하지 않은 `/Game/TAL/Maps/Lvl_TAL_Stage1`의 기존 경로를 대표 확인한다. 기존 앵커/자동 구도가 유지되어야 한다. 이미 통과한 무관한 전투 검증을 반복하지 않는다.
5. 문제가 있으면 맵·Encounter·Slot/Unit/CameraPreset 경로, 변경 필드, 선택/공격 순서를 전달한다. 배치 문제는 두 모듈의 동일 SlotId를, 카메라 문제는 CameraPreset과 BP 초기 선택/AttachCameraPreset 순서를 먼저 확인한다.

## 확인 결과와 작업 기록

- 구현자: 기존 호출·UE 5.8 editor delegate/Transaction/복제 제외 API 정적 확인, git diff --check와 신규 파일 끝 공백 확인을 통과했다. 이는 컴파일·실행 성공이 아니다.
- 담당자: 구현자 쓰기 종료 후 신규 10파일과 기존 6파일 diff를 직접 검토했다. 확정 소유권·합성·공용 Spawn·카메라·프리뷰 갱신/정리 경계를 확인했으며 범위 밖 변경과 불필요한 fallback을 발견하지 못했다.
- 작업자 결과: 이름 가림 수정 뒤 Development Editor 빌드 성공, BP Compile·Save 완료. 에이전트는 신규 native 클래스5개와 StageEncounter 프로퍼티 반영을 조회했다. MCP 설정·Save·재조회와 Stage2 인스턴스 연결까지 완료했다.
- 에이전트 미실행: C++ 빌드, 자동화 테스트, Data Validation 실행, 별도 BP Compile, PIE, 기즈모/Undo/화면 동작 검증. 남은 완료 조건은 수동 동작 확인이다.
- 초기 설계 2026-09-20 21:58:03~22:06:16 KST. 모듈 분리 답변 뒤 같은 검토자의 변경분 검토 22:13:27~22:18:40, 요구 변경 재검토1회.
- 구현 시작22:32:25 → 1단계 약22:41 → 프리뷰 작성22:45 → 정적 확인/쓰기 종료22:50:05. 구현 도구 오류 재시도0회. 엔진 헤더 후보 경로1건은 실제 경로로 확인했다.
- 담당자 최종 diff·문서 검토22:50:24~22:55:29, 수정 요청·오류 재시도0회. 에디터 연결은 미시작이다. 사용자 빌드/자산 이름/실행 검증 대기는 코드 작업 시간과 별도다.
- 자산 이름 확정 뒤 에디터 연결 사전 확인23:00:09~23:02:38. 신규 클래스 미반영과 확정 경로 자산 부재를 확인하여 쓰기 전 중단했다. 생성/연결/저장 재시도0회, 부분 변경 없음. 빌드·실행·별도 BP Compile은 수행하지 않았다. 독립 작업으로 확정 경로와 중단 근거를 문서에 반영했다.
- 사용자 빌드 성공 뒤 에디터 단계23:20:04 재개 →23:26 자산4개 생성 →23:31 모듈·Preview·Camera Save →23:46 BP Save·여섯 패키지 dirty=false 확인/쓰기 종료. 담당자 최종 범위·저장근거·문서 검토23:46:20~23:51:12. Stage1 파일 무변경과 승인된 Content 변경 범위를 확인했고 문서 반영 뒤 diff --check를 통과했다.
- 에디터 도구 오류는 Slate Type1회, 반환값 처리1회, DSL localization1회, 정수 비교 노드 표시명/등록명 불일치1회였다. 각 실제 상태/스키마를 확인해 처리했고 같은 실패를 반복하지 않았다. DSL은 같은 검토자의 원인 확인 후 중단했고 부분 변경을 복구했다. 저장되지 않은 부분 변경은 없다.
- 2026-09-21 StageEncounter 마무리: 프로퍼티 재조회08:51:01, 구현자08:51:42~08:53:39 설정·Save·참조/dirty 확인, 오류·재시도0회. 담당자 최종 저장근거·범위·문서 검토08:53:56~08:55:57, diff --check 통과. 기존 설정은 반복하지 않았다. Compile·PIE·Data Validation은 추가 실행하지 않았다.
- 노션 업무가 특정되지 않아 페이지·상태를 변경하지 않았다. 필요한 연결과 사용자 검증이 끝나기 전에는 전체 업무를 완료 처리하지 않는다. Git add/commit/push/PR은 수행하지 않았다.

## 사용자 첫 빌드 실패와 최소 수정

- 사용자 보고: `Build.bat Project_TALEditor` 종료 코드6, `'Handle' 선언은 이전 로컬 선언을 숨깁니다`, `'Owner' 선언은 클래스 멤버를 숨깁니다`.
- 원인: `BattleEncounterPreviewActor.cpp`의 같은 else-if 체인에서 Slot/Unit 포인터에 모두 Handle을 사용했고, Component 소유자 지역변수 Owner가 상속된 AActor::Owner를 가렸다.
- 수정: 192/206행 선언과 참조를 SlotHandle/UnitHandle로, 251행 선언과 참조를 ComponentOwner로 변경했다. 이 파일의 8줄 이름만 바꿨으며 동작·자산·다른 사용자 변경은 수정하지 않았다.
- 구현자 수정23:11:25~23:12:18 KST. 검색 glob 오류1회 뒤 rg -g 방식으로 교정, patch 재시도0회. 담당자는23:12:33부터 변경된 선언·참조를 직접 확인했다. 구현자의 정적 검색과 git diff --check는 통과했다.
- 이후 작업자가 Development Editor 재빌드 성공을 보고했고23:20 신규 클래스 조회도 성공했다. 2026-09-21에는 BP Compile·Save 완료 확인과 Stage2 인스턴스 연결·저장도 끝냈다. 같은 빌드/Compile은 다시 요구하지 않는다.

## 수동 편집 실패와 최소 수정 (2026-09-21)

- 사용자 보고: 수치가 수정되지 않고 슬롯·유닛 편집 항목이 Details에 보이지 않는다.
- 확정 원인1: UE의 일반 Actor 속성 편집도 PreEditChange에서 컴포넌트를 잠시 해제하는데 Preview의 PostUnregisterAllComponents가 모든 파생 핸들을 파괴했다. 일시 재등록과 수명 종료를 혼동한 구현 누락이었다. 해당 ClearPreview만 제거하고 Destroyed·PrePIE·유효하지 않은 Encounter의 정리는 유지했다.
- 확정 원인2: 상속 BattleRotation은 편집 가능했지만 Refresh가 CameraPreset 회전으로 다시 덮었다. Preview에서 해당 필드만 CanEditChange로 차단하고 Actor Transform/CameraPreset으로 편집 경로를 통일했다. 자기 속성 변경 Refresh도 실제 Preview 설정5개로 제한했다.
- 안내 누락: EditTarget은 기록할 모듈만 정하고 개별 Actor를 선택하지 않는다. PreviewStatus에 Outliner 개별 Actor 또는 원본 DataAsset 편집 안내를 넣었다. PreviewActor 자체에는 Slots/Units 배열이 없으며, 개별 핸들 선택 뒤 Details 공백 현상은 미확정이다.
- RF_Transient 원인 의심은 철회했다. UE5.8 기본 레벨 Outliner는 transient 표시를 허용한다. 임시 Actor 플래그는 유지했으며 파생 객체를 맵에 저장하는 우회는 하지 않았다.
- MCP 읽기: Stage2, PIE=false, PreviewActor만 선택, EditTarget=Slot, EditingAsset=DA_SlotLayout_Stage2, 슬롯·유닛 각각4개가 존재했다. 사용자 HUD0.390603989와 CameraPreset 위치 약(-1781.4594,2133.3993,826.2806)를 확인했고 변경하지 않았다. Slot/Unit 값은 기존 이행값과 같았다. 이번에는 자산 Save나 dirty=false 재검증을 수행하지 않았다.
- 검토09:19:35~09:28 KST, 구현09:30:24~09:31:53. patch 재시도0회, rg 경로 오류1회는 명시 경로로 교정했다. 수정 범위는 PreviewActor h/cpp이며 새 공개 Blueprint API는 없다. 담당자가 변경 부분·정리 경계·설정 필터를 직접 검토했다. 빌드·실행·화면 검증은 미실행이며 위 수동 절차로 인계한다.
- 담당자 최종 변경분·문서 검토09:32:11~09:33:56 KST. diff --check 통과, 오류 재시도0회. 기존 사용자 변경을 보존했고 노션 업무 상태와 Content는 수정하지 않았다. 사용자 빌드·수동 검증 대기는 이 시간에 포함하지 않는다.

## GitHub 커밋 문구 (최신)

Summary: Encounter 편집 모드를 제거하고 변경 객체로 원본 모듈 자동 판정

Description:
- EditTarget enum·프로퍼티와 EditingAsset 표시를 제거하고 Preview Slot/Unit/Camera의 실제 변경 객체로 공유 원본을 판정한다. 슬롯은 항상 표시하며 기존 값 검사·Undo·dirty·PIE 정리를 유지했다. 자산/BP 변경은 없고 새 Editor 빌드 뒤 자동 판정·렌즈·Undo·저장 확인이 남아 있다.
- CameraComponent 재등록 중 속성 변경 구독을 유지해 FOV·ProjectionMode·OrthoWidth를 기존 CameraPreset 기록 경로로 전달한다. PostUnregisterAllComponents override만 제거하고 실제 Actor 종료 정리는 유지했다. 사용자 확인상 Transform·Slot·Unit 편집은 정상이며, 새 Editor 빌드 뒤 렌즈 편집·Undo·저장 확인은 남아 있다.
- PreviewActor의 임시 컴포넌트 재등록 중 핸들을 유지하고, 카메라 원본 편집 경로와 슬롯·유닛 선택 안내를 바로잡았다. C++ 두 파일과 관련 문서만 이번에 수정했으며 사용자 배치·카메라 자산값은 보존했다. 새 Editor 빌드 후 수치 편집·Undo·저장 재열기 확인이 필요하다.
- Stage 맵·SlotLayout·UnitLayout·CameraPreset을 Encounter가 참조하고 기존 Runtime/View 생성 경로에 연결하는 API를 추가했다.
- 기즈모·Details의 원본 모듈 편집, 의존 프리뷰 갱신·Undo·PIE 임시 객체 정리와 저장 카메라 시작/복귀를 구현했다.
- 기존 앵커/자동 카메라 진입을 유지하고 한국어 설계·수동 인계 문서를 추가했다.
- 사용자 빌드에서 발견한 PreviewActor의 Handle/Owner 이름 가림을 8줄 지역변수 이름 수정으로 해결했고 작업자의 재빌드 성공을 받았다.
- MCP로 승인된 DataAsset4개·Stage2 Preview·카메라 자동 맞춤과 BP P18/P20/P22 그래프를 저장하고 여섯 패키지 dirty=false 및 변경값/핀을 재조회했다. Stage1과 기존 앵커는 보존했다.
- 한글 DSL 도구의 self/Exec 처리 오류로 개별 노드 편집을 사용했다. 작업자의 BP Compile·Save 완료 확인 뒤 Stage2 인스턴스만 Encounter를 지정하고 참조·Save·dirty=false와 CDO None 유지, Stage1 무변경을 확인했다. PIE·Undo/화면 동작 검증은 아직 받지 않았다.

## Camera 모드의 렌즈 편집 실패와 수정 (2026-09-21)

- 사용자 추가 확인: EditTarget=Camera에서 PreviewActor Transform은 적용되지만 CameraComponent의 FOV와 Projection Mode는 Perspective/FOV50으로 즉시 돌아갔다. Slot·Unit 편집은 정상이라고 확인했다. 따라서 앞선 조회 시 Slot 모드였던 사실만으로 이 문제를 설명할 수 없다.
- 원인: 중첩 CameraComponent 편집 시 부모 Actor의 PreEditChange가 컴포넌트를 잠시 해제했다. Preview의 PostUnregisterAllComponents가 속성 변경 구독까지 해제해 먼저 발생하는 CameraComponent 알림을 놓쳤다. 재등록 이후 Refresh는 기록되지 않은 이전 CameraPreset을 적용했다. 앞선 수정은 핸들 파괴만 막았고 이 구독 수명 결함을 놓쳤다.
- 최소 수정: PreviewActor h/cpp의 PostUnregisterAllComponents 선언·구현만 제거했다. 델리게이트는 Actor 수명 동안 유지하고 Destroyed/BeginDestroy에서 해제한다. PostRegister의 PropertyHandle 유효성 검사로 중복 등록을 막는 기존 코드도 유지한다.
- 기존 CameraComponent FieldOfView/ProjectionMode/OrthoWidth 알림 → Camera 모드 확인 → CaptureCamera → Modify → CameraPreset 대입 → 변경 알림·dirty 순서를 그대로 사용한다. bUpdating 재진입 방지와 Transaction/Undo 경로도 변경하지 않았다. 새 공개 API·자산·UI 계층은 없다. Aspect Ratio는 기존 PreviewAspectRatio 소유권을 유지한다.
- Content와 사용자 HUD·카메라값은 수정하지 않았다. 별도 MCP 쓰기·Save·PIE·Compile·Data Validation·빌드는 수행하지 않았다. 새 C++를 반영하는 Development Editor 빌드가 필요하다.
- 검토10:57:38~10:57:55 KST, 구현10:59:00~10:59:53. 오류·재시도0회. 구현자는 정확한 선언1줄·함수와 빈줄6줄 삭제만 저장하고 쓰기를 종료했다. 미추적 두 파일을 포함한 whitespace 정적 확인을 통과했다.
- 담당자 최종 변경분·문서 검토11:00:12~11:01:19 KST. 구독 중복 방지·실제 종료 정리·기존 렌즈 기록 분기를 직접 확인했고 diff --check를 통과했다. 오류·재시도0회. 노션 상태와 Content는 변경하지 않았다.

### 이번 수정의 최소 수동 확인

1. Project_TAL에서 작업 중 자산을 Save All하고 에디터를 닫는다. 기존 솔루션의 Development Editor / Win64를 빌드한 뒤 프로젝트와 `/Game/TAL/Maps/Lvl_TAL_Stage2`를 다시 연다. 새 BP API가 없어 재배선이나 검증용 BP Compile은 요구하지 않는다.
2. Outliner의 `BattleEncounterPreviewActor_0`을 선택한다. 후속 자동 판정 변경으로 Edit Target은 제거됐으므로 모드 설정은 필요 없다.
3. CameraComponent의 Details → Camera Settings에서 Field Of View를 현재 값과 다른 유효한 값으로 변경하고 Enter를 누른다. 즉시 이전 값으로 돌아가지 않고 `/Game/DataAssets/Camera/DA_CameraPreset_Stage2`의 Camera.FOV도 같은 값이어야 한다.
4. Projection Mode를 Orthographic으로 변경한 뒤 Ortho Width도 변경한다. 모드·너비가 유지되고 CameraPreset의 대응 필드도 일치해야 한다. 확인용 수치는 임의 기획값으로 저장하지 말고 원래 값을 기록하거나 Undo로 복원한다.
5. 각 변경에서 Ctrl+Z/Ctrl+Y를 한 번씩 눌러 화면과 CameraPreset이 함께 복원·재적용되는지 확인한다. Refresh Preview를 눌러도 현재 원본값이 유지되어야 한다.
6. 원하는 최종값에서 File → Save All, 맵 재열기 후 값 유지 확인. 같은 세션에서 Actor Transform 대표 변경1회만 확인한다. 사용자에게 정상 확인을 받은 Slot·Unit 전체 검증은 반복하지 않는다.
7. 실패하면 선택한 CameraComponent/Actor 이름, 바꾼 FOV/Projection/OrthoWidth 항목과 입력 전후 값, Undo 여부를 전달한다. 이번 동작 확인은 아직 통과로 기록하지 않는다.

## 편집 모드 제거와 자동 원본 판정 (2026-09-21)

- 사용자 확정 요청으로 Edit Target을 제거했다. 앞선 실패 기록의 당시 모드값은 과거 근거로만 유지한다. 현재 사용에는 모드 전환이 없다.
- 변경 클래스는 ABattleEncounterPreviewActor 하나이며 h/cpp에서 EBattlePreviewEditTarget·EditTarget·EditingAsset과 관련 분기·표시 계산·속성 감시 항목을 제거했다. 새 클래스·폴더·Content 자산은 없다. 기존 폴더 구조와 Encounter 참조는 유지한다.
- Preview가 추적 중인 Slot Actor의 위치 변경은 SlotLayout, Unit Actor의 Transform은 UnitLayout, PreviewActor 위치·회전과 자신의 CameraComponent 렌즈 변경은 CameraPreset에 기록한다. 클래스만 비교하지 않고 소유 핸들의 객체 일치를 검사하므로 기존 맵 앵커를 잘못 기록하지 않는다.
- 슬롯 핸들은 항상 에디터에 표시된다. 원본 DataAsset 직접 편집도 기존 참조 변경 감지로 즉시 표시한다. Modify·Transaction·dirty·Undo, bUpdating 재진입 방지, 임시 핸들 수명·PIE 정리와 렌즈 알림 구독은 유지했다. 선택 감시 UI나 마지막 편집 자산 상태는 추가하지 않았다.
- Content·BP 배선·사용자 카메라/HUD 값은 변경하지 않았다. UENUM/UPROPERTY 제거 반영을 위해 Editor 종료 후 Development Editor / Win64 빌드·재오픈이 필요하다. BP 공개 함수는 바뀌지 않았으며 재배선은 없다. 맵·모듈을 새로 만들 필요 없이 기존 자산을 사용하고 Save All한다.
- 최소 수동 완료 조건: Stage2의 Preview Details에서 Edit Target/Editing Asset 제거와 슬롯 표시 확인 → 모드 없이 Slot/Unit/Camera를 차례로 편집해 각각 해당 원본만 변경되는지 확인 → FOV/Projection/OrthoWidth 유지 → 각 Undo/Redo → 원본 DA 직접 편집 즉시 표시 → Save All·맵 재열기 유지. 위의 정확한 자산·Actor·필드 절차를 사용하며 실행 성공으로 미리 기록하지 않는다.
- 검토11:39:58~11:40:19 KST, 구현11:41:21~11:42:53. 오류·재시도0회. Source 전체의 제거 식별자 참조가 없고 미추적 파일 포함 whitespace 정적 확인을 통과했다. 빌드·PIE·Data Validation·BP Compile은 수행하지 않았다. 노션 업무 완료 처리는 하지 않는다.
- 담당자 최종 변경분·문서 검토11:43:13~11:45:17 KST. 객체 일치 분기와 저장·guard 경계를 직접 확인하고 diff --check를 통과했다. 안내 문구의 '선택하면'을 '선택해 수정하면'으로 명확히 하는 수정 요청1회 후 저장을 확인했다. 도구 오류 재시도0회. 새 바이너리·수동 검증 대기는 별도다.

## Details Transform 드래그 갱신 수정 (2026-09-28)

- 사용자 보고: 부위 또는 유닛 배치를 Details에서 숫자 드래그로 바꿔도 카메라 미리보기에 반영되지 않는다.
- 확정 결함: Preview의 변경 알림은 RootComponent와 카메라 렌즈만 원본에 기록하고, 개별 부위 컴포넌트 변경은 무시했다. VisualDefinition 변경 때는 Transform만 수정해도 즉시 해당 Unit Actor를 파괴·재생성했다. Unit·Camera 이동의 원본 기록 뒤에는 별도 화면 갱신 요청도 없었다.
- 엔진 근거: UE5.8 `ComponentTransformDetails.cpp`는 숫자 드래그마다 Interactive 알림을 보내고 컴포넌트를 재등록한다. `MathStructProxyCustomizations.cpp:751`은 FTransform 자체 PropertyHandle로 알림을 보낸다. 전역 속성 알림은 재등록 완료보다 먼저 발생할 수 있다. 따라서 Interactive 알림 자체가 없는 문제로 판단하지 않는다.
- 한계: 실행 중 UnrealEditor가 없어 실제 화면 재현은 하지 않았다. 이전 대화의 “렌더 상태 손상이 확정 원인”이라는 설명은 확인된 사실로 취급하지 않는다. 이번 수정은 확인된 원본 기록 누락과 편집 중 객체 교체·화면 갱신 경계를 보완하며, 사용자 증상 해소는 아래 수동 확인이 필요하다.

### 확정 설계와 구현

1. 변경 클래스는 `ABattleEncounterPreviewActor`와 `ABattleUnitViewActor`다. 새 클래스·자산·폴더·의존성은 없다. 최종 파일 구조는 기존 `Battle/Encounter/BattleEncounterPreviewActor.h/.cpp`, `Battle/View/BattleUnitViewActor.h/.cpp`를 유지한다.
2. UnitView는 에디터 전용 C++ 함수로 실제 RuntimeParts의 컴포넌트 포인터를 VisualPartId에 대응시킨다. Preview는 소유 중인 유닛의 부위만 해당 VisualDefinition의 `Parts[].RelativeTransform`에 Modify·변경 통지·dirty 순서로 기록한다. 유닛 전체 배치는 기존 UnitLayout, 카메라는 CameraPreset 소유다.
3. Visual Parts의 RelativeTransform 변경은 기존 Actor·Component를 유지하며, 다음 Tick에 같은 원본을 사용하는 모든 Preview Unit의 상대 Transform을 적용한다. 부모 부위와 연결된 자식의 기존 attachment를 유지한다. 배열·ID·부모·Flipbook 같은 구조 변경만 기존 재생성 경로를 사용한다.
4. 원본 배치·구조 변경과 슬롯 이동의 Refresh를 기존 예약 플래그로 다음 Tick에 처리한다. Unit·Camera 이동은 전체 Refresh 없이 다음 Tick에 기본 에디터 뷰포트 다시 그리기를 요청한다. Undo/Redo는 기존 원본 Transaction과 복구 경로를 유지한다. 표시 적용에서는 Modify나 원본 대입을 하지 않는다.
5. 이번 수정에 필요한 MCP 자산·필드 설정은 없다. 기존 Encounter와 모듈을 사용한다. P03의 논리 SlotId와 월드 배치 분리 기획은 변경하지 않는다. 별도 모듈식 Preview 노션 업무가 특정되지 않아 페이지·상태는 수정하지 않았다.
6. 다음 작업은 작업자가 C++를 반영하고 아래 편집 확인 결과를 전달하는 것이다. 리플렉션·BP 공개 API가 바뀌지 않아 BP 재배선이나 별도 Compile은 필요하지 않다.

### 이번 변경의 최소 수동 확인

1. `Project_TAL`에서 작업 중 자산을 File → Save All로 저장하고 에디터를 닫는다. Visual Studio에서 `Project_TAL.sln`을 열고 Development Editor / Win64로 Project_TAL을 Build한다. 성공하면 프로젝트와 `/Game/TAL/Maps/Lvl_TAL_Stage2`를 다시 연다.
2. Outliner의 `BattleEncounterPreviewActor_0`을 선택해 카메라 미리보기의 고정 버튼으로 화면을 유지한다. 실제 Actor 이름이 달라졌다면 Outliner에서 `BattleEncounterPreviewActor` 타입으로 찾는다. 뷰포트 실시간 갱신도 켠다.
3. `Preview Unit Enemy 0`을 선택하고 Details → Transform의 Location·Rotation·Scale 숫자를 각각 한 번 드래그한다. 누르는 동안 화면이 따라오고 놓은 뒤 유지되어야 한다. `/Game/DataAssets/Layout/DA_UnitLayout_Stage2`의 Units에서 SlotId=Enemy 0 항목의 Relative Transform이 대응해야 한다. 배열 인덱스는 현재 SlotId를 읽어 찾으며 기존 순서를 가정하지 않는다.
4. 같은 유닛의 Details 컴포넌트 목록에서 실제 부위 FlipbookComponent를 선택하고 Transform의 Location·Rotation·Scale을 드래그한다. 부위와 붙어 있는 자손이 따라오며 선택이 유지되어야 한다. 사용 중인 VisualDefinition은 `/Game/DataAssets/Encounter/DA_Encounter_Stage2` → Enemy Visuals[0]의 돋보기로 찾는다. 그 자산의 Parts에서 동일 VisualPartId의 Relative Transform이 바뀌어야 한다. 다른 유닛이 같은 VisualDefinition을 참조하면 함께 바뀌는 것이 정상이다. 실제 부위 ID·외형 자산 경로는 현재 참조에서 확인한다.
5. 해당 VisualDefinition의 Parts → Relative Transform, UnitLayout의 Units → Relative Transform을 직접 숫자 드래그한다. 카메라 화면이 따라오고 Transform만 바꾼 유닛 Actor가 교체되지 않아야 한다. 원래 값은 확인 전에 기록한다.
6. 각 편집 경로에서 Ctrl+Z, Ctrl+Y를 한 번씩 눌러 원본 값과 화면의 복원·재적용을 확인한다. Undo 뒤 기존 복구 경로가 Actor를 다시 만들 수 있으므로 다음 편집 전 Outliner에서 다시 선택한다.
7. 기존 뷰포트 기즈모 Unit 이동과 PreviewActor의 CameraComponent → Camera Settings → Field Of View 변경을 각각 한 번 확인한다. 유닛이 사라지거나 카메라 값이 이전 값으로 돌아가지 않아야 한다.
8. 원하는 값을 정한 뒤 File → Save All, 맵 재열기로 유지 여부를 확인한다. 이번 변경은 에디터 편집 확인이므로 PIE는 필요 없다. 문제 발생 시 선택 객체·원본 자산·필드와 드래그 중/놓은 뒤/숫자 입력의 차이, Undo 순서를 기록한다.

### 확인과 시간 기록

- 구현자 정적 확인: `git diff --check`, 미추적 Preview h/cpp의 no-index whitespace 확인 통과. 빌드·자동화 테스트·PIE·BP Compile·화면 조작은 미실행이다. Content·맵·BP 저장값도 이번에는 변경하지 않았다.
- 담당자 최종 검토: 객체 포인터→부위 ID 대응, 원본 Modify 경계, Transform만 적용하는 분기, 다음 Tick 갱신과 공유 외형 적용, 기존 Undo 경로와 런타임 비영향을 직접 확인했다. 새 UPROPERTY/UFUNCTION은 없다.
- UTC 기준: 작업 시작09:14:34, 읽기 설계 검토09:14:58~09:52:53, 구현09:54:09~09:57:14, 담당자 최종 diff·문서 검토09:57:20~09:59. 설계 검색 경로 오류2회, 구현 검색 경로 오류2회는 실제 경로 확인으로 해결했다. 구현·패치 재시도0회. 에디터 연결은 필요 없으며 수동 빌드·화면 확인 대기는 별도다.

### 이번 수정의 GitHub 커밋 문구

Summary: Details 드래그의 부위 원본 기록과 Encounter 미리보기 갱신 수정

Description:
- Preview Unit의 실제 부위 컴포넌트를 VisualPartId에 대응시켜 원본 RelativeTransform을 기록한다.
- 부위 Transform 편집은 Actor와 컴포넌트를 유지하고 공유 외형에 다음 Tick으로 반영한다.
- 배치·구조 갱신을 속성 알림 이후로 옮기고 Unit·Camera 이동 후 뷰포트 다시 그리기를 요청한다.
- 정적 diff·whitespace 확인 완료. MCP 자산 설정은 없으며 C++ 빌드와 Details 드래그·Undo/Redo·저장 후 재열기는 작업자가 확인한다.
