# ST 资产与 spec 命名规范

来源：Lyra 的 `ShooterExplorer`（唯一用 StateTree 的官方示例）组织方式 + 本项目已验证的构建器约束。

## 目录

```
Content/<Feature>/AI/StateTrees/
    Trees/        L_STT_<Purpose>        e.g. L_STT_FollowPlayer
    Tasks/        STT_<Verb>             e.g. STT_GoTo, STT_PlayAnimMontage
    Evaluators/   EV_<Data>              e.g. EV_PlayerPosition
    Conditions/   STC_<Predicate>        e.g. STC_HasLineOfSight
Content/<Feature>/AI/BehaviorTrees/
    BT_<Agent>_<Role>                    e.g. BT_Lyra_Shooter_Bot
    BB_<Agent>                           e.g. BB_Main
```

## 前缀

| 前缀 | 含义 | 备注 |
|---|---|---|
| `L_STT_` | StateTree 树资产 | Lyra 用 `L_` 表示"logic"，与 BT 区分 |
| `STT_` | StateTree Task（结构体节点） | 必须是 `FStateTreeTaskCommonBase` 派生；Blueprint 节点类构建器无法实例化 |
| `STC_` | StateTree Condition | 同上，`FStateTreeConditionCommonBase` 派生 |
| `EV_` | StateTree Evaluator | 每帧求值、供任务读的数据源 |
| `BT_` / `BB_` | 行为树 / 黑板 | 沿用 BT Forge 既有约定 |

## spec 文件命名

```
Specs/ST_<Purpose>.json      与目标资产同名，放仓库而非 Content
Specs/BT_<Agent>_<Role>.json
```

好处：spec 是构建器的唯一输入，与产物同名便于 diff 与回滚；`replace:true` 重建时能直接对上。

## 构建顺序

1. `BT_*` + `BB_*`（`create_behavior_tree_asset` → `build_behavior_tree`）
2. `L_STT_*`（`build_state_tree`，任务参数里引用上一步的 BT 路径）
3. `start_verify`（kind=bt + stateTree + expectedStates）

## 资产命名与 spec 的一致性要求

- `assetPath` 必须与文件名一致（`/Game/AI/StateTrees/Trees/L_STT_FollowPlayer`）。
- ST 里引用的 `BehaviorTree` 参数必须写完整对象路径（`/Game/AI/BehaviorTrees/BT_Guard.BT_Guard`），软引用不做存在性校验，写错会在运行期才发现。
- 同一功能的状态名用 PascalCase 且全局唯一（构建器按名字解析转移目标，重名直接报错）。
