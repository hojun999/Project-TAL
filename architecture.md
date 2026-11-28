# Project TAL 아키텍처

## 장산범 외형 교체의 적용 상태 (2026-10-01)

- `/Game/DataAssets/Encounter/DA_Encounter_Stage2`의 `EnemyVisuals[0]`을 TEST 외형에서 기존 `DA_P19_JangsanVisual`로 변경·저장했다. `[1]`도 같은 외형을 사용하며 두 슬롯은 기존 `UDA_Jangsan`의 7부위·AI·전체 HP/머리 HP 사망 규칙을 읽는다. 맵·배치·카메라 참조와 TEST/Origin 자산은 보존했다.
- 기존 꼬리 `j_tail`의 HP120·방어10·타격저항72·절단저항54·Layer1·몸통 양방향 연결은 실제 저장값을 유지하고 노션의 누락 설명만 보완했다. 작업자가 Texture7을 새 PNG로 재임포트했고 크기·MD5 일치를 조회했다. MCP로 Sprite7의 유효 영역·중심 피벗과 P19 부위 Transform·Focus를 저장했다. PPU5·기존 반전·부모·깊이·RenderLayer·Flipbook은 유지하며 새 알파7개의 저장 내용과 dirty=false를 확인했다. 화면 배치·선택·절단 검증은 아직 수동 확인 전이다. [교체 설계와 수동 인계](Docs/Design/TAL-Jangsan-Image-Replacement.md)에 실제 수치와 남은 검증을 기록한다.

## 모듈식 Encounter와 에디터 배치 미리보기 (2026-09-20)

- `UBattleEncounterDefinition`은 기존 Stage 맵, `UBattleSlotLayoutDefinition`, `UBattleUnitLayoutDefinition`, `UBattleCameraPreset`과 적 Visual 배열을 참조한다. Stage는 구조물·바닥·조명을 포함하는 기존 `UWorld`이며 별도 Stage 클래스는 없다.
- SlotLayout은 `SlotId`별 기준 위치만, UnitLayout은 같은 ID의 추가 위치·회전·크기를 저장한다. 맵 월드 좌표/cm 기준으로 `UnitRelative * TranslationOnlySlot`을 합성한다. 유닛 내부 파츠 Transform은 기존 `UUnitVisualDefinition`이 소유한다. 점유 슬롯 누락·중복·무효값에 대체값을 넣지 않는다.
- `BuildEnemyParticipants`가 기존 적 입력 배열을 만들고, 실제 아군 입력·배열 순서에 따른 SlotId·Runtime 상태는 기존 구조를 사용한다. `UBattlePresentation::InitializeEncounter`는 모듈 배치만 읽고 기존 `Initialize`는 앵커를 읽는다. 요청 검사·View 생성·실패 정리는 내부 공용 경로를 사용한다.
- `AttachCameraPreset`은 저장 카메라 위치·회전·렌즈를 적용한다. `ABattleCameraActor`는 원근 포커스 기준 폭만 계산하며 저장 pose를 재배치하지 않고, 복귀 시 저장 기본 구도를 사용한다. 기존 `AttachCamera` 자동 구도 경로는 유지한다.
- `ABattleEncounterPreviewActor`는 EditorOnly native 카메라이며 Slot/Unit/Camera 편집 대상의 DataAsset 원본을 기즈모·Details에서 수정한다. 변경/Undo 이벤트로 파생 표시를 갱신하고, 임시 앵커와 기존 UnitView를 사용한다. 원본은 dirty 처리하고 디스크 저장은 UE Save가 맡는다. 프리뷰는 PIE 직전 정리하고 종료 뒤 복구하며 Cook/복제에서 제외한다.
- 일반 속성 편집의 컴포넌트 재등록 때는 파생 핸들을 유지한다. Preview의 상속 BattleRotation은 읽기 전용이며 카메라 회전은 Actor Transform/CameraPreset에서 편집한다. EditTarget·EditingAsset은 제거했고, 소유 Slot 핸들→SlotLayout, Unit 핸들→UnitLayout, PreviewActor/CameraComponent→CameraPreset으로 변경 객체를 자동 판정한다. 슬롯은 항상 표시하고 원본 DataAsset 직접 편집도 감지한다. 2026-09-21 자동 판정 변경의 Editor 빌드·동작 확인은 아직 수행하지 않았다.
- CameraComponent 편집 중 임시 컴포넌트 해제에도 에디터 변경 구독을 유지한다. 기존 FOV·ProjectionMode·OrthoWidth 처리에서 CameraPreset을 먼저 기록하고 Refresh가 그 값을 표시한다. 구독 해제는 실제 Destroyed/BeginDestroy에서 수행한다. 작업자가 Transform·Slot·Unit 정상 동작을 확인했고, 렌즈 알림 누락 수정 후 Editor 빌드·동작 확인은 남아 있다.
- Details의 부위 컴포넌트 Transform은 UnitView의 실제 RuntimeParts 키로 VisualPartId를 찾아 VisualDefinition에 기록한다. 부위 Transform만 바뀌면 기존 Actor·Component를 유지하고 공유 외형의 상대 Transform을 다음 에디터 Tick에 적용한다. 배치·외형 구조 변경의 Refresh와 Unit·Camera 이동 후 화면 다시 그리기도 속성 알림이 끝난 다음 Tick에 처리한다. 표시 적용에서는 원본을 다시 수정하지 않는다.
- 에디터 의존성 `UnrealEd`는 editor 빌드에만 추가했다. 실행용 별도 StageRoot·Subsystem·배치 Provider·전용 Editor Module은 없다.
- PreviewActor의 Handle/Owner 이름 가림을 수정한 뒤 작업자가 Development Editor 빌드 성공을 보고했고 신규 native 클래스5개 반영도 조회했다.
- `/Game/DataAssets/Encounter/DA_Encounter_Stage2`, `/Game/DataAssets/Layout/DA_SlotLayout_Stage2`, `DA_UnitLayout_Stage2`, `/Game/DataAssets/Camera/DA_CameraPreset_Stage2`를 생성·저장했다. Stage2에 `BattleEncounterPreviewActor_0`을 배치하고 기존4 앵커의 위치/회전/크기, 아군 돌쇠/무사와 적 장산범2개 외형을 연결했다. 기존 앵커와 Stage1 맵은 보존했다.
- 카메라는 실제 Play 설정1280×720과 HUD0.3으로 Frame All Units를 적용했다. Perspective/FOV50/회전(-20,-50,0), 위치 약(-1610.633,1929.816,822.904)를 CameraPreset에 저장했다. 네 자산·Stage2·Debug BP 총 여섯 패키지 Save와 dirty=false, 변경 필드·참조·BP 핀을 재조회했다.
- Debug BP의 P18 참가자 입력, P20 모듈 View 생성, P22 초기 선택 후 저장 카메라 연결 분기를 편집·저장했다. 한글 DSL 도구 제한으로 개별 노드 도구를 사용했고 에이전트의 별도 Compile은 없었다. 작업자의 BP Compile·Save 완료 확인 뒤 2026-09-21 Stage2 `BP_EquipmentStateDebug_C_0.stageEncounter`만 DA_Encounter_Stage2로 지정했다. 맵 Save·참조 재조회·dirty=false, CDO None 유지와 Stage1 무변경을 확인했다. 런타임 참조 연결까지 끝났으며 PIE·Undo/화면 동작의 수동 확인은 남아 있다. 정확한 저장값·핀 근거·수동 절차는 [설계 및 인계 문서](Docs/Design/TAL-Modular-Encounter-Preview.md)에 있다.

## Stage2 원근 구도와 피해 숫자 (2026-09-18)

