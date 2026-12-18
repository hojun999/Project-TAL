# 자동 테스트 단계

P는 우선순위(Priority)다. 숫자가 작을수록 핵심이다.
기존 테스트 이름의 `P10`, `P23` 같은 숫자는 옛 업무 번호이며, 이 단계와 관계없다.

| 단계 | 뜻 | 실행 시점 |
| --- | --- | --- |
| P0 | 깨지면 게임을 못 하는 핵심 | 모든 변경 후 |
| P1 | 게임 기능 전체 | 전투·장비·부위·배치 등 공용 코드 변경 후 |
| All | 모든 테스트 | 사용자 요청 또는 묶음 마무리 때 |

## 대상 테스트

### P0
- 빌드 성공 (Development Editor, Win64)
- (첫 업무에서 핵심 테스트를 지정해 추가한다)

### P1 (P0 포함)
- ProjectTAL.P01.BattleRuntimeDataBoundary
- ProjectTAL.P02.BattleSessionFlow
- ProjectTAL.P03.BattleSlotPlacement
- ProjectTAL.P05.RoundTurnOrder
- ProjectTAL.P10.PartStateResolver
- ProjectTAL.P15.EquipmentDefinition
- ProjectTAL.P16.PartyEquipmentState
- ProjectTAL.P19.UnitView
- ProjectTAL.P20.BattlePresentation
- ProjectTAL.P23.AttackSelection
- ProjectTAL.P23.SavedPartPicking
- ProjectTAL.P24.JangsanContent
- ProjectTAL.P50.SpeedHitChance
- ProjectTAL.P55.PartSelectionNavigation
- ProjectTAL.P55.PartSelectionData
- ProjectTAL.P55.PartRenderOrder
- ProjectTAL.P56.TargetingFlow
- ProjectTAL.P56.PointerPartTrace
- ProjectTAL.P81.UnitNavigation
- ProjectTAL.P83.BattleAnnounce.Lifetime
- ProjectTAL.P85.HUDLayout
- ProjectTAL.P85.ManualCameraShots

### All
- `ProjectTAL` 으로 시작하는 모든 테스트

## 실행 방법

엔진 경로: `C:\Program Files\Epic Games\UE_5.8` (2026-11-29 로그로 확인)

```
"C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "<프로젝트 경로>\Project_TAL.uproject" -ExecCmds="Automation RunTests ProjectTAL;Quit" -unattended -nullrhi -nosplash -log
```

- 특정 테스트만: `RunTests ProjectTAL.P10.PartStateResolver`
- 새 테스트를 만들면 이 파일의 알맞은 단계에 추가한다.
