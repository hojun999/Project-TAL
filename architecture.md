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
