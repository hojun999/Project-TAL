# TAL-P03 전투 슬롯 및 참가 유닛 배치 — 구현 설계

상태: 1·2단계 구현·맵 설정·검증 및 최종 변경 검토 완료.

## 근거와 확정 범위

- [TAL-P03 업무](https://app.notion.com/p/3b57cdeaf1ce81988e59d96571a9860b): 양 진영 N개 슬롯, 2vs1·2vs2, 입력 순서 저장, 논리 슬롯과 월드 위치 분리.
- [전투 시스템 기획](https://app.notion.com/p/3b37cdeaf1ce81c1ac29e5edc5425bc7): 복수 Allies/Enemies, 기획자의 직접 배치, Stage 1 김돌쇠+박무사 대 장산범, Stage 2 적 장산범 한 명 추가 부분만 참고.
- [프로토타입 기술 설계](https://app.notion.com/p/3b37cdeaf1ce8104bd01ffeee97b6f7e): Runtime 생성 → 논리 슬롯 → Anchor Transform → View 생성의 책임 분리 부분만 참고.
- [P05](https://app.notion.com/p/3b57cdeaf1ce813883bbd71c4e28cf47)는 행동 순서를 계산하고, [P20](https://app.notion.com/p/3bf7cdeaf1ce818c92f5c147477d7b8f)는 Anchor를 찾아 실제 유닛 ViewActor를 생성한다.

사용자 확정 사항:

1. 슬롯 정보는 `FBattleUnitRuntime::SlotId`에만 저장한다. Notion 초안의 `FUnitSlotAssignment` 구조체와 별도 배열은 만들지 않는다.
2. 작업자가 Stage 1·2 전용 맵을 만들고 Anchor를 배치한다.
3. 검증용 테스트 파일은 최초 검증 후 삭제하고 프로젝트와 커밋에 남기지 않는다.
4. 필요한 슬롯이나 Anchor가 없을 때 임의 번호·원점·다른 Anchor로 대체하지 않는다.

P20 문서의 `FUnitSlotAssignment` 재사용 항목은 후속 설계에서 `GetAllies()/GetEnemies()`와 유닛의 `SlotId`, 또는 `GetSlotId()` 조회로 바꿔야 한다. 이번 설계에서는 해당 Notion 페이지를 수정하지 않았다.

## 1. 변경되는 클래스와 파일

| 대상 | 파일 | 변경 책임 |
| --- | --- | --- |
| `FBattleUnitRuntime` 구조체 | `Source/Project_TAL/Battle/Runtime/BattleRuntimeTypes.h` | 읽기 전용 `FBattleSlotId SlotId` 추가. 월드 좌표는 저장하지 않는다. |
| `UBattleRuntime` | `Source/Project_TAL/Battle/Runtime/BattleRuntime.h`, `.cpp` | 기존 참가 생성 경로에서 슬롯 배정, `GetSlotId()` 조회 추가. |
| 아키텍처 문서 | `architecture.md` | 논리 슬롯 소유권과 Anchor 경계를 기록. 구현 완료 시 예정 표시 제거. |

`CreateAllyRuntime()`과 `CreateEnemyRuntime()`이 공통 `CreateUnitRuntime()`에 진영을 전달한다. 공통 함수는 기존 입력 검증을 통과한 유닛에 `Side`와 추가 직전 `TargetUnits.Num()`을 부여한다. 슬롯 배정은 이 한 경로에서만 일어난다.

`StartBattle()`의 외부 인자와 기존 실패 시 전체 초기화, 사망 유닛 보존, 전투 종료 처리 방식은 유지한다. 기존 `FindUnitRuntime()`을 조회에 재사용한다.

`UUnitDefinition`, `FStageUnitState`, `FBattleParticipantInput`, `FBattleEndResult`에는 슬롯을 추가하지 않는다. `GameMode`, `PlayerController`, 기존 템플릿 클래스도 수정하지 않는다.

## 2. 추가되는 타입·클래스와 책임

새 폴더: `Source/Project_TAL/Battle/Placement/`

| 파일 | 추가 대상 | 책임 |
| --- | --- | --- |
| `BattleSlotTypes.h` | `EBattleSide` | `Ally`, `Enemy` 구분. |
| `BattleSlotTypes.h` | `FBattleSlotId` | `Side`와 `Index`만 갖는 값. 유효성 및 동등 비교 제공. |
| `BattleSlotAnchor.h`, `.cpp` | `ABattleSlotAnchor : ATargetPoint` | 레벨에 배치하는 슬롯 위치 표식. Slot ID와 기본 Actor Transform 제공. |

`BattleSlotTypes`라는 UObject 클래스와 빈 `.cpp`는 필요 없다. 기존 모듈의 Core·CoreUObject·Engine 및 루트 include 경로를 사용하므로 새 모듈이나 의존성은 추가하지 않는다. 다른 폴더에서는 `Battle/Placement/BattleSlotTypes.h`로 포함한다.

### Slot ID 계약

- `Index`는 0부터 시작한다. `Ally 0`과 `Enemy 0`은 다른 슬롯이다.
- 초기 미지정 값은 `Index = INDEX_NONE`이다. 유효한 진영이고 `Index >= 0`인 경우에만 유효하다.
- `IsValid()`와 `operator==`만 제공한다. 사용하지 않는 해시·정렬 도우미는 추가하지 않는다.
- 구조체 필드는 Anchor의 Details 설정에 사용할 수 있게 노출한다. 유닛 Runtime 안의 `SlotId`는 `VisibleAnywhere, BlueprintReadOnly`로 노출한다.
- `UBattleRuntime`의 실제 유닛 배열은 기존처럼 외부에서 직접 수정할 수 없다.

### Runtime 조회 계약

```cpp
bool GetSlotId(const FGuid& UnitInstanceId, FBattleSlotId& OutSlotId) const;
```

Blueprint에서도 조회할 수 있는 `BlueprintPure` 함수로 제공한다. 존재하며 유효한 슬롯을 가진 유닛이면 복사본과 `true`를 반환한다. 존재하지 않는 ID 또는 유효하지 않은 슬롯이면 `OutSlotId`를 미지정 값으로 비우고 `false`를 반환한다. 호출자는 성공 여부를 확인해야 한다.

별도 슬롯 입력·수정 API는 만들지 않는다. 진영별 배열에 순서대로 추가하는 방식으로 중복·음수 슬롯 생성을 막으므로, 별도 Assignment 생성과 동기화 검증 함수도 필요 없다. 중복 UnitInstanceId는 기존 생성 검증에서 거부한다.

### Anchor 계약

- `ATargetPoint`의 위치·회전·크기와 에디터 표식을 재사용한다.
- Anchor의 `SlotId`는 배치된 인스턴스의 Details에서 설정하고 Blueprint에서는 읽기만 허용한다.
- `CheckForErrors()`를 에디터 빌드에서 재정의하고 `Super` 검사 후 Map Check에 오류를 표시한다.
- 검사 대상은 미지정·음수 Index, 잘못된 Side, 같은 로드된 World 안의 동일 Slot ID 중복이다. 중복 메시지에는 문제 Actor와 Slot ID를 포함한다.
- 중복 검사는 Map Check 실행 시에만 한다. 매 프레임 검사나 자동 번호 수정은 하지 않는다.
- Map Check는 아직 없는 참가 입력을 알 수 없으므로 필요한 Anchor의 누락 여부는 판정하지 않는다. P03 에디터 검증에서 맵별 목록을 확인하고, P20이 실제 참가 목록과 비교해 스폰 전 누락·중복을 거부한다.
- Anchor는 Runtime·UnitInstanceId를 소유하지 않는다. Runtime도 World·Anchor를 참조하지 않는다.

## 3. 최종 폴더 구조

P03 관련 최종 구조다. 기존 템플릿과 설정 폴더는 유지하며, 빌드 생성물은 생략한다. 맵 두 개는 2단계에서 작업자가 생성한다.

```text
Project-TAL/
├─ architecture.md
├─ Docs/
│  └─ Design/
│     └─ TAL-P03.md
├─ Source/
│  ├─ Project_TAL.Target.cs
│  ├─ Project_TALEditor.Target.cs
│  └─ Project_TAL/
│     ├─ Project_TAL.Build.cs
│     ├─ Project_TAL*.h / .cpp                  (기존 파일 유지)
│     ├─ Battle/
│     │  ├─ Runtime/
│     │  │  ├─ UnitDefinition.h / .cpp
│     │  │  ├─ BattleRuntimeTypes.h / .cpp
│     │  │  ├─ BattleSessionTypes.h
│     │  │  └─ BattleRuntime.h / .cpp
│     │  └─ Placement/
│     │     ├─ BattleSlotTypes.h
│     │     └─ BattleSlotAnchor.h / .cpp
│     ├─ Variant_Strategy/                     (기존 유지)
│     └─ Variant_TwinStick/                    (기존 유지)
├─ Content/
│  ├─ TAL/
│  │  └─ Maps/
│  │     ├─ Lvl_TAL_Stage1.umap
│  │     └─ Lvl_TAL_Stage2.umap
│  └─ 기존 콘텐츠 폴더들/
└─ Config/                                    (기존 유지)
```

최종 구조에는 검증용 `Tests` 폴더, 테스트 코드, 테스트 전용 Blueprint·맵을 남기지 않는다. 위 Stage 맵은 이후 업무에서도 사용할 실제 배치 맵이므로 유지한다.

## 4. 설계 후 아키텍처와 동작

```text
진영별 FBattleParticipantInput 배열
  → UBattleRuntime::StartBattle()
  → 기존 입력 검증 및 FBattleUnitRuntime 생성
  → 각 Runtime에 SlotId = (진영, 입력 순서) 저장
  → P05가 SlotId.Index를 동률 정렬 기준으로 조회

레벨의 ABattleSlotAnchor
  → SlotId + Actor Transform
  → P20이 Runtime의 SlotId와 매칭
  → P20이 해당 Transform에 ViewActor 생성
```

`UBattleRuntime`은 참가 유닛과 논리 배치를, 레벨은 월드 위치를 소유한다. 연결 키는 `FBattleSlotId`다. 유닛 식별은 계속 `UnitInstanceId`를 사용한다.

| 상황 | 동작 |
| --- | --- |
| Stage 1 입력 | Allies에 김돌쇠·박무사 순서로 입력하여 Ally 0·1, Enemies의 장산범에 Enemy 0 배정. |
| Stage 2 입력 | 같은 Ally 순서, 서로 다른 인스턴스인 장산범 A·B에 Enemy 0·1 배정. 같은 Definition 사용 가능. |
| N명 입력 | 각 진영에 0..N-1 배정. 인원 상한 규칙은 추가하지 않는다. 기존 StartBattle의 빈 진영 거부는 유지한다. |
| Anchor 이동·회전 | Runtime의 슬롯 번호·진영·유닛 ID는 변하지 않는다. |
| 유닛 사망 | 기존처럼 Runtime을 유지하고 슬롯을 다시 매기거나 당기지 않는다. 행동 목록에서 제외하는 것은 P05 책임이다. |
| 참가 생성 중 실패 | 기존 Reset으로 유닛과 그 안의 슬롯이 함께 제거된다. 재시도는 다시 0부터 시작한다. |
| 전투 종료 | 종료된 Runtime이 유지되는 동안 슬롯 조회 가능. 슬롯은 Stage State로 내보내지 않는다. 다음 전투는 새 Runtime과 입력 순서로 배정한다. |

P03에는 행동 순서 계산, 실제 ViewActor 생성, 파티 UI·영입·프리셋·최대 인원 규칙, 거리·전열·후열 규칙, 슬롯 이동 이벤트를 포함하지 않는다.

## 5. 단계별 구현·검증

### 1단계 — 코드 구현 및 자동 검증

작업 지시: **“TAL-P03 설계의 1단계 구현 및 검증을 진행해.”**

1. `BattleSlotTypes.h`와 `ABattleSlotAnchor`를 작성한다.
2. `FBattleUnitRuntime::SlotId`와 공통 생성 경로의 배정을 연결한다.
3. `GetSlotId()`와 Anchor Map Check 검사를 구현한다.
4. 임시 Unreal 자동화 테스트 파일 하나로 아래 계약을 검증한다.
5. 최초 검증 후 임시 테스트 소스를 삭제한다. 테스트용 객체·World는 테스트 종료 시 정리하고 테스트 Asset은 저장하지 않는다.
6. 테스트 삭제 후 Editor 타깃을 다시 빌드하고, Game 타깃도 빌드하여 에디터 전용 코드가 게임 빌드에 섞이지 않는지 확인한다.
7. 실행 결과와 미검증 항목을 작업 보고에 남기고 `architecture.md`의 구현된 구조를 갱신한다. 실패 항목을 완료로 처리하지 않는다.

| 검증 항목 | 기대 결과 |
| --- | --- |
| 각 진영 1·2·4명 조합 및 2vs1·2vs2 | 각 유닛에 자기 진영의 입력 순서대로 0..N-1이 한 번만 배정된다. |
| 동일 적 Definition 두 명 | 서로 다른 UnitInstanceId와 Enemy 0·1을 가진다. |
| 없는 ID 조회 | `false`와 미지정 Slot ID를 반환한다. 직전 성공 결과가 남지 않는다. |
| 중복 UnitInstanceId 또는 중간 참가자 오류 | StartBattle 실패, 양 진영 배열 비움, 다시 유효 입력으로 시작하면 0부터 배정. |
| 사망 및 전투 종료 | 남아 있는 Runtime의 Slot ID 유지, Stage State에 슬롯 정보 미포함. |
| 읽기 결과 복사본 수정 | Runtime 원본의 슬롯이 변하지 않는다. |
| Anchor 이동·회전 | 같은 UnitInstanceId의 Slot ID는 유지되고 Anchor Transform만 바뀐다. |
| 유효성·중복 검사 | 미지정/음수 Index·잘못된 Side 거부. 같은 진영/번호 중복은 Map Check 오류, Ally 0과 Enemy 0 조합은 정상. |

Anchor 오류 검증은 예상 오류를 명시한 자동화 검사로 확인하고 실제 맵에서도 2단계 Map Check로 확인한다. 테스트 소스 삭제 후 실패 수정으로 재검증이 필요하면 임시 파일을 다시 만들고 해당 검증 후 삭제한다.

### 2단계 — 작업자의 에디터 설정 및 업무 항목 검증

작업 지시: **“1단계 결과를 확인하고, TAL-P03 설계의 2단계 에디터 설정 및 검증을 진행해.”**

1. 1단계 빌드가 완료된 상태로 에디터를 다시 연다. 새 C++ 타입 추가는 Live Coding만으로 확인하지 않는다.
2. 콘텐츠 브라우저에서 `/Game/TAL/Maps` 폴더를 만든다.
3. World Partition을 사용하지 않는 빈 레벨 두 개를 만들고 `Lvl_TAL_Stage1`, `Lvl_TAL_Stage2`로 저장한다. 각 Stage는 별도 맵으로 연다.
4. C++ `BattleSlotAnchor` 클래스를 레벨에 직접 배치한다. Blueprint 파생 클래스나 메시·스프라이트 Asset은 필요 없다.
5. 각 Anchor의 Details에서 `SlotId.Side`, `SlotId.Index`, 위치·회전을 설정한다.

| 맵 | 권장 Actor Label | Side | Index | 이후 연결할 유닛 |
| --- | --- | --- | --- | --- |
| Stage 1 | Slot_Ally_0 | Ally | 0 | 김돌쇠 |
| Stage 1 | Slot_Ally_1 | Ally | 1 | 박무사 |
| Stage 1 | Slot_Enemy_0 | Enemy | 0 | 장산범 |
| Stage 2 | Slot_Ally_0 | Ally | 0 | 김돌쇠 |
| Stage 2 | Slot_Ally_1 | Ally | 1 | 박무사 |
| Stage 2 | Slot_Enemy_0 | Enemy | 0 | 장산범 A |
| Stage 2 | Slot_Enemy_1 | Enemy | 1 | 장산범 B |

Actor Label은 사람이 구분하기 위한 이름이다. 실제 연결은 Side와 Index로 하며, 위 유닛 이름이나 Definition을 Anchor에 저장하지 않는다. 월드 좌표는 작업자가 구도를 보며 정한다. 특정 좌표나 Actor 나열 순서로 슬롯을 추정하지 않는다.

6. 각 맵에서 Map Check를 실행한다. Stage 1은 3개, Stage 2는 4개의 위 ID 조합이 있는지 직접 확인한다.
7. Anchor 하나를 잠깐 복제해 같은 ID의 중복 오류를 확인한다. 복제본을 삭제하고 다시 Map Check를 실행하여 슬롯 관련 오류가 없는 상태로 저장한다.
8. Anchor 위치·회전을 바꿔도 Side와 Index가 유지되는지 확인한다. Runtime까지 포함한 위치 분리 검증은 1단계 자동 검사 결과와 함께 판단한다.

현재 C++에는 실제 맵에서 `StartBattle()`을 호출하는 전투 진입 코드가 없다. P03에서는 이를 위한 영구 GameMode·테스트 실행 Actor를 추가하지 않는다. 참가 배열과 논리 배정은 1단계에서 검증하고, 맵에서는 Anchor 구성을 검증한다. 실제 캐릭터 표시와 자동 전투 진입은 P20 및 스테이지 통합 업무에서 연결한다. P03 완료 시 PIE에서 캐릭터가 보이는 것은 완료 조건이 아니다.

최종 업무 검증은 N개 슬롯, 2vs1·2vs2, 논리/위치 분리, 범위 밖 기능 부재를 자동 검사 결과와 두 맵의 설정 결과에 대응시킨다. 에디터 작업이 끝나지 않았다면 코드 완료와 업무 전체 완료를 구분해서 보고한다.

## 6. 작업자가 다음에 지시할 작업

P03의 구현·검증은 완료했다. 후속 업무에서는 P05가 Slot ID를 행동 순서 계산에 사용하고, P20이 단일 Runtime 저장 방식에 맞춰 Anchor 조회 및 View 생성을 구현한다. 다음 업무를 시작할 때 해당 업무의 구현 설계를 지시한다.

## 7. 1단계 검증 결과 — 2026-09-05

- Unreal Engine 5.8.1 / Win64 Development에서 검증했다.
- 임시 테스트 포함 Editor 빌드: 성공.
- `ProjectTAL.P03.Runtime`: 성공. 1·2·4명씩 9개 조합(2vs1·2vs2 포함), 같은 Definition의 독립 ID·HP, 읽기 복사본 보호, 없는 ID 조회, 실패 시 전체 초기화와 재시작, 사망·전투 종료 후 슬롯 유지를 확인했다.
- `ProjectTAL.P03.Anchors`: 성공. 미지정·음수 Index·잘못된 Side, 같은 ID 중복의 Map Check 오류와 다른 진영의 같은 번호 허용, Anchor 위치·회전·크기 변경과 논리 슬롯의 분리를 확인했다.
- 자동화 결과: 성공 2, 경고 포함 성공 0, 실패 0, 미실행 0. 오류 입력 검사의 Map Check 메시지는 예상 오류로 검증했다.
- 최초 테스트 실행 후 `BattleSlotVerification.cpp`와 해당 임시 컴파일 부산물 4개를 삭제했다. 테스트 소스·테스트 Asset은 남기지 않았다.
- 테스트 삭제 후 Editor 빌드: 성공. Game 타깃 빌드: 성공.
- `git diff --check`: 통과. 커밋은 작성하지 않았다.

검증 기록은 Git에서 제외되는 `Saved` 아래에 있다.

| 기록 | 경로 |
| --- | --- |
| 테스트 결과 | `Saved/Automation/P03/index.json` |
| 테스트 실행 로그 | `Saved/Logs/P03-Automation.log` |
| 테스트 포함 Editor 빌드 | `Saved/Logs/P03-Editor-WithTests.log` |
| 테스트 제거 후 Editor 빌드 | `Saved/Logs/P03-Editor-Final.log` |
| Game 빌드 | `Saved/Logs/P03-Game-Final.log` |

위 1단계 결과는 코드와 임시 World에 대한 검증이다. 실제 Stage 맵 검증은 아래 2단계 결과에 기록한다.

## 8. 2단계 설정 및 검증 결과 — 2026-09-05

별도의 Unreal Editor 프로세스에서 기본 Python 편집 API로 두 맵을 생성·설정했다. World Partition을 사용하지 않는 빈 레벨에 C++ Anchor를 직접 배치했다. 현재 열려 있던 사용자의 에디터를 조작하거나 종료하지 않았다.

| 맵 | Anchor | 위치 X, Y, Z (cm) | Yaw |
| --- | --- | --- | --- |
| `Lvl_TAL_Stage1` | Ally 0 | -300, -150, 0 | 0° |
| `Lvl_TAL_Stage1` | Ally 1 | -300, 150, 0 | 0° |
| `Lvl_TAL_Stage1` | Enemy 0 | 300, 0, 0 | 180° |
| `Lvl_TAL_Stage2` | Ally 0 | -300, -150, 0 | 0° |
| `Lvl_TAL_Stage2` | Ally 1 | -300, 150, 0 | 0° |
| `Lvl_TAL_Stage2` | Enemy 0 | 300, -150, 0 | 180° |
| `Lvl_TAL_Stage2` | Enemy 1 | 300, 150, 0 | 180° |

- 두 맵 모두 저장 후 다시 열어 Anchor 수, Side·Index, Actor Label, 위치·회전을 확인했다.
- 각 맵에서 Ally 0을 임시 복제하고 실제 `MAP CHECK DONTDISPLAYDIALOG` 명령을 실행했다. 원본·복제본에 각각 중복 오류 1개씩, 총 2개가 검출되었다.
- 임시 복제본 삭제 후 최종 Map Check: 두 맵 모두 오류 0, 경고 0.
- 저장된 맵을 다시 연 뒤 Map Check: 두 맵 모두 오류 0, 경고 0.
- Anchor 위치·회전을 변경해도 Side·Index가 유지됨을 확인하고 원래 배치로 복구하여 저장했다.
- 각 실행 후 임시 `P03_SetupMaps.py`를 삭제했다. 임시 복제 Actor와 테스트 전용 맵은 최종 결과에 없다.
- 2단계에서는 C++ 코드를 추가 변경하지 않았다. 1단계의 Editor·Game 빌드 결과를 사용한다.

| 완료 조건 | 근거 | 결과 |
| --- | --- | --- |
| 양 진영 N개 논리 슬롯 | 1단계 1·2·4명 조합 자동 검사 | 통과 |
| Stage 1 2vs1 / Stage 2 2vs2 배치 | 1단계 참가 입력 검사 + 실제 맵의 3개·4개 Anchor 저장·재로드 | 통과 |
| 슬롯 순서와 월드 위치 분리 | 1단계 Runtime/Transform 검사 + 2단계 실제 Anchor 이동·회전 검사 | 통과 |
| 파티 편성 기능 미포함 | 코드 변경 범위 및 맵 구성 확인 | 통과 |

최종 기록: `Saved/Logs/P03-Maps-Final.log`, `Saved/Automation/P03-Maps/placement.json`. 기본 배치는 X축으로 마주 보는 구성이다. NullRHI로 데이터와 Map Check를 검사했으며, 렌더링된 화면의 구도 검토나 캐릭터 표현 검증은 수행하지 않았다. 실제 유닛 View 생성은 P20 범위다.

진행 중 명령 처리 전용 모드에서 Actor 복제 시 Unreal이 종료되어 일반 Editor 모드로 전환했다. 이어 임시 회전 검사 실패를 수정하고, 이름을 지정한 회전 인자 및 허용 오차로 전체 배치·저장·재로드 검증을 다시 통과했다. 이전 시도 로그는 `P03-Maps.log`, `P03-Maps-Editor.log`에 남겼다. 최종 실행의 엔진 초기화 구간에도 별도 `LogAutomationTest: Condition failed` 메시지가 있으나 원인은 확인하지 않았다. 위 성공 판정은 명시적으로 구분한 P03 검사 구간과 저장 결과에 대한 것이다.

## 9. 최종 변경 검토 — 2026-09-05

완료 조건 4개를 위 검증 기록과 최종 변경에 대조했다. 추가 C++ 변경이 없어 통과한 자동화 검사와 최종 Editor·Game 빌드 결과를 사용한다.

커밋 대상은 총 10개 파일이다.

- 기존 C++ 수정 3개: `BattleRuntime.h`, `BattleRuntime.cpp`, `BattleRuntimeTypes.h`.
- 신규 C++ 3개: `BattleSlotTypes.h`, `BattleSlotAnchor.h`, `BattleSlotAnchor.cpp`.
- 신규 맵 2개: `Lvl_TAL_Stage1.umap`, `Lvl_TAL_Stage2.umap`.
- 문서 2개: `Docs/Design/TAL-P03.md`, `architecture.md`.

검증용 소스·스크립트는 삭제되었으며, 검증 로그와 빌드 생성물은 커밋 대상에 포함하지 않는다. 파티 편성 기능, ViewActor 생성, 임의 슬롯·위치 fallback은 추가하지 않았다.
