# TAL-P21 최소 전투 HUD

## 근거와 범위

- 업무: https://app.notion.com/3b57cdeaf1ce8127a888c6538ed09759
- 전투 기획: https://app.notion.com/3b37cdeaf1ce81c1ac29e5edc5425bc7
- 부위 기획: https://app.notion.com/3b57cdeaf1ce819a9940e06b150c3170
- 기술 설계: https://app.notion.com/3b37cdeaf1ce8104bd01ffeee97b6f7e
- 김돌쇠 기본 봉 공격: https://app.notion.com/3b77cdeaf1ce811d9758e290fa2fa490
- 박무사 기본 칼 공격·가로 참격: https://app.notion.com/3b77cdeaf1ce811e8671f14a1a734b97
- P22 대상 선택·기억·카메라는 이번 업무에서 구현하지 않는다: https://app.notion.com/3b57cdeaf1ce813b987ece096c8bea3a

현재 차례/AP, 복수 아군 HP, 선택 적 전체/부위 HP·상태, 파괴 누적, 생존 순서·속도, 행동 가능 여부, 실행 결과 피드백, 장비 Snapshot 스탯을 표시한다. 최종 스타일·인벤토리 UI·정식 스킬 소유 시스템은 제외한다. 기존 Debug BP의 ID·스킬 후보·실행 결과를 입력으로 사용한다.

## 확정된 파괴 표시 규칙

2026-09-17 사용자 확정: 선택 행동의 실제 공격 타입을 우선한다. 해당 타입이 선택 부위를 파괴할 수 없거나 행동 미선택이면 파괴 가능한 타입 중 누적/Threshold 비율이 가장 높은 타입을 표시한다. 동률은 타격(Blunt)이다.

- 실행 불가 상태라도 선택 공격의 실제 타입은 유지한다. Guard·Wait·EndActivation은 공격 타입이 없다.
- 맨손 기본공격은 스킬 자산 타입과 관계없이 Blunt다. 기존 실행과 조회가 작은 순수 타입 결정 함수를 공유한다. 유효한 공격자·스킬 없이 추측하지 않는다. 모방은 실제 선택된 기록이 있을 때만 그 타입을 사용한다.
- 비율 비교는 100% 제한 전에 한다. 양수 Threshold는 int64 교차 곱으로 비교한다.
- Threshold 0일 때 누적 0은 비교 진행도 0, 양수는 모든 유한 비율보다 높게 처리한다. 전투 규칙은 변경하지 않는다.
- 두 타입 모두 파괴 불가능하면 주요 타입 없음·진행 바 숨김·파괴 불가를 표시한다. 상세에서는 실제 누적값을 유지한다.
- 진행 바만 0~1로 제한한다. 실제 수치와 `Threshold 초과 시 파괴` 설명을 표시한다. 같음은 파괴 완료가 아니다.

## 변경·추가 클래스와 최종 폴더 구조

```text
Source/Project_TAL/Battle/
├─ Runtime/BattleRuntime.h/.cpp       기존 검증 재사용 상세 조회·실제 공격 타입 조회
└─ UI/
   ├─ BattleHUDTypes.h               표시 전용 값
   ├─ BattleHUDLibrary.h/.cpp        정적 조회·피드백 변환
   └─ BattleHUDWidget.h/.cpp         native UMG 표시
Docs/Design/TAL-P21-Minimal-Battle-HUD.md
architecture.md
```

- UBattleRuntime은 기존 실행 계획 검증을 재사용한다. AP·차례 거절 원인을 표시할 수 있도록 필요한 조회만 보완하며 실행 규칙은 유지한다. 부위·무기 실패는 기존 UsagePartsUnavailable을 공통 문구로 표시해 판정 중복을 피한다.
- UBattleHUDLibrary는 Runtime을 호출 인수로만 받고 GUID·부위 ID·후보 스킬을 표시 값으로 바꾼다. UObject 참조나 상태를 장기 보관하지 않는다.
- UBattleHUDWidget은 복사된 이름·숫자·ID·문구만 표시한다. Runtime·Definition·View 참조를 소유하지 않는다. 기존 UMG/Slate 의존성을 사용한다.
- 새 Content 자산은 만들지 않는다. 기존 BP에서 native Widget을 생성한다.

## 아키텍처

기존 Debug BP의 Runtime·선택 ID·스킬 후보 → 정적 조회 경계 → 표시 값 → HUD.
실제 전투 호출의 반환 결과 → 피드백 변환 → HUD.

