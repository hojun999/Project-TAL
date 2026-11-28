# 장산범 부위 이미지 교체 (2026-10-01)

## 현재 판정

자산 설정과 저장 확인을 마쳤다. 작업자가 Texture7을 새 PNG로 재임포트했고 에이전트가 원본·크기를 대조한 뒤 Sprite7·P19 배치·Focus·선택 마스크를 저장했다. Stage2의 두 적은 실제 장산범을 사용하며 노션의 꼬리 누락도 보완했다. 실제 화면 배치·선택·절단·AI/사망은 미검증이므로 TAL-P24 상태는 대기/완료 NO를 유지한다.

## 확정 설계

1. 변경 클래스: 없음. 기존 `UUnitDefinition`, `UUnitVisualDefinition`, `ABattleUnitViewActor`, `UBattleEncounterDefinition`의 연결을 재사용한다.
2. 추가 클래스·코드 폴더·신규 Content 자산: 없음. 기존 Texture/Sprite/Flipbook 경로를 유지한다.
3. 최종 폴더 구조: `/Game/Resources/Sprites/Jangsan`의 Texture 7개, 하위 `Sprites/S_Jangsan_*` 7개와 `Flipbooks/FB_Jangsan_*` 7개, `Materials/M_Jangsan_SelectedOutline`을 재사용한다. 외형 정의는 `/Game/TAL/Debug/UnitView/Definitions/DA_P19_JangsanVisual`, 전투 정의는 `/Game/DataAssets/UnitDefinition/Enemy/UDA_Jangsan`, Stage2 연결은 `/Game/DataAssets/Encounter/DA_Encounter_Stage2`다.
4. 아키텍처: Encounter가 P19 Visual을 읽고, P19가 UDA의 게임플레이 7부위에 그림 7개를 연결한다. 두 적은 같은 정적 정의를 사용하며 런타임 상태는 기존처럼 독립이다. TEST 슬롯도 실제 7부위·AI·머리 사망 규칙을 사용한다는 사용자 답변을 받았다.
5. MCP 작업: Stage2 `enemyVisuals[0]` 연결, Sprite 영역·중심 피벗, P19 배치·Focus와 Visual 저장을 완료했다. 기존 깊이·RenderLayer를 유지했다. 재임포트는 현재 MCP 미지원이므로 작업자가 수행했고 원본 MD5·크기를 조회해 확인했다. 화면·동작 확인은 작업자 책임이다.
6. 다음 지시: 아래 수동 실행 확인 결과를 알려준다. 재임포트나 저장된 자산 필드 입력을 반복할 필요가 없다. 외형이 맞지 않으면 맵·Enemy 번호·부위와 어긋난 위치를 알려주면 그 범위만 조정한다.

## 교체 매핑과 보존 범위

기존 원본은 `C:/Users/junny/Desktop/TAL_Docs/Animations/jangsan/`이다. 아래 기존 Texture 이름에 `.png`를 붙인 7개 파일과 ImportData MD5가 일치한다. 기존 앞발 좌우는 같은 그림이며 뒷발 좌우도 같은 그림이다. 기존 몸통에는 붉은 단면이 없고 새 몸통에는 목·앞발 연결 부위의 단면이 있다.

| 부위 ID | 기존 Texture/PNG 이름 | 새 PNG | Sprite/Flipbook 접미사 |
|---|---|---|---|
| j_head | jangsan_head | j_head.png | Head |
| j_body | jangsan_body | j_body_wound.png | Body |
| j_leg_left_front | jangsan_front_left_leg | j_leg_front_left.png | FrontLeftLeg |
| j_leg_right_front | jangsan_front_right_leg | j_leg_front_right.png | FrontRightLeg |
| j_leg_left_back | jangsan_back_left_leg | j_leg_back_left.png | BackLeftLeg |
| j_leg_right_back | jangsan_back_right_leg | j_leg_back_right.png | BackRightLeg |
| j_tail | jangsan_tail | j_tail.png | Tail |

