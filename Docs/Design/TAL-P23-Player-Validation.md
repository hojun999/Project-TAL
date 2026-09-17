# TAL-P23 플레이어 검증 콘텐츠

## 2026-09-17 검증 담당 변경

- 작업자 요청으로 이후 실행 검증은 작업자가 수동으로 수행한다. 아래 과거 에이전트 실행 기록은 보존하며, 기존 계획의 에이전트 검증 지시보다 이 항목과 최신 `AGENTS.md`를 우선한다.
- 에이전트는 구현·저장값 확인·최종 diff 검토·수동 안내까지만 수행한다. 별도 요청 없이 빌드·자동화·Data Validation·PIE·화면 입력 검증을 재개하거나 검증용 에디터 종료·재시작을 요청하지 않는다.
- 이번 변경의 남은 수동 확인: 호버 이탈 후 확정 부위 외곽선 복원, F키를 길게 눌러도 1회만 실행, HUD 빈 여백 클릭 관통 방지, 카메라 이동 중 호버와 화면 가독성·조작감. 아래 수동 확인 절차를 사용하며 이미 통과한 항목은 반복하지 않는다.
- 작업자의 확인 결과를 받기 전까지 노션 상태는 `진행 중`으로 유지한다.

## 2026-09-17 추가 설계: 독립 선택과 F 실행

작업자 최종 답변에 따라 공격과 대상 부위를 각각 선택한다. 공격→부위, 부위→공격 두 순서 모두 가능하다. 마우스 호버는 임시 강조, 클릭은 부위 선택 확정이며 F를 눌러 두 선택을 조합해 실행한다. 기존 공격 이름 버튼의 즉시 실행은 유지한다. 새 `선택` 버튼은 피해·AP를 바꾸지 않는다.

### 변경 클래스와 최종 구조

- `UBattleHUDWidget`: 선택 공격 ID·행동자 GUID·라운드를 보관한다. 현재 대상까지 검사하는 `Action.bAvailable`은 즉시 실행 버튼에만 사용한다. 별도 공격 선택 버튼은 아군 차례에서 고를 수 있다. 행동자·라운드 변경과 종료 시 선택 공격을 해제한다.
- `UBattleHUDWidget`: 기존 PlayerController에 전투용 InputComponent를 넣어 F·왼쪽 클릭을 받는다. F는 눌림 한 번만 처리하고 텍스트 편집 중에는 실행하지 않는다. 하위 TopDown 이동 입력은 차단하고 종료 때 Component를 제거한다. 매 프레임 현재 카메라로 부위를 조회하며 HUD 버튼·스크롤·텍스트 영역에서는 월드 클릭을 막는다.
- `ABattleUnitViewActor`: 보이는 비절단 파츠의 native 충돌을 직접 조회하고 가장 가까운 부위를 반환한다. 사망 View는 제외한다.
- `UBattlePresentation`: Runtime의 생존 적과 View Registry를 GUID로 연결해 조회한다. 호버 강조는 확정 선택과 분리하고 마우스 이탈 시 확정 강조로 복원한다.
- 기존 `BP_EquipmentStateDebug`: `InitializeWorldInput`·`ShutdownWorldInput`만 기존 수명 흐름에 연결한다. F도 기존 공격 이벤트와 `P22AttackRequested → ExecuteSkill`을 사용한다. 새 피해·AP 계산은 없다.

추가 클래스·코드 폴더·Content 자산은 없다. 최종 폴더 구조는 아래 기존 P23 구조와 같으며 `Battle/UI/BattleHUDWidget.*`, `Battle/View/BattleUnitViewActor.*`, `Battle/View/BattlePresentation.*`, 기존 검증 BP, 기존 장산범 Visual/Sprite/Flipbook을 수정했다. 초기 검토에서는 BP의 `P22SelectedSkill` 재사용을 제안했으나 이 변수는 실행 직전에도 쓰이므로 실제 독립 선택 상태는 HUD가 소유한다.

### 구현 순서와 MCP 설정

1. 기존 `DA_P19_JangsanVisual`의 Transform·미러·깊이를 조정해 첨부 그림처럼 꼬리는 화면 오른쪽, 앞다리는 밀착, 큰 앉은 뒷다리는 오른쪽에 둔다. Gameplay/Visual ID·원본 Texture·Flipbook·Material·게임 수치는 유지한다.
2. `/Game/Resources/Sprites/Jangsan/Sprites/S_Jangsan_*` 7개의 `SpriteCollisionDomain=Use3DPhysics`, `CollisionGeometry.GeometryType=ShrinkWrapped`, `CollisionThickness=0.2`를 설정한다. 외곽선 공간을 위한 사각형 RenderGeometry는 유지한다. 해당 `Flipbooks/FB_Jangsan_*` 7개는 `CollisionSource=FirstFrameCollision`으로 설정한다.
3. 부위 클릭은 기존 Targeting 확정 선택으로 보내고 호버는 카메라를 움직이지 않는다. F는 현재 활성 행동자·라운드·선택 존재를 확인한 뒤 공용 실행으로 보낸다. AP 부족·절단·사망·전투 종료는 기존 Runtime 검증을 재사용한다.
4. Editor 빌드, 영향 BP 컴파일·저장, 14개 자산 저장 재조회, 선택/Trace 자동화와 실제 입력을 검증한다.

