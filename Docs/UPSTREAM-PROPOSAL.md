# 上游提案：StateTree / BehaviorTree 的 GraphDsl 方言

> 目标：向 `EpicGames/UnrealEngine` 提交一套"模型可读写、且可逆"的文本形态，补上 StateTree / BehaviorTree 目前缺的表示层。
> 本文是**决策与执行方案**，不是 PR 本身。所有关于 Epic 内部约束的判断都标注了来源：`[原文]` = 仓库里的原话；`[推断]` = 从代码与取舍历史反推。

---

## 0. TL;DR

| 项 | 结论 |
|---|---|
| 先做哪个 | **StateTree**（寻址稳定），BehaviorTree 第二 |
| 首个 PR 范围 | 只读方言：`GetInfo` + `Raise` + `Docs` + `Schema`，**不含 `Lower`** |
| 首个 PR 规模 | 约 **1,200–1,800 行**（含测试与文档），预计 8–12 个文件 |
| 放哪 | 新插件 `Engine/Plugins/Experimental/StateTreeDsl`，依赖 `GraphDsl` + `StateTree` + `StateTreeEditorModule`，**不改** StateTree 自身 |
| 目标分支 | `ue6-main`（新特性）；回归修复走 `release` |
| 成功率判断 | 只读版 ~55%，带写入 ~30%（依据：UE PR 接受率 ~40%，且"新增方言"属于他们明确欢迎的扩张方向 `[原文]`） |
| 失败退路 | 第三方插件先行 + 公开 conformance 报告，6 个月后二次提案 |

---

## 1. 为什么这件事在 Epic 的语境里成立

**① 方言扩张是他们写明的路径，不是我们发明需求。** `GraphDsl/README.md` 开场就是"这份文档是教你**写一个方言**"，并给了完整的九步 authoring path、文件清单、测试套件 `[原文]`。

**② 已有先例：一个核心 + 两个方言。** 仓库里 `BlueprintToolsets` 有 71 个 `Dsl*` 文件，`AnimBlueprintToolset` 有 33 个——Animation Blueprint 是"派生方言"，README 明确说"变体继承基方言，不复制" `[原文]`。说明"再加一个方言"是被验证过的动作。

**③ 缺口是实的，不是我猜的。** `StateTreeToolset` 插件在 `ue6-main` 上只有 `StateTreeToolset.h`(346B) + `StateTreeToolset.cpp`(349B)，`Description` 写的是 "Toolset for StateTree Inspection" `[实测]`。BehaviorTree 有 25 个 JSON 工具，但**没有任何文本表示** `[实测]`。

**④ 但必须先回答"为什么 JSON/Python 不够"。** 他们删 GeometryToolset 的理由是 *"toolsets are unstable APIs, and Python gives agents a superset of this functionality"* `[原文]`。所以提案的第一段不能讲"我做了个方言"，必须讲**JSON 工具做不到什么**（见 §2）。

---

## 2. 立项论证：文本相对 JSON 工具的三个不可替代性

这是整个提案的生死线。写成一页，放在 PR 描述最前面。

| # | 能力 | JSON 工具（现状） | 文本方言 |
|---|---|---|---|
| 1 | **一次读完**整棵树 | 只能逐层 `GetChildGraphNodes`，N 次往返；或一次性返回嵌套 JSON，token 爆炸 | 一次 `Read` 拿到规范文本；`Scope` 可只取一个子树 |
| 2 | **局部手术** | 每次 `build_*` 是重建 → 节点位置、注释、手工调整全丢；`repair_graph` 就是为收拾这个而存在 `[实测]` | `Edit` 是"精确替换 + 全批预演"，失败不改资产；只触碰被改的行 |
| 3 | **可 diff、可评审** | JSON 参数调用在 git 里不可读 | 一节点一行的文本，PR 里能 review，能 blame |

补充三条工程性理由：

- **确定性**：JSON 工具没有"规范输出"，同一棵树两次 `inspect` 可能字段顺序不同 → 无法做基于哈希的陈旧检测。文本方言由 `revision = SHA1(文本)[0..10]` 提供这个能力 `[原文/代码]`。
- **失败语义**：文本方言有稳定的 model-facing 错误码词表 + "问题 + 命令式补救 + 合法替代" 的消息格式 `[原文]`；JSON 工具目前只有 `{"ok":false,"error":"..."}`。
- **可逆性**：`Write`/`Edit` 在事务里执行，"A failure leaves the asset unchanged" `[原文]`。这是"可逆"的工程含义，不是"我再解析一遍"。