HUD는 전투를 실행하거나 차례를 진행하지 않는다. 기존 제어 흐름이 변경 요청을 끝낸 뒤 갱신한다. 차례 시작 실패에도 출혈·사망이 반영될 수 있으므로 갱신한다. 종료 시 Widget을 제거한다. 매 프레임 후보 전체 검사는 하지 않는다.

GetCurrentRoundView의 현재 ID는 bActivationInProgress와 함께 해석한다. 출력은 조회 전에 초기화해 실패 시 이전 값을 표시하지 않는다. 순서·속도·전체 최대 HP는 기존 조회값을 재사용한다. 피해 적용 전 OnUnitHit 대신 실제 DirectResults·SecondaryResults·상태 전이 결과를 사용한다.

## 구현 단계

1. 표시 값·공통 조회·native Widget을 구현한다. 사용자 확정 규칙과 아래 검증 기준을 유지한다.
2. MCP가 연결되면 대상 프로젝트·실제 도구 스키마·기존 BP 그래프를 읽고 기존 BP에 생성·갱신·결과 전달·제거를 연결한다. 연결이 계속 불가하면 설정을 완료로 주장하지 않고 수동 인계를 작성한다.
3. 합의한 자동화 묶음·기존 회귀 검사·영향받는 BP 컴파일·PIE를 수행한다. 새 검증 파일은 삭제하고 최종 빌드를 수행한다. 실행 불가 검증은 원인과 함께 남긴다.
4. 담당자가 쓰기 종료 뒤 diff·완료 조건을 검토하고 실제 구현 구조·노션 결과를 갱신한다. 필요한 수동 확인이 남으면 업무 완료 처리하지 않는다.

## 최소 검증과 성공 기준

| 항목 | 검증·성공 기준 |
|---|---|
| 현재 차례/AP/복수 HP | 고정 시드 아군2·적2. 현재 ID와 강조 일치, 아군별 HP 독립 갱신, 플레이어 현재/최대 AP 표시, 적 AP 숨김 |
| 선택 적/부위 | 동일 Definition 두 적의 GUID 전환 시 독립 값, 무효·미선택·제거 시 오래된 값 없음 |
| 파괴 표시 | 선택 타입 우선, 파괴 불가/비공격 선택 시 최대 비율, 동률 Blunt, 100% 초과, Threshold 0/동일/초과, 두 타입 파괴 불가, 재사용 불가 맨손도 Blunt |
| 순서/속도 | 기존 라운드 순서·FinalSpeed 그대로, 사망 제외, 현재/완료 차례 구분 |
| 행동/스킬 | 기본공격 소모·AP 부족·Guard 부위 절단·무기 운용 불가·보호 조건에서 조회와 실제 요청 일치. 무력화·손상만으로 사용 불가 처리 금지 |
| 피드백 | 실제 적중/빗나감/보호·직접 최종 피해·2차 AppliedDamage·직접/종속 상태 전이 표시 |
| Snapshot | 무기 배율·명중 보정·Snapshot 부위 방어·적용 후 방어. 가짜 단일 최종 공격력 생성 금지 |
| 조회 부작용 | 동일 시드 두 Runtime 중 하나만 반복 조회해 이후 결과·순서 동일, HP/AP/누적/상태/View 무변경·종료 후 안전 제거 |
| 빌드/연결 | 기존 ProjectTAL.P10.PartStateResolver 회귀, 리플렉션 영향 Debug BP 컴파일, 실제 Widget PIE, 새 테스트 삭제 후 최종 빌드 |

자동화는 고정 시드 2:2와 필요한 초기 상태 변형을 한 묶음으로 검사한다. 영향 없는 검증은 반복하지 않는다. 테스트 파일 삭제 뒤 해당 새 테스트는 현재 소스에서 재실행할 수 없음을 결과에 기록한다.

## MCP로 완료한 에디터 설정