설정 출처는 본 P23 노션 페이지와 2026-09-17 사용자 추가 요청·첨부 완성 이미지다. 충돌 설정은 클릭 판정을 위한 기술값이며 전투 수치가 아니다. Paper2D의 바깥 윤곽 충돌을 재사용하므로 닫힌 투명 구멍까지 픽셀 단위로 일치한다고 보장하지 않는다. 꼬리 굴곡·파츠 사이의 빈곳과 앞뒤 겹침을 실제 화면에서 확인한다.

저장 후 재조회한 Visual 값은 아래와 같다. 모든 회전은 0, 부모는 None, 부위 Focus는 identity이며 UnitFocus Z=160을 유지한다. 대상은 `/Game/TAL/Debug/UnitView/Definitions/DA_P19_JangsanVisual`이다.

| 파츠 | Location X/Y/Z | Scale X/Y/Z | RenderLayer |
|---|---|---|---:|
| 몸통 | 25/3/125 | -0.9/0.9/0.9 | 3 |
| 머리 | 25/6/184 | -0.95/0.95/0.95 | 6 |
| 오른앞발 | 37/5/115 | -0.95/0.95/0.95 | 5 |
| 왼앞발 | -13/5.5/115 | -0.95/0.95/0.95 | 5 |
| 오른뒷발 | -22/1/90 | -0.65/0.65/0.65 | 1 |
| 왼뒷발 | -43/4/115 | -0.95/0.95/0.95 | 4 |
| 꼬리 | -38/0/125 | -1.1/1.1/1.1 | 0 |

Sprite 윤곽의 AlphaThreshold=0.1, DetailAmount=0.5, SimplifyEpsilon=2도 저장 후 확인했다. 이 값은 충돌만 제어하며 원본 그림과 렌더 사각형은 유지한다.

### 추가 검증 기록

- 배치: Stage1/2 실제 카메라 확인 및 Visual 저장 재조회 성공. 최종 Stage1 화면은 `Saved/P23/mouse-layout-final.png`다. 담당자도 파일을 직접 열어 오른쪽 꼬리·앞다리 밀착·오른쪽 앉은 뒷다리·몸통 외곽선을 확인했다.
- C++: 첫 빌드의 Slate 배열 range-for 오류를 `Num()/[]`로 수정했다. 15:13:59 빌드 성공 후 하위 이동 입력 차단과 최소 Trace 검증을 묶어 15:41 재빌드 성공(26.48초). 실제 명령은 `& 'C:/Program Files/Epic Games/UE_5.8/Engine/Build/BatchFiles/Build.bat' Project_TALEditor Win64 Development 'C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject' -WaitMutex`다. UBT 기본 로그는 `C:/Users/junny/AppData/Local/UnrealBuildTool/Log.txt`이며 후속 빌드로 갱신될 수 있다.
- BP: 새 초기화·종료 API를 연결하고 경고를 오류로 취급한 컴파일·저장 성공. Sprite7·Flipbook7의 위 설정을 저장 후 재조회했다.
- `Automation RunTests ProjectTAL.P23`: `AttackSelection`, `SavedPartPicking` 두 체크가 15:44:15~18 성공했다. `Saved/Logs/P23-MouseFinal.log:2303`과 `:2315`가 근거다. 공격 선택 보존·행동자/라운드/종료 해제, 저장된 7부위 노출 Trace, 바깥 투명 여백, 절단 꼬리·사망 제외를 검사한다. 새 테스트 파일 없이 기존 cpp 안에 체크를 두었으므로 재실행할 수 있다.
- 실제 Stage1: `단일참격 선택` 후 즉시 공격 없이 선택명만 바뀌었다. F 한 번으로 `slash_single → j_body`, AP3→1의 한 행동을 확인했다. 머리 화면 클릭은 확정 대상을 몸통→머리로 바꾸고 머리 외곽선을 표시했으며 클릭만으로 공격하지 않았다.
- 실제 Stage1 역순: 부위 머리 클릭→단일참격 선택→F로 `slash_single → j_head`, AP3→1을 확인했다. Stage2는 첫 GUID `5788309E`에서 두 번째 `3548F1B6`의 머리를 실제 클릭하여 HUD 확정 대상과 외곽선이 두 번째로 이동했다. 16:05에 입력 점유 종료·Stage2 PIE Stop을 마쳤다.
- 추가 직접 검증: 기존 기본 칼 공격 이름 버튼을 눌러 두 번째 장산범 GUID `8865E4B2`의 `j_head`에 `sword_basic_attack`, AP3→5 실행을 확인했다. 다른 적 머리 호버 동안 HUD 확정 대상은 두 번째 적 머리를 유지했다. HUD 공격 버튼 클릭 뒤에도 대상이 유지되어 해당 버튼의 관통은 없었다. Pawn XY는 `(0,0)`으로 유지됐지만 Z는 기존 낙하로 변했으므로 전체 위치 불변은 성공으로 기록하지 않는다.
- 미확인: 호버 이탈 후 확정 outline 복원은 캡처 시점·드래그의 선택 발생·기존 Pawn 낙하 후 재생성/카메라 변경이 섞여 결함이나 성공으로 단정하지 않았다. HUD 빈 여백 관통과 카메라 이동 중 호버도 개별 검증하지 않았다. 전투 HUD에는 텍스트 입력 필드가 없어 현재 화면의 텍스트 편집 포커스 시험은 비해당이다.
- F 홀드: MCP와 Computer Use의 확인된 키 도구는 press/release만 제공하고 key-down/up·홀드시간을 제공하지 않는다. 코드는 `IE_Pressed`만 바인딩하지만 실제 F2초 홀드 시험은 미실행이다. 사용자 수동 확인으로 남긴다.
- 호버 이탈의 실제 HUD fallback·Targeting·Presentation·Material 경계를 검사하는 최소 자동화를 기존 P20 fixture에 추가했으나 미빌드였다. 자동 승인 검토가 에디터 정상 종료를 미저장 상태 손실 위험으로 두 번 거절했다. 두 번째 요청 전 현재 전역 `모두 저장됨`, Stage2/BP `is_dirty=false`를 확인했지만 거절됐다. 종료를 우회하지 않고 이 추가 검사 약25줄·include2개·테스트 friend만 정확히 제거했다. 기존 통과 빌드 소스로 복귀했고 `git diff --check`를 통과했다. 제거한 추가 검사는 실행한 적이 없고 현재 소스에도 없다. 기존 성공한 두 P23 체크는 보존했다.
- 배경 자동화 대기 해소를 위해 임시 변경한 `bThrottleCPUWhenNotForeground`는 원래 `true`로 복원하고 재조회했다.
- 별도 기존 오류: TopDownController의 Pawn 파괴→PlayerStart 목록→RandomArrayItem 경로에서 빈 배열 오류가 있었다. IMC에는 F가 없으며 새 F 실행과 직접 충돌한 근거는 없다. 이 기존 재생성 로직은 수정하지 않았다.