---

## 3. 标的对比与选择

| 维度 | StateTree | BehaviorTree |
|---|---|---|
| 节点有无稳定名字 | **有**：状态有名，转换按名字/句柄指向目标 | **无**：`UBTCompositeNode` + `Children[]`，任务挂在 child 项上 |
| 寻址方案 | 状态名 + 数组索引 + 结构类型 | 必须由 `Raise` **生成**名字（等价于 Blueprint 的 `bind`） |
| 图形态 | 层级状态机 + 转换（有"边"，但语义是条件而非引脚） | 树（父子 + 装饰器/服务挂在节点上） |
| 现有 AI 面 | **空壳**（349B）——做出来就是净增能力 | 25 个 JSON 工具——容易被质疑"已有替代" |
| 布局 | 状态图有作者位置 → `bDomainOwnsLayout = true` | 编辑器自动排布 → `false`，交给核心的 `InjectAutoLayout` |
| 首战难度 | **中** | 高（造名 + 去重 + 稳定性） |

**结论：StateTree 先做。** 而且它的"空壳"状态让我们可以用同一份 PR 说明"这是从 0 到 1，不是替换现有实现"，绕开 Geometry 那类质疑。

> 待验证（动手前必须确认）：ST 的任务/evaluator 是否有可稳定引用的标识。若只能靠"索引 + 类型"，则 `Raise` 需要输出 `:!idx` 这类元数据并在 `Lower` 里校验——这会略微抬高复杂度，但仍在可控范围。

---

## 4. 语法草案（可直接放进 PR 描述给人看）

目标：**人能读、模型能写、diff 友好**。不用 S-表达式硬凑，沿用 GraphDsl 的形态：`(head arg...)`，名字用反引号。

### 4.1 StateTree

```
(stattree `/Game/AI/ST_Guard`
  (schema `StateTreeAIComponentSchema`)
  (context (`Actor` `AActor`))

  (parameters
    (param `AlertRadius` Float 1500.0)
    (param `TargetActor` Object))

  (state `Root`
    (type Group)                          ; Group / State / Linked
    (selection- Behavior)
    (task `FStateTreeDelayTask`
      (param `Duration` Float 1.0)
      (param `bRunOnce` Bool true))
    (evaluator `FStateTreeActorEvaluator`)

    (state `Combat`
      (type State)
      (selection- TrySelectChildren)
      (transition
        (target `../Recover`)              ; 相对引用，可读且稳定
        (trigger OnTick)
        (condition `FStateTreeCompareFloatCondition`
          (param `Left` (`Health`))
          (param `Comparison` Less)
          (param `Right` Float 0.3)))
      (task `FStateTreeRunBTTask`
        (param `BehaviorTree` SoftObject `/Game/AI/BT_Pressure`)))

    (state `Idle`
      (type State)
      (task `FStateTreeWaitTask` (param `Duration` Float 2.0))))
)
```

要点：

- **相对引用**（`../Recover`）代替内部 ID；`Raise` 负责把句柄翻译成路径，`Lower` 负责解析回句柄。
- **任务/求值器按结构类型名**（`FStateTreeDelayTask`）而不是类路径，天然可读；`Schema` 决定可用类型集合，`Docs` 工具里给出全集。
- **参数按反射写**：`(param `X` Float 1.0)`，嵌套 struct 展开成子 form。
- **metadata 用 `:!` 前缀**，例如 `:!pos [x y]`、`:!delete` 墓碑。

### 4.2 BehaviorTree（第二期）

```
(behaviortree `/Game/AI/BT_Pressure`
  (blackboard `/Game/AI/BB_Pressure`
    (key `TargetEnemy` Object)
    (key `LastSeenLocation` Vector))

  (root (selector `Root`
    (sequence `Engage`
      (task `BTTask_MoveTo` ((`BlackboardKey` `TargetEnemy`)) (param `AcceptableRadius` Float 150.0))
      (decorator `BTDecorator_Cooldown` (param `CoolDownTime` Float 1.0))
      (service `BTService_UpdateTarget` (param `Interval` Float 0.25)))
    (task `BTTask_RunEQSQuery` ((`QueryTemplate` `/Game/AI/EQS/EQS_FindCover`))))))
)
```

BT 的 `bind` 名（`Root`/`Engage`）就是"造出来的稳定名"，`Raise` 必须保证：同结构 → 同名字（按深度优先 + 兄弟序号，不按哈希表顺序）。

---