- `ABattleCameraActor`는 기존 직교 기본값을 유지하며 Perspective일 때 View Bounds 8개 꼭짓점의 깊이·수평 FOV·화면비·하단 HUD 영역으로 필요한 거리를 계산한다. 기존 포커스·복귀 위치 보간을 재사용한다. 화면비는 기존처럼 초기화 시 읽는다.
- 기존 `BP_EquipmentStateDebug`의 `UsePerspectiveBattleCamera`는 기본 false이며 Stage2 인스턴스만 true다. `ConfigureBattleCamera`가 기존 카메라 생성과 AttachCamera 사이에서 Perspective·FOV50·회전(-20,-50,0)을 적용한다. Stage2에는 기존 Plane·그레이 그리드 재질의 2000×1600cm 바닥을 저장했다. Stage1 맵은 변경하지 않았다.
- `UBattleRuntime::OnDamageReported`는 직접·Connected·무력화 분산·손상 분산·출혈·절단 추가 피해의 기존 정산 수치를 HP/상태 변경 전에 전달한다. 기존 `OnUnitHit`과 게임플레이 계산은 유지한다. `UBattlePresentation`은 숨긴 부위도 포함한 View Bounds 상단 위치를 HUD에 값으로 복사한다.
- `UBattleHUDWidget`은 숫자 배열과 기존 NativeTick/NativePaint로 화면 투영·중첩 간격·상승·페이드·소멸을 처리한다. 직접/출혈/절단은 28, Connected/분산은 기본 배율0.65의 작은 글자다. View 제거와 입력 종료 뒤에도 이미 표시한 숫자는 수명을 마치며 HUD 제거/새 전투에서 정리한다. 새 Actor·Widget 클래스·Content 자산은 없다.
- 코드 diff와 BP/Stage2 저장값 재조회를 확인했다. BP 연결 반영 Compile만 수행했으며 새 C++ 빌드·PIE·자동화 검증은 미실행이다. 세부 설정·수동 절차·작업 기록은 [설계 및 인계 문서](Docs/Design/TAL-Stage2-Perspective-And-Damage-Numbers.md)에 있다.

## 네임드 검증 콘텐츠의 공용 코드 (TAL-P24)

- `UBattleRuntime::BuildSkillExecutionPlan`은 각 직접 Hit 직전의 무력화·손상 상태로 20%·75% 분산을 계획한다. 직접 피해·상태이상 뒤 Connected와 분산을 별도 배열로 순차 적용하고 두 결과를 `SecondaryResults`에 기록한다. Blunt/Slash와 모든 기존 대상 모드가 같은 경로를 사용한다. 이번 적중으로 기점이 절단되면 두 2차 경로를 생략한다.
- `UUnitVisualDefinition`의 `DisabledTint`·`DamagedTint`는 기본 White이며 유한 RGB0~1·완전 검정 제외·Alpha1을 검증한다. `ABattleUnitViewActor::RestoreVisualPart`가 상태 그림과 색을 함께 복원한다. 기존 Hit/Action 종료·절단 숨김 흐름을 재사용한다.
- 기존 P10/P19 자동화 코드에 분산 중복·경계와 상태 색 검증·복원 사례를 보강했다. 이번 빌드·자동화·에디터 실행 검증은 수행하지 않았다. 실제 구현과 남은 수동 작업은 [P24 문서](Docs/Design/TAL-P24.md)에 기록한다.
- MCP로 `DA_Skill_Jangsanbeom_Claw/Bite/Mimic`을 생성하고 기존 `UDA_Jangsan`의 부위·저항·연결·출혈·타입 배율과 AIActionOptions3개를 저장했다. AI Weight는 할퀴기45(한앞발30)/깨물기35/모방20이다. 기존 장산범 Visual에 DisabledTint0.85/DamagedTint0.65(선형RGB, Alpha1)를 저장했다. 변경5자산의 재조회 일치·dirty=false를 확인했다.
- `BP_EquipmentStateDebug:P23AdvanceTurn`의 기존 BeginCurrentActivation 성공→Enemy 분기→RunEnemyActivation→다음 차례 연결과 선택 Material의 VertexColor→Custom.Tint 연결을 MCP로 확인했다. BP·Material을 중복 수정하지 않았다.

## 플레이어 검증 콘텐츠 (TAL-P23)

- 기존 `BP_EquipmentStateDebug`가 돌쇠·무사의 기본 공격과 스킬 3개씩을 소유하고, HUD의 스킬·방어·대기 ID 이벤트를 공용 Runtime 실행과 차례 진행에 연결한다. UnitDefinition에 스킬 목록이나 새 장비 시스템을 추가하지 않는다. 두 유닛은 각각 봉·칼과 부위별 방어구 6개를 독립 Equipment Snapshot으로 사용한다.
- `UBattleHUDWidget`은 `OnSkillRequested`와 `OnBasicActionRequested`를 전달한다. `UBattlePresentation::HighlightSelection`은 카메라 포커스와 별도로 선택 GUID·부위를 관리하고 선택 변경·절단·사망·종료·View 파괴·Shutdown 때 정리한다. `ABattleUnitViewActor`는 `UUnitVisualDefinition::SelectedPartMaterial`을 해당 파츠에 적용한다.
- HUD는 공격 ID·선택 당시 행동자·라운드를 보관한다. 기존 즉시 공격 버튼과 별도로 공격을 선택하고, 확정 대상은 기존 `UBattleTargetingController`가 보관한다. 부위 클릭은 대상만 확정하며 F 눌림은 두 선택으로 기존 공격 이벤트를 보낸다. 차례 변경·종료 시 공격 선택을 해제한다.
- HUD의 전투용 InputComponent는 F·왼쪽 클릭을 연결하고 하위 이동 입력을 막는다. 매 프레임 현재 카메라 광선과 View의 현재 Sprite 평면을 조회하고, VisualDefinition에 저장된 원본 알파가 기본 재질 컷오프를 통과한 가장 가까운 적 부위를 찾는다. 투명 여백은 다음 부위로 통과한다. 호버는 임시 강조만 바꾸고 이탈 시 확정 강조를 복원한다. 버튼·스크롤·텍스트 입력 위 마우스와 텍스트 편집 중 F는 실행하지 않으며 종료 시 입력 Component를 제거한다.
- `UUnitVisualDefinition::PreSave`는 연결된 Sprite의 원본 영역 알파와 좌표 변환을 저장한다. 실행 중에는 저장 데이터만 읽는다. 마스크 누락은 초기화 경고·해당 부위 선택 불가로 처리한다. 2026-09-17 새 코드의 에디터 반영을 로그로 확인했고 기존 Visual 3개 마스크를 MCP로 생성·저장했다. 실제 호버·클릭 확인은 작업자에게 인계했으며 상세 근거는 P23 문서에 있다.
- 장산범은 사용자 Texture 7개를 Sprite·정지 Flipbook 7개로 조립한다. 별도 `j_tail`을 포함한 Gameplay/Visual 7부위를 연결하며 선택 부위에 보라색 `#A040FF`, 원본 기준 4픽셀 외곽선을 표시한다. 절단 시 해당 파츠를 숨긴다. 돌쇠·무사의 기존 도형 표현을 재사용한다.
- 장산범의 기존 시각 Transform·깊이를 참조 그림에 맞춰 조정했다. Sprite7은 사각형 RenderGeometry를 유지하고 ShrinkWrapped·Use3DPhysics·두께0.2의 윤곽 충돌을 사용한다. Flipbook7은 FirstFrameCollision이며 View는 QueryOnly/채널Ignore 상태에서 부위별 직접 Trace를 사용한다. 닫힌 투명 구멍까지 픽셀 단위로 일치하는 판정은 아니다.
- 기존 Stage1은 아군2/적1, Stage2는 아군2/적2를 표시한다. Stage2 Ally0/1 Anchor는 `(-528.530,-141.413,-32)`/`(-191.470,141.413,-32)`, Enemy0/1은 `(191.470,-141.413,0)`/`(528.530,141.413,0)`이며 적 yaw180·scale0.85를 유지한다. 같은 진영을 카메라 화면 가로축으로 440cm 간격 배치하여 진영 안의 깊이차를 제거했다. 적 AI 데이터와 기존 차례 연결은 P24에서 저장·조회했고 정식 Stage 진입·결과 반환은 후속 업무 범위다.
- 실제 자산·검증 결과와 남은 화면 확인은 [P23 문서](Docs/Design/TAL-P23-Player-Validation.md)에 기록한다.

## 부위 선택과 카메라 (TAL-P22)

