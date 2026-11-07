# 自然语言 → 状态机 + 行为树：生成契约

面向 agent 的唯一契约：**agent 只产出 JSON spec，构建器是唯一写入者**。本文件定义输入、输出、顺序、纠错与验收。

---

## 1. 流水线

```
自然语言需求
   │
   ▼ ① 侦察（只读）
get_capability_catalog        → 已有 BT 节点类、EQS、黑板类型
get_state_tree_catalog        → 可用 ST struct 任务/条件（含每个节点的可写 params）、选择模式、已有 BT 资产
   │
   ▼ ② 规划（agent 内部，不落盘）
{ modes[], goals[], conditions[], actions[] } → 决定要几个状态、每个状态跑哪棵 BT
   │
   ▼ ③ 产出 spec（固定顺序）
1) BT specs   → create_behavior_tree_asset → build_behavior_tree（每个状态一棵）
2) ST spec    → build_state_tree（引用上一步真实存在的 BT 路径）
   │
   ▼ ④ 运行验证
start_verify（kind=bt + stateTree + expectedStates）→ get_verify_result
   │
   ▼ ⑤ 纠错
把 {"ok":false,"error":"<json path>: msg"} 原样回喂，回到 ③，最多 3 轮
```

**硬顺序**：BT 先于 ST。ST 里的 `BehaviorTree` 参数是软引用，构建期不校验存在性，但运行期必须存在——先建 BT 才能让 verify 通过。

---

## 2. Agent 输出格式

```jsonc
{
  "plan": "一句话说明状态机划分理由",
  "behaviorTrees": [
    { "assetPath": "/Game/AI/BT_Pressure", "spec": { /* TreeJson */ } },
    { "assetPath": "/Game/AI/BT_Recovery", "spec": { /* TreeJson */ } }
  ],
  "stateTree": {
    "assetPath": "/Game/AI/ST_Guard",
    "spec": { /* STSpec */ }
  },
  "verify": {
    "assetPath": "/Game/AI/BT_Pressure",
    "stateTree": "/Game/AI/ST_Guard",
    "expectedStates": ["Combat", "Pressure"],
    "durationSec": 8
  }
}
```

调用映射：

| 字段 | 工具 | 参数 |
|---|---|---|
| `behaviorTrees[].assetPath/spec` | `create_behavior_tree_asset` → `build_behavior_tree` | `AssetPath`, `BlackboardJson` / `TreeJson` |
| `stateTree.assetPath/spec` | `build_state_tree` | `SpecJson` |
| `verify` | `start_verify` | `OptionsJson` |

---

## 3. 规则（违反即被构建器拒绝）

**ST spec**

1. 状态名全树唯一；`transitions[].target` 必须是已声明状态名或 `Succeeded` / `Failed` / `Next`。
2. 每个 `State` 至少要有一条 transition，或以 `Succeeded` 终止。
3. `type` 只能是 `State` / `Group` / `Subtree`；`Group` 没有 tasks，只选子。
4. `selection` 只能是 `Order` / `Utility` / `HighestUtility` / `Random` / `RandomWeighted`；`Utility` 需要每子状态给 `weight`。
5. `tasks[].class` / `enterConditions[].class` 必须是 `get_state_tree_catalog` 返回过的 **struct** 路径（Blueprint 节点类不支持）。
6. `tasks[].params` / `enterConditions[].params` 的键名必须来自 catalog 里该节点的 `params[].name`。写错的键不会报错，会被反射写入器静默忽略——这是最容易产生"看起来建成了但参数没生效"的坑。
7. `assetPath` 必须 `/Game/` 开头且不存在（构建器不覆盖）。
8. **条件里的"输入属性"必须绑定**，不能当常量写。例如 `StateTreeCompareBoolCondition.bLeft`、`StateTreeCompareDistanceCondition.Source` 被编译器判定为需要 binding，直接给字面量会得到：
   `Input property 'bLeft' ... is expected to have a binding`。这类条件目前在 spec 里只能留空（走上下文绑定）或改用纯参数型条件。
9. `FGameplayTag` / `FGameplayTagContainer` 可直接写字符串（构建器会翻译，不必写导出格式 `(TagName="A.B")`），但标签必须已在项目里注册，否则报 `unknown gameplay tag 'A.B'`。
7. `OnEvent` 转移的 `event` 用合法 GameplayTag；拿不准就不要写事件转移，先用 `OnStateCompleted`。

**BT spec**：沿用既有契约（Root 必须 Sequence/Selector，composites 非空，未知类型带 JSON 路径报错）。

---

## 4. 错误回喂格式

构建器返回：

```json
{ "ok": false, "error": "$.root.children[1].tasks[0].class: node struct not found (class nodes are unsupported by the builder): /Script/Foo.Bar" }
```

ST 编译失败会带编译器原文：

```json
{ "ok": false, "error": "$.root: StateTree compilation failed: Idle  Task 'BT Forge: Run Behavior Tree'：  Malformed task, missing instance value." }
```

Agent 处理规则：

- 只改 `error` 指向的 JSON 路径，不要重写整份 spec；
- 同类错误连续两次不改路径 → 换方案（例如把 Blueprint 任务换成 struct 任务）；
- 3 轮仍失败 → 停止，输出失败 spec + 错误链，要求人工介入。

---

## 5. 验收契约

`get_verify_result` 返回里与本架构相关的检查：

| check | 含义 |
|---|---|
| `pie_started` | PIE 起来了 |
| `st_started` | StateTreeComponent 真启动 |
| `st_expected_states_seen` | `expectedStates` 按序出现在状态时间线里（detail 给完整时间线） |
| `st_bt_ran_while_active` | ST 状态活跃期间 BT 真的在跑（证明"ST 决策 / BT 执行"不是空话） |
| `finished_gracefully` | BT 正常结束 |
| `no_log_errors` | 无错误日志 |

附加字段 `stateTree: {asset, started, expected[], timeline[], btRunningWhileActive}`。

**必须全绿才算交付**；`pass` 是全部 check 的 AND。

---

## 6. 示例：一句话需求 → 完整产物

需求：*"守卫在近距离时压制玩家，玩家空挥后立刻反打，缺血时回到防御姿态。"*

agent 规划：

| 状态 | 类型 | selection | 任务 | 转移 |
|---|---|---|---|---|
| Combat | Group | Utility | — | — |
| Pressure | State | weight 2.0 | BT_Pressure | OnStateCompleted → Recovery |
| Punish | State | weight 1.5 | BT_Punish | OnStateCompleted → Combat |
| Guard | State | weight 1.0 | BT_Guard | OnEvent(AI.Event.Healed) → Combat |

产出 4 棵 BT + 1 棵 ST，`expectedStates` 取 `["Combat","Pressure"]` 或按实际运行序列填写。

---

## 7. 与"学习型 AI"的关系

本架构只提供**机制**，不提供学习：状态权重与条件由 spec 静态给出。若要做影之刃零式的"自适应"，在 ST 之上再加一层遥测→张力评分，把 `weight` 改成运行时写入（`UStateTreeState::Weight` 可通过绑定/参数更新），生成阶段保持不变。
