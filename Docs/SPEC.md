# Spec reference

> Moved out of the main README so the landing page stays readable. Every example here is a real, accepted spec.

## Overview

### Behavior Tree

```json
{
  "type": "Selector", "name": "Root",
  "children": [
    {"type": "Sequence", "name": "Patrol", "children": [
      {"type": "RunEQS", "name": "FindGoal",
       "params": {"BlackboardKey": "MoveGoal",
                  "EQSRequest": {"QueryTemplate": "/Game/AI/EQS_FindWeapon",
                                 "RunMode": "SingleResult"}}},
      {"type": "MoveTo", "params": {"BlackboardKey": "MoveGoal", "AcceptableRadius": 100}},
      {"type": "Wait", "params": {"WaitTime": 3.0, "RandomDeviation": 1.0}}
    ]}
  ]
}
```

Services and decorators attach structurally:

```json
{"type": "Sequence", "services": [{"type": "RunEQS", "params": {"EQSRequest": {"QueryTemplate": "/Game/AI/EQS_AIPerceptionEnemy"}}}],
 "children": [{"type": "MoveTo", "decorators": [{"type": "Blackboard", "params": {"BlackboardKey": "TargetEnemy"}}]}]}
```

### EQS

```json
{
  "options": [{
    "optionName": "FindCover",
    "generator": {"type": "SimpleGrid",
                  "params": {"GridSize": 1500, "SpaceBetween": 200}},
    "tests": [{
      "type": "Distance",
      "params": {"TestPurpose": "Score",
                 "ScoringEquation": "InverseLinear",
                 "ScoringFactor": 1.0,
                 "DistanceTo": "/Script/AIModule.EnvQueryContext_Querier"}
    }]
  }]
}
```

Notes that matter in practice:

- `TestPurpose` defaults to `FilterAndScore` with a `Range[0,0]` filter — a pure scoring test must set `TestPurpose: "Score"`, otherwise all items are filtered out.
- Parameter names are exact UPROPERTY names. Call `get_capability_catalog` to see names, C++ types, and **JSON shapes** (`boolean`, `number`, `enum: ...`, `class path (...)`).
- EQS references contexts by **class**, not by instance. `BTForgeRuntime` ships `BTForgeEnvQueryContext_Blackboard` (`/Script/BTForgeRuntime.BTForgeEnvQueryContext_Blackboard`); its `BlackboardKey` value comes from the class default (per-query key configuration needs a Blueprint subclass — see roadmap).

### Native node library (M5)

`BTForgeRuntime` ships seven parameterized native nodes — the common behaviors that
used to require Blueprint authoring. They appear in `get_capability_catalog` with
full parameter schemas and accept short aliases in specs:

| Alias | Class | What it does |
|---|---|---|
| `ComputeValue` | `BTForgeTask_ComputeValue` | `LeftKey` <op> (`RightKey` or `RightConstant`) → `ResultKey`; ops Add/Subtract/Multiply/Divide/Min/Max; Float/Int keys |
| `Log` | `BTForgeTask_LogMessage` | checkpoint message (+ one key value) to `LogBTForge`; `Severity` `Error` deliberately fails a verify run, `Warning` shows up in `logWarnings` |
| `SetValue` (service) | `BTForgeService_SetBlackboardValue` | periodic typed write: per-type constants, or a copy of any compatible `SourceKey` |
| `UpdateDistance` (service) | `BTForgeService_UpdateDistance` | periodic `dist(SourceKey, TargetKey)` (Object-actor or Vector keys) → Float `ResultKey` |
| `FloatCompare` (decorator) | `BTForgeDecorator_FloatCompare` | `BlackboardKey` <op> (`CompareToKey` or `CompareToValue`), six operators; observes its keys and aborts the branch on change |
| `DistanceCheck` (decorator) | `BTForgeDecorator_DistanceCheck` | range gate `dist(SourceKey, TargetKey)` in `[MinDistance, MaxDistance]`; a negative bound disables that side; no bounds = fail-closed |
| `Chance` (decorator) | `BTForgeDecorator_Chance` | passes with `Probability` percent (exact at 0/100) |

Example — keep a `DistToTarget` key fresh and gate an attack branch on it:

```json
{"type": "Selector", "services": [
   {"type": "UpdateDistance", "params": {"SourceKey": "SelfActor", "TargetKey": "TargetEnemy", "ResultKey": "DistToTarget"}}],
 "children": [
   {"type": "Sequence",
    "decorators": [{"type": "FloatCompare", "params": {"BlackboardKey": "DistToTarget", "Operator": "LessOrEqual", "CompareToValue": 800}}],
    "children": [{"type": "MoveTo", "params": {"BlackboardKey": "TargetEnemy", "AcceptableRadius": 150}}]},
   {"type": "Log", "params": {"Message": "target out of range", "Severity": "Warning"}}]}
```

Engine-native nodes (the engine's own `Set-key` tasks on 5.6+ take key-bound
values via `{"Value": {"Key": "SomeKey"}}`) and Blueprint node classes appear in
the same catalog and mix freely with these aliases.

### Blueprint node generation (M6)

`create_node_blueprint` generates a data-only Blueprint node asset from a spec:
a compiled `/Game/..._C` class derived from a BT node base class, with
per-project defaults on the class CDO — no Blueprint authoring, no event graph.
The BTForge node classes are `Blueprintable`, so they are natural parents:

```json
{"AssetPath": "/Game/AI/BTA_LogShot",
 "ParentClassPath": "/Script/BTForgeRuntime.BTForgeTask_LogMessage",
 "ParamsJson": "{\"Message\":\"shot fired\",\"Severity\":\"Warning\"}"}
```

The returned `classPath` works as a node `type` in `build_behavior_tree`, the
capability catalog lists the new class automatically, and PIE verification
proves the defaults drive runtime behavior. Engine `*BlueprintBase` classes are
also valid parents; engine-native BT classes are not `Blueprintable` and are
rejected with an explanation.

**Event-graph recipes** (`RecipeJson`) go one step further and synthesize a
working K2 graph. The recipe `"call_function"` generates, on the node's main
event (`ReceiveExecuteAI` for tasks, `ReceiveActivationAI` for services), a
call to a zero-parameter BlueprintCallable function on the AI controller or its
pawn — taken straight from the event's `OwnerController`/`ControlledPawn` pins
— and tasks finish with success:

```json
{"AssetPath": "/Game/AI/BTA_Reload",
 "ParentClassPath": "/Script/AIModule.BTTask_BlueprintBase",
 "RecipeJson": "{\"recipe\":\"call_function\",\"target\":\"controller\",\"function\":\"ForceNetUpdate\"}"}
```

The graph shape is fixed and everything is validated at creation (function
exists on `AAIController`/`APawn`, BlueprintCallable, non-pure, zero
parameters); a failed attempt deletes the asset. PIE verification shows the
synthesized graph executing end to end.

---