- 프로젝트: Project_TAL. 기존 BP: `/Game/Debug/BP/BP_EquipmentStateDebug`.
- 기존 맵: `/Game/TAL/Maps/L_For_Debug`, `/Game/TAL/Maps/Lvl_TAL_Stage1`, `/Game/TAL/Maps/Lvl_TAL_Stage2`.
- 기존 스킬: `/Game/DataAssets/SkillDefinition/Active/DA_Skill_StaffBasicAttack`, `DA_Skill_SwordBasicAttack`, `DA_Skill_HorizontalSlash`.
- 노션 근거에 따라 기존 캐릭터 GUID별 후보를 공급한다. 새 GUID 상수·기획 수치를 만들지 않는다.
- Runtime 생성 후 Widget 생성·초기 값 공급, 기존 행동 후 반환 결과 전달·갱신, EndPlay 제거가 필요하다.
- 최초에는 Editor가 없어 MCP가 연결되지 않았지만 기존 프로젝트 Editor 실행 뒤 실제 등록 도구와 스키마를 조회했다. 새 서버 설정은 만들지 않았다.
- `BlueprintTools`의 실제 노드·핀 조회/생성/연결, `AssetTools.save_assets`, `ObjectTools.get_properties`, `SceneTools`, `EditorAppToolset.StartPIE/StopPIE`를 사용했다. DSL 성공 응답 뒤 부분 작성이 발견되어 노드·핀 직접 연결로 전환했다.
- `EventGraph`: 기존 장비 초기화 → `CreateWidget`의 Class=`/Script/Project_TAL.BattleHUDWidget`, OwningPlayer=`GetPlayerController(0)` → `Set P21HUD` → `AddToViewport(ZOrder=0)` → 기존 `P18RunBattleDebug`. Runtime 생성 전 조회는 하지 않는다.
- `P21RefreshHUD`: `P21HUD` 유효 검사 → `BuildHUDFrame` → `SetHUDFrame` → `SetFeedback`. Runtime=`P18BattleRuntime`, ActingUnitId=`GetCurrentRoundView.OutCurrentUnitInstanceId`, SelectedEnemyId=`P18EnemyRuntimeId`, SelectedPartId=`j_body`. 후보/선택 스킬·피드백은 함수 인수다.
- 돌쇠 호출의 CandidateSkills[0]=`DA_Skill_StaffBasicAttack`, SelectedSkill도 같은 참조. 무사 호출은 [0]=`DA_Skill_SwordBasicAttack`, [1]=`DA_Skill_HorizontalSlash`, SelectedSkill은 칼 기본공격. 참조 루트는 위 기존 스킬 경로다.
- 차례 시작 성공/실패·스킬 실행·기본 행동 결과 뒤 갱신한다. 공격 결과는 `BuildSkillFeedback`, 기본 행동 결과는 `BuildActionFeedback`에 전달한다.
- `EndPlay`: `P21HUD`가 유효하면 `RemoveFromParent` 후 기존 Presentation Shutdown. HUD가 없을 때도 기존 정리는 실행한다.
- 직접 영향 결함을 검토한 뒤 `P18ExecuteRepresentativeAttack.K2Node_MakeStruct_2`의 Type=`EndActivation`, ActionPointCost=0을 유지하고 bEndsActivation만 true→false로 수정했다. 비 Skill 요청의 true는 Runtime이 거절하며 EndActivation 자체가 차례를 끝내기 때문이다.
- warnings_as_errors=true Compile → Save true → 저장 그래프 재조회 완료. 최종 EventGraph 40개·대표 공격 39개·HUD 함수 10개 노드. 임시 PrintText 0개, 공격 뒤 임시 자동 차례 진행 연결 없음.
- `Saved/Logs/TAL-P21-FinalBPGraph.json`에 저장 반환값과 실제 노드/핀/배열/참조를 기록했다. 맵은 변경하지 않았고 Stage2의 기존 p20EnemyCount=2를 재조회했다.

## 실행 검증과 한계

| 검증 | 실제 결과·근거 |
|---|---|
| Editor 첫 빌드 | UHT 포함 성공, 164초. 최초 사용자 UBT 로그 경로 권한 문제 뒤 승격 실행 |
| P21 자동화 | `ProjectTAL.P21.HUD` 성공. 2:2·GUID 독립·승인된 파괴 경계·사용 불가 맨손·실행 판정 일치·피해 피드백·Snapshot·조회 무변경·native Widget 구성/제거. `TAL-P21-Automation.log:2089` |
| 임시 테스트 제거 | `BattleHUDTemporaryTest.cpp` 삭제. 현재 소스에서는 이 묶음을 재실행할 수 없음 |
| 제거 후 최종 빌드 | 성공, 9.53초. `TAL-P21-FinalBuild.log` |
| 기존 회귀 | `ProjectTAL.P10.PartStateResolver` 성공. `TAL-P21-Editor.log:2079` |
| BP | warnings_as_errors Compile·Save·재조회 성공. 최종 그래프 JSON에 근거 보관 |
| Data Validation | 프로젝트 Blueprint 33개 검사에서 변경 BP 개별 Valid, 종료 코드0·오류0. MCP 라이선스 안내 경고1. `TAL-P21-DataValidation-Retry.log:1854` |
| 최종 Stage2 PIE | native Widget 실제 참조, 2:2, 대표 칼 공격 Failure=None, j_body HP 200→185·직접 피해15·AP2 확인. 정상 시작/Stop. `TAL-P21-FinalPIE.json` |
| 오류 구분 | 초기 연결 중 Runtime 이전 조회 Accessed None 수정. 적 종료 검증용 미저장 임시 순환 연결은 루프를 만들어 실패. 소유 Editor만 종료하고 정상 저장본 복구·재컴파일·재저장·PIE 성공. 최종 로그 구간에 Accessed None/반복 오류 없음 |
| 화면 | NullRHI 실행이라 실제 배치·가독성·스크롤 조작 미확인. private Transient HUD 값을 ObjectTools가 노출하지 않아 자동화 값 검증과 PIE 생성/전투 반환값 확인으로 구분 |
| 정적 점검 | 최종 소스·저장 그래프 직접 검토. 범위 밖 수정 없음. `git diff --check` 성공 |

