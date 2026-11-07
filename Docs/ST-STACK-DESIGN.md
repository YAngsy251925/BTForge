# BT Forge：ST 式状态机层（5.8 基线）

目标：在现有 BT Forge 之上加一层 StateTree 语义的决策层，形成

```
GameplayAbility / 组件 Tick
        │
        ▼
ST 决策层（状态机：State / Group / Subtree + Task + Transition + Utility 选择）
        │  Task: BTForgeSTTask_RunBehaviorTree
        ▼
BT 执行层（BT Forge 现有能力：BT + Blackboard + EQS，确定性 JSON 构建）
```

Agent 侧契约不变：**只产出 JSON spec，构建器是唯一写入者**，失败返回带 JSON 路径的错误供自纠。

---

## 1. 模块划分

| 模块 | 类型 | 职责 |
|---|---|---|
| `BTForgeRuntime` | Runtime | 增加 `UBTForgeSTTask_RunBehaviorTree`（ST → BT 的桥） |
| `BTForgeCore` | Editor | 现有 BT/BB/EQS 构建器（不动） |
| `BTForgeStateTree` | Editor（新增） | ST spec 校验 + `UStateTree` 资产构建 + ST 目录 |
| `BTForgeMCP` | Editor | 增加 3 个工具：`build_state_tree` / `validate_state_tree` / `get_state_tree_catalog` |

依赖：`BTForgeStateTree` 需要 `StateTreeModule`、`StateTreeEditorModule`、`UnrealEd`、`Json`、`AssetRegistry`、`BTForgeRuntime`。

---

## 2. STSpec 结构

```jsonc
{
  "assetPath": "/Game/AI/ST_Guard",          // 目标资产
  "schema": "ai",                             // "ai" | "component"
  "contextActorClass": "/Script/AIModule.AIController",
  "root": {
    "name": "Root",
    "type": "State",                          // State | Group | Subtree
    "selection": "Utility",                   // Order | Utility | Random | RandomWeighted
    "tasksCompletion": "Any",                 // Any | All
    "children": [
      {
        "name": "Combat",
        "type": "Group",
        "selection": "Utility",
        "children": [
          {
            "name": "Pressure",
            "weight": 2.0,                    // Utility 权重
            "enterConditions": [
              { "class": "/Script/BTForgeRuntime.BTForgeSTCondition_Distance",
                "params": { "MaxDistance": 600.0 } }
            ],
            "tasks": [
              { "class": "/Script/BTForgeRuntime.BTForgeSTTask_RunBehaviorTree",
                "params": { "BehaviorTree": "/Game/AI/BT_Pressure" } }
            ],
            "transitions": [
              { "trigger": "OnStateCompleted", "target": "Recovery" },
              { "trigger": "OnEvent", "event": "AI.Event.PlayerWhiff",
                "target": "Punish", "priority": "High", "delay": 0.15 }
            ]
          }
        ]
      }
    ]
  }
}
```

字段语义：

- `type`：`State`（叶子，跑 Task）、`Group`（只选子）、`Subtree`（引用其它 ST 资产）。
- `selection`：映射到 `EStateTreeStateSelectionBehavior`；`Utility` 用 `TrySelectChildrenBasedOnRelativeUtility`，`RandomWeighted` 用 `TrySelectChildrenAtRandomWeightedByUtility`。
- `weight`：Utility 模式下的相对权重。
- `transitions[].trigger`：`OnStateCompleted | OnTick | OnEvent`。
- `transitions[].target`：状态名，或保留字 `Succeeded / Failed / Next`。
- `delay`：映射 `bDelayTransition` + `DelayDuration`。

---

## 3. 自然语言 → ST + BT 的生成流水线

```
用户需求（自然语言）
   │
   ▼ ① 规划：agent 读 get_capability_catalog + get_state_tree_catalog
结构化意图 { modes[], goals[], conditions[], actions[] }
   │
   ▼ ② 拆分
   ├─ ST spec：模式/状态/转移/效用权重        → build_state_tree
   └─ BT spec × N：每个状态的可执行行为序列    → build_behavior_tree（现有）
   │
   ▼ ③ 校验（构建前）
validate_state_tree → 状态名唯一、target 存在、类路径可达、BT 资产存在
   │
   ▼ ④ 构建
build_state_tree（失败返回 {"ok":false,"error":"$.root.children[1].tasks[0].class: ..."}）
   │
   ▼ ⑤ 运行验证
PIE 里跑 verify 会话：断言状态进入序列、BT 运行、黑板值
   │
   ▼ ⑥ 自纠：把错误 JSON 路径回喂 agent，回到 ②
```

关键约束（沿用 BT Forge 现有契约）：

1. 构建器只做加法、不覆盖已存在资产；
2. 所有校验在创建任何 UObject 之前完成；
3. 错误信息带 JSON 路径，agent 可直接定位修复；
4. 每个状态必须至少有一条 transition 或以 `Succeeded` 终止，否则拒绝构建（避免死态）。

---

## 4. 5.8 实现要点（已按引擎头核对）