- `Battle/Targeting/BattleTargetingController.h/.cpp`의 `UBattleTargetingController`가 선택 GUID·부위 ID와 GUID별 마지막 성공 선택을 보관한다. 최초 `InitialTargetPartId`, 무효 시 정의 배열 순서의 비절단 핵심 → 비핵심·비보호·비절단 → Unit-only 선택을 사용한다. 생존·부위·보호 상태는 기존 Runtime에서 읽고 공격은 기존 P11 검증으로 처리한다.
- `Battle/Camera/BattleCameraActor.h/.cpp`의 `ABattleCameraActor`는 직교 기본값과 원근 구도를 지원하는 native 카메라다. View Bounds·화면비·하단 HUD 30%로 구도를 계산하며 직교는 위치·폭, 원근은 고정 FOV에서 위치·거리를 보간한다. native 기본 회전은 `(0,-50,0)`이며 거리1500cm·최소폭1200cm·여백120cm·부위혼합0.25·확대0.9·포커스0.20초·복귀0.25초다. Stage2 전용 원근 설정은 위 항목과 같다.
- 기존 Runtime 준비 알림이 공격자와 실제 대상 GUID·Part ID를 전달한다. Presentation은 기존 P20 Focus와 공격자 View의 재생 완료·취소를 사용해 포커스·복귀를 연결한다. 이전 요청 구독을 해제하며 재생 거절·View 파괴·전투 종료에도 복귀한다.
- 기존 `/Game/Debug/BP/BP_EquipmentStateDebug`가 선택 객체와 런타임 생성 카메라를 소유한다. 실제 화면 크기 준비 전에는 next-tick TimerHandle 하나로 기다리고 EndPlay 첫 단계에서 취소한다. 종료 시 기존 ViewTarget·커서를 복원하고 현재 전투 맵의 GameOnly 입력으로 돌아간다. 새 Content 자산은 없다.
- HUD는 읽기 값의 적·비절단 부위 버튼과 기본공격 ID 이벤트를 제공한다. 기존 텍스트·진행 바는 유지하며 절단 부위는 선택 버튼에서 제외한다. 기본 Slate 버튼의 값 전달을 재사용하고 `SlateCore` 모듈을 직접 링크한다.
- Stage1/2 실제 입력·GUID별 기억·보호 차단·카메라 복귀, 선택/카메라 임시 자동화, 기존 P10/P20, 기존 P18 적0 경로, BP 저장 재조회와 자산6개 Data Validation을 통과했다. 임시 검증 파일 삭제 후 최종 Editor 빌드도 통과했다. 2026-09-17 작업자가 가독성·조작감 확인을 완료하여 TAL-P22의 모든 완료 조건을 충족했다. 상세 근거·로그 한계·재현 안내는 [P22 문서](Docs/Design/TAL-P22-Targeting-And-Camera.md)에 있다.

## 최소 전투 HUD (TAL-P21)

- `Battle/UI/BattleHUDTypes.h`는 UObject 참조 없는 표시 값을 정의한다. `UBattleHUDLibrary`가 기존 Runtime 조회·GUID·부위 ID·후보 스킬을 `FBattleHUDFrame` 복사본으로 바꾸고 실제 실행 결과를 피드백 문구로 변환한다.
- `UBattleHUDWidget`은 표시 값·텍스트·진행 바와 선택 입력을 소유한다. P23 월드 입력 동안 Runtime·Presentation·Targeting 참조를 보관하고 ID 이벤트로 공격 요청을 전달한다. 현재 차례/AP·아군 HP·선택 적/부위·파괴 누적·순서/속도·행동 불가·Snapshot을 스크롤 영역에 표시한다.
- `UBattleRuntime::QuerySkillAvailability()`는 기존 실행 계획과 행동 실패 원인을 재사용한다. `GetSkillAttackType()`과 실제 실행은 맨손/모방 타입 결정 함수를 공유한다. 선택 타입 우선, 파괴 불가·미선택 시 누적/Threshold 최대, 동률 타격 규칙을 표시에 사용한다.
- 기존 `/Game/Debug/BP/BP_EquipmentStateDebug`가 native Widget을 전투 시작 전에 생성한다. P22 연결 뒤 `P21RefreshHUD`는 현재 GUID·실제 선택 적/부위 ID·후보 스킬·실제 결과를 공급한다. EndPlay에서 입력·카메라를 정리하고 Widget·Presentation을 종료한다. 새 Content 자산은 없다.
- Editor 빌드·HUD 임시 자동화·기존 P10 회귀·BP Compile/Save·Data Validation·Stage2 NullRHI PIE를 검증했다. 실제 화면 가독성은 아직 수동 확인이 필요하다. 상세 결과와 재현은 [P21 문서](Docs/Design/TAL-P21-Minimal-Battle-HUD.md)에 기록한다.

## 전투 View 연결 (TAL-P20)

- `Battle/View/BattlePresentation.h/.cpp`의 `UBattlePresentation`이 Runtime ID별 View Registry, 슬롯·정의 선검증, Deferred Spawn, 초기 부위 상태 적용과 Focus 조회를 제공한다. 입력·실패 값은 `BattlePresentationTypes.h`에 있다.
- `UBattleRuntime`은 공격 준비·피격·부위 상태·사망·최초 전투 종료를 ID 기반 Delegate로 알린다. Presentation과 View는 게임플레이 상태를 수정하지 않는다.
- 전투 결과는 즉시 확정하고 Presentation은 진행 중인 Death가 끝난 뒤 자체 생성 View를 정리한다. 명시적 Shutdown과 외부 Actor 파괴 처리도 구현돼 있다.
- 기존 `BP_EquipmentStateDebug`가 Runtime과 Presentation을 보관한다. Runtime 생성 → 실제 GUID별 Spawn 요청 → Initialize·IsReady 성공 → P22 선택·카메라 입력 초기화 순서이며 EndPlay에서 Shutdown한다. `P20EnemyCount=0`은 기존 P18 자동 공격 경로를 유지하고 Stage1/2 인스턴스는 각각 1/2다.
- Stage1의 View 3개와 Stage2의 View 4개, 같은 장산범 정의의 독립 GUID·View, Focus와 Death·EndPlay 정리를 PIE에서 확인했다. 설정·검증 근거는 [P20 문서](Docs/Design/TAL-P20-View-Binding.md)를 참조한다.

## 2.5D 유닛 표현 (TAL-P19)

- 상세 입력값·검증·재현: [TAL-P19 문서](Docs/Design/TAL-P19-Unit-View.md).
- `Battle/View/UnitVisualTypes.h`와 `UUnitVisualDefinition`은 시각 파츠 ID·게임플레이 매핑·부모 계층·상대 변환·6종 Flipbook·대표 Focus를 정의한다. 기존 `UUnitDefinition`을 정적으로 참조하고 양쪽 `VisualPartIds` 일치, 부모 순환, 유효한 재생 길이와 대표 Focus를 공통 검증한다.
- `ABattleUnitViewActor`는 외부 GUID·정의·SlotTransform으로 한 번 초기화한다. 단일 `UPROPERTY` 맵이 복수 `UPaperFlipbookComponent`를 보관한다. 생성 후 계층을 연결하며 Actor Tick·충돌 없이 고정 Facing을 유지한다. Runtime 참조와 전투 상태 쓰기 경로는 없다.
- 상태 입력은 Normal/Disabled/Damaged를 표시한다. 절단은 직접 매핑과 전체 시각 자손을 영구 숨기되 게임플레이 상태는 변경하지 않는다. 명시 대표 Component의 월드 Focus를 반환하며 없거나 숨겨지면 Identity와 실패를 반환한다.
- 일회성 표현은 사망 > 피격 > 공격 순서로 하나만 재생한다. 공격/피격 뒤 최신 상태를 복원하고 사망은 마지막 프레임을 유지한다. 수락한 명령은 완료 또는 취소를 한 번 알린다. 정상 완료 콜백의 다음 재생은 허용하고 교체 취소 중 재진입은 거절한다.
- `/Game/TAL/Debug/UnitView`의 임시 도형 자산16개와 기존 유닛 정의3개 매핑으로 돌쇠6·무사7·장산범6 파츠를 검증했다. 모두 MaskedUnlit·RenderLayer0이며 비제로 Layer의 겹침 정렬은 검증 범위가 아니다.
- 기존 `L_For_Debug`의 Simulate 월드에 직접 주입하여 3종 표시·상태 색·1:N 절단을 확인했다. 새 BP/맵이나 영구 배치 View는 없다. 최종 Editor 기본 DLL 빌드 및 P10/P15/P16/P19 자동화4개가 통과했다.

## 전투 진입 장비 Snapshot (TAL-P18)

