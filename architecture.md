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

- `UBattleRuntime` is the single owner of participants and battle phase.
- Failed participant initialization rolls back the whole session.
- Round order, victory/defeat, AI, presentation, UI, and stage transition remain outside the current boundary.