설계 검토는 배치와 입력 변경 경계만 수행했다. 배치 시작은 14:53, 최종 코드 검증은 15:41~15:44, 실제 GUI 핵심 입력 검증·첫 정리 종료는 16:05다. 담당자 최종 diff·문서 검토는 16:01부터 진행했으며 이후 위 추가 회귀 결과를 반영했다. 주요 재시도는 DSL 빈 출력2회 후 node/subgraph 조회로 전환, 충돌 domain 변경의 geometry 초기화1회 보정, Slate 컴파일 오류1회 보정, 에디터 종료 중 Live Coding 잠금1회, GUI 오류창 조회935초 고착 후 동일 구현자 복구1회다. 사용자 입력 감지 보호에서는 자동 클릭을 멈추고 사용자의 입력 중지·에디터 전경 복원 답변 뒤 재개했다. 최종 에디터는 열린 상태, PIE는 종료 상태이며 배경 제한은 원복했다. 추가 종료 거절2회 뒤 재시도와 검증 확대를 종료했다.

### 작업자가 확인하는 순서

1. `Project_TAL.uproject`를 열고 Content Browser의 `/Game/TAL/Maps/Lvl_TAL_Stage1`을 연다. 상단 `Play`를 누른다.
2. 공격 이름 왼쪽 `선택`을 누른다. `선택 공격` 문구만 바뀌고 AP·적 HP는 그대로여야 한다. 적 머리·몸통·꼬리에 마우스를 올리면 해당 부위가 보라색으로 강조된다.
3. 원하는 부위를 클릭한다. HUD 부위 선택이 바뀌며 공격은 아직 실행되지 않는다. `F`를 한 번 누르면 선택한 공격이 해당 부위에 실행된다.
4. 새 차례에서는 먼저 부위를 클릭하고 나중에 공격의 `선택`을 누른 뒤 `F`를 누른다. 같은 방식으로 실행돼야 한다. 기존 공격 이름 버튼을 누르면 기존처럼 즉시 실행된다.
5. 호버 뒤 빈 공간으로 이동해 확정 부위 강조가 돌아오는지, HUD를 누를 때 뒤의 부위가 바뀌지 않는지, F를 길게 눌러 여러 번 공격하지 않는지 확인한다.
6. `Stop` 후 `/Game/TAL/Maps/Lvl_TAL_Stage2`를 열고 `Play`를 누른다. 두 장산범의 서로 다른 부위를 클릭해 HUD GUID와 선택 부위가 해당 적을 가리키는지 확인한다.
7. 이 확인은 Actor/Component Details 수정이나 Compile·Save가 필요 없다. 문제 시 같은 맵에서 재시작해 공격 선택명·선택 GUID/부위·AP·누른 키와 화면을 전달한다. 설정 확인 위치는 `/Game/Debug/BP/BP_EquipmentStateDebug`와 `/Game/TAL/Debug/UnitView/Definitions/DA_P19_JangsanVisual`이다.

