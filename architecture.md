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