## 5. 与 GraphDsl 九步 authoring path 的映射

照着 README 的顺序做，每一步都给出"可验证"的判据（原文：*"the sequence is driven by what you can verify rather than by what is interesting"*）。

| 步 | 交付物 | 验收 |
|---|---|---|
| 1 `GetInfo` | `FStateTreeDslDomainInfo`：`StatementHeads`（用 `bExecStatementBodies=false`，因为 ST 是声明式）、`ValueFormHeads`、`DisplayBlockHeads`（`state`/`transition`/`task`）、`Vocabulary` 全集、`MetaKeywords`(`pos`,`id`,`delete`) | `ValidateDomainVocabulary(GetInfo(), Error)` 在真实 `GetInfo()` 上通过（这是**唯一**能自动发现词表不一致的地方） |
| 2 `Raise` | 状态树 → forms；给每个可被整体寻址的 form 打 `InternalNodeId`；无条件发 `:!pos`；名字读 **source string** 而非显示名 | 同一资产两次 `Raise` → **字节一致**；golden 文本通过 |
| 3 `Lower` | forms → 状态树；两遍（先建名字表）；先烘焙字面值再接生产者再类型检查 | `TDialectConformance::RoundTripCases` 全绿 |
| 4 `bDomainOwnsLayout` | `true`（改用 `RunLayeredLayout`，尊重作者 `:!pos`） | 布局测试：positioned 节点不动 |
| 5 mutation bracket | `OnBeginMutation`/`OnEndMutation`；`VerifyAfterMutation` 编译并只报**新增**错误 | "写坏 → 失败且资产不变"用例 |
| 6 `DeleteEntry` | 墓碑处理（`(state `X` :!delete)`） | 删除成功 / 重复删除警告成功 / 定义与删除冲突 |
| 7 `GetNodeSchema` | 任务/求值器/条件的参数 schema（`DeterminingKeys` 先留空） | Schema 用例：写前查询能拿到 pin/参数形状 |
| 8 `GetChangeCounter` | **先 return 0**（raise-and-hash 陈旧检测），证明稳定后再上真实计数器 | `bExpectChangeCounter` 通过 |
| 9 granular tier | `SetValue`/`ClearValue` → `Connect`/`Disconnect`（转换）→ `CreateNode`/`DeleteNode` | 每个 delta 一条 `bExpectFastPath=true` 用例；另需一条 `bExpectFastPath=false` 证明升级仍正确 |

**文件布局**（照 README 那张表，一个不多一个不少）：

```
StateTreeDsl/
├── Source/StateTreeDsl/
│   ├── Private/
│   │   ├── StateTreeDslDomain.cpp        # IGraphDslDomain 实现 + Info + bracket + verify + counter
│   │   ├── StateTreeDslRaise.cpp         # 树 → forms
│   │   ├── StateTreeDslLower.cpp         # forms → 树
│   │   ├── StateTreeDslDocs.cpp          # 方言手册（目标 10–12KB，参考 Blueprint）
│   │   ├── StateTreeDslGraphOps.cpp      # 所有变更只走这一层（含 Lower 与 granular 共用）
│   │   ├── StateTreeDslDomainOps.cpp     # granular tier（第二期）
│   │   ├── StateTreeDslSchema.cpp        # GetNodeSchema
│   │   ├── StateTreeDslErrorCodes.h      # 方言私有错误码
│   │   └── StateTreeDslModule.cpp        # 校验词表 + 注册 + 反注册
│   ├── Public/StateTreeDslToolset.h      # 五个入口：Read/Write/Edit/Docs/Schema
│   └── Tests/StateTreeDslConformance.cpp # TDialectConformance 用例
└── StateTreeDsl.uplugin
```

---

## 6. 提交规范：怎么让这个 PR 像"他们自己写的"

### 6.1 硬规范（不遵守必被拒）

| 项 | 要求 |
|---|---|
| 目标分支 | `ue6-main`（新特性） |
| PR 模板 | 必填 `## Description`；勾选"符合 Epic 代码规范" `[实测：模板只有这两项]` |
| 版权头 | 每个新文件 `// Copyright Epic Games, Inc. All Rights Reserved.` |
| 导出宏 | `STATETREEDSL_API`，头文件里 `#define UE_API …` 再 `#undef UE_API` |
| 依赖方向 | **StateTree 不能依赖我们**；我们单向依赖 `GraphDsl` + `StateTree` + `StateTreeEditorModule` |
| 第三方代码 | 一个字节都不要带（含你现有 BTForge 的代码）——那是另一套许可证与归属 |
| 一个 PR 一个逻辑变更 | 见 6.2 |
| 不要动 `.uproject`/Build.cs 之外的既有文件 | 首版零侵入 |