다음 지시는 화면 가독성·조작감과 아래 최종 검증에 남은 항목의 확인 결과다. 기존 P23의 사용자 화면 확인 전에는 노션 완료 상태를 바꾸지 않는다.

담당자 최종 문서·노션 저장 재조회와 diff 확인 종료: 2026-09-17 16:23 KST. 추가 구현·재시도는 중단했으며 위 미확인 검증은 그대로 남겼다.

추가 변경 커밋 Summary: `TAL-P23 독립 공격·부위 선택과 F 실행 및 장산범 배치 보정`

Description:
- 기존 즉시 공격을 유지하며 공격 선택·부위 클릭·F 실행을 공용 전투 흐름에 연결한다.
- 기존 장산범 Visual을 참조 이미지에 맞춰 조립하고 Sprite7/Flipbook7의 윤곽 충돌을 MCP로 저장·재조회한다.
- Editor 빌드·영향 BP 컴파일·공격선택/7부위 Trace 자동화와 기록된 Stage1 직접 입력을 검증한다.
- 호버 이탈의 실제 화면 복원·F홀드·HUD 빈 여백과 화면 가독성·조작감은 위 미확인/미실행 항목으로 남긴다. 추가 검증을 위한 정상 에디터 종료가 자동 승인에서 거절되어 미빌드 검사만 제거했다. 노션은 진행 중으로 유지하며 실제 git add·commit·push는 하지 않는다.

## 범위와 확정 답변

- 업무: https://app.notion.com/p/3b57cdeaf1ce8141b08cfc9c97f3d9cc
- 기존 Stage1 검증 Blueprint와 HUD에서 김돌쇠·박무사의 기본 공격, 각 스킬 3개, 방어·대기·차례 진행을 직접 조작한다.
- 정식 Stage 진입·결과 반환은 P25, 적 AI 콘텐츠는 P24에 남긴다. 새 Party System·장비 시스템·캐릭터 C++ 클래스를 추가하지 않는다.
- 사용자 제공 장산범 Texture 7개를 조립한다. 위치·크기·겹침 조정은 구현자에게 위임됐다. 모든 상태는 같은 정지 그림을 공유하고 상태는 HUD로 표시하며 절단 시 숨긴다. 돌쇠·무사의 기존 도형 표현은 유지한다.
- 선택된 장산범 부위는 보라색 `#A040FF`, 원본 텍스처 기준 4픽셀 외곽선으로 표시한다. 머티리얼의 실제 렌더링을 확인한다.
- 꼬리는 별도 Gameplay Part `j_tail`이다. HP120, 방어10, 타격 손상 저항72, 참격 절단 저항54, HorizontalLayer1, 부모 `j_body`, 몸통과 양방향 직접 연결, 종속 절단 없음, 연결계수0이다. 비핵심·보호없음·회피보정0·현재 유닛 타입배율 상속이며 전체HP1170·기본선택·사망·AI를 유지한다.
- 기존 사용자 변경 `Content/Resources/`를 보존한다. 전체 장산범 전투 수치의 P24 기획 적용은 이번 범위가 아니다.

## 변경되는 클래스와 책임

| 대상 | 변경 책임 |
|---|---|
| `UBattleHUDWidget` | 기존 표시 값으로 스킬·방어·대기 입력을 제공하고 ID 이벤트를 전달 |
| `UUnitVisualDefinition` | 선택 표시용 Material 참조 보관 |
| `ABattleUnitViewActor` | 선택 Gameplay Part에 대응하는 보이는 Visual Part에 선택 재질 적용·해제 |
| `UBattlePresentation` | GUID별 선택 강조 전환과 수명 정리. 카메라 포커스 상태와 분리 |
| 기존 `BP_EquipmentStateDebug` | 현재 캐릭터의 스킬 참조, 공용 Runtime 실행, 차례 진행, HUD·선택 강조 연결 |

추가 클래스·구조체·코드 폴더는 없다. 기존 `UUnitDefinition`, `UBattleRuntime`, 장비·타게팅 계산을 재사용한다. 구현 중 확인된 필수 변경이 있으면 그 근거를 기록하고 이 표를 실제 구조에 맞춘다.

## 최종 폴더 구조