자동화 로그의 실행 시작 전 엔진 자체 `Condition failed` 출력과 실제 선택한 `ProjectTAL.P21.HUD`의 성공 이벤트는 구분한다. 최종 PIE 근거는 복구 뒤 별도 `TAL-P21-FinalEditor.log` 2094행 이후다. 기존 Editor 로그의 임시 검증 실패를 최종 성공으로 계산하지 않는다.

실행 명령(프로젝트 경로는 `C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject`):

```powershell
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Build/BatchFiles/Build.bat' Project_TALEditor Win64 Development '-Project=C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject' -WaitMutex -NoHotReloadFromIDE '-Log=C:/Users/junny/Desktop/Unreal5/Project-TAL/Saved/Logs/TAL-P21-FinalBuild.log'
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' 'C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject' -unattended -NullRHI -nosplash -nop4 -NoSound '-ExecCmds=Automation RunTests ProjectTAL.P21.HUD' '-TestExit=Automation Test Queue Empty' '-abslog=C:/Users/junny/Desktop/Unreal5/Project-TAL/Saved/Logs/TAL-P21-Automation.log' -stdout -FullStdOutLogOutput
```

위 P21 명령은 제거 전 실행 기록이며 지금 재실행 명령으로 사용하면 안 된다. 기존 P10은 동일 Editor의 `-ExecCmds="Automation RunTests ProjectTAL.P10.PartStateResolver"`로 실행했다. 저장 BP 검증은 실제 MCP Compile/Save 및 PIE 호출로 수행했다.

Data Validation은 다음 확인된 명령으로 완료했다. 첫 시도는 클래스 경로 중간 공백으로 0개 조회 및 기존 Editor와 MCP 포트 충돌이 있었으므로 성공으로 계산하지 않는다. 엔진 Commandlet 소스와 실제 로그로 원인을 확인한 뒤 Editor가 종료된 상태에서 한 번 재시도했다. 개별 자산 경로 필터가 없어 Blueprint 클래스 33개를 검사했으며 대상 BP의 개별 Valid를 확인했다.

```powershell
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' 'C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject' -run=DataValidation '-AssetType=Blueprint' -IncludeOnlyOnDiskAssets -unattended -NullRHI -nosplash -nop4 -NoSound '-abslog=C:/Users/junny/Desktop/Unreal5/Project-TAL/Saved/Logs/TAL-P21-DataValidation-Retry.log' -stdout -FullStdOutLogOutput
```

Data Validation의 수동 재실행은 필요 없다. 검증에 사용한 Editor·Commandlet은 모두 종료했다.

## 남은 수동 화면 확인

