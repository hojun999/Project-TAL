# 자동 테스트 단계

기존 테스트 이름의 `P10`, `P23` 같은 숫자는 옛 업무 번호이며, 이 단계와 관계없다.

| 단계 | 내용 | 실행 시점 |
| --- | --- | --- |
| P0 | 빌드 성공 | 이미지 등 게임 동작과 무관한 자산만 바뀌었을 때 |
| P1 | 빌드 + 아래 전체 테스트 | C++·DataAsset·레벨처럼 게임 동작에 쓰이는 것이 바뀌었을 때 |

- 테스트를 골라 돌리지 않는 이유: 전체 테스트가 약 11초 걸리고, 실행 시간 대부분(약 1분)은 에디터 시작이다 (2026-12-03 로그). 일부만 돌려도 시간이 거의 줄지 않는다.
- 테스트가 늘어 전체 실행이 느려지면 그때 핵심 테스트를 골라 단계를 다시 나눈다.

## 대상 테스트 (P1)

새 테스트를 만들면 이 목록에 추가한다. 목록의 테스트는 완료 증거이므로 삭제하지 않는다. 설계가 바뀌어 테스트를 없애야 하면 사용자에게 묻는다 (AGENTS.md 4절).

- ProjectTAL.P01.BattleRuntimeDataBoundary — `Source/Project_TAL/Battle/Runtime/BattleRuntimeTypes.cpp`
- ProjectTAL.P02.BattleSessionFlow — `Source/Project_TAL/Battle/Runtime/BattleRuntime.cpp`
- ProjectTAL.P03.BattleSlotPlacement — `Source/Project_TAL/Battle/View/BattlePresentation.cpp`
- ProjectTAL.P05.RoundTurnOrder — `Source/Project_TAL/Battle/Runtime/BattleRuntime.cpp`
- ProjectTAL.P10.PartStateResolver — `Source/Project_TAL/Battle/Parts/PartStateResolver.cpp`
- ProjectTAL.P15.EquipmentDefinition — `Source/Project_TAL/Equipment/EquipmentDefinition.cpp`
- ProjectTAL.P16.PartyEquipmentState — `Source/Project_TAL/Equipment/EquipmentDefinition.cpp`
- ProjectTAL.P19.UnitView — `Source/Project_TAL/Battle/View/BattleUnitViewActor.cpp`
- ProjectTAL.P20.BattlePresentation — `Source/Project_TAL/Battle/View/BattlePresentation.cpp`
- ProjectTAL.P23.AttackSelection — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P23.SavedPartPicking — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P24.JangsanContent — `Source/Project_TAL/Battle/AI/JangsanContentTest.cpp`
- ProjectTAL.P48.GajiNodeDefinition — `Source/Project_TAL/Gaji/GajiSubsystem.cpp`
- ProjectTAL.P48.GajiLearnFlow — `Source/Project_TAL/Gaji/GajiSubsystem.cpp`
- ProjectTAL.P50.SpeedHitChance — `Source/Project_TAL/Battle/Runtime/BattleRuntime.cpp`
- ProjectTAL.P51.GajiActionRules — `Source/Project_TAL/Battle/Runtime/BattleRuntime.cpp`
- ProjectTAL.P51.GajiBloomExecution — `Source/Project_TAL/Battle/Runtime/BattleRuntime.cpp`
- ProjectTAL.P52.TargetRange — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P52.PartEffectStack — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P52.RangeHighlightMaterial — `Source/Project_TAL/Battle/View/BattleUnitViewActor.cpp`
- ProjectTAL.P53.GajiBloomCue — `Source/Project_TAL/Battle/View/BattlePresentation.cpp`
- ProjectTAL.P55.PartSelectionNavigation — `Source/Project_TAL/Battle/Targeting/BattleTargetingController.cpp`
- ProjectTAL.P55.PartSelectionData — `Source/Project_TAL/Battle/AI/JangsanContentTest.cpp`
- ProjectTAL.P55.PartRenderOrder — `Source/Project_TAL/Battle/View/BattleUnitViewActor.cpp`
- ProjectTAL.P56.TargetingFlow — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P56.PointerPartTrace — `Source/Project_TAL/Battle/View/BattlePresentation.cpp`
- ProjectTAL.P57.PartDiagram — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P57.BloomToolTip — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P67.GajiCombatEffectsBuild — `Source/Project_TAL/Gaji/GajiSubsystem.cpp`
- ProjectTAL.P67.GajiWearerApply — `Source/Project_TAL/Battle/Runtime/BattleRuntime.cpp`
- ProjectTAL.P81.UnitNavigation — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P82.HitView — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P82.HitOrder — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P83.BattleAnnounce.Lifetime — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P85.HUDLayout — `Source/Project_TAL/Battle/UI/BattleHUDWidget.cpp`
- ProjectTAL.P85.ManualCameraShots — `Source/Project_TAL/Battle/Camera/BattleCameraActor.cpp`

## 실행 방법

엔진 경로: `C:\Program Files\Epic Games\UE_5.8` (2026-11-29 로그로 확인)

### 빌드 (P0)

```
"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" Project_TALEditor Win64 Development -Project="<프로젝트 경로>\Project_TAL.uproject" -WaitMutex
```

- 에디터가 켜져 있으면 Live Coding(에디터 안 즉시 컴파일)이 이 빌드를 막는다. 에디터를 저장 후 닫고 빌드한다 (AGENTS.md 8절).
- `UPROPERTY`·`UFUNCTION` 등 반영 정보(리플렉션)가 바뀌면 Live Coding으로는 안 되고 이 빌드가 필요하다.

### 테스트 (P1)

```
"C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "<프로젝트 경로>\Project_TAL.uproject" -ExecCmds="Automation RunTests ProjectTAL;Quit" -unattended -nullrhi -nosplash -log
```

- 특정 테스트만: `RunTests ProjectTAL.P10.PartStateResolver`
- 결과는 로그의 `Test Completed. Result={Success}` 줄로 확인한다.
