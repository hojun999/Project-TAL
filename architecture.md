# Project TAL Architecture

## Battle

- Static definition: `UUnitDefinition`, `FPartDefinition`, `FDeathConditionDefinition`
- Stage-persistent state: `FStageUnitState`, `FStagePartState`
- Per-battle state: `UBattleRuntime` owns `FBattleUnitRuntime` arrays for Allies and Enemies
- Runtime identity: each participant is addressed by `UnitInstanceId`
- State changes: external systems request changes through `UBattleRuntime`; runtime arrays are not directly writable

### Session

`FBattleParticipantInput[]`
→ `UBattleRuntime::StartBattle()`
→ independent Ally/Enemy runtimes
→ `EBattlePhase::InProgress`
→ guarded runtime state changes
→ `UBattleRuntime::EvaluateBattleResult()`
→ `Victory`, `Defeat`, or `Invalid`
→ cached `FBattleEndResult`

- `UBattleRuntime` is the single owner of participants, battle phase, and result.
- Failed participant initialization rolls back the whole session.
- A dead unit stays in the runtime arrays but cannot act.
- Finishing a battle exports only stage-persistent unit state and blocks further state changes.
- Round order, AI, presentation, UI, and stage transition remain outside the current boundary.

### Placement (TAL-P03)

- `Battle/Placement/BattleSlotTypes.h`: `EBattleSide` and `FBattleSlotId` (Side + Index).
- `FBattleUnitRuntime::SlotId` is the only stored unit-to-slot mapping; no separate assignment array.
- `UBattleRuntime` assigns slots in each side's input order and exposes read-only `GetSlotId()` lookup.
- `Battle/Placement/BattleSlotAnchor.h`: `ABattleSlotAnchor : ATargetPoint` supplies a level-owned Slot ID and Actor Transform.
- Runtime owns logical slots; levels own world placement. Runtime does not reference World or Anchors.
- Anchor Map Check rejects invalid and duplicate Slot IDs within the loaded World.
- `Content/TAL/Maps/Lvl_TAL_Stage1.umap` contains Ally 0/1 and Enemy 0 Anchors.
- `Content/TAL/Maps/Lvl_TAL_Stage2.umap` contains Ally 0/1 and Enemy 0/1 Anchors.
- P05 consumes slot order; P20 matches Slot IDs to Anchors and spawns views. These consumers are future work.
- Slot IDs remain with dead/finished unit runtimes and are not exported to stage-persistent state.

### Parts (TAL-P04 implemented and verified)

- `Battle/Parts/PartRuntimeTypes.h`: attack/state enums and `FPartTypeDefinition`.
- `UUnitDefinition` owns static parts, unit attack-type multipliers, an explicitly selected `InitialTargetPartId`, and death conditions.
- `FPartDefinition` owns defense/type overrides, resistance/destructibility, direct connections, severing dependents, horizontal layer, and Visual Part IDs.
- Direct connections are explicitly reciprocal; severing dependents, display parents, horizontal layers, and visual mapping are separate relations.
- `UUnitDefinition` supplies shared definition validation, editor selection options, and read-only static queries.
- `IsDataValid()` and battle initialization call the same `ValidateDefinition()`; invalid references are rejected without automatic repair.
- `UBattleRuntime` creates and owns independent `FBattleUnitRuntime::Parts` values; all runtime writes go through this owner.
- `FPartRuntime` and `FStagePartState` store integer HP, `EPartState`, and integer accumulations for exactly Blunt and Slash.
- New parts start at maximum HP, Normal, and zero accumulations. Stage restore rejects missing or invalid state instead of repairing it.
- `GetPartRuntime()` returns a copy. Part state and accumulation changes are accepted only through `UBattleRuntime` while battle is in progress.
- Flow: validated Definition + optional Stage state → per-unit Part runtimes → stage-persistent values on battle end.
- P09 owns damage calculations; P10 owns state transitions; P19/P22 consume stable IDs and read-only state for presentation/targeting.