- `UStateTree::EditorData` 为 `TObjectPtr<UObject>`（`WITH_EDITORONLY_DATA`），实际类型 `UStateTreeEditorData`。
- `UStateTreeEditorData::AddRootState()` / `AddSubTree(FName, EStateTreeStateType)` 是官方入口。
- `UStateTreeState` 字段：`Name`、`Type`、`SelectionBehavior`、`TasksCompletion`、`Weight`、`EnterConditions`、`Tasks`、`SingleTask`、`Transitions`、`Children`、`LinkedAsset`、`Parameters`。
- `FStateTreeTransition`：`Trigger`、`RequiredEvent`、`State`（`FStateTreeStateLink`）、`Priority`、`bDelayTransition`、`DelayDuration`、`Conditions`。
- `FStateTreeStateLink`：`Name`、`ID`、`LinkType`；目标状态在编译期按名字/ID 解析。
- 运行时 task 基类：`UStateTreeTaskBlueprintBase`，覆写 `EnterState/ExitState/Tick`。

**唯一待首次编译确认的点**：`FStateTreeEditorNode` 的实例化重载（类节点 vs 结构体节点）。代码里集中在 `CreateEditorNode()` 一个函数，含两条候选实现，编译报错时只改这一处。

---

## 5. 5.4–5.7 的差异（等 5.8 定稿后再评估）

| 版本 | 差异 | 处理 |
|---|---|---|
| 5.4 | StateTree 为实验性插件，`UStateTreeEditorData` 类名/字段与 5.8 有出入；无 `ExecutionRuntimeData` | 关闭 `BTForgeStateTree` 模块，或提供 5.4 分支的属性名映射表 |
| 5.5 | 引入 `LinkedAsset`/Subtree 语义调整 | 校验 `UStateTreeState::LinkedAsset` 是否存在 |
| 5.6/5.7 | `EStateTreeStateSelectionBehavior` 枚举扩充（utility 相关） | 用 `#if` 或运行时枚举查名降级 |
| 5.8 | 基线 | — |

策略：新模块在 `.uplugin` 里用 `"TargetAllowList": ["Editor"]`，并在 Build.cs 里按 `Target.Version.MinorVersion` 决定是否编译 ST 支持；5.4–5.7 先不启用该模块，等 5.8 稳定后回到版本矩阵。

---

## 6. 构建与验证命令

```powershell
# 生成工程文件
& "D:\Epic\Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" EXEditor Win64 Development `
  -Project="D:\ZcodeUEProject\EX\EX.uproject" -WaitMutex

# 启动编辑器验证资产
& "D:\Epic\Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "D:\ZcodeUEProject\EX\EX.uproject"
```

---

## 7. 实现状态（2026-11-07）

已在 UE 5.8.2 上编译通过：`Result: Succeeded`。

新增/修改文件：

| 文件 | 作用 |
|---|---|
| `Source/BTForgeStateTree/BTForgeStateTree.Build.cs` | 新模块依赖：StateTreeModule / StateTreeEditorModule / GameplayTags / UnrealEd / Json |
| `Source/BTForgeStateTree/Public/BTForgeStateTreeLibrary.h` | `BuildStateTree` / `ValidateStateTree` / `GetStateTreeCatalog` |
| `Source/BTForgeStateTree/Private/BTForgeStateTreeLibrary.cpp` | spec 解析、校验、递归建态、转移解析、保存 |
| `Source/BTForgeStateTree/Private/BTForgeStateTreeModule.cpp` | 模块入口 |
| `Source/BTForgeRuntime/Public/BTForgeTask_RunBehaviorTree.h` | **结构体** ST 任务：ST → BT 的桥 |
| `Source/BTForgeRuntime/Private/BTForgeTask_RunBehaviorTree.cpp` | RunBehaviorTree / Tick 轮询 / Exit 停止 |
| `Source/BTForgeRuntime/Public/BTForgeSTTask_RunBehaviorTree.h(.cpp)` | UObject 版同类任务（手摆资产时可用） |
| `BTForge.uplugin` | 注册 `BTForgeStateTree` 模块 |
| `EX.uproject` | 启用 `BTForge` 插件 + 追加插件搜索路径 `D:/ZcodeUEProject/BTForge` |

编译期确认的三件事：

1. 模块 API 宏是 `BTFORGESTATETREE_API`（全大写拼接），不是驼峰。
2. `FInstancedStruct` 只有 `InitializeAs(const UScriptStruct*, const uint8*)`；`InitializeAsScriptStruct` 不存在。
3. **Blueprint 节点类（UStateTreeTaskBlueprintBase、UStateTreeConditionBlueprintBase）无法从运行期 UClass 构造**——它们在 StateTree 内部被 `FStateTreeBlueprintTaskWrapper<T>` 这类"每类生成一个"的结构体包着，模板参数在编译期绑定。因此构建器只接受**结构体节点**（`FStateTreeTaskCommonBase` 派生），桥接任务因此实现为 `FBTForgeTask_RunBehaviorTree`。

5.8 另有一处弃用：`EStateTreeStateSelectionBehavior::TrySelectChildrenBasedOnRelativeUtility` 已废弃，`selection: "Utility"` 映射到 `TrySelectChildrenAtRandomWeightedByUtility`。

尚未验证：`BuildStateTree` 的运行时行为（需要打开编辑器会话实际调用一次），以及生成资产在 ST 编辑器里的可读性。
