# TAL-P17 무기 운용 부위 및 성능 보정

- 설계 확정일: 2026-09-15
- 상태: 확정된 P17 범위 구현·검증 완료.
- 작업자 답변: 세 질문 모두 예. 추가 설계 질문 없음.
- 범위: 순수 운용 계산과 기존 P12/P13 결합 자동 검증. Snapshot 공급·아군 무기 공격 분류·실제 전투 연결·PIE는 P18에 인계한다.
- 원칙: Ponytail full. 기존 Profile 검증·몸 상태 계산·피해 계산을 재사용한다.

## 근거와 확정 결정

| 자료 | 적용 규칙 |
|---|---|
| [P17 업무](https://app.notion.com/p/3b77cdeaf1ce81498b73d90e91912e6a) | 정상·최소·대체·사용 불가, 절단만 부위 부재, 운용 보정과 P12 책임 분리 |
| [전투 기획](https://app.notion.com/p/3b37cdeaf1ce81c1ac29e5edc5425bc7)·[기술 설계](https://app.notion.com/p/3b37cdeaf1ce8104bd01ffeee97b6f7e) | 전투 중 Inventory·장착 상태를 직접 조회하지 않는다. |
| [P12](https://app.notion.com/p/3b57cdeaf1ce81b0b359d245b7f34693) | 사용 부위 최악 상태와 골절 보정을 한 번 적용한다. |
| [P18](https://app.notion.com/p/3b77cdeaf1ce81b6ba93d46879d49672) | 장비 값·운용 프로필을 불변 Snapshot으로 공급한다. |
| [봉](https://app.notion.com/p/3b77cdeaf1ce81ec9cd1e8c44b199a04) | 오른팔 정상, 왼팔 대체 0.6/-15, 양팔 절단 사용 불가 |
| [칼](https://app.notion.com/p/3b77cdeaf1ce8126a821f99edb82dc29) | 양팔 정상, 한 팔 최소 0.6/-10, 양팔 절단 사용 불가 |

작업자가 2026-09-15 확정한 내용:

1. P17은 순수 계산과 결합 자동 검증으로 완료를 판단한다. 실제 Snapshot 공급·전투 연결·PIE는 P18 완료 조건으로 인계한다.
2. 무기 공격의 몸 상태·골절은 기존 고정 팔 목록 대신 실제 선택된 운용 팔로 계산한다.
3. 무기 보정은 아군 무기 기본 공격·무기 스킬에 적용한다. 장산범 행동·모방은 제외한다. 실제 스킬 분류 구현은 P18에서 수행한다.

현재 Snapshot에는 `bIsSet`만 있다. P17에서 임시 Inventory 조회나 Snapshot 공급을 만들지 않는다. 기존 스킬 실행은 고정 UsageParts의 동작을 유지하고 P17 자동 검증만 선택 운용 팔을 공통 함수에 전달한다.

## 1. 변경되는 클래스와 함수

| 파일·대상 | 변경 책임 |
|---|---|
| `Equipment/EquipmentTypes.h`의 `FWeaponOperationProfile` | 일반 C++ `Validate()` 선언. 리플렉션 필드 변경 없음. |
| `Equipment/EquipmentDefinition.cpp` | 기존 Profile 검증을 위 함수로 옮겨 Definition과 Resolver가 함께 호출한다. 기존 오류의 자산 경로 표시를 유지한다. |
| `Battle/Skills/SkillExecutionTypes.h` | 지정 부위의 기존 P12/P13 보정을 계산하는 일반 C++ 함수 선언. |
| `Battle/Runtime/BattleRuntime.cpp` | 기존 몸 상태·골절 계산을 공통 순수 함수로 추출하고 기존 호출부에서 사용한다. 부분 허용·최소 개수·HitCount·모방 처리는 호출부에 유지한다. |
| `Battle/Parts/PartStateResolver.cpp` | 기존 자동화 구조에 P17 운용·P12/P13 결합·P09 단계 검증을 추가한다. 새 테스트 파일은 만들지 않는다. |

`FEquipmentSnapshot`, `USkillDefinition` 필드, Skill Context의 운용 필드는 변경하지 않는다. P09 계산 순서와 기존 명중 계산을 재사용하며 실제 입력 연결은 P18에 남긴다.

## 2. 추가되는 클래스·책임·폴더

`Source/Project_TAL/Battle/Equipment/WeaponOperationResolver.h/.cpp`를 추가한다.

- `EWeaponOperationState`: Normal, Minimum, Alternative, Unavailable.
- `FWeaponOperationResult`: 상태, 선택된 Part ID 배열, 피해 배율, 명중 보정.
- `FWeaponOperationResolver`: 검증된 Profile 규칙과 공격자 부위 상태로 결과만 계산한다.
- 일반 C++ 타입만 사용한다. 새 UObject·Actor·Data Asset·UENUM·USTRUCT·Blueprint 공개 API는 필요하지 않다.
- 별도 사용 가능 bool은 두지 않는다. 잘못된 입력은 함수 실패, 양팔 절단은 성공한 Unavailable 결과로 구분한다.

## 3. 최종 관련 폴더 구조

아래는 이번 변경 관련 파일이다. 그 밖의 기존 파일은 유지한다.

```text
Source/Project_TAL/
├─ Equipment/
│  ├─ EquipmentTypes.h
│  └─ EquipmentDefinition.cpp
└─ Battle/
   ├─ Equipment/
   │  └─ WeaponOperationResolver.h/.cpp   신규
   ├─ Skills/SkillExecutionTypes.h
   ├─ Runtime/BattleRuntime.cpp
   └─ Parts/PartStateResolver.cpp
Docs/Design/TAL-P17-Weapon-Operation.md
architecture.md                           구현 검토 뒤 실제 구조만 기록
```

Content 폴더·자산은 추가하지 않는다.

## 4. 설계 후 아키텍처

```text
기존 경로: UsageParts → 공통 몸 상태·골절 계산 → 기존 최소 개수·HitCount·모방 처리
P17 검증: Profile + 공격자 부위 → 운용 결과 → 선택 운용 팔의 같은 공통 계산
           → 기존 P09의 운용·몸 상태 입력 → 단계별 피해 검증
P18 인계: 장착 상태 → Snapshot → 아군 무기 공격 분류 → 실제 Context·P08/P09 연결
```

### 운용 계산

- `FWeaponOperationProfile::Validate()`로 기존 None·중복·필요 개수·수치 검사를 재사용한다.
- 활성 프로필 ID가 공격자의 Definition 또는 Runtime에 없으면 명시적으로 실패한다. 절단으로 처리하지 않는다.
- 정상·무력화·손상은 존재한다. 절단만 존재 개수에서 제외한다.
- Primary의 Normal → Minimum → 허용된 Alternative 순서로 판정한다.
- 선택 ID는 해당 운용 배열의 비절단 ID를 원래 배열 순서대로 반환한다.
- 비활성 Alternative 필드의 잔여 ID·값은 검사하거나 사용하지 않는다.
- Profile·Definition·Runtime 원본은 변경하거나 보관하지 않는다.

### 공통 몸 상태·골절 계산

`CalculateBodyStateModifiers(Unit, Skill, PartIds, OutResult)`는 지정 ID의 Runtime 존재, 비절단 개수, 최악 상태·원인 ID, 스킬 재정의 또는 기본 상태 보정, 골절 0.9/-5를 계산한다. 기본 무력화는 0.75/-10, 손상은 0.5/-20이다.

부분 사용 허용·최소 개수·HitCount·모방 HitCount 정책은 기존 Runtime 호출부에 남긴다. 공통 함수의 HitCount 기본값은 1이다. 운용 부족 보정을 몸 상태 함수에서 다시 만들지 않는다.

### 구현 단계

1. 기존 Profile 검증을 공통 함수로 옮기고 순수 운용 Resolver를 구현한다.
2. P12/P13 몸 상태·골절 계산을 공통 함수로 추출한다. 기존 실행 동작을 유지하며 선택 운용 팔의 결합 자동화를 추가한다.
3. Editor/Game 빌드와 `ProjectTAL` 기존 자동화 전체를 실행한다. 담당자가 diff와 결과를 직접 검토한다.
4. 실제 구현·MCP 읽기 확인·검증 결과로 문서와 아키텍처·노션을 갱신한다.

2026-09-15 작업자가 이번 업무에 한해 루트 에이전트의 직접 구현·검증을 허용했다. 루트가 단독으로 코드를 작성하고 기존 담당자가 읽기 검토를 수행했다.

## 5. MCP 자산·필드·근거·검증과 수동 항목

### 실제 조회한 자산 값

조회일: 2026-09-15. `find_assets` → `list_properties` → `get_properties`의 실제 응답을 확인했다. 필드 접두사는 `weaponData.operationProfile`이다.

| 경로·필드 | 현재 저장값 | 판정 |
|---|---|---|
| `/Game/DataAssets/EquipmentDefinition/Weapon/DA_Equipment_Staff` | `equipmentId=staff_default`, `weaponClassId=staff`, `attackType=Blunt`, `equipSlot=MainHand` | 기존 봉 |
| 봉 `primaryPartIds[0]` | `d_arm_right` | 오른팔 정상 |
| 봉 `normalRequiredPartCount/minimumRequiredPartCount` | 1/1 | 기존 프로필 |
| 봉 `minimumDamageMultiplier/minimumAccuracyModifier` | 1/0 | 기존 프로필 |
| 봉 `bAlternativeAllowed/alternativePartIds[0]` | true/`d_arm_left` | 왼팔 대체 |
| 봉 `alternativeDamageMultiplier/alternativeAccuracyModifier` | 0.6/-15 | 봉·P17 기획 일치 |
| `/Game/DataAssets/EquipmentDefinition/Weapon/DA_Equipment_Sword` | `equipmentId=sword_default`, `weaponClassId=sword`, `attackType=Slash`, `equipSlot=MainHand` | 기존 칼 |
| 칼 `primaryPartIds[0]`, `[1]` | `m_arm_right`, `m_arm_left` | 양팔 정상 |
| 칼 `normalRequiredPartCount/minimumRequiredPartCount` | 2/1 | 한 팔 최소 |
| 칼 `minimumDamageMultiplier/minimumAccuracyModifier` | 0.6/-10 | 칼·P17 기획 일치 |
| 칼 `bAlternativeAllowed` | false | 대체 없음 |

float 0.6은 MCP 직렬화에서 `0.60000002384185791`로 읽힌다. 칼의 비활성 Alternative 잔여값은 `[d_arm_left]`, 0.8/+5이며 사용하지 않는다. 두 자산의 일반 장비 보정은 1/+5로 읽혔다. 이는 별도 장비 보정으로 이번 P17 설정 범위에 포함하지 않는다.

### 직접 설정과 저장

- P17 활성 운용 값이 이미 저장되어 있어 새 자산 생성·기존값 재설정은 필요하지 않다.
- `AssetTools.save_assets`, `ObjectTools.set_properties`, `DataAssetTools.create` 스키마도 확인했지만 호출하지 않았다.
- 현재 맵 조회 결과는 `/Game/TAL/Maps/L_For_Debug`다. 이번 P17에는 맵 변경·PIE가 없다.
- 루트가 프로젝트 EngineAssociation 5.8, UE_5.8 Build.bat/UnrealEditor-Cmd.exe와 Editor/Game Target을 확인했다.
- 조회를 이번 저장·Data Validation·PIE 성공으로 표현하지 않는다. 추가 설정이 필요해지면 노션 근거와 현재값을 먼저 확인한 뒤 저장·재조회한다.

### 검증 계획

- 봉·칼의 양팔 4상태 조합: 정상·최소·대체·사용 불가 및 피해·명중 값.
- 잘못된 Profile·존재하지 않는 활성 ID와 정상 Unavailable 구분.
- 입력 원본 불변, 비활성 Alternative 무시.
- 선택 팔의 무력화·손상·골절 한 번 적용, 사용하지 않는 반대 팔의 손상·골절 무영향.
- 복수 사용 팔의 최악 상태 하나 적용.
- 기존 P09 장비 → 운용 → 몸 상태 단계와 최종 정수 내림. float 0.6 및 골절 결합도 실제 피해 계산기로 검사한다.
- 운용 명중과 몸 상태 명중은 별도 값으로 검사한다. 실제 P08 전투 연결을 검증했다고 기록하지 않는다.
- 기존 P12/P13/P14와 P15/P16 회귀를 포함한 `ProjectTAL` 자동화 전체, Editor/Game 빌드.

리플렉션·Blueprint 공개 API를 바꾸지 않으므로 이 변경만을 이유로 BP 전체 컴파일은 수행하지 않는다. 새 검증 파일은 만들지 않고 기존 테스트 파일은 유지한다.

### 남은 수동 작업

확정된 P17 완료 조건에는 필수 수동 에디터 작업이 없다. Snapshot 공급·실제 전투 연결·PIE는 P18의 구현·검증 업무이다. 이번에 수행하지 않은 작업을 사용자의 수동 미완료 항목으로 바꾸지 않는다.

P18에서 사람의 확인이 필요해지면 프로젝트·맵·대상 자산·메뉴·버튼·Details 분류·필드값·배열 번호·ID·Compile·Save·PIE 순서와 정상 결과·오류 재현 절차를 실제 구현 후 안내한다. 아직 없는 조작 버튼이나 경로는 만들지 않는다.

## 6. 작업자가 다음에 지시할 작업

이번 P17은 확정 범위대로 구현·검증을 진행한다. 추가 승인이나 자산 이름 답변은 필요하지 않다. 완료 후 다음 업무 진행을 지시하면 조정자가 선행 조건과 번호 순서를 다시 확인한다. P18에 위 공급·분류·실제 연결·PIE를 인계한다.

## 구현·검증 결과

설계 재검토와 MCP 읽기 확인을 완료했다. P17 노션의 기존 설계를 최소 범위 취소선과 날짜 수정으로 보존했고, 완료 조건의 자동 검증 범위와 P18 인계를 저장·재조회했다. 최종 검증에 따라 P17만 완료 처리하며 P18은 시작하지 않는다.

2026-09-15 구현자 생성 시 `agent thread limit reached` 오류가 발생했다. 작업자가 루트의 직접 구현·검증 예외와 하위 에이전트 한도 증가를 허용했다. `.codex/config.toml`의 `agents.max_concurrent_threads_per_session`을 2에서 3으로 변경하고 저장값을 확인했다. 현재 열린 작업에 즉시 적용되는지는 검증하지 않았다.

확정된 코드 7개 파일을 구현했고 담당자의 읽기 코드 리뷰에서 수정이 필요한 결함은 발견되지 않았다. 신규 회귀 검사는 기존 `PartStateResolver.cpp`에 추가했다. 신규 테스트 파일은 생성하지 않았으므로 삭제할 새 테스트 파일·폴더도 없다. 아래 검사는 현재 소스에서 재실행할 수 있다.

### 실행 결과 (2026-09-15)

| 검사 | 실제 결과 |
|---|---|
| 최초 제한된 환경의 Editor 빌드 | DotNet 시작 메시지 이후 진행·로그 생성이 없어 중단. 원인 단정 없이 권한을 높여 재실행했다. |
| 첫 정상 실행 Editor 빌드 | C++ 파일 모두 컴파일. 열린 에디터가 DLL을 점유하여 링크 LNK1104 실패. `P17-Editor-Build.log`에 기록. |
| Editor 최종 빌드 | 대상 에디터의 Project_TAL 명령줄을 확인하고 `CloseMainWindow()` 정상 종료 후 재실행, exit 0 / Succeeded. |
| Game 최종 빌드 | exit 0 / Succeeded. |
| ProjectTAL 자동화 | exit 0. 3개 성공, 실패 0, 미실행 0. 각 검사 오류 0·경고 0. |
| P17 추가 사례 | 봉·칼 양팔 상태 32조합, 선택 부위 순서, 원본 유지, 활성 ID 오류, 비활성 대체값 무시, P12/P13 보정과 P09 피해 30·54 검증 통과. |
| 기존 회귀 | P10에 포함된 P12/P13/P14와 P15·P16 모두 통과. |
| 최종 diff | `git diff --check` 성공. Content 변경 없음. |

자동화 시작 전 엔진 초기화 로그에 `Condition failed` 메시지가 있지만, ProjectTAL 실행 구간과 최종 JSON 보고서의 3개 검사는 모두 오류·경고 0이다. 전체 초기화 로그가 무오류였다고 판정하지 않는다.

실행한 최종 명령 (PowerShell):

```powershell
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Build/BatchFiles/Build.bat' Project_TALEditor Win64 Development '-Project=C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject' -WaitMutex -NoHotReloadFromIDE '-Log=C:/Users/junny/Desktop/Unreal5/Project-TAL/Saved/Logs/P17-Editor-Final.log'
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Build/BatchFiles/Build.bat' Project_TAL Win64 Development '-Project=C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject' -WaitMutex -NoHotReloadFromIDE '-Log=C:/Users/junny/Desktop/Unreal5/Project-TAL/Saved/Logs/P17-Game-Final.log'
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' 'C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject' -unattended -nop4 -nosplash -NullRHI -nosound '-ExecCmds=Automation RunTests ProjectTAL' '-TestExit=Automation Test Queue Empty' '-AbsLog=C:/Users/junny/Desktop/Unreal5/Project-TAL/Saved/Logs/P17-Automation.log' '-ReportExportPath=C:/Users/junny/Desktop/Unreal5/Project-TAL/Saved/Automation/P17' -stdout -FullStdOutLogOutput
```

- 보고서: `Saved/Automation/P17/index.json`.
- 이번 자산 저장·Data Validation 명령·BP Compile·PIE는 수행하지 않았다. 기존 자산 활성값은 MCP로 읽어 기획과 대조했고, Profile 검증은 기존 P15 자동화를 통해 확인했다. 자산·리플렉션·BP 공개 API 변경은 없다.
- 에디터를 기존 `/Game/TAL/Maps/L_For_Debug`로 다시 열고 MCP 현재 레벨 조회로 복원을 확인했다. 실제 스킬 장비 연결의 PIE 검증으로 간주하지 않는다.

## GitHub 커밋용 문안

### Summary

TAL-P17 무기 운용 계산과 부위 상태 보정 결합 검증 구현

### Description

- 기존 Profile 검증을 공통화하고 정상·최소·대체·사용 불가를 계산하는 순수 Resolver를 추가했다.
- 기존 몸 상태·골절 계산을 재사용하고 봉·칼 32조합 및 P09 결합 회귀를 추가했다. Editor/Game 빌드와 ProjectTAL 자동화 3개가 통과했다.
- MCP로 기존 봉·칼의 활성 운용값을 확인했다. 신규 자산 설정과 필수 수동 작업은 없다.
- Snapshot 공급·무기 공격 분류·실제 Context/P08/P09 연결·PIE는 P18에 인계했다.
- 요청에 따라 프로젝트 하위 에이전트 한도를 2에서 3으로 늘렸다.

Git add·커밋·push·PR은 수행하지 않는다.