- 상세 설계·설정·검증: [TAL-P18 문서](Docs/Design/TAL-P18-Equipment-Snapshot.md).
- `FBattleParticipantInput`은 아군의 `PartyEquipmentState`와 `CharacterId`를 전달한다. `StartBattle()`은 같은 파티의 Inventory를 한 번 읽고 등록 정의·캐릭터 ID·복원 Stage ID를 검사한다. 외부 Snapshot 입력은 없으며 하나라도 실패하면 전체 초기화를 취소한다.
- `Battle/Equipment/EquipmentSnapshotBuilder.h/.cpp`의 일반 C++ `FEquipmentSnapshotBuilder`가 소유 Instance·장착 슬롯·Definition·허용 클래스를 검증하고 `bool + OutSnapshot + OutError`로 완성된 값만 반환한다. 상태·객체 참조나 별도 결과 관리자를 소유하지 않는다.
- `FEquipmentSnapshot`은 무기 Instance/Definition ID·Class·AttackType·피해/명중 보정·복사된 운용 Profile·부위별 방어 Map을 가진다. 각 `FBattleUnitRuntime`이 값 복사본을 소유한다. 전투 중 Inventory·Character Equipment State·장비 Definition을 재조회하지 않으며 다음 진입에서 새 값을 복사한다.
- `UUnitDefinition::EquipmentSlotPartIds`는 신체 6개 슬롯을 실제 Part ID에 대응한다. 잘못된 슬롯·없는 부위·중복 부위를 거절한다. 방어는 피격자의 기본/Override 방어에 해당 부위 Snapshot 방어를 더한다.
- 아군 무기 기본공격과 요구 무기 클래스가 있는 스킬은 Snapshot으로 기존 클래스 검사·P17 운용을 수행한다. P17이 선택한 팔의 P12/P13 보정을 한 번 사용하고 장비/운용 값을 P08/P09에 전달한다. 적 행동·모방은 무기 보정에서 제외한다.
- 무기 없는 아군은 기본공격만 허용한다. 오른팔→왼팔 중 비절단 팔마다 한 번 공격하며 해당 팔의 상태·골절을 그 타격 명중에만 반영한다. Single·Blunt·스킬명중0·필중false·적중 직접피해1·골절1%·출혈0%이며 AP+2와 차례당1회는 행동 전체에 한 번 적용한다. 실제 해결 Context를 모방 기록에 저장하며 모방은 기존 자기 몸 상태와 피해×0.8 규칙을 유지한다.
- 승인된 기본공격 자산은 `/Game/DataAssets/SkillDefinition/Active/DA_Skill_StaffBasicAttack`(`staff_basic_attack`), `DA_Skill_SwordBasicAttack`(`sword_basic_attack`)이다. 무기2종 일반명중0·피해배율1, 방어구6종 해당 부위 방어+5와 두 아군 슬롯 맵을 저장했다.
- 기존 `PartStateResolver.cpp` 자동화에 Snapshot 독립성·갱신·실패 경계·실제 무기/방어/맨손/모방 검증을 추가했다. 기존 장비 정의·파티 상태 자동화와 함께 3/3 통과했고 Editor/Game 빌드와 대표 PIE를 검증했다. 실행 명령·로그 한계는 상세 문서에 기록한다.

## 무기 운용 계산 (TAL-P17)

- 상세 설계·검증·인계: [TAL-P17 문서](Docs/Design/TAL-P17-Weapon-Operation.md).
- `Battle/Equipment/WeaponOperationResolver.h/.cpp`의 일반 C++ `FWeaponOperationResolver`는 Profile과 유닛의 정의·부위 Runtime을 읽어 Normal → Minimum → Alternative 순으로 운용을 판정한다. 절단만 부위 개수에서 제외하며 잘못된 활성 ID는 오류, 양팔 절단은 정상 Unavailable 결과다.
- `FWeaponOperationResult`는 상태·선택 부위 ID·피해 배율·명중 보정만 반환한다. 객체나 실행 상태를 보관하지 않는다. Blueprint 공개 API는 없다.
- `FWeaponOperationProfile::Validate()`를 Definition 검증과 Resolver가 함께 사용한다. 기존 필드·검증 규칙을 유지하며 비활성 Alternative 잔여값은 무시한다.
- `SkillExecutionTypes.h`에서 선언하고 `BattleRuntime.cpp`에서 구현한 `CalculateBodyStateModifiers()`가 지정한 비절단 부위의 최악 상태·골절 보정을 한 번 계산한다. 기존 스킬 검증은 UsageParts를 전달하며 최소 개수·타격 수·모방 정책은 호출부가 유지한다.
- P17 자동화는 선택 운용 팔을 이 공통 함수에 전달하고 P09의 운용·몸 상태 입력을 결합한다. P18은 실제 아군 무기 실행에 Snapshot의 Profile과 장비 값을 공급하고 선택 운용 팔을 공통 몸 상태 함수에 연결한다.

## 인벤토리·장착 상태 (TAL-P16)

- 상세 구현·검증·남은 작업: [TAL-P16 문서](Docs/Design/TAL-P16-Inventory-Equipment-State.md).
- `Equipment/PartyEquipmentState.h/.cpp`의 `UPartyEquipmentState`가 파티 소유 장비와 캐릭터별 장착 상태를 단독으로 수정한다. `EquipmentStateTypes.h`는 인벤토리·캐릭터 상태·명령 결과·실패 사유를 정의한다.
- `FPartyInventory.Equipment`는 GUID와 장비 Definition 참조를 보관한다. `FCharacterEquipmentState`는 캐릭터 GUID, 등록 시 고정한 UnitDefinition 참조, 슬롯별 장비 GUID를 보관한다. 내부 상태와 정의 참조는 `UPROPERTY`로 추적된다.
- `CreateAndAddEquipment()`는 P15 인스턴스 생성 함수를 재사용하고, C++ `AddEquipment()`는 무효·중복 인스턴스를 거절한다. `RegisterCharacter()`는 유효한 GUID·정의를 한 번 연결하며 중복 등록으로 정의를 바꾸지 않는다.
- `TryEquip()`은 소유·정의·클래스·슬롯·중복 검사를 통과한 뒤 슬롯만 변경한다. `AlreadyEquipped`와 `EquippedByOtherCharacter`를 구분한다. `TryUnequip()`은 슬롯 연결만 제거하며 소유 장비는 유지한다.
- `GetInventory()`와 `GetCharacterState()`는 복사본을 반환한다. 전투 Runtime과 별개 UObject다. P18이 CharacterId를 전투 ID와 연결하며 GameInstance 보관·맵 전환 유지는 구현하지 않았다.
- Editor/Game 빌드와 `ProjectTAL.P15.EquipmentDefinition`, `ProjectTAL.P16.PartyEquipmentState` 자동화 2개가 통과했다. 검사는 기존 `EquipmentDefinition.cpp`에 있다.
- `/Game/Debug/BP/BP_EquipmentStateDebug`의 BeginPlay가 상태 객체 생성, 두 캐릭터 GUID 1회 저장·등록, 봉·칼 생성·소유 등록·MainHand 장착, 조회 복사본 갱신을 실행한다. 기존 `EquipmentState`, `DolsoeEquipment`, `MusaEquipment`, `DolsoeCharacterId`, `MusaCharacterId`, `StaffInstance`, `SwordInstance` 7개 변수를 유지한다.
- P18의 `P18RunBattleDebug`, `P18ExecuteRepresentativeAttack`은 기존 장착 완료 뒤 두 아군과 장산범으로 seed1 전투를 시작하고 실제 활성 ID에 맞는 기본공격을 실행한다. 추가 변수는 `P18BattleRuntime`, `P18DolsoeRuntime`, `P18MusaRuntime`, `P18AttackResult`, `P18BattleStarted`, `P18AttackExecuted`, `P18EnemyRuntimeId`다. 별도 디버그 C++·새 BP·새 맵은 없다.
- `/Game/TAL/Maps/L_For_Debug`에는 `BP_EquipmentStateDebug_C_0` 한 개가 배치되어 있다. BP Compile·BP/맵 저장 후 dirty=false를 확인했고, PIE의 두 캐릭터와 장비 GUID·정의·MainHand 대응 및 Details 화면 표시를 검증했다. 개발용 입력은 게임 초기 지급 구성이 아니다.
- P18 대표 PIE에서도 두 독립 Snapshot과 캐릭터 ID를 조회했다. 무사의 `sword_basic_attack`은 명중85/Roll44로 적중해 `j_body`에 최종15·AP+2를 반환했다. 기존 TopDownController의 별도 빈 배열 오류는 P18 결과와 구분한다.

