# Stage2 원근 구도와 부위별 피해 숫자

작성일: 2026-09-18. 코드 구현과 MCP 설정·저장값 확인은 완료했다. 새 C++ 빌드와 실행 검증은 작업자 확인 전이며, 이번 추가 요청을 완료 처리하지 않는다.

## 확정 범위와 근거

- 원근 카메라·바닥·배치는 `/Game/TAL/Maps/Lvl_TAL_Stage2`만 변경한다. Stage1 맵과 기본 직교 설정은 유지한다.
- 직접·출혈·절단 추가 피해는 기본 크기, Connected·무력화/손상 분산은 작은 숫자로 표시한다.
- [P22](https://app.notion.com/p/3b57cdeaf1ce813b987ece096c8bea3a)의 기존 선택/카메라 경계와 카메라 초기 조정값 위임을 재사용한다.
- [전투 기획](https://app.notion.com/p/3b37cdeaf1ce81c1ac29e5edc5425bc7)의 HP0 비절단 직접 피해·수신 부위 남은 HP 제한과 [P24](https://app.notion.com/p/3b57cdeaf1ce81b78efed76cb36c6f93)의 Connected/분산 별도 적용을 유지한다.
- 적용 맵, 출혈·절단 포함, Connected 작은 글자는 작업자가 이번 대화에서 확정했다. 아래 카메라·배치·글꼴 수치는 구현 초기 조정값이며 원작이나 기존 전투 기획의 확정 수치가 아니다.

## 변경 클래스와 최종 구조

| 기존 클래스 | 변경 책임 |
|---|---|
| ABattleCameraActor | Perspective에서 Bounds 깊이·FOV·화면비·HUD 여백으로 거리 계산, 기존 포커스/복귀 재사용 |
| UBattleRuntime | 기존 정산 수치의 OnDamageReported native 이벤트 발행 |
| ABattleUnitViewActor | 동일 GameplayPartId 파츠 Bounds의 상단 위치 조회, 숨김 파츠 포함 |
| UBattlePresentation | 실제 Runtime 이벤트 구독과 순간 위치 복사, HUD 전달 |
| UBattleHUDWidget | 임시 숫자 배열, 화면 투영, 중첩 간격, 상승/페이드/수명 |
| BP_EquipmentStateDebug | Stage2 인스턴스에만 기존 런타임 카메라 원근 설정 |

추가 클래스·소스 폴더·모듈 의존성은 없다. 피해 종류 enum은 기존 BattleRuntimeTypes.h, 임시 숫자 구조체는 기존 BattleHUDWidget.h 안에 둔다. 새 Content 자산 없이 맵에 기존 메시를 사용하는 바닥 Actor만 추가했다.

```text
Source/Project_TAL/Battle/
  Camera/BattleCameraActor.cpp
  Runtime/BattleRuntime.h, .cpp, BattleRuntimeTypes.h
  View/BattlePresentation.h, .cpp, BattleUnitViewActor.h, .cpp
  UI/BattleHUDWidget.h, .cpp
Content/
  Debug/BP/BP_EquipmentStateDebug.uasset
  TAL/Maps/Lvl_TAL_Stage2.umap
Docs/Design/TAL-Stage2-Perspective-And-Damage-Numbers.md
architecture.md
```

## 실제 구현 흐름

1단계: 기존 직교 기본값을 유지하면서 Perspective를 지원한다. Bounds 8개 꼭짓점의 깊이를 포함해 화면 상하·좌우 경계와 near clip을 만족하는 거리를 계산한다. FOV는 고정하고 기존 위치 보간으로 포커스/복귀한다. 화면비는 기존처럼 초기화 때 읽으며 실행 중 창 크기 변경 자동 재구도는 추가하지 않는다.

2단계: Runtime은 HP/상태 변경 전에 숫자 전용 OnDamageReported를 발행한다. Presentation은 View Registry에서 해당 부위를 찾아 월드 Bounds 상단 위치를 값으로 복사한다. HUD는 View를 다시 참조하지 않고 매 프레임 현재 카메라로 화면에 투영한다.

| 피해 종류 | 표시값 | 크기 |
|---|---|---|
| 직접 | FinalDamage | 기본 |
| Connected | AppliedDamage | 작게 |
| 무력화·손상 분산 | AppliedDamage | 작게 |
| 출혈 | 기존 계산 Damage | 기본 |
| 절단 추가 | 직접 피해 처리 뒤 부위 RemainingHP | 기본 |

기존 OnUnitHit과 피격 애니메이션은 유지한다. 출혈·절단에 Hit 연출을 추가하지 않는다. 기존 계산·HP 변경·사망 순서를 변경하지 않는다. 양수만 표시하며 출혈 반복에서 이미 TotalHP가 0인 후속 숫자는 생략한다. Preview Runtime에는 Presentation을 연결하지 않는다.

절단은 Component를 숨기므로 숫자 전용 위치 조회는 숨김 파츠도 읽는다. 기존 Focus의 숨김 거절은 유지한다. HUD 숫자는 입력 종료/View 제거 뒤에도 수명을 마치며 새 InitializeWorldInput/NativeDestruct에서 정리한다. 같은 부위에 새 숫자가 생기면 기존 숫자를 위로 벌려 덮어쓰지 않는다.

HUD 구현 기본값: DamageFontSize=28, SecondaryDamageScale=0.65(반올림 결과18), DamageLifetime=1초, DamageRise=48, DamageGap=6. 위치·간격은 DPI가 적용되는 화면 위젯 좌표다. 흰 글자와 검은 그림자를 사용한다. 조정필드는 `Battle HUD|Damage`에 있다. 숫자는 기존 InitializeWorldInput에서 연결되므로 별도 BP 이벤트 배선은 필요 없다.

## MCP로 저장하고 재조회한 설정

대상 프로젝트 Project_TAL, 맵 `/Game/TAL/Maps/Lvl_TAL_Stage2`. 초기 PIE가 실행 중이어서 쓰지 않았고, 작업자가 종료한 뒤 PIE=false와 실제 맵 경로를 확인했다. 도구 목록/입력 스키마와 기존 프로퍼티를 먼저 조회했다.

### 기존 BP

자산 `/Game/Debug/BP/BP_EquipmentStateDebug`:

- 인스턴스 편집 bool `UsePerspectiveBattleCamera`의 기본값 false.
- `ConfigureBattleCamera`: true 분기에서 기존 CameraComponent `ProjectionMode=Perspective`, `FieldOfView=50`, 카메라 `BattleRotation=(-20,-50,0)` 순서로 적용.
- `P22InitializeInput`: 기존 Set P22Camera → ConfigureBattleCamera → AttachCamera. 기존 화면비와 HUDHeightFraction=0.3 유지.
- Stage2의 `BP_EquipmentStateDebug_C_0`에서만 bool=true.
- 새 함수 실행·데이터 핀과 상수를 저장 후 get_node_infos로 재조회했다. 그래프 반영에 필요한 Compile만 수행했다. Save 성공·dirty=false를 확인했다. 이는 새 C++ 빌드 또는 실행 검증 통과가 아니다.

### Stage2 Anchor

아래 Actor의 전체 경로 앞부분은 `/Game/TAL/Maps/Lvl_TAL_Stage2.Lvl_TAL_Stage2:PersistentLevel.`이다. 번호는 Actor 이름 및 Slot 번호이며 배열 위치를 추정한 값이 아니다.

| Actor | Slot | 이전 위치 cm | 저장 위치 cm | 저장 회전/Scale |
|---|---|---|---|---|
| BattleSlotAnchor_0 | Ally 0 | (-360,-220,-32) | (-528.530,-141.413,-32) | (0,0,0)/(1,1,1) |
| BattleSlotAnchor_1 | Ally 1 | (-360,220,-32) | (-191.470,141.413,-32) | (0,0,0)/(1,1,1) |
| BattleSlotAnchor_2 | Enemy 0 | (360,-220,0) | (191.470,-141.413,0) | (0,180,0)/(0.85,0.85,0.85) |
| BattleSlotAnchor_3 | Enemy 1 | (360,220,0) | (528.530,141.413,0) | (0,180,0)/(0.85,0.85,0.85) |

2026-09-18 16시 수정: 작업자가 아군은 화면 왼쪽 아래, 적은 중앙 위쪽에서 각 진영 두 명을 가로로 나란히 놓도록 요청했다. 화면 오른쪽 축 R=(0.766044,0.642788,0)을 따라 기존 진영 중심의 ±220cm로 배치했다. 같은 진영의 간격440cm와 화면 세로·깊이를 맞추고 두 진영 사이 깊이·높이 및 서로 마주보는 방향을 유지한다. 표의 이전 위치는 이번 가로 정렬 직전 값이다. 정확한 화면 중앙 픽셀 고정이나 Sprite 비겹침을 실행 확인한 것은 아니다.

아군 발 위치 근거는 chest160 + leg(-96) - 반높이32 = 기존32cm이다. 장산범은 Sprite Bounds가 투명 여백을 포함하므로 단순 하단 높이를 쓰지 않았다. 원본 PNG와 ImportData MD5 일치·alpha≥85 최하단·5px/cm·파츠 scale0.95·Actor scale0.85로 앞발 약0.53cm를 확인해 Z0을 유지했다. 실제 화면 접촉은 아직 확인하지 않았다.

### 바닥

- Actor `StaticMeshActor_0`, World Outliner label `BattleGround`, Component `StaticMeshComponent0`.
- Mesh `/Game/LevelPrototyping/Meshes/SM_Plane.SM_Plane`.
- Materials 배열 Element 0: `/Game/LevelPrototyping/Materials/MI_PrototypeGrid_Gray.MI_PrototypeGrid_Gray`.
- Location/Rotation=(0,0,0), Scale=(20,16,1). 원본100×100cm → 최종2000×1600cm.
- 최종 메시·재질 참조·전체 Transform·Stage2 bool 재조회 일치, 맵 Save 성공·dirty=false. Stage1 맵 파일은 변경하지 않았다.

## 확인 결과와 남은 수동 작업

완료한 확인: 담당자 최종 C++ diff 검토, Unreal5.8의 사용 API 헤더 확인, git diff --check, BP/맵 저장 후 변경값·핀 재조회. 구현된 6종 수치·글자 분류, 숨김 위치, 마지막 숫자 수명은 코드로 확인했다.

미실행: 새 C++ 빌드, 자동화 테스트, Data Validation, PIE, 실제 그림/조작 확인. 과거 P22 통과 기록은 이번 원근/숫자 동작의 검증 결과가 아니다. 작업자 완료 답변 전에는 이번 추가 작업을 완료 처리하지 않는다.

### 1. 새 코드를 에디터에 반영

1. Project_TAL 에디터에서 PIE 중이면 Stop을 누르고 에디터를 종료한다. 변경 자산은 이미 저장돼 있어 다시 설정하지 않는다.
2. 프로젝트 루트의 `Project_TAL.sln`을 Visual Studio로 연다. 상단 구성은 `Development Editor`, 플랫폼은 `Win64`, 프로젝트는 `Project_TAL`의 Editor 대상이다.
3. 솔루션 탐색기에서 Project_TAL을 오른쪽 클릭 → Build. 정상 결과는 오류0, 빌드 성공이다. 실패하면 첫 오류와 파일/줄을 전달한다. 실행 검증용 임시 파일이나 도구를 만들 필요 없다.
4. `Project_TAL.uproject`를 다시 열고 Content Browser에서 `/Game/Debug/BP/BP_EquipmentStateDebug`를 더블클릭한다. 상단 Compile → Save. 새 HUD 리플렉션이 로드된 상태에서 오류가 없어야 한다.
5. Blueprint 오류가 나면 My Blueprint → Functions → `P22InitializeInput`/`ConfigureBattleCamera`에서 위 연결을 확인하고 첫 오류를 전달한다. 저장값을 임의로 바꾸지 않는다.

### 2. Stage2 구도와 선택 확인

1. Content Browser `/Game/TAL/Maps/Lvl_TAL_Stage2`를 연다. World Outliner에서 `BP_EquipmentStateDebug` 인스턴스를 선택한다. Details 검색에 `UsePerspectiveBattleCamera` 또는 `Use Perspective Battle Camera`를 입력해 true인지 확인한다. 분류명은 에디터 표시상 확인 필요이며 검색으로 찾는다. 값은 이미 저장됐으므로 다시 입력할 필요 없다.
2. Play 옆 화살표 → New Editor Window (PIE) → Play. 아군2·적2, 바닥 격자, 앞뒤 거리의 크기 차이, 발 접촉, HUD 위 유닛 전체가 보이는지 확인한다.
3. 장산범의 불투명 부위와 투명 여백 위로 마우스를 옮긴다. 불투명 부위만 강조되고 투명 여백은 뒤의 유효 부위로 통과해야 한다.
4. 하단 공격의 `선택` 버튼 → 장산범 부위 클릭 → F. 또는 기존 직접 실행 버튼을 사용한다. 선택·공격 포커스와 기본 구도 복귀에서 유닛이 잘리지 않아야 한다.
5. 바닥/발이 어긋나면 Stop 후 위 Anchor를 선택하고 Details → Transform → Location/Rotation/Scale과 Slot을 표와 비교한다. 바닥은 BattleGround → StaticMeshComponent0 → Static Mesh 및 Materials Element0을 확인한다. 결과가 불편하면 맵·유닛·부위·문제를 전달한다.
6. 창 크기 비교는 Stop → PIE 창 크기 변경 → Play 재시작으로 한다. 실행 중 창 크기 변경의 자동 재구도는 이번 기능에 없다.
7. `/Game/TAL/Maps/Lvl_TAL_Stage1`을 열어 Play하고 기존 직교 구도가 유지되는지만 확인한다. 과거 검증 전체를 반복하지 않는다.

16시 가로 배치 변경의 최소 추가 확인: 같은 Stage2를 열어 Play하고 아군 두 명은 왼쪽 아래, 적 두 명은 중앙 위쪽에 각자 가로로 나란히 보이는지, 서로 겹치지 않고 마주보는지 확인한다. 부위 선택 후 기본 구도 복귀에서도 잘림이 없어야 한다. 문제가 있으면 Stop → 위 Anchor 0~3의 Details/Transform과 표를 비교하고 같은 맵에서 재현한다. 이번 변경은 맵 Transform만 수정해 별도 빌드/Compile은 필요 없다. 이전 C++가 아직 반영되지 않았다면 앞의 빌드 절차는 여전히 필요하다. 이미 통과한 피해 숫자 검증은 이번 배치 때문에 다시 요구하지 않는다.

### 3. 피해 표시 확인

1. Project_TAL의 Stage2에서 PIE를 시작한다. 아래 HUD에서 공격을 선택하고 적 부위를 클릭한 뒤 F로 실행한다. 기존 턴 진행/방어/대기를 사용해 다음 아군 차례로 진행한다. 실제 공격 라벨·활성 조건은 HUD가 현재 Runtime에서 제공하는 값을 따른다.
2. 직접 적중: 피격 부위 위에 기본 크기 숫자가 올라오고 약1초 동안 흐려지며 사라져야 한다. HP0 비절단 부위도 직접 피해 숫자가 표시되어야 한다. 직접값을 부위 HP 차이로 비교하지 않는다.
3. 무력화/손상 부위를 기점으로 공격: 각 분산 수신 부위 바로 위에 더 작은 숫자가 표시되어야 한다. Connected 공격도 작은 숫자를 사용한다. 기존 `/Game/DataAssets/SkillDefinition/Active/DA_Skill_ConnectedBlunt`는 연결 사례의 후보이며 실제 사용 가능 상태/공격 버튼 노출은 현재 BP 설정에서 확인한다.
4. 절단이 발생하면 직접 숫자와 남은 부위 HP 추가 숫자가 각각 보이고, 부위가 숨겨져도 표시된 숫자는 정상 소멸해야 한다. 같은 부위의 동시 숫자가 덮어써지지 않아야 한다.
5. 출혈 상태의 유닛이 다음 활성화 시작에 피해를 받으면 원래 부위 위에 기본 크기 숫자가 표시돼야 한다. 절단된 부위도 해당 위치에서 숫자가 뜨며 새 Hit 연출이 추가되면 안 된다.
6. 마지막 적 사망 또는 출혈 사망: 마지막 숫자가 보인 뒤 소멸하고 전투 종료가 정상 진행돼야 한다. HP0 이후 같은 출혈 반복의 후속 숫자는 없어야 한다.
7. 수치의 정확한 비교가 필요하면 Visual Studio에서 UnrealEditor에 Attach하고 `BattleRuntime.cpp`의 OnDamageReported.Broadcast 줄에 중단점을 둔다. 직접 FinalDamage, 2차 AppliedDamage, 출혈 Damage, 절단 RemainingHP를 읽고 Continue한다. 코드를 수정하거나 새 로그 API를 추가할 필요 없다. 2차는 남은 HP 제한 적용 후 수치다.
8. 출혈/절단/분산의 정확한 발생 공격·Part ID·확률은 기존 기획/현재 자산을 기준으로 확인 필요다. 새로운 고정 ID/확률을 만들지 않는다. 확률 때문에 해당 사례가 나오지 않으면 통과로 기록하지 말고 사용한 공격·부위·상태와 함께 미확인으로 전달한다. HUD 부위 행에서 현재 ID·상태·HP를 확인할 수 있다.
9. 오류 재현은 Stop → 같은 Stage2 → 같은 공격/부위 순서로 한다. 숫자가 없으면 Runtime 수치 발생 여부, `InitializeWorldInput` 호출, Presentation의 해당 View/부위 매핑을 차례로 확인한다. PIE 종료 시 남는 숫자는 없어야 한다.

저장 완료한 카메라·Anchor·바닥 설정을 수동으로 다시 입력할 필요 없다. 다음 작업자 지시는 위 빌드·Compile·PIE 확인 결과 또는 실패한 항목과 재현 순서 전달이다.

## 작업 시간과 재시도

- 최초 설계: 2026-09-17 22:36:47~22:42:17 KST, 재시도0. 사용자 답변 뒤 출혈/절단·Stage2 경계만 같은 검토자가 추가 검토했다. 해당 추가 검토의 정확한 시각은 별도 계측하지 않았다.
- 구현 위임: 2026-09-18 14:42:34. 구현자 시작14:43:28, 카메라 코드 완료14:47:05, 코드 쓰기 종료14:51:13.
- 에디터 연결은 구현 시작 뒤 병행 확인, 최종 저장·재조회 종료15:13:38. 별도 최초 에디터 호출 시각은 미기록. 초기 사용자 PIE 종료 대기는 구현 시간과 일부 겹치며 대기 총분은 계측하지 않았다.
- 담당자 최종 diff 검토15:01:57~15:18:59. 코드 쓰기 종료 후 코드와 엔진 API 근거를 확인하고, 에디터 쓰기 종료 후 자산 변경 범위·저장 근거와 문서를 함께 검토했다. 수정 요청0회.
- 한국어 문서/architecture 및 노션 최소 수정·저장 재조회 완료15:18:59. P22 원문 한 문장을 취소선으로 보존하고 바로 아래에 날짜가 붙은 변경 내용을 추가했다. 노션 수정 재시도0회, 상태/완료 속성 변경 없음.
- MCP read_graph_dsl 빈값2회 후 중단. write_graph_dsl1회 부분 작성은 저장 전 실제 저수준 노드/핀으로 복구했다. set_actor_transform이 생략 회전/크기를 초기화해 적2개를 전체 Transform으로 각각1회 복구한 뒤 재저장·재조회했다. 미해결 부분 변경 없음.
- 빌드/실행 재시도0. 작업자 수동 검증 대기는 에이전트 구현 완료 뒤 별도이며 아직 결과를 받지 않았다.

## GitHub 커밋 문구

16시 배치 변경 Summary: Stage2 아군과 적을 화면 가로축에 맞춰 진영별로 나란히 배치

16시 배치 변경 Description: 기존 Stage2 슬롯4개만 화면 가로축의 ±220cm로 정렬하고 진영 중심·높이·회전·크기를 유지했다. MCP Save 뒤 4개 Slot/전체 Transform과 dirty=false를 확인했다. 코드·BP·카메라·바닥·피해 숫자는 유지했다. 빌드/Compile/PIE는 미실행이며 실제 좌하단/중상단 구도·겹침·복귀 후 잘림은 작업자 확인이 남았다.

16시 배치 변경 기록: 설계 시작16:09:05, 구현16:10:40~16:14:07(저장16:13:01), 최종 범위 검토·문서/노션 수정 및 저장 재조회16:15:23~16:16:20, 오류·재시도0. 동일 검토자가 변경된 화면축 경계만 검토했다. 저장 후 재조회와 담당자 범위 검토를 수행했고 BP 파일 SHA256은 전후 동일하다. 새 클래스·자산·코드는 없다.

아래는 앞선 원근 구도/피해 숫자 전체 구현의 커밋 문구다.

Summary: Stage2 원근 구도와 부위별 직접·분산·출혈·절단 피해 숫자 추가

Description:
- 기존 카메라의 직교 기본값을 보존하고 원근 거리 계산·포커스/복귀를 지원한다.
- Runtime 숫자 전용 이벤트와 기존 Presentation/View/HUD로 6종 피해를 표시한다. Connected·분산은 작은 글자이며 중첩·상승·페이드·마지막 피해 수명을 처리한다.
- MCP로 기존 BP의 Stage2 전용 카메라 옵션, Stage2 Anchor4개와 기존 메시/재질 바닥을 설정했다. 저장 후 핀·수치·참조와 dirty=false를 확인했다.
- C++ 빌드, 새 코드 반영 후 BP Compile/Save, PIE 구도·선택·피해·전투 종료 확인은 작업자에게 인계했다. 실행 검증은 미실행이며 작업자 결과를 아직 받지 않았다.

실제 git add/commit/push/PR은 수행하지 않았다.