첨부 PNG 폴더는 `C:/Users/junny/Downloads/jangsan_origin (2)/`다. 실제 재임포트 원본은 몸통·오른뒷발이 이 폴더이고, 나머지5개는 작업자가 옮긴 `C:/Users/junny/Desktop/TAL_Docs/Animations/jangsan/`의 `j_*.png`다. ImportData MD5와 첨부 PNG MD5가 7개 모두 일치한다. 첫 레퍼런스 `C:/Users/junny/Desktop/TAL_Docs/Reference/jangsan_origin.png`, 기존 `jangsan_*.png`7개, TEST Unit/Visual과 Origin Texture/Sprite/Flipbook은 보존했다. 기존 Texture의 픽셀 내용은 새 그림으로 대체됐으며 삭제한 파일은 없다.

새 크기는 몸통1183×1174, 머리600×689, 왼뒷발827×1166, 오른뒷발1142×1187, 왼앞발342×516, 오른앞발428×851, 꼬리413×791이다. 뒷발의 큰 투명 여백을 줄이고 원본1254×1254 레퍼런스를 참고한1280×1280 정규화 조립 좌표를 사용했다. 중심X640·발끝Y1230·PPU5를 기준으로 기존 X반전을 유지했다. 정상 상태의 머리·앞발 단면 가림은 수동 확인이 필요하다. 머리 절단 불가 규칙은 그대로다.

## 실제 적용과 저장 확인

- 대상 프로젝트: `C:/Users/junny/Desktop/Unreal5/Project-TAL/Project_TAL.uproject`, PIE=false.
- `/Game/DataAssets/Encounter/DA_Encounter_Stage2.enemyVisuals[0]`: `/Game/UnitVisualDefinition/Enemy/DA_TEST_JangsanVisual` → `/Game/TAL/Debug/UnitView/Definitions/DA_P19_JangsanVisual`.
- `[1]`은 기존 P19 그대로다. `stageMap=/Game/TAL/Maps/Lvl_TAL_Stage2`, `slotLayout=/Game/DataAssets/Layout/DA_SlotLayout_Stage2`, `unitLayout=/Game/DataAssets/Layout/DA_UnitLayout_Stage2`, `cameraPreset=/Game/DataAssets/Camera/DA_CameraPreset_Stage2`는 변경 전후 동일하다.
- Set/Save=true, 저장 뒤 `is_dirty=false`와 두 P19 참조를 확인했다. 담당자도 구현자 쓰기 종료 후 두 참조와 나머지 네 필드를 직접 다시 읽었다. 원래 미추적 자산이므로 Git의 HEAD 비교 대신 변경 전후 필드 기록으로 변경 범위를 검토했다.
- 1차 구현 당시 Texture/Sprite/P19 변경은0건이었다. 이후 작업자가 Texture7 재임포트·저장을 완료했고 에이전트가 Sprite7/P19를 저장했다. Source·BP·맵·Flipbook·UDA는 이번 작업에서 수정하지 않았다. 기존 dirty 변경은 보존했다.
- 구현 근거는 Git에서 제외된 `Saved/JangsanImageReplacement/implementation-result.json`과 `implementation-resumed-result.json`에 있다. 테스트나 관리 도구가 아니라 변경 전후 응답 기록이다.

### Sprite 저장값

아래는 `/Game/Resources/Sprites/Jangsan/Sprites/S_Jangsan_` 뒤에 붙는 이름이다. 모두 `PivotMode=Center_Center`, PPU5다. 원본 A≥85(기존 재질 cutoff0.3333)인 영역에 가능한4픽셀 여백을 포함했다. SourceBoundingBox 렌더·ShrinkWrapped 충돌 방식은 유지했다.

| 접미사 | SourceUV | SourceDimension | 중심 Pivot |
|---|---|---|---|
| Body | 26,164 | 1156,982 | 604,655 |
| Head | 70,0 | 496,688 | 318,344 |
| FrontLeftLeg | 6,0 | 336,515 | 174,258 |
| FrontRightLeg | 1,357 | 426,493 | 214,604 |
| BackLeftLeg | 546,994 | 281,170 | 687,1079 |
| BackRightLeg | 541,1001 | 141,116 | 612,1059 |
| Tail | 0,1 | 408,790 | 204,396 |

### P19 Visual Parts 저장값

배열 순서는 실제 저장 순서다. 모든 ParentVisualPartId=None, 회전0, 대표Focus=true와 기존6종 Flipbook을 유지했다. 아래 Focus는 각 부위의 로컬 좌표이며 단위는 cm다. 기존 UnitFocus=(0,0,160)은 그대로다.