### 6.2 PR 序列（每个都能独立通过，避免"一次性 5000 行"）

| PR | 内容 | 规模 | 通过后的信号 |
|---|---|---|---|
| **#1** | `GetInfo` + `Raise` + `Docs` + `Schema`（只读）+ conformance 的 round-trip 用例 | ~1.5k 行 | "这个方言能读" |
| **#2** | `Lower`（整篇重建路径，允许每步 `NotImplemented` 升级）+ 失败不改资产用例 | ~1.2k 行 | "能写，慢但正确" |
| **#3** | granular tier：`SetValue` → `CreateNode/DeleteNode` → 转换的 `Connect/Disconnect` | ~1.5k 行 | "能局部手术" |
| **#4** | `GetChangeCounter` 真实实现 + profile/性能用例 | ~300 行 | "能撑交互式会话" |

**PR #1 的 DoD**：`Read` 一个真实 ST 资产 → 得到规范文本 → 再 `Raise` 一次**字节一致**；`Docs` 能让一个没看过代码的人写出合法文本；`Schema` 能查到每种任务的参数形状。

### 6.3 commit message 形态（照他们仓库的样本）

```
[StateTreeDsl] Add a read-only StateTree dialect for GraphDsl

GraphDsl has Blueprint and Animation Blueprint dialects; StateTree has no textual
form, so an agent can only rebuild it from JSON tool calls and cannot diff or edit it.

- GetInfo: declarative heads (state/transition/task/parameter), vocabulary validated
  in StartupModule; a malformed declaration refuses registration.
- Raise: deterministic, byte-identical across runs; emits :!pos unconditionally;
  names come from source strings, never display text.
- Docs: 11 KB dialect reference, worked example every few lines.
- Conformance: round-trip and idempotency cases; refused cases for unknown heads.

#rb <reviewer>
#jira <id if assigned>
```

> `[原文]` 依据：他们自己的提交就是"`[Tag] 一句话` + 空行 + 为什么 + 做了什么 + `#rb` / `#jira`" 的形状（例：ConsoleToolset 折叠那条列了 12 条 bullet）。

---

## 7. 预演评审：他们会问的 12 个问题

| # | 问题 | 我们的答复（要点） |
|---|---|---|
| 1 | 为什么不直接用现有 JSON toolset？ | 见 §2：整树读取、局部手术、可 diff——三条都做不到。JSON 工具每次 build 是重建，位置/注释会丢，`repair_graph` 就是证据 |
| 2 | 为什么不用 Python？ | Python 在 cooked 不可用；ST 编辑需要事务、撤销、编译校验；而且 Python 没有"规范文本"可 diff |
| 3 | 为什么放 Experimental？ | 依赖 `GraphDsl`（experimental）+ editor-only；API 不稳定，与现有两个方言同档 |
| 4 | 为什么不塞进 `StateTreeEditorModule`？ | 依赖方向反了：StateTree 不应依赖 GraphDsl/Toolset。插件隔离让不装的人零成本 |
| 5 | 性能？Raise 一次多大开销？ | 只读路径纯内存遍历；首次 Read 后按 `revision` 缓存；`Scope` 允许只取子树。基线数据会附在 PR 里（1k 状态规模） |
| 6 | 双向可逆的边界在哪？ | 明确列出**不可表达**的结构（如运行时生成的临时节点、编辑器图里的注释框若无法承载则明确拒绝并给 code），绝不做"静默丢弃" |
| 7 | 和现有 BT toolset 冲突吗？ | 不冲突：共存，DSL 是第二条通路；BT 侧等 ST 落地后再议 |
| 8 | UEFN / 受限宿主？ | 遵循现有权限接口：`IsToolsetHidden` + `GetToolsToHide`；`NoRedist` 标记照抄 |
| 9 | 本地化？ | 名字一律读 source string；附带 locale 测试（Blueprint 已有先例 `[原文]`） |
| 10 | 测试覆盖？ | conformance 七类用例全给：每个 container head 一条 round-trip、每个 delta 一条 fast-path、一条升级、每类拒绝、一条"失败不改资产"、墓碑三态、词表校验 |
| 11 | 维护成本？ | 首版只读（~1.5k 行），写入分三个 PR 增量；每步都可停在"能用"的状态 |
| 12 | 会不会变成第二套真相？ | 不会：文本是**交换格式**，不落盘，资产仍是唯一真相 `[原文]` |