## 장비 데이터 (TAL-P15)

- 상세 설계·검증·에디터 인계: [TAL-P15 노션 업무](https://app.notion.com/p/3b77cdeaf1ce813abf68fc954e261bdb).
- `Equipment/EquipmentDefinition.h/.cpp`의 `UEquipmentDefinition` 하나가 무기와 방어구의 정적 값을 소유한다. 공통 `EquipSlot`은 MainHand와 신체 6개 슬롯을 구분하며 타입에 맞는 데이터만 검사한다.
- `Equipment/EquipmentTypes.h`는 장비 타입·슬롯, 무기·방어구 값, 정적 운용 프로필, `FEquipmentInstance`를 정의한다. 인스턴스 생성은 Definition 검증 후 GUID와 Definition 참조만 반환한다.
- `UUnitDefinition`의 허용 무기·방어구 클래스 목록은 빈 배열을 허용하고 배열 내부 None·중복을 거절한다. `USkillDefinition::IsWeaponClassAllowed()`는 요구 클래스가 없거나 전달된 클래스와 같을 때 true를 반환한다.
- 장비는 스킬·소유자·장착 상태를 보관하지 않는다. 클래스 비교는 전달된 값만 검사하며 P18 전투 실행이 Snapshot의 무기 클래스를 공급한다. 전투 계산은 원본 장비 대신 Snapshot 값을 읽는다.
- 에디터 Data Validation과 인스턴스 생성은 같은 `ValidateDefinition()`을 사용한다. 개발 자동화 검사는 `EquipmentDefinition.cpp`에 포함되어 있다.
- 실제 자산 루트는 `/Game/DataAssets`다. `EquipmentDefinition/Weapon`에는 `DA_Equipment_Staff`, `DA_Equipment_Sword`, `EquipmentDefinition/Armor`에는 머리·몸통·좌우 팔·좌우 다리의 `DA_Armor_*` 6개가 있다.
- `UnitDefinition/Ally/UDA_Dolsoe`는 `staff`, `UnitDefinition/Ally/UDA_Musa`는 `sword`를 허용한다. 두 유닛은 방어구 클래스 `head`, `torso`, `right_arm`, `left_arm`, `right_leg`, `left_leg`를 허용한다. 적 정의는 `UnitDefinition/Enemy/UDA_Jangsan`이다.
- `SkillDefinition/Active/DA_Skill_HorizontalSlash`는 `sword`를 요구한다. 장비·스킬·유닛은 클래스 ID와 실제 부위 ID로 연결하며 폴더 이름으로 판정하지 않는다.

## 전투

- 정적 정의: `UUnitDefinition`, `FPartDefinition`, `FDeathConditionDefinition`
- 스테이지 간 유지 상태: `FStageUnitState`, `FStagePartState`
- 전투별 상태: `UBattleRuntime`이 아군과 적군의 `FBattleUnitRuntime` 배열인 `Allies`, `Enemies`를 소유한다.
- 실행 중 식별자: 각 참가자는 `UnitInstanceId`로 구분한다.
- 상태 변경: 외부 시스템은 `UBattleRuntime`을 통해 변경을 요청하며, 실행 중 배열을 직접 수정할 수 없다.

### 전투 세션

`FBattleParticipantInput[]`
→ `UBattleRuntime::StartBattle()`
→ 서로 분리된 `Allies`, `Enemies` 실행 상태
→ `EBattlePhase::InProgress`
→ 검증을 거친 실행 상태 변경
→ `UBattleRuntime::EvaluateBattleResult()`
→ `Victory`, `Defeat`, `Invalid` 중 하나
→ 저장된 `FBattleEndResult`

- `UBattleRuntime`은 참가자, 전투 단계, 전투 결과를 단독으로 소유한다.
- 참가자 초기화에 실패하면 전투 세션 전체를 초기 상태로 되돌린다.
- 사망한 유닛은 실행 상태 배열에 남지만 행동할 수 없다.
- 전투 종료 시 스테이지 간 유지할 유닛 상태만 내보내고, 이후 상태 변경을 막는다.
- 라운드 순서는 `UBattleRuntime` 내부의 P05 상태가 소유한다. 외부 제어 코드는 차례 진행을 요청하며, 인공지능·화면 표현·사용자 인터페이스·스테이지 전환은 각각 외부 시스템에서 처리한다.

### 배치 (TAL-P03)

- `Battle/Placement/BattleSlotTypes.h`: `EBattleSide`와 `FBattleSlotId`(`Side` + `Index`)를 정의한다.
- `FBattleUnitRuntime::SlotId`만 유닛과 슬롯의 연결을 저장하며, 별도의 배정 배열은 두지 않는다.
- `UBattleRuntime`은 각 진영의 입력 순서대로 슬롯을 배정하고 읽기 전용 조회 함수 `GetSlotId()`를 제공한다.
- `Battle/Placement/BattleSlotAnchor.h`: `ABattleSlotAnchor : ATargetPoint`가 레벨에 속한 `SlotId`와 액터 위치·회전·크기를 제공한다.
- `UBattleRuntime`은 논리적인 슬롯을 소유하고 레벨은 월드 배치를 소유한다. `UBattleRuntime`은 월드나 `ABattleSlotAnchor`를 참조하지 않는다.
- 앵커 맵 검사는 현재 불러온 월드 안에서 잘못되거나 중복된 `SlotId`를 거부한다.
- `Content/TAL/Maps/Lvl_TAL_Stage1.umap`에는 `Ally 0`, `Ally 1`, `Enemy 0` 앵커가 있다.
- `Content/TAL/Maps/Lvl_TAL_Stage2.umap`에는 `Ally 0`, `Ally 1`, `Enemy 0`, `Enemy 1` 앵커가 있다.
- P05는 슬롯 순서를 사용한다. P20은 `SlotId`와 앵커를 연결하여 화면용 액터를 생성한다.
- 사망하거나 전투를 마친 유닛의 실행 상태에는 `SlotId`가 남지만, 스테이지 간 유지 상태로 내보내지는 않는다.

### 부위 (TAL-P04 구현 및 검증 완료)

- `Battle/Parts/PartRuntimeTypes.h`: 공격 종류, 부위 상태 열거형과 `FPartTypeDefinition`을 정의한다.
- `UUnitDefinition`은 정적 부위 정보, 유닛의 공격 종류별 배율, 명시적으로 선택한 `InitialTargetPartId`, 사망 조건을 소유한다.
- `FPartDefinition`은 `DefenseOverride`, `AttackTypes`, `ConnectedPartIds`, `ConnectionCoefficient`, `SeveredDependentPartIds`, `HorizontalLayer`, `VisualPartIds`, 기본 보호 여부를 소유한다.
- 직접 연결은 양쪽 부위에 각각 명시한다. 절단 영향 관계, 화면 표시 부모, 가로 배치 층, 화면 표현 연결은 서로 다른 관계로 관리한다.
- `UUnitDefinition`은 공통 정의 검증, 에디터 선택 항목, 읽기 전용 정적 조회 기능을 제공한다.
- `IsDataValid()`와 전투 초기화는 같은 `ValidateDefinition()`을 호출한다. 잘못된 참조는 자동으로 고치지 않고 거부한다.
- `UBattleRuntime`은 유닛마다 독립된 `FBattleUnitRuntime::Parts` 값을 만들고 소유한다. 실행 중 부위 값은 모두 이 객체를 통해 변경한다.
- `FPartRuntime`과 `FStagePartState`는 정수 HP, `EPartState`, `Blunt`와 `Slash`의 정수 누적값을 저장한다.
- 새 부위는 최대 HP, `Normal`, 누적값 0으로 시작한다. 스테이지 상태를 복원할 때 값이 없거나 잘못되었으면 자동으로 고치지 않고 거부한다.
- `GetPartRuntime()`은 복사본을 반환한다. 부위 상태와 누적값은 전투 진행 중에만 `UBattleRuntime`을 통해 변경할 수 있다.
- 흐름: 검증된 `UUnitDefinition` + 선택적인 `FStageUnitState` → 유닛별 `FPartRuntime` → 전투 종료 시 `FStagePartState`
- P09는 피해 계산, P10은 부위 상태 변경을 담당한다. P19와 P22는 안정적인 ID와 읽기 전용 상태를 사용해 화면 표현과 대상 선택을 처리한다.

### 라운드와 행동 순서 (TAL-P05 구현 및 검증 완료)

- `UBattleRuntime`은 계속해서 단독 소유자이며, `FBattleRoundState`와 전투마다 `RandomSeed`가 지정된 `FRandomStream`을 가진다.
- `Battle/Turns/BattleTurnTypes.h`는 `FRoundOrderEntry`와 `FBattleRoundState`를 정의한다. 사용자 인터페이스는 상태의 복사본을 읽는다.
- 각 순서 항목은 `UnitInstanceId`, `SlotId`, `BaseSpeed`, `RandomRoll`, `FinalSpeed`를 저장한다. 라운드 상태는 `RoundNumber`, `OrderedEntries`, `CurrentEntryIndex`, `bActivationInProgress`를 소유한다.
- 정렬 규칙: `Definition.Speed + Random Int(1..8)`을 계산한 뒤 최종 속도 내림차순, 기본 속도 내림차순, `Ally` 우선, `SlotId.Index` 오름차순으로 정렬한다. 속도 보정값은 사용하지 않는다.
- `FBattleUnitRuntime`에는 라운드 속도나 행동 완료 상태를 중복 저장하지 않는다.
- 제어 흐름: 전투 시작 시 1라운드 준비 → 제어 코드가 `BeginCurrentActivation()` 호출 → P06 행동 정산 → 전투 결과 판정 → 필요하면 런타임 내부 `CompleteCurrentActivation()` 호출 → 제어 코드가 다시 `BeginCurrentActivation()` 호출하며, 기존 순서를 모두 사용했으면 다음 라운드를 만든다. 직접 차례 종료는 `EndActivation` 행동으로 요청한다.
- 사망 가능성이 있는 HP 변경 함수는 사망한 유닛을 행동 순서에서 즉시 제거하고 해당 차례를 종료한다. 유닛 실행 상태와 P06의 이미 준비한 행동은 남아 정산할 수 있다. 제거 과정에서 다음 행동이나 다음 라운드를 자동으로 시작하지 않는다.
- 전투 결과 판정과 스테이지 상태 내보내기는 현재 행동의 피해 처리와 행동력 정산이 끝난 뒤 수행한다. 상태 변경 함수가 전투를 직접 종료하지 않는다.
- 라운드 상태는 현재 전투 안에서만 사용한다. P06과 P07은 행동 정산, P13은 행동 시작 효과 연결, P21은 읽기 전용 행동 순서 표시를 담당한다.

### 행동력과 기본 행동 (TAL-P06 구현 및 검증 완료)

- 상세 설계와 검증 기록: [TAL-P06](Docs/Design/TAL-P06.md).
- `Battle/Actions/BattleActionTypes.h`: 행동 종류·실패 이유, 행동 요청·정산 결과, 정적 `FGuardDefinition`을 정의한다. 새 관리 객체는 추가하지 않는다.
- `UUnitDefinition`: 초기·최대 행동력, 행동력 사용 여부, 방어 부위·기본 경감률을 소유한다.
- `FBattleUnitRuntime`: 기존 현재 행동력·방어 여부·부위 상태를 유지한다. `FBattleRoundState`는 현재 차례의 기본 공격 사용 여부를 추가로 소유한다.
- `UBattleRuntime`: 행동 검증·정산과 방어·대기·직접 종료를 담당한다. 실행 중 정산 대기 요청과 ID 한 건을 보관하여 중복 정산과 정산 전 전투 종료를 막는다.
- API: `CanExecuteAction()`은 읽기 전용 검증, `ExecuteBasicAction()`은 방어·대기·직접 종료를 처리한다. C++ 전용 `PrepareAction()`과 `CommitPreparedAction()`은 공격·스킬의 동기 실행 전후에 호출한다. 실제 효과 실행은 P07 이후 연결한다.
- 흐름: 행동 검증·준비 → P07 이후 효과 실행 → P06 행동력 정산 → 승패·지속 상태 저장 → 필요 시 P05 차례 완료. 다음 차례 시작은 제어 코드가 요청한다.
- 방어 경감률은 현재 방어 여부와 지정 부위 상태에서 조회한다. 방어 부위 미지정은 방어 불가이고, 절단·사망·자기 차례 시작·전투 종료 시 방어를 해제한다.
- P09는 상태 변경 전 경감률로 이번 피해를 확정하고, P10의 부위 상태 변경 후 다음 피해부터 새 경감률을 읽는다. 경감률 캐시는 소유하지 않는다.
- 전투 종료 시 보유 행동력을 `FStageUnitState`로 그대로 반환한다. 다음 스테이지는 이 값을 복원하며, 진입 행동력으로 제한하지 않는다. 방어·차례·정산 대기 상태는 스테이지로 내보내지 않는다.

### 스킬 실행 파이프라인 (TAL-P07 구현 및 검증 완료)

- 상세 설계·검증·에디터 인계: [TAL-P07](Docs/Design/TAL-P07.md).
- `Battle/Skills/SkillDefinition.h/.cpp`: `USkillDefinition`이 공격·명중·상태이상·행동력 설정을 정적으로 소유하며, `FSkillPartRequirement`가 사용 부위 ID·최소 남은 개수·부분 사용 허용 여부를 정의한다. 런타임 검사와 에디터 Data Validation은 같은 정적 검증을 사용한다.
- `Battle/Skills/SkillExecutionTypes.h`: 요청은 스킬·행동자·예상 라운드·대상 부위, 결과는 스킬 참조·ID·대상·진행 단계·효과 계산 완료 여부와 기존 `FActionCommitResult`를 전달한다. 호출 내부 `FSkillExecutionContext`는 `BattleRuntime.cpp` 안에서만 사용한다.
- `CanExecuteSkill()`과 `ExecuteSkill()`은 하나의 검증 흐름을 공유한다. P06 행동 검증, 사용 부위 존재·절단 조건, 살아 있는 상대 진영의 비절단 선택 부위를 검사한다. P11이 Single·Connected·Horizontal·All 직접 후보를 만들며 HP 0 비절단 부위도 허용한다.
- 기본 공격도 같은 진입점을 사용한다. 정의에서 비용 0·강제 종료 false만 허용하고 P06의 AP +2·최대치·차례당 1회 제한을 그대로 적용한다.
- 흐름: 공통 검증에서 P12 사용 부위·P13 골절 보정과 타격 수 계산 → P11 순차 실행 계획 → P06 준비 → 타격 번호·대상 순서대로 P08 명중과 P09 직접 HP·누적 → P10 부위 상태·절단 → P13 직접 대상 상태이상 → 해당 타격의 Connected 2차 피해 → P24 무력화·손상 분산 → P06 AP 1회 정산·승패 확정·필요 시 차례 종료 → 결과 반환. 준비와 정산 사이에 외부 입력을 기다리지 않는다.
- 명중은 실제 시도하는 비보호·비절단 직접 대상마다 전투 난수를 한 번 사용한다. P13 일반 타격 골절·출혈 가능한 참격은 적중 후 상태이상 난수를 한 번 더 사용한다. 복제 난수 계획의 확정 결과만 실제에 적용하며 `bEffectsCalculated`는 Miss를 포함한 성공 실행에서 true, 거절에서 false다. 실제 상태 소유자는 계속 `UBattleRuntime` 하나다.
- P07은 Content 자산이나 맵 배치 없이 메모리의 정의로 자동화 검증했다. 검증 후 사용자 요청으로 테스트 소스를 제거했으며, 현재 소스에는 P07 Automation 테스트가 없다. 과거 실행 결과는 상세 설계 문서에 기록했다.

### 단일 부위 명중·회피 (TAL-P08)

- 상세 설계·검증·선택적 에디터 설정: [TAL-P08](Docs/Design/TAL-P08.md).
- `FPartDefinition::PartEvasionModifier`는 정적 부위 회피 보정이며 기본값은 0이다. `UUnitDefinition::ValidateDefinition()`이 명중·회피의 유한한 비음수와 부위 보정의 유한성을 검사한다.
- `BattleRuntime.cpp` 내부 `FHitCheckInput`과 순수 계산 함수가 명중 공식을 double로 합산한 뒤 일반 5~95, 필중 100을 계산한다. 부위 상태 입력은 P12 결과를 사용하고 아군 무기 행동의 장비·운용 명중 입력은 P18 Snapshot과 P17 결과에서 얻는다. 맨손은 해당 타격 팔의 명중 보정만 사용한다.
- `ResolveDirectHit()`은 기존 전투 `FRandomStream`에서 정수 1~100을 한 번 뽑는다. 필중도 한 번 뽑으며 `Roll <= HitChance`로 판정한다.
- `FSkillExecutionResult::HitCheckResult`는 Single·Connected 기점의 Unit/Part ID, 명중률, Roll, 적중 여부를 계속 제공한다. P11의 다중 결과는 `DirectResults`에서 같은 결과 타입을 읽는다. 단계 값 2는 `HitCalculated`다.
- Miss는 후속 계산을 건너뛰고 공통 행동 정산을 실행한다. 사전 조회·거절 요청은 명중 난수를 소비하지 않는다. HP·누적·부위 상태는 그대로 유지한다.

### 직접·2차 피해 (TAL-P09 구현 및 검증 완료)

- 상세 설계·검증·에디터 안내: [TAL-P09](Docs/Design/TAL-P09.md).
- `Battle/Damage/BattleDamageCalculator.h/.cpp`: 일반 C++ 계산기 `FBattleDamageCalculator`와 값 타입 `FDirectDamageInput`, `FDirectDamageResult`, `FSecondaryDamageInput`, `FSecondaryDamageAllocation`, `FSecondaryDamageResult`를 정의한다. 상태나 Inventory를 소유하지 않는다.
- 직접 계산: 기본 피해 → 공격자 → 장비 → 무기 운용 → 몸 상태 배율 → `100 / (100 + max(0, Defense))` → 공격 타입 배율 → Guard 경감 → 소수점 버림 → 최소 1. 중간값은 double, 최종값은 int32다. P18이 장비·운용 배율과 피격 부위 방어구 값을 공급하고 몸 상태는 P12/P13 결과를 사용한다. 별도 공급자가 없는 공격자 배율은1이다. 맨손은 기존 계산기에 기본피해1·배율1·계산 방어0/Guard0을 전달하여 적중 직접피해1을 유지한다.
- P11의 `BuildSkillExecutionPlan()`이 기존 방어·타입 Override와 각 피해 시점의 Guard로 호출 내부 Context를 준비한다. 피해·누적이 int32 범위를 넘으면 AP·원본 명중 난수·HP 변경 전에 거절한다.
- 적중하면 `UBattleRuntime`의 private `ApplyDirectDamage()`가 기존 HP·타입 누적 변경 함수를 호출한다. HP는 0에서 멈추며 파괴 가능한 타입 누적에는 최종 피해 전체를 더한다. HP 0 비절단 부위 재공격도 같은 규칙을 사용한다.
- `FSkillExecutionResult::DirectDamageResult`가 대상 ID·타입·단계별 수치·최종 피해를 읽기 전용으로 제공한다. 단계 숫자 3은 `DamageCalculated`이며 전체 효과 완료 여부는 P13까지 포함한 실행 결과에서 제공한다.
- 2차 계산은 `FinalDirectDamage × ConnectionCoefficient`를 버린 Pool을 나누고, 나머지를 수신 목록 앞부터 1씩 배정한다. `ApplySecondaryDamage()`는 전체 Allocation 검증 후 보호 몫을 0으로 만들고 남은 부위 HP까지만 적용하여 실제량만 전체 HP에 반영한다. `ESecondaryDamageType`은 Connected·DisabledDispersion·DamagedDispersion을 구분한다.
- 2차 경로는 방어·타입·Guard·최소 1·타입 누적·상태이상·재귀 피해를 적용하지 않는다. 보호 몫과 HP 부족분은 재분배하지 않는다. P11의 Connected와 P24의 상태 기반 분산은 같은 수신 부위에도 별도 배치로 적용한다. 분산 발동은 각 직접 Hit 직전 상태를 읽으므로 상태를 만든 첫 Hit는 제외하고 후속 Hit부터 적용한다.
- Editor 빌드, 임시 자동화 1개, 프로젝트 Blueprint 32개 검증을 통과했다. 새 테스트 소스·빈 폴더·allowlist는 삭제했고 필수 신규 에디터 설정은 없다.

### 무력화·손상·절단 상태 전이 (TAL-P10)

- 상세 설계와 검증: [TAL-P10](Docs/Design/TAL-P10.md).
- `Battle/Parts/PartStateResolver.h/.cpp`: `FPartStateResolver`가 기존 부위 상태·HP·타입 누적과 정의를 읽어 최고 상태를 계산한다. 파괴 가능 타입의 누적이 저항보다 클 때만 손상·절단되며, 상태는 내려가지 않는다.
- `UBattleRuntime::ApplyDirectDamage()`가 직접 HP·누적 반영 뒤 `EvaluatePartStateAfterDirectDamage()`를 호출한다. 대상·종속 부위의 절단은 단일 부위용 `ApplySevering()`을 재사용해 남은 HP만 추가 차감한다.
- 종속 처리는 대상 정의의 명시된 전체 목록만 순회한다. 이미 절단된 부위는 건너뛰고 재귀하지 않는다. HP 변경 즉시 사망자를 행동 순서에서 제거하되, 종속 처리와 행동력 정산을 모두 마친 뒤 승패를 확정한다.
- `FSkillExecutionResult::PartStateTransitionResult`는 유닛·부위 ID, 이전·최종 상태, 전이 여부, 직접 피해 전후 HP, 대상 절단 추가 차감량과 새로 절단된 종속 ID를 제공한다. 단계 값 4는 `PartStateCalculated`다.
- 기존 스킬 검증과 방어율 조회는 최종 절단·손상 상태를 읽는다. P11의 `ApplySecondaryDamage()`는 실제 피해로 HP 0이 된 Normal 부위만 Disabled로 바꾸며 기존 Damaged는 유지한다. 타입 저항이나 상태이상은 다시 평가하지 않는다.
- 별도 상태 관리자나 Content 설정은 없으며, 계산기 cpp의 기존 개발 자동화 1건에서 P10과 P12를 함께 검증한다.

### 단일·연결·가로·전체 공격 (TAL-P11)

- 상세 설계·검증·에디터 안내: [TAL-P11](Docs/Design/TAL-P11.md).
- 대상 선정은 `BattleRuntime.cpp` 내부 함수다. Single·Connected는 선택 부위, Horizontal은 같은 Layer, All은 해당 유닛의 비절단 부위를 `FNameLexicalLess` 순으로 고정한다. HP 0 비절단도 포함한다.
- 현재 보호는 `FPartRuntime::bProtected`이며 전투 생성 때 `FPartDefinition::bProtectedByDefault`를 복사한다. `SetPartProtected()`로만 변경을 요청하고 스테이지 상태에는 저장하지 않는다.
- `BuildSkillExecutionPlan()`은 정적 검증 뒤 기존 `UBattleRuntime` 임시 인스턴스에 대상 유닛만 복사한다. 원본 난수의 복사본으로 실제 순서를 계산하고 기존 피해·상태·절단·Guard 함수를 그대로 사용한다. 임시 객체는 차례·AP를 복사하거나 승패를 정산하지 않는다.
- 검증 성공 뒤 실제 전투에 기존 변경 API로 계획의 효과를 적용한다. 검증용 스냅샷으로 원본을 덮어쓰지 않는다. 앞선 종속 절단은 건너뛰고 사망 후 남은 직접 공격은 중단하며 해당 대상은 명중 난수를 사용하지 않는다. 전부 보호이면 AP·기본 공격 횟수·난수를 바꾸지 않고 Protected로 거절한다.
- Connected는 기점 적중·P10 처리 뒤 기점이 비절단일 때만 현재 비절단 1단계 연결 수신자를 찾는다. 타격·참격을 모두 허용하고 계수는 기점 부위 정의를 따른다. 보호 수신자도 분모에 포함한다.
- `FSkillDirectTargetResult`는 대상별 처리 상태와 기존 명중·피해·상태 결과·단계를 묶는다. `FSkillExecutionResult::DirectResults`와 `SecondaryResults`가 배열을 제공하며 기존 단일 결과 필드는 Single·Connected 기점과 호환된다. Horizontal·All의 기존 단일 필드는 기본값이다.

### 사용 부위 상태 보정과 다단 공격 (TAL-P12)

- 상세 설계·검증·콘텐츠 인계: [TAL-P12](Docs/Design/TAL-P12.md).
- 기존 `FSkillPartRequirement::bUseRemainingPartCountAsHitCount`는 기본 false다. 부분 사용 허용과 별도로 남은 부위 개수를 타격 수로 선택하며, 기존 스킬은 1회 타격을 유지한다.
- `USkillDefinition`의 `FPartStatePenalty`가 무력화·손상 보정을 정의한다. 기본은 0.75/-10과 0.50/-20, 정상은 1/0 고정이다. 재정의는 유한한 값만 허용하며 무력화의 두 값은 정상보다 낮고, 손상의 두 값은 무력화보다 낮아야 한다. 피해 배율은 양수다. 런타임과 Data Validation이 같은 검증을 쓴다.
- 기존 공통 사용 부위 검사에서 절단만 남은 개수에서 제외하고, 남은 관련 부위 중 최악 상태 하나만 선택한다. `FBodyStateModifierResult`는 상태·원인 ID·보정·남은 개수·타격 수를 기록하며 이번 호출의 Context와 실행 결과에만 둔다. 새 계산기 객체나 상태 저장소는 없다.
- 실행 계획은 타격 번호를 바깥 순서로 두며 A·B의 2회 공격은 A1→B1→A2→B2다. 기본 피해는 매 타격 전체 적용하고, 일반 스킬·무기 행동은 동일한 공격자 보정을 P08/P09에 한 번씩 공급한다. P18 맨손은 각 타격에 해당 팔의 명중 보정을 사용한다. 직접 대상의 현재 Guard·절단·사망과 타격별 명중은 매 시점 반영한다.
- `FPlannedDirectTarget`이 해당 타격의 연결 피해 배열을 가진다. 임시 검증과 실제 실행은 직접 피해→상태→해당 타격 연결 피해 순서가 같으며, 뒤쪽 수치 오류도 원본 변경 전에 거부한다. `SecondaryResults`에는 매 타격 결과를 순서대로 추가한다.
- `DirectResults.HitIndex`는 0부터 시작한다. Single·Connected의 기존 단일 결과는 첫 타격 기점 결과이며 Horizontal·All은 기본값이다. AP·기본 공격 횟수·승패는 행동 전체에서 한 번 정산한다.
- 기존 `PartStateResolver.cpp` 자동화에 P12 회귀 검증을 추가했다. 실제 장산범 스킬 DataAsset·AI 연결·PIE는 P24 콘텐츠 업무로 인계한다.

### 최소 골절·출혈 상태이상 (TAL-P13)

- 상세 설계·검증·에디터 인계: [TAL-P13](Docs/Design/TAL-P13.md).
- `UUnitDefinition::bCanBleed`는 `Status Effect` 분류의 기본 false 설정이다. 기존 Skill의 `FractureChance`, `BleedingChance`와 0~1 검증을 재사용한다.
- 기존 `BattleRuntimeTypes.h`의 `FFractureRuntime`은 남은 횟수만 저장하고 `FPartRuntime::Fracture`가 소유한다. `FBleedRuntime`은 Source ID·남은 횟수를 저장하며 `FBattleUnitRuntime::Bleeds`가 소유한다. 같은 Source는 2/3회로 갱신하고 별도 관리자는 없다.
- `BuildSkillExecutionPlan()`이 직접 적중의 P10 처리 뒤 Blunt 골절 또는 Slash·CanBleed 출혈을 판정한다. 일반 확률 0/1도 FRand 1회, Miss·보호·앞서 절단·사망한 대상과 출혈 불가 참격은 상태이상 난수를 쓰지 않는다. 새로 절단된 직접 대상과 종속 부위 각각은 CanBleed일 때 난수 없이 출혈한다. 기존 절단은 갱신하지 않는다.
- private `ApplyStatusEffects()`를 Preview와 실제 실행이 함께 사용한다. `ApplySecondaryDamage()`와 임의 `SetPartState()`에는 상태이상 발생을 붙이지 않는다. `FSkillDirectTargetResult::StatusEffectResults`는 Source·타입별 Roll 여부/값·적용 여부를 배열로 제공한다. 단계 숫자 5는 `StatusEffectCalculated`다.
- `BeginCurrentActivation()`은 Unit ID를 값으로 확보한 뒤 Source마다 `(int64(MaxHP) * 3 + 99) / 100`의 피해를 Total HP에만 적용한다. 시작 효과 뒤 승패를 평가하고 사망자는 false·빈 ID·라운드 0을 반환하며 다음 차례를 자동 시작하지 않는다.
- 정상 차례 종료마다 골절·출혈 횟수를 한 번 줄이고 출혈 0은 제거한다. 같은 차례의 여러 행동마다 줄이지 않는다. `FinishBattle()`에서 양 진영의 상태를 정리하고 Stage 상태로 내보내지 않는다.
- 비절단 사용 부위 중 활성 골절이 하나 이상이면 P12 보정에 ×0.9/-5를 행동당 한 번 합친다. `FBodyStateModifierResult::DamageMultiplier`는 double로 저장하여 기본 피해 100의 골절 결과가 90이 되도록 한다. 기존 테스트에 P13을 추가했고 새 코드 파일·콘텐츠 자산은 없다.

### 프로토타입 적 AI와 기술 모방 (TAL-P14)

- 상세 설계·검증·에디터 인계: [TAL-P14](Docs/Design/TAL-P14.md).
- `Battle/AI/BattleAITypes.h`의 `FAIActionDefinition`은 자체 스킬·모방 Source, 스킬 참조, 기본 Weight와 남은 사용 부위 수별 `RemainingUsagePartCountWeights`를 정의한다. `UUnitDefinition::AIActionOptions`가 소유하고 사용 부위 ID·스킬·재정의 키를 검증한다. 0 이하 Weight는 정의에 허용하되 실행 후보에서 제외한다.
- `UBattleRuntime::RecordedPlayerAttacks`는 전투 공용 `FRecordedPlayerAttack` 배열이다. Ally 공격 실행·정산 성공 후 정의 객체별로 실제 실행 Context의 해결된 공격 타입·피해·확률과 예정 Hit 수를 추가·갱신한다. 원본 참조는 동일성·식별용이며 모방 계산은 저장값을 읽는다. 맨손도 실제 Blunt·피해1·골절0.01·타격 수를 기록한다. 목록은 UPROPERTY로 추적하고 Stage에 내보내지 않는다. Reset은 private, 새 전투는 새 Runtime을 사용한다.
- `RunEnemyActivation()`은 외부 차례 시작 성공 뒤 현재 적 ID·라운드로 요청한다. `BattleRuntime.cpp` 내부 `FindValidAITargets()`가 기존 `ValidateSkillRequest()`를 재사용해 후보·대상·부위를 찾는다. 별도 AI 객체·Actor·StateTree는 없다.
- 후보 검사에는 난수를 쓰지 않는다. 선택은 행동 Weight→모방일 때 기록 균등 선택→유효 생존 Ally→유효 부위 순이다. 정의·기록·아군 배열 순서와 부위 ID 사전순을 사용한다. 명시 Override 0은 기본 Weight로 되돌리지 않으며 모방 기록 수는 행동 Weight를 늘리지 않는다.
- 기존 공개 Skill 요청과 API를 유지하고 내부 `ExecuteSkillInternal()`·공통 Context에서 모방 허용 값을 공급한다. BaseDamage×0.8과 기록된 예정 Hit 수를 사용하며 모방 자신의 머리 P12/P13 보정을 적용한다. AP 비용 0·스킬 명중 보정 0·필중 false로 실행하고 플레이어 AP·사용 부위·장비·운용·몸 상태를 복사하지 않는다.
- 후보가 없으면 기존 Wait를 실행한다. 성공 공격·Wait의 종료는 P06에 맡기며 유효 차례의 실행 거절·Weight 합계 상한 초과는 기존 EndActivation으로 끝낸다. `FAIActionDecision`이 공격자·선택 스킬·모방 원본·대상·Roll과 기존 정산 결과를 반환한다.
- 기존 `PartStateResolver.cpp` 자동화에 P14를 추가했다. Editor 빌드·통합 자동화·프로젝트 Blueprint 로드와 컴파일을 통과했다. 실제 장산범 자산·맵 AI 연결·PIE는 P24 콘텐츠 인계다.