```text
Source/Project_TAL/Battle/
  UI/BattleHUDWidget.h, .cpp
  View/UnitVisualDefinition.h, .cpp
  View/BattleUnitViewActor.h, .cpp
  View/BattlePresentation.h, .cpp
Content/
  Debug/BP/BP_EquipmentStateDebug.uasset
  DataAssets/
    UnitDefinition/Ally/UDA_Dolsoe.uasset, UDA_Musa.uasset
    UnitDefinition/Enemy/UDA_Jangsan.uasset
    SkillDefinition/Active/
      DA_Skill_StaffBasicAttack.uasset
      DA_Skill_SwordBasicAttack.uasset
      DA_Skill_HorizontalSlash.uasset
      DA_Skill_SingleBlunt.uasset
      DA_Skill_ConnectedBlunt.uasset
      DA_Skill_AllBlunt.uasset
      DA_Skill_SingleSlash.uasset
      DA_Skill_AllSlash.uasset
    EquipmentDefinition/Weapon/                 기존 봉·칼
    EquipmentDefinition/Armor/                  기존 방어구6종
  Resources/Sprites/Jangsan/
    jangsan_*.uasset                            사용자 Texture7개
    Sprites/S_Jangsan_{Head,Body,FrontRightLeg,FrontLeftLeg,BackRightLeg,BackLeftLeg,Tail}.uasset
    Flipbooks/FB_Jangsan_{Head,Body,FrontRightLeg,FrontLeftLeg,BackRightLeg,BackLeftLeg,Tail}.uasset
    Materials/M_Jangsan_SelectedOutline.uasset
  TAL/Debug/UnitView/Definitions/
    DA_P19_DolsoeVisual.uasset
    DA_P19_MusaVisual.uasset
    DA_P19_JangsanVisual.uasset
  TAL/Maps/Lvl_TAL_Stage1.umap, Lvl_TAL_Stage2.umap
Docs/Design/TAL-P23-Player-Validation.md
```

스킬5개 및 Sprite7·Flipbook7·Material1의 생성 경로와 이름은 사용자 승인됐다. 같은 경로가 이미 있으면 타입·용도를 확인하고 재사용한다.

## 설계 후 아키텍처

검증 BP가 파티 장비 상태, Runtime, Presentation, HUD와 선택 객체를 조립한다. 캐릭터별 SkillDefinition 참조는 BP에서 소유한다. UnitDefinition에 플레이어 스킬 목록을 새로 만들지 않는다. 현재 행동자 GUID와 후보 ID를 검증해 기존 `ExecuteSkill`·`ExecuteBasicAction`을 호출한다. Runtime이 HP·AP·차례·장비 Snapshot을 단독으로 변경한다.

기본 공격의 AP+2·차례당1회, 스킬 비용·반복, 방어·대기 비용과 종료는 공용 Runtime을 사용한다. 실패한 요청은 차례를 넘기지 않는다. 적 차례는 기존 검증 흐름을 재사용하며 P24 AI를 새로 구현하지 않는다.

선택 객체의 GUID·Part ID 이벤트가 HUD·카메라와 별도로 Presentation의 강조를 갱신한다. 강조 View는 이전 선택을 해제한 뒤 새 부위에 재질을 적용한다. 카메라 `FocusSelection`은 공격 준비에도 사용되므로 선택 강조를 그 함수에 합치지 않는다. 절단·사망·전투 종료·Shutdown 때 잔여 강조를 정리한다.

선택 재질은 Paper2D `SpriteTexture`의 알파 주변을 읽어 외곽선을 만들고 원래 그림·VertexColor를 유지한다. Material0 override를 해제하면 Flipbook 기본 재질로 돌아간다. CustomDepth·후처리·MID·추가 Component는 만들지 않는다. 아웃라인 공간을 위해 Sprite Render Geometry는 전체 사각형을 사용한다.

장산범은 Unit7부위와 Visual7파츠를 1:1로 연결한다. `j_tail`은 자기 대표 Focus를 가진다. 전체 공격은 비절단7부위, 가로 공격은 같은 HorizontalLayer, 연결 공격은 실제 직접 연결만 사용한다. 기존6부위 Stage 저장값은7부위 정의에 복원되지 않으므로 새 전투로 검증한다.

## 단계별 구현과 최소 검증

1. 현재 MCP 프로젝트·등록 도구·입력 스키마를 확인하고 기존 자산·BP 그래프를 읽는다. 스킬·Unit·장비를 기획과 대조한 뒤 승인된 필드만 보정한다.
2. 기존 HUD·View·Presentation을 보강한다. C++ 리플렉션 변경을 빌드하고 영향 BP를 로드·컴파일한다.
3. 스킬5개와 승인된 장산범 표현 자산15개를 생성·연결한다. 꼬리7번째 부위와 시각 매핑을 입력한다. 기존 공용 P19 도형 Flipbook은 변경하지 않는다.
4. 기존 검증 BP에서 캐릭터별 후보·실행·차례 진행·선택 강조를 연결한다. Compile·Save 후 자산·배열·참조를 재조회한다.
5. 실제 저장 자산으로 아래 필수 검증을 수행한다. 새 검증 파일은 실행 후 삭제하고 최종 빌드를 수행한다. 사람의 화면·조작 확인이 남으면 완료 처리하지 않는다.

