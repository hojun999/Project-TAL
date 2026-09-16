# TAL-P19 2.5D 유닛 표현 기반 — 구현·검증 완료

- 검토일: 2026-09-16
- 상태: **구현·MCP 설정·저장 재조회·자동화·PIE 화면 검증 완료. 필수 수동 작업 없음.**
- 확정된 작업자 답변: 임시 도형 기능 검증, 명시적 연결·대표 그림 Focus, **절단 시 그림의 자손도 숨김**, 아래 최소 재생 정책 전체.
- 클래스 구조와 의미 정책은 재검토했다. 아래 16개 자산 경로·이름과 기존 검증 맵은 작업자가 승인했다. 작업자가 “설계 문서의 임시파츠/수치표를 기능 검증값으로 사용해”라고 답하여 신규 Visual ID·수치도 확정했다.
- 범위: 김돌쇠·박무사·장산범의 View 기반. P20 자동 생성/전투 연결, P22 카메라, P24 최종 전투 콘텐츠는 포함하지 않는다.

## 근거

| 출처 | 이번 업무에 사용하는 내용 |
|---|---|
| [P19 업무](https://app.notion.com/p/3bf7cdeaf1ce81bba18dda1448baf5c4) | 1:N 시각 파츠, 상태 표시, 절단, 재생, Focus, 세 유닛 검증 |
| [기술 설계](https://app.notion.com/p/3b37cdeaf1ce8104bd01ffeee97b6f7e) | 게임플레이 상태와 시각 표현 분리 |
| [비주얼 가이드](https://app.notion.com/p/3b37cdeaf1ce81eaa511ed26f6fbd477) | 파츠 기반 2.5D. 가이드의 8~12fps 등은 확정 입력값이 아님 |
| [부위 기획](https://app.notion.com/p/3b57cdeaf1ce819a9940e06b150c3170) | 게임플레이 부위 및 종속 절단 관계 |
| `Source/Project_TAL/Battle/Runtime/UnitDefinition.h`의 `FPartDefinition` | 실제 필드는 단수가 아니라 `TArray<FName> VisualPartIds` |
| `UnitDefinition.cpp`의 검증/검색 함수 | `FindPartDefinition`, `ValidateDefinition` 재사용 |
| `BattleRuntime.cpp`의 부위 절단 처리 | `SeveredDependentPartIds`에 명시된 게임플레이 부위만 함께 절단 |
| `architecture.md` | 실제 Runtime/부위/슬롯 구조 재사용. 연결된 과거 설계 파일은 작업 트리에 없어 근거로 사용하지 않음 |

노션은 2026-09-16에 수정 직전 재조회한 뒤 기존 원문의 최소 범위를 취소선으로 보존하고 확정 설계를 추가했다. 구현 전에는 완료 여부 NO를 유지했다. 최종 구현·검증 기록과 실제 API/컨테이너/정렬 한계를 최소 수정하고 재조회한 뒤, 상태 완료·완료 여부 YES 저장을 재조회로 확인했다.

## 1. 변경되는 클래스

- `Project_TAL.Build.cs`: Paper2D 모듈 의존성을 추가했다.
- 기존 게임플레이 클래스의 책임과 전투 판정은 유지한다. `UUnitDefinition`의 기존 `VisualPartIds` 필드에 실제 시각 ID를 설정하는 에디터 작업은 필요하다.
- `Project_TAL.uproject`는 변경하지 않았다. 기본 활성화된 Paper2D가 실제 로드됐으며 모듈 의존성 추가 후 Editor 빌드가 통과했다.

## 2. 추가되는 클래스와 책임

| 클래스/구조체 | 책임 |
|---|---|
| `UUnitVisualDefinition` | 대상 `UUnitDefinition` 정적 참조, 시각 파츠 정의, 공통 검증. `IsDataValid()`와 초기화가 같은 검증을 사용 |
| `FVisualPartDefinition` | Visual/Gameplay/Parent ID, 변환, 깊이, 상태별 Flipbook, Focus 설정 한 행 |
| `FVisualPartRuntime` | 생성한 Component의 GC 참조와 표현 복원에 필요한 마지막 상태. 전투 판정에는 사용하지 않음 |
| `ABattleUnitViewActor` | 초기화, 상태 표시, 절단 숨김, 일회성 재생, 월드 Focus 조회. Runtime 포인터/쓰기 API 없음 |

추가 폴더는 `Source/Project_TAL/Battle/View/` 하나를 추가한다. Subsystem, Interface, Factory, 별도 Renderer, 예비 Billboard 옵션은 만들지 않는다.

## 3. 최종 폴더 구조

```text
Source/Project_TAL/
├─ Project_TAL.Build.cs
└─ Battle/
   ├─ Runtime/                 기존 구조 재사용
   ├─ Parts/                   기존 EPartState 재사용
   ├─ Placement/               기존 SlotTransform 재사용
   └─ View/                    신규
      ├─ UnitVisualTypes.h
      ├─ UnitVisualDefinition.h
      ├─ UnitVisualDefinition.cpp
      ├─ BattleUnitViewActor.h
      └─ BattleUnitViewActor.cpp
Docs/Design/TAL-P19-Unit-View.md
```

Content의 다음 16개 자산을 **작업자 확정 입력값으로 생성·저장·재조회했다.**

| 확정 생성 폴더 | 확정 자산 이름 | 개수/목적 |
|---|---|---|
| `/Game/TAL/Debug/UnitView/Textures` | `T_P19_PartStates` | 1개. 상태/일회성 표현용 색상 도형 아틀라스 |
| `/Game/TAL/Debug/UnitView/Sprites` | `S_P19_Normal`, `S_P19_Disabled`, `S_P19_Damaged`, `S_P19_Action`, `S_P19_Hit`, `S_P19_Death` | 6개. 세 유닛이 공유 |
| `/Game/TAL/Debug/UnitView/Flipbooks` | `FB_P19_Normal`, `FB_P19_Disabled`, `FB_P19_Damaged`, `FB_P19_Action`, `FB_P19_Hit`, `FB_P19_Death` | 6개. 상태 3개와 일회성 3개 |
| `/Game/TAL/Debug/UnitView/Definitions` | `DA_P19_DolsoeVisual`, `DA_P19_MusaVisual`, `DA_P19_JangsanVisual` | 3개. 기존 게임플레이 정의 참조 |

검증 맵은 `/Game/TAL/Maps/L_For_Debug`를 재사용했다. 신규 맵/BP나 영구 배치 Actor는 만들지 않았다.

## 4. 설계 후 아키텍처

```text
기존 UnitDefinition ← UnitVisualDefinition의 정적 참조
                              ↓
P20의 결과 변환 → View 표현 함수 → 복수 PaperFlipbookComponent
P20의 슬롯 조회 → SlotTransform → View 초기화
P22의 카메라   ← 월드 Focus 조회
```

View는 Runtime 상태를 판정하거나 수정하지 않는다. P19 검증에서는 입력을 직접 주입한다. 자동 Spawn, 결과 이벤트 변환, 실제 전투 진행은 P20에 남긴다.

실제 공개 함수는 `InitializeView(FGuid, UUnitVisualDefinition*, FTransform)`, `GetUnitInstanceId`, `SetGameplayPartState`, `SeverGameplayPart`, `PlayAction`, `PlayHit`, `PlayDeath`, `GetUnitFocusTransform`, `GetGameplayPartFocusTransform`이다. 유효한 외부 GUID로 한 번 초기화하며 재초기화는 거절한다. 잘못된 입력은 Component 생성 전에 거절하고 등록 실패 시 생성한 Component를 정리한다.

`RuntimeParts`는 `UPROPERTY(Transient) TMap<FName, FVisualPartRuntime>` 하나로 Component 참조와 최신 표현 상태·숨김 여부를 보관한다. 별도 Gameplay 조회 캐시는 없다. 정의 배열을 순회해 대응 파츠를 찾는다. Component 생성과 계층 부착을 두 번에 나누므로 자식이 배열에서 먼저 와도 동작한다. Actor Tick과 충돌은 끄고 PaperFlipbookComponent의 기본 재생을 사용한다.

`OnPlaybackFinished(bool)`는 C++ multicast delegate다. 정상 완료 콜백은 다음 표현을 시작할 수 있다. 교체 취소 콜백 안의 새 재생 요청은 거절하여 재귀 교체를 막는다. 사망 수락 뒤 상태 입력은 최신 상태만 보관하며 사망 마지막 프레임을 덮지 않는다. Focus 실패 시 출력 Transform은 Identity다. Runtime 참조나 쓰기 경로는 없다.

`RenderLayer`는 실제 구현에서 Component의 `TranslucencySortPriority`에 전달한다. 이번 자산은 모두 Layer 0·MaskedUnlit·비겹침이다. **Masked 재질에서 0이 아닌 Layer의 겹침 순서는 검증하지 않았으며 이 값만으로 깊이 정렬을 보장하지 않는다.** 별도 깊이 규칙이나 카메라 기능은 추가하지 않았다.

### 작업자가 확정한 정책

1. **매핑/Focus:** VisualDefinition이 기존 UnitDefinition을 참조하고 양쪽 시각 매핑을 일치 검사한다. Gameplay Part마다 대표 VisualPart 하나를 명시한다. 그 Component 월드 변환에 Focus 로컬 변환을 적용한다. 없거나 숨겨졌으면 실패한다. 평균 좌표나 다른 부위로 대체하지 않는다.
2. **절단:** 입력 GameplayPartId에 매핑된 모든 Visual Part를 시작점으로 시각 계층의 전체 자손도 숨긴다. 다른 Gameplay Part에 속한 자손도 표현상 숨기지만 Runtime 상태는 바꾸지 않는다. 게임플레이 종속 절단 결과 전달은 P20이 맡는다. 숨겨진 자손은 이후 상태 복원으로 다시 표시하지 않으며 대표 Focus도 실패한다. 다른 Gameplay Part를 시각 자식으로 연결한 사실 자체를 검증 오류로 거절하지 않는다.
3. **일회성 재생:** 작업자가 아래 최소 정책 전체를 확정했다.

| 명령 | 대상 | 종료 후 |
|---|---|---|
| 공통 공격 1종 | 보이는 전체 파츠 | 각 파츠의 최신 상태 표현 복원 |
| 피격 | 지정 GameplayPartId의 보이는 파츠 | 각 파츠의 최신 상태 표현 복원 |
| 사망 | 보이는 전체 파츠 | 마지막 프레임 유지 |

- View당 일회성 표현 하나만 실행한다. 우선순위는 사망 > 피격 > 공격이다.
- 높은 우선순위가 현재 재생을 취소한다. 피격 중 새 피격은 교체하고, 재생 중 새 공격은 거절한다.
- 상태 입력은 최신 표현 상태를 갱신한다. 일회성 재생 종료 후 Normal/Disabled/Damaged를 복원한다.
- 절단은 해당 매핑과 시각 자손을 즉시 숨기며 이후 복원에서 다시 표시하지 않는다. 숨긴 자손도 재생 대상과 완료 대기에서 제외한다.
- 사망 수락 후 공격/피격은 거절한다. 자동 Destroy는 하지 않고 P20이 수명을 관리한다.
- 실제 재생 대상이 없으면 거절한다. 수락한 명령은 종료 통지 한 번: 정상 종료 `bCompleted=true`, 교체/취소는 `false`. 거절된 명령에는 통지를 보내지 않는다.
- 참여한 모든 파츠가 끝나면 정상 종료한다. 절단된 대상은 대기에서 제외하며 모두 사라지면 취소한다.
- 큐, 재생 레이어, Skill ID별 표, 누락 애니메이션 자동 대체는 추가하지 않는다.

### 확정된 임시 도형 파츠 입력표

아래 Visual ID와 구조는 **작업자가 기능 검증값으로 확정**했다. Gameplay ID와 기존 자산 경로는 실제 MCP 조회값이다. 1:N 검증을 위해 무사 오른팔 한 곳만 두 시각 파츠로 나눈다. 장식용 무매핑 파츠는 만들지 않는다.

| 유닛 | 기존 Gameplay ID | Visual ID | ParentVisualPartId | 대표 Focus |
|---|---|---|---|---|
| 돌쇠 | `d_chest` | `d_chest` | None | `d_chest` |
| 돌쇠 | `d_head` | `d_head` | `d_chest` | `d_head` |
| 돌쇠 | `d_arm_right`, `d_arm_left` | 각각 동일 ID | `d_chest` | 각각 자기 ID |
| 돌쇠 | `d_leg_right`, `d_leg_left` | 각각 동일 ID | `d_chest` | 각각 자기 ID |
| 무사 | `m_chest` | `m_chest` | None | `m_chest` |
| 무사 | `m_head` | `m_head` | `m_chest` | `m_head` |
| 무사 | `m_arm_right` | `m_arm_right`, `m_hand_right` | 각각 `m_chest`, `m_arm_right` | `m_arm_right` |
| 무사 | `m_arm_left` | `m_arm_left` | `m_chest` | `m_arm_left` |
| 무사 | `m_leg_right`, `m_leg_left` | 각각 동일 ID | `m_chest` | 각각 자기 ID |
| 장산범 | `j_body` | `j_body` | None | `j_body` |
| 장산범 | `j_head` | `j_head` | `j_body` | `j_head` |
| 장산범 | `j_leg_right_front`, `j_leg_left_front`, `j_leg_right_back`, `j_leg_left_back` | 각각 동일 ID | `j_body` | 각각 자기 ID |

도형 원본은 **가로 384 × 세로 64픽셀, 64 × 64 타일 6개**를 사용한다. Normal=회색 `#B0B0B0`, Disabled=파랑 `#4676D7`, Damaged=빨강 `#D84A4A`, Action=노랑 `#F2C94C`, Hit=흰색 `#FFFFFF`, Death=진회색 `#303030`이다. Pivot은 중앙, PixelsPerUnrealUnit=1, FPS=10을 사용한다. 상태 Flipbook은 타일 하나, 일회성 Flipbook은 Normal 한 프레임 후 해당 명령 타일 한 프레임의 총 0.2초를 사용한다. 이는 최종 아트 수치가 아니라 작업자가 승인한 **기능 검증값**이다.

#### 확정된 임시 변환·Focus 입력값

단위는 cm다. 기본 Sprite 평면의 X축을 좌우, Z축을 위아래로 사용한다. 아래 `(X,Z)`는 **시각 부모 기준 상대 위치**다. 모든 파츠는 64×64cm 정사각형, Y=0, 회전 0, 스케일 1, RenderLayer=0을 사용한다. 재질은 실제 존재를 확인한 `/Paper2D/MaskedUnlitSpriteMaterial`을 재사용한다. 도형은 서로 겹치지 않게 두므로 별도 깊이 오프셋/재질을 만들지 않는다. 파츠별 크기 조절도 생략하여 부모 스케일로 자식 위치와 크기가 달라지는 문제를 만들지 않는다.

| 대상 Visual Part | 부모 기준 (X,Z) |
|---|---|
| 돌쇠/무사 `*_chest` | (0,160) |
| 돌쇠/무사 `*_head` | (0,80) |
| 돌쇠 `d_arm_right`, 무사 `m_arm_right` | (96,0) |
| 무사 `m_hand_right` | (32,-80) |
| 돌쇠/무사 `*_arm_left` | (-96,0) |
| 돌쇠/무사 `*_leg_right` | (40,-96) |
| 돌쇠/무사 `*_leg_left` | (-40,-96) |
| 장산범 `j_body` | (0,160) |
| 장산범 `j_head` | (100,20) |
| 장산범 `j_leg_right_front` | (120,-100) |
| 장산범 `j_leg_left_front` | (40,-100) |
| 장산범 `j_leg_right_back` | (-40,-100) |
| 장산범 `j_leg_left_back` | (-120,-100) |

부위 Focus는 표의 대표 Component 중앙, 즉 Focus Local Transform을 Identity로 사용한다. Unit Focus는 Actor 로컬 `(0,0,160)`cm, 회전 0, 스케일 1을 사용한다. 검증 시 입력하는 SlotTransform은 돌쇠 `(0,0,0)`, 무사 `(400,0,0)`, 장산범 `(850,0,0)`cm, 회전 0, 스케일 1로 사용한다. 이는 기존 슬롯 자산 값을 변경하는 작업이 아니라 P19의 직접 초기화 검증 입력이다. 슬롯 회전이 바뀌어도 카메라 추적 없이 전체 View가 함께 회전하는지를 별도로 확인한다.

위 값은 모두 **작업자가 승인한 기능 검증값**이다. 최종 아트 제작값으로 확대 해석하지 않는다.

## 5. Unreal MCP 설정·검증과 수동 작업

### 실제 적용과 저장 재조회

대상은 `C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject`, UE 5.8이다. 도구 목록·스키마와 현재 세션 로그로 프로젝트를 먼저 확인했다. 에디터 호출은 순차 실행했다.

| 노션/작업자 근거 | 실제 대상과 적용 내용 | 저장 후 검증 |
|---|---|---|
| P19 1:N 및 승인 도형 값 | 위 Texture 1, Sprite 6, Flipbook 6. 384×64 원본, 타일 UV=(0/64/128/192/256/320,0), 크기64×64, 중앙 Pivot, PPUU1, 승인 재질, FPS10. 상태1프레임/명령2프레임. Texture Nearest·NoMipmaps·Pixels2D, Sprite/Flipbook 충돌 없음 | `AssetVerification.json` 재조회에서 6개 Sprite 크기/UV/PPUU와 6개 Flipbook FPS/길이·참조 일치 |
| P19 매핑 | `/Game/DataAssets/UnitDefinition/Ally/UDA_Dolsoe`, `UDA_Musa`, `/Game/DataAssets/UnitDefinition/Enemy/UDA_Jangsan`의 `Parts[*].VisualPartIds` | 기존 18행을 적용 전후 전체 비교: **이 필드 외 차이 0**. 무사 오른팔만 `[m_arm_right,m_hand_right]`, 그 밖에는 같은 Gameplay ID 하나 |
| P19 정의·작업자 입력표 | 세 `DA_P19_*Visual`의 `UnitDefinition`, `UnitFocusLocalTransform`, `Parts[0..5/6/5]`. Visual/Gameplay/Parent ID, RelativeTransform, RenderLayer, bGameplayPartFocus, FocusLocalTransform, 6종 Flipbook 참조 | 19개 시각 파츠의 ID·부모·위치·Layer·대표 Focus·매핑을 승인표와 자동 대조: 불일치 0 |
| P19 고정 Facing/Focus | PIE View 초기화 입력으로 승인 위치 및 회전0·스케일1 사용 | 세 `InitializeView=true`, Unit Focus 월드 위치 (0/400/850,0,160). 로컬→월드 및 숨김 Focus 실패는 C++ 자동화 통과 |
| P19 상태·절단 | 돌쇠 d_chest Disabled, 무사 m_arm_right Damaged, 이후 무사 오른팔 절단 | 팔+손 동시 Damaged, 절단 후 둘만 invisible·다른5개 visible. 실제 화면과 Component 참조 대조 |

실행 경로는 TextureTools.import_file, PaperSpriteFactory/PaperFlipbookFactory와 AssetTools, DataAssetTools.create, ObjectTools.set_properties/get_properties, AssetTools.save_assets다. Slate의 에디터 콘솔에서 Python을 실행해 네이티브 Factory와 EditorValidatorSubsystem을 사용했다. Python에서 직접 쓸 수 없는 EditDefaultsOnly 배열은 실제 조회한 전체 배열을 ObjectTools로 설정했다. 관련 없는 UDA 필드는 보존했다.

신규16개와 기존3개를 명시해 저장했고 19개 모두 dirty=false를 조회했다. 재시작 후 신규16개 존재 및 Definition3/UDA3/기존 맵 dirty=false를 다시 확인했다. `EditorValidatorSubsystem.is_asset_valid(AssetData, MANUAL)` 결과는 **19개 모두 VALID**다. 반환된 오류·경고 배열은 주소 문자열이라 개수를 주장하지 않는다. 새 클래스에 의존하는 기존 Blueprint가 없어 영향받은 Blueprint 컴파일 대상은 없다.

아트 원본 `SourceArt/TAL/P19/T_P19_PartStates.png`를 로컬에 보존했고 Texture import 원본 경로도 이 파일이다. 기존 `.gitignore:46`의 `SourceArt/**/*.png` 때문에 Git에는 포함되지 않는다. 다른 환경의 재임포트에는 위 384×64·6색 표로 원본을 다시 만들거나 이 로컬 파일을 별도 전달해야 한다. Git ignore는 변경하지 않았다.

### 실행한 검증과 결과

| 검증 | 실제 결과와 근거 |
|---|---|
| 최종 기본 DLL 빌드 | `Saved/Logs/TAL-P19-FinalBuild5.log`: `Result: Succeeded`, 11.02초. `-NoHotReloadFromIDE`, 기본 `UnrealEditor-Project_TAL.dll` 링크 후 에디터 재실행 |
| 자동화 회귀 | 2026-09-16 UTC 05:09:59.487 `ProjectTAL.P10.PartStateResolver`, 59.844 `ProjectTAL.P15.EquipmentDefinition`, 05:10:00.377 `ProjectTAL.P16.PartyEquipmentState`, 00.767 `ProjectTAL.P19.UnitView` 모두 Success. **4/4**, 각 이벤트 구간 오류 없음 |
| 실제 엔진 재생 종료 | 별도 테스트 world에 `InitializeActorsForPlay(FURL())` 적용 후 각 Component `TickComponent(0.21f)` 호출. 실제 Stop → OnFinishedPlaying → Actor UFUNCTION → 완료1회·상태복원 통과 |
| 정의 검증 코드 리뷰 | 부모 순환·중복·없는 ID·잘못된 매핑 및 Flipbook 길이/변환 검증의 구현을 읽기 확인했다. 각 잘못된 정의를 자동화에 주입해 실행한 것은 아니다 |
| 자동화 경계 검사 | 정상 1:N 정의, 자식 우선 배열 계층, 무효 GUID 초기화 실패 시 빈 Component 상태, GUID·1회 초기화, 잘못된 enum 거절, 자손 숨김, 숨김 Focus 실패/Identity, 정상완료 콜백의 다음 재생 수락, 취소 콜백 재요청 거절, 사망 후 복원 방지 통과. 등록 실패 중간 정리 경로는 코드 리뷰로 확인했다 |
| 완료/재생 중 혼합 상태 절단 | 같은 길이 Flipbook 중 하나를 Stop한 상태에서 남은 재생 파츠를 절단하여 종료 판정 확인. 실제로 길이가 다른 두 자산을 재생한 검증으로 표현하지 않음 |
| 실제 3종 PIE 표시 | `/Game/TAL/Maps/UEDPIE_0_L_For_Debug`에 transient View3개 직접 생성. 초기화 true3, Component6/7/6·visible·NoCollision. `PIEViews.json`, `PIEViewInspection.json` 및 캡처00001 |
| 상태·절단 화면 | 캡처00002에서 회색 Normal, 파랑 Disabled, 무사 팔+손 빨강 Damaged를 구분. 캡처00003에서 무사 팔+손 숨김·나머지5개 보존. `PIEStateInspection.json`, `PIESeverInspection.json`과 일치 |
| 정리 | 검증용 임시 Python10개·임시 PNG·실패한 검정 캡처 삭제. 새 테스트 파일 없음. 실행 가능한 자동화는 `BattleUnitViewActor.cpp` 안에 남김. 정리 후 최종 빌드·4개 테스트 성공. `git diff --check` 통과 |

실제 빌드 명령(PowerShell):

```powershell
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Build/BatchFiles/Build.bat' Project_TALEditor Win64 Development '-Project=C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject' -WaitMutex -NoHotReloadFromIDE '-log=C:/Users/junny/Desktop/Unreal5/Project-TAL/Saved/Logs/TAL-P19-FinalBuild5.log'
```

자동화는 에디터 Automation 도구에서 위 4개 이름을 실행했다. 재실행은 Session Frontend의 Automation 탭에서 `ProjectTAL`을 검색하고 해당 4개를 선택해 Start Tests를 누르면 된다. 개별 P19는 에디터 콘솔 `Automation RunTests ProjectTAL.P19.UnitView`로 실행할 수 있다.

중간 실패도 구분한다. 테스트 world를 중복 초기화한 첫 하네스는 WorldSettings assertion이 났다. 이를 제거한 뒤 초기 자동화는 통과했다. 실제 Tick 검사를 보강하자 Actor 초기화 전 `ProcessEvent`가 delegate를 실행하지 않아 실패했고 `InitializeActorsForPlay`로 해결했다. 중간에 추가한 전체 `World->Tick`은 WorldContext가 없는 테스트 world에서 assertion을 발생시켜 제거했다. 최종은 개별 Component Tick으로 실제 엔진 완료 경로를 검사한다. 이 실패들을 최종 성공으로 숨기거나 제품 동작 성공의 근거로 사용하지 않았다.

검증 JSON은 `Saved/P19/`에, 정상/상태/절단 캡처는 `Saved/Screenshots/WindowsEditor/HighresScreenshot00001.png`, `00002.png`, `00003.png`에 있다. Saved 자료는 로컬 실행 증거이며 Git 추적 문서에는 위 실행 시각·결과를 남긴다. 최종 게임 카메라가 아니라 **PIE 월드 파츠를 Simulate 에디터 뷰포트에서 캡처**했다.

최종 검증 뒤 별도 에디터 변경도 구분했다. 구현자 인계 전에는 맵 dirty=false이며 Git 맵 변경이 없었다. 이후 UTC 05:16:59에 UI 저장창을 통한 `L_For_Debug.umap` 저장이 발생했다. 재조회된 편집 월드에는 조명·하늘 Actor가 있고 P19 View는 없었다. 이 맵 변경은 에이전트의 P19 작업이 아니므로 되돌리지 않고 보존했다.

### 필수 수동 작업과 선택 재현 방법

**남은 필수 수동 작업은 없다.** MCP 저장·검증·화면 확인을 완료했으므로 같은 설정의 수동 완료 답변을 다시 요구하지 않는다. 최종 아트와 자동 전투 연결은 후속 업무다.

다시 화면을 보려면 다음 순서로 재현할 수 있다. 맵을 여는 것만으로 P19 View가 자동 생성되지는 않는다. Definition/GUID/RuntimeParts는 transient이고 P19는 호출 경계만 구현했다.

1. `Project_TAL.uproject`를 UE 5.8에서 연다. Content Browser의 `/Game/TAL/Maps/L_For_Debug`를 연다.
2. Play 옆 메뉴에서 **Simulate**를 실행한다(Alt+S). MCP에서는 `StartPIE(bSimulate=true, playMode=PlayMode_Simulate, warmupSeconds=1)`로 실행했다.
3. 아래 세 코드 블록을 **각각 따로 실행**한다. 먼저 생성 블록만 임시 `.py`에 복사하고 에디터 콘솔에서 `py "해당 파일의 실제 절대 경로"`로 실행한다. 다음 단계는 화면을 확인한 뒤 별도 임시 파일로 실행한다. 성공한 실제 reflection 경로를 사용하며 종료 뒤 임시 파일을 지운다.

```python
import unreal
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
assert world and 'UEDPIE' in world.get_path_name()
cls = unreal.load_class(None, '/Script/Project_TAL.BattleUnitViewActor')
statics = unreal.get_default_object(unreal.GameplayStatics)
for name, x, identifier in [('Dolsoe', 0, 1), ('Musa', 400, 2), ('Jangsan', 850, 3)]:
    transform = unreal.Transform(location=unreal.Vector(x, 0, 0), rotation=unreal.Rotator(), scale=unreal.Vector(1, 1, 1))
    actor = statics.call_method('BeginDeferredActorSpawnFromClass', args=(world, cls, transform, unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN, None, unreal.SpawnActorScaleMethod.MULTIPLY_WITH_ROOT))
    actor = statics.call_method('FinishSpawningActor', args=(actor, transform, unreal.SpawnActorScaleMethod.MULTIPLY_WITH_ROOT))
    actor.set_actor_label('P19_' + name)
    guid = unreal.Guid()
    guid.set_editor_property('a', identifier)
    asset = unreal.load_asset('/Game/TAL/Debug/UnitView/Definitions/DA_P19_' + name + 'Visual')
    assert actor.initialize_view(guid, asset, transform)
```

정상 회색 19개를 확인한 뒤 상태 변경 블록만 실행한다.

```python
import unreal
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
cls = unreal.load_class(None, '/Script/Project_TAL.BattleUnitViewActor')
actors = {actor.get_actor_label(): actor for actor in unreal.GameplayStatics.get_all_actors_of_class(world, cls)}
assert actors['P19_Dolsoe'].set_gameplay_part_state('d_chest', unreal.PartState.DISABLED)
assert actors['P19_Musa'].set_gameplay_part_state('m_arm_right', unreal.PartState.DAMAGED)
```

파랑 가슴과 빨강 팔·손을 확인한 뒤 절단 블록만 실행한다.

```python
import unreal
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
cls = unreal.load_class(None, '/Script/Project_TAL.BattleUnitViewActor')
actors = {actor.get_actor_label(): actor for actor in unreal.GameplayStatics.get_all_actors_of_class(world, cls)}
assert actors['P19_Musa'].sever_gameplay_part('m_arm_right')
```

4. World Outliner의 PIE `P19_Dolsoe`, `P19_Musa`, `P19_Jangsan`을 확인한다. Simulate 뷰포트를 정면으로 이동하면 6/7/6개 도형이 보인다. 실제 MCP `SetCameraTransform`에 사용한 위치는 `(425,-1500,200)`, 회전 `(Pitch=0,Yaw=90,Roll=0)`, 스케일1이다. 맵 저장값이나 P22 카메라 설정이 아니다.
5. Details 값을 수동으로 바꾸거나 Compile/Save할 대상은 없다. 결과를 확인한 뒤 **Stop**을 누른다. transient Actor는 사라지고 원래 맵은 유지된다.
6. 정상 결과는 회색19개 → 돌쇠 가슴 파랑·무사 팔/손 빨강 → 무사 팔/손만 숨김이다. 화면이 비면 Simulate 여부·UEDPIE world·위의 카메라 방향과 `InitializeView` 반환값을 확인한다. 초기화 실패는 3개 VisualDefinition의 UnitDefinition/Parts 및 기존 UDA의 VisualPartIds를 표와 비교하고 Data Validation 오류를 먼저 해결한다.

## 6. 작업자가 다음에 지시할 작업

이 업무에 필요한 답변·구현·설정·검증은 끝났다. 다음 진행 가능한 TAL 업무 하나의 선택을 지시할 수 있다. P20 자동 Spawn/전투 결과 연결과 P22 카메라는 이번 코드에 넣지 않았다.

구현은 1단계 정의·검증·초기화 → 2단계 상태·절단·재생·Focus → 3단계 MCP 자산·PIE → 4단계 코드 리뷰·문서/노션 결과 정리 순서로 수행했다. 구현자 쓰기가 끝난 뒤 담당자가 문서를 갱신했다. Git add/commit/push/PR은 실행하지 않았다.