| 배열 / VisualPartId | Relative Location XYZ | Relative Scale XYZ | Focus Location XYZ | RenderLayer |
|---|---|---|---|---|
| 0 / j_body | -8.8,3,104.6 | -1,1,1 | -10.8,0,27 | 3 |
| 1 / j_head | 26.76,6,164.58 | -1.05,1.05,1.05 | -11.6,0,30.8 | 6 |
| 2 / j_leg_right_front | 71,5,48.4 | -1,1,1 | 17.2,0,7.8 | 5 |
| 3 / j_leg_left_front | 21.6,5.5,50.6 | -1,1,1 | 12.2,0,-2.4 | 5 |
| 4 / j_leg_right_back | -9.4,1,27.2 | -1,1,1 | -0.2,0,-0.2 | 1 |
| 5 / j_leg_left_back | -49,4,22.8 | -1,1,1 | -0.4,0,-0.2 | 4 |
| 6 / j_tail | -79,0,130.22 | -0.9,0.9,0.9 | 19.2,0,-32.8 | 0 |

Sprite7/P19 Save 성공·필드 일치·dirty=false와 Stage2 두P19/다른 참조 유지를 확인했다. 담당자 변경 전후 비교에서 P19 Parts는 RelativeTransform/FocusLocalTransform만 달랐다. 마스크는 비공개 필드여서 MCP 직접조회가 불가능했으나, 저장된 P19.uasset 안에 새 crop 영역의 전체 알파 바이트7개가 정확히 일치했다. 마스크별 Sprite/Size/PixelOrigin/PixelAxis를 직접 해석한 결과는 아니며 좌표 대응은 조회한 Sprite 값·기존 PreSave 코드 근거와 수동 선택 확인으로 구분한다.

## 꼬리 노션 반영