| 완료 조건 | 최소 검증·성공 기준 |
|---|---|
| 두 플레이어 동시 참가 | 실제 Unit2의 독립 GUID·6부위·HP/AP·Ally0/1·View2개 |
| 총8개 공격 | 실제 자산의 타입·대상 방식·비용·결과 ID 일치 |
| AP·종료 | 기본공격+2·최대8·같은 차례 재사용 거절, AP가 충분한 스킬 반복 성공, 부족 시 불변, 방어-1·대기0·차례 종료 |
| 몸 상태 | 운용 부위의 무력화0.75/-10·손상0.50/-20, 최악 상태 하나 적용 |
| 무기 운용 | 봉 Normal/Alternative/Unavailable, 칼 Normal/Minimum/Unavailable; 무기 스킬도 실제 Snapshot/Profile 사용 |
| 장비 Snapshot | 유닛별 무기ID·Class·Profile·방어Map 독립, 원본 장착 변경 소급 없음, 부위별 방어+5 |
| 꼬리 | Unit/Visual7개·독립 선택·HP/전체HP 피해·승인 저항의 상태전이·절단 숨김·꼬리HP0만으로 사망하지 않음 |
| 범위 | All7부위·Layer1 가로 대상은 현재 자산의 몸통/꼬리만(앞다리는 기존Layer2 유지)·몸통↔꼬리 연결·연결계수0과 일치 |
| 외곽선 | 선택 GUID/Part만 강조, Stage2 동일 적2개 독립, 변경·절단·사망·종료·외부 View 파괴 정리, 카메라 복귀가 선택을 바꾸지 않음 |
| 실제 렌더링 | Stage1/2의 크기·좌우 다리·꼬리·겹침·투명 외곽선 잘림 확인, 기존 아군 표현 유지 |
| 저장·회귀 | 저장 재조회·Data Validation·영향 BP Compile·Editor 빌드·기존 P10, 공유BP의 Stage2 초기화/정리; 적0 경로 영향 시 확인 |

## MCP 설정 근거와 입력값

공통 출처는 P23 업무의 관련 문서·유닛·장비·스킬 링크 및 2026-09-17 작업자 답변이다. 기존 자산의 현재 값과 적용값을 구현 기록에 구분한다. 과거 Saved 기록만으로 현재 적용 성공을 판정하지 않는다.

| 스킬 | TargetMode / AttackType | BaseDamage | AP비용 | 명중 | 골절 / 출혈 |
|---|---|---:|---:|---:|---|
| 봉 기본공격 | Single / Blunt |20|0|0|0.10 / 0|
| 단일타격 | Single / Blunt |42|2|5|0.20 / 0|
| 연결타격 | Connected / Blunt |34|3|0|0.15 / 0|
| 전체타격 | All / Blunt |12|4|-5|0.05 / 0|
| 칼 기본공격 | Single / Slash |18|0|3|0 / 0.15|
| 단일참격 | Single / Slash |38|2|5|0 / 0.25|
| 가로참격 | Horizontal / Slash |24|3|0|0 / 0.15|
| 전체참격 | All / Slash |11|4|-8|0 / 0.08|

공통 필중false·행동종료false. 기본공격만 BasicAttack, 나머지는 Skill. RequiredWeaponClassId는 staff/sword를 사용한다. 연결타격은 고정40%가 아니라 대상 부위 ConnectionCoefficient를 사용한다.

- 돌쇠: 전체HP709, 부위HP75/150/70/70/90/90, 속도9·명중82·회피8·방어14, 초기AP3/최대8, 왼팔 Guard0.40.
- 무사: 전체HP585, 부위HP65/125/55/55/75/75, 속도13·명중90·회피14·방어8, 초기AP3/최대8, 오른팔 Guard0.30.
- 봉: 오른팔 정상, 왼팔 대체 피해0.60·명중-15. 칼: 양팔 정상, 한팔 최소 피해0.60·명중-10. 양팔절단 운용불가. 무기 일반 피해배율1·명중0, 방어구는 해당 부위+5.
- 장산범 Texture7개는 현재 사용자 자산을 그대로 참조한다. Sprite/Flipbook 실제 타입·소스·프레임·FPS·재질·시각 Transform은 생성 후 저장·재조회하고 기록한다.
- 꼬리 필드는 본 문서 첫 절의 사용자 확정값으로 입력한다. 기존 장산범의 다른 P24 기획 차이는 유지한다.
- 꼬리 파괴는 초과 기준이다. 누적 타격72는 미손상·73은 손상, 참격54는 미절단·55는 절단이다. 가로참격은 정상 상태의 `{j_body,j_tail}`을 선택하며 절단된 꼬리는 제외한다.

MCP 미지원 여부는 현재 등록 도구와 실제 호출 결과로 판단한다. 동일 오류2회 뒤 추측 재시도하지 않고 오류·스키마·부분변경·저장 여부를 담당자에게 보고한다.

## 수동 작업과 다음 지시

스킬5개, 장산범 Sprite7개·Flipbook7개·선택 Material1개, 꼬리 정의·Visual 매핑, 두 플레이어 방어구12개, HUD/BP 입력과 차례 연결을 MCP로 적용했다. Stage2 배치도 저장 후 맵 재로드로 확인했다. 설정을 다시 수동 입력할 필요는 없다.