---

## 8. 风险与退路

| 风险 | 概率 | 应对 |
|---|---|---|
| 被判定"JSON 工具已够" | 中 | 首版只读 + §2 三条硬指标 + 一段真实对比（同一棵树的 JSON 往返 vs 文本 diff） |
| 只接受 Read，拒绝 Write | 中 | 正好是我们的 PR #1；Write 留待下一轮 |
| "实验态 API 不稳定"被驳回 | 低 | 与他们自己的 `GraphDsl` 同档；提案里明确"跟随 GraphDsl 的 breaking 策略" |
| 评审周期长（中位 ~372 天 `[实测]`） | 高 | 第三方插件先行发布，把 conformance 报告作为后续 PR 的弹药 |
| ST 内部结构变动（experimental） | 中 | 依赖面收敛到 `StateTreeEditorModule` 的公开 API；不吃私有头 |

**退路**：若被拒，先以独立插件（`GIthub` 发布 + 公开 conformance 输出）存在，6 个月后带"已有人用/已发现问题"的证据二次提案。历史上他们对外部 PR 的处理是"接受并合入，bot 留言 accepted and committed" `[实测]`，说明门是开的。

---

## 9. 时间表（周级）

| 周 | 目标 | 验收 |
|---|---|---|
| W1 | 读透 `BlueprintDsl*`（71 文件）+ `GraphDsl` 核心；跑通一个只读实验（直接改本地引擎源码，不提交） | 能 `Raise` 出一段稳定文本 |
| W2 | `GetInfo` + `ValidateDomainVocabulary`；`Docs` 初稿（6KB） | 词表校验通过；文档能让第三方写出合法片段 |
| W3 | `Raise` 完整 + golden 用例 | 两次读取字节一致；round-trip 通过 |
| W4 | `Schema` + 拒绝用例 + 打包 PR #1 描述 | PR #1 可提 |
| W5–6 | `Lower`（整篇重建）+ 失败不改资产用例 → PR #2 | `Edit == Write` 通过 |
| W7–9 | granular tier → PR #3 | fast-path 用例通过 |
| W10 | `GetChangeCounter` + profile → PR #4 | 交互式会话不陈旧 |

---

## 10. 附录：英文 PR 描述模板（可直接粘贴）

```markdown
## Description

Adds a read-only **StateTree** dialect to GraphDsl. Blueprint and Animation Blueprint
already have one; StateTree has no textual form at all, so the only way an agent can
author it today is a sequence of JSON tool calls that rebuilds the asset and cannot be
diffed or reviewed.

This PR adds `GetInfo`, `Raise`, `Schema` and `Docs`. It does **not** add `Lower`:
nothing writes yet.

### Why text, when JSON tools already exist
- **Whole-tree read in one call.** The JSON toolset needs N round trips to walk a tree,
  or one giant nested payload.
- **Local surgery.** `build_*` rebuilds; node positions and comments are lost, which is
  why `repair_graph` exists.
- **Reviewable diffs.** One node per line in git, not a tool-call transcript.

### Design
- Declarative heads (`state` / `transition` / `task` / `parameter`); no statement
  bodies, so `bExecStatementBodies` is false.
- `Raise` is deterministic and emits `:!pos` unconditionally; names are read from
  source strings, never display text.
- Targets of transitions are printed as relative paths (`../Recover`), never as internal
  handles.
- New plugin, one-way dependency on `GraphDsl` + `StateTree` + `StateTreeEditorModule`;
  nothing in StateTree depends on this.

### Testing
- `TDialectConformance` round-trip and idempotency cases for every container head.
- Refused cases for unknown heads and unresolvable state paths.
- `ValidateDomainVocabulary` asserted on the real `GetInfo()`.

### Not in this PR
- `Lower`, granular ops, change counter (follow-ups).

#rb <reviewer>
```

---

## 附：本文中标注为 `[推断]` 的清单

- "PR 接受率 ~40%"、"中位 372 天"来自 30 个已关 PR 的抽样，样本小，只作量级参考。
- "只读版 55% / 带写入 30%"是我的估计，不是 Epic 的数据。
- §2 的"三条不可替代性"是从他们删除 GeometryToolset 的理由反推的，不是他们写下的判据。
- ST 的任务/evaluator 是否可稳定引用（§3 末）**未验证**，是实现前第一件要确认的事。