1. 일반 그래픽 모드의 Unreal Editor에서 `Project_TAL.uproject`를 연다. 검증용 Hidden/NullRHI Editor는 정상 종료했다.
2. Content Browser에서 `/Game/TAL/Maps/Lvl_TAL_Stage2`를 두 번 눌러 연다. `/Game/Debug/BP/BP_EquipmentStateDebug`는 이미 연결·저장돼 있으므로 다시 만들지 않는다.
3. World Outliner에서 `BP_EquipmentStateDebug_C_0`를 선택한다. 표시 이름이 다르면 해당 BP 클래스 Actor를 찾는다. Details 검색칸에 `P20EnemyCount`를 입력해 기존 값 2를 확인한다. 분류 이름은 화면에서 확인 필요이며 검색칸으로 찾을 수 있다. 값을 바꾸거나 GUID를 새로 입력하지 않는다.
4. 툴바의 Play를 누른다. 현재 차례 표시와 AP, 아군 2명 HP, 선택 적의 `j_body` HP/상태, 주요 파괴 누적/Threshold와 전체 누적, 생존 순서·속도, 행동 사용 불가 이유, Snapshot 스탯을 읽을 수 있는지 확인한다. 긴 정보는 HUD 위에 커서를 놓고 휠로 내려 본다. 커서가 게임에 잡혔다면 Shift+F1로 해제한다.
5. 대표 실행의 무사 칼 기본공격 피드백은 직접 피해15·AP2이고 기본공격은 이미 사용됨, 가로 참격은 후보에 보여야 한다. 실제 GUID는 매 실행 생성되므로 기록된 GUID 문자열을 입력하거나 고정하지 않는다. 상태 피드백의 Normal/Disabled/Damaged/Severed는 각각 정상/무력화/손상/절단을 뜻한다.
6. Stop → Play를 한 번 더 누른다. HUD가 겹치거나 이전 화면에 남지 않고 다시 표시되는지 확인한다. 화면의 가독성·스크롤·중복 여부만 답하면 된다. MCP로 끝낸 연결·수치 검증의 수동 완료 답변은 다시 요구하지 않는다.
7. 화면이 없거나 오류가 생기면 Stop 후 `/Game/Debug/BP/BP_EquipmentStateDebug`를 열고 EventGraph의 전투 시작 전 CreateWidget 순서, `P21RefreshHUD`, `P18ExecuteRepresentativeAttack` 결과 전달을 확인한다. 확인 목적으로 임의 차례 반복 연결을 추가하지 않는다. BP를 수정한 경우에만 Compile → Save 후 Stage2 Play 순서로 재현하고 Output Log의 오류를 전달한다.

## 작업자가 다음에 지시할 작업

기획 추가 답변은 필요 없다. 위 화면 확인 결과를 전달한다. P21의 필수 조건이 모두 충족된 뒤 다음 업무를 선택한다. 현재는 수동 확인이 남아 업무 완료 처리하지 않는다.

## 단계 기록과 결과

- 최초 설계: 2026-09-17 07:10~07:17 KST, MCP 연결 재시도 1회. 사용자 질문 1개 반환.
- 변경 범위 재검토: 07:23:39~07:23:57 KST, 재시도 0회. 사용자 확정 규칙과 경계값 기준 확인.
- 구현: 07:25~07:43 KST. 최초 권한 문제 재시도1, 임시 검증 API 컴파일 오류 수정1.
- 에디터 연결: 07:44~08:01 KST. 실제 도구 조회 후 DSL 부분 작성1을 직접 노드 연결로 전환, 변수 type_id 오류1을 실제 등록 타입 조회로 해결. 초기 갱신 순서 오류1 수정.
- 추가 검증/복구: 08:01~08:06 KST. 미저장 검증용 순환 연결 실패1, 정상 저장본 복구와 최종 PIE 통과.
- 담당자 최종 diff/로그/그래프 검토: 08:07~08:11 KST. 구현 범위·경계 확인. Data Validation 누락1을 발견해 보완 요청.
- Data Validation: 08:09~08:14 KST. 최초 대상 필터/포트 오류 원인 검토 08:11~08:12, 원인 확인 후 재시도1로 대상 BP Valid 확인.
- 최종 문서/노션 정리: 08:14~08:17 KST. 노션 기존 빈 설계·결정·검증 섹션만 날짜를 붙여 추가하고 재조회해 저장을 확인했다. 기존 원문 삭제·상태 변경 없음. 실제 화면 확인 대기.

## GitHub 커밋용 문구

Summary: TAL-P21 최소 전투 HUD와 읽기 전용 전투 조회·기존 디버그 BP 연결 구현

Description:

- 현재 차례/AP, 복수 아군 HP, 선택 적/부위, 파괴 진행도, 순서·속도, 행동 불가 이유, 실행 결과와 Snapshot을 표시하는 native HUD를 추가했다.
- 기존 실행 판정을 재사용하고 선택 공격 타입 우선·진행도 최대·동률 타격 규칙을 반영했다. HUD는 Runtime/View 참조와 전투 상태를 소유하지 않는다.
- MCP로 기존 BP의 생성·갱신·결과 전달·제거와 EndActivation 핀을 연결하고 Compile/Save/재조회했다. 새 Content 자산은 없다.
- P21 임시 자동화·P10 회귀·임시 테스트 삭제 뒤 최종 Editor 빌드, BP Data Validation과 Stage2 PIE를 통과했다. 대표 피해15·AP2를 확인했다.
- 남은 수동 작업은 일반 그래픽 Editor에서 HUD 가독성·스크롤과 Stop/Play 후 중복 여부 확인이다. 확인 전 업무 완료 처리는 보류한다.
- 실제 git add·commit·push는 실행하지 않았다.