남은 수동 확인은 실제 화면의 가독성·조작감이다. 자동화와 화면 캡처는 통과해도 작업자가 보기 편한지는 대신 확정할 수 없다.

1. `Project_TAL.uproject`를 Unreal Editor로 연다. Content Browser에서 `/Game/TAL/Maps/Lvl_TAL_Stage1`을 더블클릭한다.
2. 상단 `Play`를 누른다. HUD의 현재 행동자·AP·적 선택·부위·행동 버튼이 읽히는지 확인한다. 아래 내용이 가려지면 HUD 스크롤을 내린다.
3. 장산범의 몸통과 꼬리 버튼을 번갈아 누른다. 선택한 부위에만 보라색 외곽선이 보이는지, 꼬리 모양이 잘리지 않는지 확인한다. 기존 돌쇠·무사 도형과 장산범 각 부위의 크기·겹침도 확인한다.
4. 현재 행동자의 기본 공격·스킬·방어·대기를 차례로 조작한다. 기본 공격 뒤 AP 증가, 스킬 뒤 AP 감소, 방어·대기 뒤 차례 변경이 HUD에서 이해하기 쉬운지 확인한다. AP가 부족한 행동 버튼은 비활성일 수 있다.
5. `Stop`으로 종료하고 `/Game/TAL/Maps/Lvl_TAL_Stage2`를 연 뒤 `Play`를 누른다. HUD의 두 장산범을 번갈아 선택하고 각 꼬리를 선택한다. 다른 장산범으로 외곽선이 정확히 이동하며 두 적을 구별할 수 있는지 확인한다.
6. 이 확인에는 Actor·Component 선택이나 Details 값 변경, Blueprint Compile·Save가 필요 없다. 문제가 있으면 `Stop` 후 같은 맵에서 다시 `Play`하고, 맵 이름·누른 적/부위/행동·현재 AP·문제 화면을 알려준다. BP 연결 확인 대상은 `/Game/Debug/BP/BP_EquipmentStateDebug`, 시각 정의는 `/Game/TAL/Debug/UnitView/Definitions/DA_P19_JangsanVisual`이다.

다음 지시는 위 화면 확인 결과다. 작업자의 완료 답변 전에는 노션 P23을 완료 처리하지 않는다. 완료 전 다음 TAL 업무를 시작하지 않는다.

## 진행 기록

- 최초 설계 검토: 2026-09-17 11:26:48~11:35:05 KST. MCP시도2/재시도1, 연결거부.
- 시각 요구 재검토: 11:55:50~12:01:11. MCP시도1/재시도0, 연결거부.
- 꼬리 독립 부위 재검토: 12:34:24~12:39:12. MCP시도1/재시도0, 연결성공.
- 최종 Layer1·Slash54 확인: 12:48:37~12:49:12, 재시도0. 설계 확정. 구현·에디터 연결·최종 검증 시각과 재시도는 실제 결과로 추가한다.
- 잔여 구현·에디터 검증 재개: 13:48~14:03 KST. 기존 구현을 재사용하고 Stage2 배치만 추가 보정했다. 최초 구현 전체 시작·종료의 독립 기록은 이번 인계에서 확인되지 않아 추정하지 않는다.
- 최종 diff 검토·문서 정리: 14:02~14:13 KST. 코드 변경은 기존 클래스4종의 7개 파일에 입력·선택 표현을 보강하는 범위이며 새 게임플레이 계산·클래스·fallback은 없다. `git diff --check` 통과. 실제 git add·commit·push는 실행하지 않았다.
- 근거 부족 범위 재검토: 기존 `P20EnemyCount=0` 분기는 대표공격으로 직결되지만 공통 BeginPlay에 P23 방어구 연결이 추가돼 초기화 영향이 있었다. 이 경계만 읽기 검토한 뒤 기존 디버그 맵 PIE1회로 보강했다. 14:12:28~46 성공, 재시도0. 코드·자산 변경은 없다.
- 재시도·보정: 부분 Transform 전달의 생략값 초기화로 전체 Transform 보정1회, PIE Viewport 캡처 오류1회 뒤 Editor 캡처로 전환, Actor 개별 저장불가1회 뒤 맵 저장으로 전환, UBT 로그 권한 오류1회 뒤 승인된 실행으로 전환, DataAsset 필터 검증0건1회 뒤 전체 검증으로 전환, 시작명령 자동화 대기1회 뒤 MCP 직접 실행으로 전환했다. 동일 오류를 추측 반복하지 않았다.

## 구현·저장 결과와 검증 근거