[P24](https://app.notion.com/3b57cdeaf1ce81b78efed76cb36c6f93) 확정값과 실제 UDA 조회값은 `j_tail`, HP120, 방어10, 타격저항72, 절단저항54, Layer1, 몸통 양방향 연결, 타격 손상·참격 절단 가능, 비핵심, 종속 절단 없음이다. 수치를 다시 변경하지 않았다.

[장산범 기획](https://app.notion.com/3b77cdeaf1ce8157a6f7eddf915fe05d)에 꼬리·연결·저항을 추가하고 기존 HP 계산 문장과 Layer1 문장을 취소선으로 남긴 뒤 날짜가 붙은 수정 내용을 넣었다. 부위 HP 합계는 꼬리 포함1020, 전체 HP는 기존 확정1170이다. 별도 Max HP Override 설명과 무관한 기획은 보존했다. 수정 후 취소선·새 내용·업무 미완료 상태를 재조회했다.

## 작업자가 완료한 재임포트

현재 등록 `TextureTools.import_file`은 기존 자산 경로를 거부한다. 공용 `asset.py`는 `replace_existing=False`로 고정돼 있고 등록 MCP에는 별도 재임포트·Python·콘솔·Object 메서드 실행 경로가 없다. 작업자가 아래 절차의 재임포트와 저장 완료를 알렸고 크기·MD5가 일치했다. 아래는 완료 기록이며 반복할 필요가 없다.

1. `Project_TAL`을 연다. Texture 교체에는 특정 맵이 필요 없다. 현재 맵은 그대로 둬도 된다.
2. Content Browser에서 `/Game/Resources/Sprites/Jangsan` 폴더를 연다.
3. 표의 기존 Texture를 **하나만** 선택한다. 우클릭 메뉴의 `Imported Asset` 구역에서 `Reimport With New File`을 누른다. `Asset Actions` 하위 메뉴가 아니며 여러 개 선택하면 표시되지 않는다. 일반 `Reimport`는 구형 원본을 다시 읽을 수 있으므로 사용하지 않는다.
4. `C:/Users/junny/Downloads/jangsan_origin (2)/`를 열고 표의 새 PNG를 선택한다. 예를 들어 `jangsan_body`에는 `j_body_wound.png`를 지정한다. 기존 자산 이름은 바꾸지 않는다.
5. Texture를 더블클릭한다. Details의 `Import Settings` → `Asset Import Data` 안 `Source File`이 새 PNG를 가리키는지 보고, 미리보기 그림이 새 부위인지 확인한다. 메뉴의 한국어 번역명은 확인 필요하므로 영어 이름을 기준으로 찾는다.
6. Texture 에디터의 `Save`를 누른다. Compile은 필요 없다. 나머지 6개도 같은 순서로 처리한다. 이 단계에서는 Sprite·Flipbook·Visual의 숫자나 UDA 부위 값은 직접 바꾸지 않는다.
7. 정상 결과는 기존 이름·경로의 Texture 7개가 새 PNG를 원본으로 사용하는 것이다. 조립 외형은 아직 맞지 않아도 된다. 이 단계에서는 PIE를 하지 않는다.
8. 실패하면 같은 Texture를 다시 열어 Source File과 선택한 PNG를 확인한다. 메뉴가 없으면 여러 자산을 선택했는지, Texture 대신 Sprite를 선택했는지 확인한다. 오류 메시지와 실패한 자산 이름을 전달한다. 일반 Import로 다른 이름 자산을 새로 만들거나 기존 자산을 삭제하지 않는다.
9. 7개 모두 저장했으면 재임포트 완료를 알려준다. 에이전트가 저장된 원본·크기를 조회하고 Sprite/Visual 설정을 이어간다.

## 지금 작업자가 할 최소 수동 실행 확인

이 항목은 아직 미실행이다. 저장된 자산값은 다시 입력하지 않는다. 새 C++/Blueprint API가 없어 추가 빌드나 검증용 Compile도 필요 없다.

1. `Project_TAL`에서 Content Browser의 `/Game/TAL/Maps/Lvl_TAL_Stage2`를 더블클릭해 열고 상단 Play를 누른다. Enemy0/1의 머리·몸통·네 발·꼬리 비율과 바닥 접지, 정상 상태의 붉은 단면 가림을 첫 레퍼런스와 비교한다. 저장 직후 프리뷰가 오래된 상태면 맵을 다시 연다.
2. HUD의 `장산범 [GUID 앞8자리]` 적 버튼 중 첫 번째가 Enemy0, 두 번째가 Enemy1이다. 화면상 좌우 위치로 판단하지 않는다. 머리·몸통·네 발·꼬리를 하나씩 호버/클릭한다. 해당 부위가 강조되고 투명 여백은 선택되지 않아야 한다. 부위 클릭 뒤 카메라 Focus가 실제 부위를 향하는지도 본다.
3. HUD의 `▶ 현재 차례`를 보고 무사 차례까지 필요하면 `차례 종료`를 누른다. Enemy0 버튼→`꼬리` 또는 `왼앞발`/`오른앞발`→`단일참격` 행의 `선택`→화면의 같은 부위 클릭→F 순서로 공격한다. 부위 버튼 선택 후 `단일참격` 이름 버튼을 누르면 즉시 실행하는 기존 경로도 있다. AP2가 부족하면 다음 무사 차례를 기다리고 공격을 다시 선택한다.
4. 참격 누적이 꼬리54·앞발108을 초과하면 `절단`이 되어 해당 그림과 선택 버튼이 사라져야 한다. 빗나감 때문에 공격 횟수는 고정하지 않는다. 다른 다리·몸통·꼬리가 함께 사라지면 실패다. 피격 뒤 색 복원과 피해 숫자가 실제 부위 근처에 나타나는지도 확인한다.
5. 별도 새 PIE에서 Enemy0의 AI를 본다. 아군 차례를 `차례 종료`로 넘기면 Enemy0 차례에 공격 처리·아군 HP 변화 또는 피격 표시 후 다음 차례로 진행해야 한다. 확률 선택이므로 특정 스킬이 첫 차례에 나올 필요는 없다. HUD만으로 AI3종 전부 사용을 입증한다고 보지 않는다.
6. 머리 사망 확인은 새 PIE에서 Enemy0→`머리`를 선택하고 무사의 `기본 칼 공격` 또는 `단일참격`을 사용한다. 머리HP0·전체HP잔여 상태에서 `(사망)` 표시, 적 버튼 비활성화, 생존 행동 순서 제외가 정상이다. 머리 `손상`만으로 사망하면 실패다. HP를 즉시0으로 만드는 UI는 확인되지 않았으므로 전투 패배 등으로 도달하지 못하면 미확인으로 보고한다.
7. Stop 후 `/Game/TAL/Maps/Lvl_TAL_Stage1`을 열고 Play하여 장산범 크기·접지만 확인한다. Stage2에서 통과한 부위 동작 전체를 반복하지 않는다.
8. 문제가 있으면 맵·Enemy번호·부위ID·사용 행동·정상/피격/절단 중 어느 상태인지와 재현 순서를 전달한다. 자산 확인 위치는 P19 Details의 Visual Parts→위 표의 배열/ID→Relative Transform/Focus Local Transform, Sprite Details의 Source UV/Dimension/Pivot이다. 값은 직접 바꾸지 않아도 되며 필요한 조정은 보고된 부위만 진행한다.

## 작업 시간과 재시도

- 읽기 설계: 10:30:22~10:35:34 KST. 최초 MCP 연결 실패1회, 재시도0.
- TEST 규칙 경계 재검토: 11:15:36~11:18:09. MCP 연결 성공, 읽기 재시도0. 사용자 답변 대기는 별도다.
- 구현 재개 준비: 11:21:25. 구현·에디터 연결: 11:22~11:25:24. 자산 쓰기/저장 오류0. 직접 HTTP 헤더 오류2응답 뒤 문자열 형식으로 수정해 재시도1회 성공, 로컬 JS 변수 오류1회 수정.
- 담당자 최종 변경·저장값 검토와 문서/노션 정리: 11:26:30~11:30:14. 문서 diff 확인과 노션 재조회 완료, 담당자 도구 재시도0회. 빌드·자동화·Data Validation·검증용 Blueprint Compile·PIE·화면 조작은 실행하지 않았다. 작업자의 재임포트와 실행 확인 대기는 에이전트 작업 시간과 구분한다.
- 작업자 재임포트 완료 후 구현·에디터 연결 재개: 11:42:34~11:49:08. 자산 쓰기 오류·재시도0. Object 경로 누락1회는 확인된 전체경로로 수정해 재시도1회 성공. 비공개 마스크 조회 거부1회는 재시도 없이 저장 바이트 대조로 전환했다. dirty 도구는 object path 대신 package path로 조회해야 하는 구현 제약을 확인했다. 읽기 분석 중 rg 경로 오류1·cv2/scipy 미설치 각1·숫자배열 범위 오류1이 있었고 추가 의존성 없이 진행했다.
- 재개 후 담당자 최종 검토·문서/노션: 11:50:13~11:53:59. 자산 diff와 전후 필드를 확인해 허용된 Transform/Focus 변경만 남았음을 검토했다. 노션 수정 전 재조회·취소선/새 내용 저장 확인 완료. 문서 경로 검색 실패1회(P23/P24 로컬 문서 없음)는 기존 검토자의 필요한 HUD 라벨 확인으로 해결했다. 실행 검증은 추가하지 않았다.

## GitHub 커밋 문안

Summary: 장산범 새 부위 이미지의 Sprite·배치를 적용하고 Stage2 실제 전투 정의와 연결

Description:
- Stage2 EnemyVisuals[0]을 기존 P19 외형으로 연결해 두 적이 UDA_Jangsan의 7부위·AI·머리 사망 규칙을 사용하도록 설정했다.
- 작업자가 재임포트한 Texture7의 크기·MD5를 확인하고 MCP로 Sprite7 영역·중심 피벗, P19 Transform·Focus를 저장했다. 기존 PPU5·부모·반전·깊이·Flipbook을 재사용했다.
- Sprite7/P19 저장값·dirty=false, 새 알파7개 저장 내용, Stage2 두참조와 맵·레이아웃·카메라 참조 보존을 확인했다. 기존 TEST/Origin과 외부 PNG는 보존했다.
- 노션 장산범의 꼬리 값·연결·Layer와 HP 합계 설명을 기존 확정값으로 보완했다.
- 실행 검증은 미실행이다. 작업자가 Stage2 외형·단면 가림·7부위 선택·앞발/꼬리 절단·Focus/피해 숫자·Enemy0 AI/머리 사망, Stage1 크기·접지를 확인한다. 재임포트·완료한 자산 설정은 반복하지 않는다.