- `/Game/DataAssets/SkillDefinition/Active/`의 신규5개는 위 스킬 표대로 저장했고 기존 기본공격2개·가로참격을 재사용했다. 돌쇠·무사의 장착 방어구는 각6개, 독립 Snapshot의 각 부위 방어+5를 확인했다.
- `/Game/DataAssets/UnitDefinition/Enemy/UDA_Jangsan`의 `Parts[6]`은 `j_tail`이며 HP120·방어10·Blunt72·Slash54·HorizontalLayer1·부모j_body·몸통 양방향 연결·연결계수0·비핵심으로 저장했다. 전체HP1170과 기존6부위는 유지한다. `DA_P19_JangsanVisual`의 7개 매핑은 승인된 Sprite/Flipbook7개 및 `M_Jangsan_SelectedOutline`을 참조한다.
- Stage2 Enemy0/1 Anchor 저장값: 각각 Location `(300,-150,0)`/`(300,200,0)`, Rotation yaw180, Scale `(0.85,0.85,0.85)`. 다른 맵을 거쳐 재로드해 확인했다. 최종 배치 화면은 `Saved/P23/stage2-final.png`다.
- Stage1 PIE에서 아군2·장산범7파츠, 기본공격·단일참격·AP·방어 차례전환·몸통/꼬리 외곽선을 확인했다. Stage2 HUD의 두 번째 장산범→꼬리를 실제 클릭하여 독립 GUID 선택을 확인했다. `Saved/P23/stage2-second-tail.png`는 최종 배치 보정 전 선택 동작 증거다.
- 영향 Blueprint 로드·Compile·Save는 초기 구현에서 통과했다. 마지막 맵 조정은 C++ 리플렉션을 바꾸지 않아 BP 컴파일을 반복하지 않았다.
- `/Game/TAL/Maps/L_For_Debug`의 `P20EnemyCount=0` 저장·PIE 값을 확인하고 기존 대표공격 분기를 검증했다. `p18BattleStarted=true`, `p18AttackExecuted=true`, `failure=None`, `sword_basic_attack`→`j_body` 피해15·HP200→185·AP5·ActionCommitted를 확인했다. StopPIE 뒤 IsPIERunning=false, Stage2 복원 완료. `Saved/Logs/P23-FinalEditor.log`의 14:12:32 `P18 Snapshot Flow Finished`가 근거다. 여기서 적0은 분기값이며 실제 Runtime에 공격 대상이 없다는 뜻은 아니다.

| 실제 실행 | 결과·범위 |
|---|---|
| `Automation RunTests ProjectTAL.P23.SavedContent` | 13:52:01~02, 성공0.511초. 저장8스킬 실행, AP 반복/부족 불변/기본공격 제한, 몸 상태 패널티, 봉·칼 운용 상태, 독립 Snapshot, 꼬리72/73·54/55 임계, 가로 몸통/꼬리, 선택 GUID 분리·절단·사망·외부파괴·Shutdown. `Saved/Logs/Project_TAL.log:2330` 이후, 오류·경고0. |
| `Automation RunTests ProjectTAL.P10.PartStateResolver` | 최초 성공0.020초. 임시 검증 소스 제거·최종 빌드 뒤 14:03:25 다시 성공0.019초, 오류·경고0. `Saved/Logs/P23-FinalEditor.log:2287`. |
| `Build.bat Project_TALEditor Win64 Development C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject -WaitMutex` | 임시 소스 삭제 후 성공, 13:59:34 시작·9.37초 실행·13:59:43경 종료. 종료시각은 실행시간으로 계산한 근사이며 UBT Log.txt와 target 수정시각을 대조했다. 최초 sandbox UBT 로그 권한 오류 후 승인된 재실행으로 성공. |
| `UnrealEditor-Cmd.exe C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject -run=DataValidation -unattended -NullRHI -nop4 -nosplash -abslog=C:/Users/junny/Desktop/Unreal5/Project-TAL/Saved/Logs/P23-FinalDataValidation-All.log` | 14:01:14~49, 자산294개/연관객체250개 검증, exit0·오류0. MCP EULA 공통 경고1. `Saved/Logs/P23-FinalDataValidation-All.log`. 최초 DataAsset 필터 실행0건은 검증 성공으로 계산하지 않았다. |

새 임시 `Source/Project_TAL/Battle/P23Validation.cpp`는 자동화 실행 직후 삭제했다. 위 P23 결과는 로그에 남지만 현재 소스에서는 재실행할 수 없다. 기존 P10 테스트는 보존했다. 화면 가독성·조작감 확인은 위 수동 항목으로 남겼다.

## GitHub 커밋 문구

Summary: TAL-P23 플레이어 전투 조작과 장산범 부위 선택 표현 구현

Description:
- 두 캐릭터의 기본 공격·스킬·방어·대기와 차례 진행을 기존 HUD·Runtime에 연결한다.
- 스킬5개와 장산범 Sprite/Flipbook7쌍·보라색 선택 외곽선, 독립 꼬리 부위(Layer1·절단저항54), 두 플레이어 방어구12개를 MCP로 설정하고 저장값을 확인한다.
- Stage1/2 실제 화면·두 적 독립 선택, P23 임시 자동화·P10 회귀, 자산 Data Validation, 임시 소스 삭제 후 Editor 빌드가 통과했다.
- 남은 수동 작업은 Stage1/2 화면 가독성·조작감 확인이다. 별도 에디터 필드 설정은 없다.
