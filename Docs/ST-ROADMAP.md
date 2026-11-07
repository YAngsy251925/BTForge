# BT Forge ST 层：完善计划（含风险与副作用）

> 工作方式约定：本文件是待办清单的唯一来源。后续按优先级自行推进，**不再就单项反复征询**；
> 只有在出现"需要用户决策的取舍"（例如改动会破坏既有资产兼容性）时才提出，并同时给出默认方案。

优先级：P0 = 不修会误导 agent 或产生静默错误；P1 = 明显缺失的功能；P2 = 工程化/可维护性。

## 执行状态

- ✅ **批次 A（#1 #2 #3 #6）** 已完成并实测：`bindable` 标记（bLeft=true / bRight=false）、未知参数报错并列出合法键、转移条件可建可编译、运行期字段标 Transient。
- ✅ **批次 B（#7 #10 #13）** 已完成并实测：`inspect_state_tree` 回读结构（含 schema、params、转移条件）、`warnings[]` 返回、`singleTask` 简写；回归 verify 仍 7/7。
- 🟡 **批次 C 部分完成**：
  - ✅ **#8 `replace:true`**：无 replace 时报 `asset already exists; set "replace":true ...`；带 replace 时先备份到 `Saved/BTForgeBackup/<时间戳>/`（实测备份出 20187 字节的旧资产），复用同一 UStateTree 对象清空重建，避免同名对象冲突；资产若在编辑器里打开则拒绝。
  - ⛔ **#9 绑定写入**：需先做一次 spike。`UStateTreeEditorData::AddPropertyBinding` 收的是 `FPropertyBindingPath`（含 StructID 段），虽然有 `FromString`，但字符串格式未文档化。做法：在编辑器里手工建一条绑定，用 `inspect_state_tree` 读出 `ToString()` 形式，再据此生成。**spike 工具已就绪**：`inspect_state_tree` 现在输出 `bindings[{source,target}]`、`evaluators`、`globalTasks`（实测为 `bindings=0 evaluators=0 globalTasks=0`）。
- ✅ **批次 D（#11 全部、#12 部分）**：
  - `forbiddenStates` / `minStateDwellSec` / `expectedTransitions` 三项断言已上线，实测 **10/10 通过**，`dwellSec={"Root":0.00,"Idle":5.46}`（BT Wait 5s，符合预期）。
  - dwell 的两次返工值得记录：先用"采样增量累加"永远得 0（采样稀疏），改为"首末观测窗口"仍得 0（后续采样时活动态为空），最终改为**进入时间戳序列**，用相邻进入时刻之差推导，对采样频率不敏感。
  - `#12` 部分完成：BT 结束时置 `bTreeCompletedNaturally` 并打日志；但"成功/失败"要暴露给 ST 需要 output binding，**依赖 #9**。
- ✅ **#17 清理**：删除 `ST_Smoke` / `ST_Smoke2` / `ST_TrCond` / `ST_Single` 等早期与临时资产，`Content/AI` 只留 `BT_Smoke(+BB)` 与 `ST_Verify`。
- ⏳ 批次 E 其余（#16 自动化测试、#18 JSON Schema、#19 dryRun、#20 命名规范）与批次 F 待做。

### 批次 E / F 执行结果（本轮）

- ✅ **#16 自动化测试**：新增控制台命令 `BTForge.ST.SelfTest`，headless 跑四步（build → inspect → dryRun → strict 参数报错），日志输出 `BTFORGE_ST_SELFTEST PASS (4 steps)`。实测通过。
- ✅ **#18 正式 schema**：`get_state_tree_catalog` 返回 `specSchema{topLevel, state, transition}`，调用方不必再从描述文字里猜键名。
- ✅ **#19 dryRun**：spec 带 `"dryRun":true` 时只校验并返回计划 `{states,tasks,transitions,wouldReplace}`，不创建任何对象、不碰资产。
- ✅ **#15 模块开关**：`Target.Version.MinorVersion < 5` 时定义 `BTFORGE_WITHOUT_STATETREE=1`，ST 模块编译为空壳，BT Forge 其余部分照常构建。5.8 上实测仍通过。
- ⛔ **#13 `singleTask`：已回退**。实测 `State->SingleTask = node` 能编译、构建报告 `tasks:1`，但保存后重新加载该状态的 tasks 为空（`counts:{"tasks":0}`）——引擎的单任务槽没有按我们写入的形态往返。`tasks:[{...}]` 单元素等价且能正确往返，因此移除该简写并在代码里注明原因。宁可少一个便利特性，也不要一个"建成了但内容丢失"的假成功。
- ⛔ **#14 5.4–5.7 适配**：按计划延后。当前只有 5.8 可验证，硬写版本分支无法验收；#15 的开关保证旧引擎不会因此编不过。
- ⛔ **#9 绑定**：仍等一条手工绑定样本。

---

## P0 — 静默错误与正确性

| # | 改动 | 新增能力 | 为什么要改 | 风险 / 副作用 |
|---|---|---|---|---|
| 1 | `params[]` 增加 `bindable: true` 标记 | agent 能区分"可填字面量"与"必须绑定"的参数 | 实测 `StateTreeCompareBoolCondition.bLeft` 直接写 `true` 会被编译器拒绝（`expected to have a binding`），但 catalog 现在看不出来，agent 必然踩坑 | 无破坏性；旧消费方忽略多余字段即可。判定依据是属性上的 `CPF_EditConst`/`EditCondition` 元数据，可能对个别节点误判，需以编译结果为准 |
| 2 | 未知参数键改为**默认报错**（`strictParams` 默认 true） | 拼错参数名立刻失败 | 现在 `ApplyJsonToStruct` 对不存在的键静默跳过 → "建成了但参数没生效"，最难排查的一类 bug | 会让现有宽松 spec 失败；已有 spec 需按 catalog 修正。提供 `"strictParams": false` 回落 |
| 3 | 实现 `transitions[].conditions` | 转移条件（带条件的状态切换） | spec 文档写了但 `ResolveTransitions` 完全忽略该字段 → agent 写的条件被静默丢弃，行为与预期不符 | 需要额外校验（条件类必须是 struct 条件）；错误路径变多，需补 JSON 路径报错 |
| 4 | 实现 `evaluators` / `globalTasks` | 顶层 Evaluator（如 `EV_PlayerPosition`）与全局任务 | 没有 Evaluator 的 ST 基本无法做真实决策；Lyra 的 explorer 示例第一个就是 `EV_PlayerPosition` | 需要 `UStateTreeEditorData::AddEvaluator/AddGlobalTask` 路径，5.4–5.7 签名可能不同（见 #16） |
| 5 | `schemaClass` / `contextActorClass` 要么实现、要么从文档删除 | 消除文档与实现不一致 | 文档里写了 `contextActorClass`，代码从未读取；AI schema（`UStateTreeAIComponentSchema`）确实需要 context actor class | 实现需要反射设置 schema 的 class 属性，字段名随版本变动；若删除则少一个能力 |
| 6 | 运行期字段标 `Transient` | 防止 `Controller/TreeComponent` 被序列化进资产 | `FBTForgeRunBehaviorTreeInstanceData` 里的 `TObjectPtr<AAIController>` 现在是普通 UPROPERTY，可能写入资产默认值造成悬挂引用/资产膨胀 | 无行为影响；需要在重建后确认旧资产不再引用 |

---

## P1 — 明显缺失的功能

| # | 改动 | 新增能力 | 为什么要改 | 风险 / 副作用 |
|---|---|---|---|---|
| 7 | `inspect_state_tree` 工具 | 读回已建 ST 的结构（状态树、任务类、参数值、转移、编译状态） | 现在 agent 建完无法自查；BT 侧有 `inspect_behavior_tree`，ST 侧缺失导致"只能盲建" | 只读，无破坏性。需要遍历 `UStateTreeEditorData` 并与编译数据对齐，可能暴露 builder 与资产不一致的问题 |
| 8 | `replace: true` 重建模式 | 覆盖已存在的 ST 资产 | 现在靠人删 `.uasset` 才能重建，agent 无法迭代 | **有破坏性**：覆盖前必须先备份到 `Saved/BTForgeBackup/<timestamp>/`；同时要检查资产是否被打开（打开状态下覆盖会在下次保存时被编辑器写回） |
| 9 | 绑定支持：`bindings: [{property, source}]` | 让"必须绑定"的参数真正可用 | #1 只是标记问题，真正的解法是能写绑定；否则一类条件永远无法用 spec 表达 | 需要 `FStateTreeEditorPropertyBindings` 编辑期 API，且绑定源（Context/ExternalData/参数）语义复杂，错误信息难做准；建议先支持"绑定到 Context Data"一种 |
| 10 | `inspect`/`build` 返回 `warnings[]` | 编译告警（非致命）单独返回 | 现在只回 `ok` + error；告警被吞掉 | 无破坏性；需注意告警数量可能很大，要做截断 |
| 11 | verify 增强：`forbiddenStates`、`minDwellTime`、`expectedTransitions` | 断言"不该进的状态没进"、"某状态至少驻留 N 秒"、"某条转移真的触发过" | 现在只能断言"进过哪些状态且顺序对"，无法区分"进去立刻弹走"和"稳定停留" | 采样是逐帧轮询，驻留时间精度受帧率影响（低帧率下可能漏采），需在结果里标注采样间隔 |
| 12 | verify 断言 BT 完成状态 | 区分 ST 里的 BT 是"成功结束"还是"被中断" | 现在 Tick 只判断 `IsRunning()` 为假就返回 Succeeded，失败与成功不可区分 | 需要在 run 期记录 `OnBehaviorTreeFinished` 的结果位；对已有验证脚本是纯增量字段 |
| 13 | `singleTask` 支持 | 单任务状态的简写 | 引擎原生支持，spec 只有 `tasks[]`，agent 写单任务要套数组 | 低风险；校验时需禁止 `singleTask` 与 `tasks` 同时出现 |

---

## P2 — 工程化与可移植

| # | 改动 | 新增能力 | 为什么要改 | 风险 / 副作用 |
|---|---|---|---|---|
| 14 | 5.4–5.7 版本适配层 | 同一份 spec 在旧引擎可用 | 现在硬依赖 5.8 的 `AddChildState`、`InitializeAs(Outer,Struct)`、`CompileStateTree` | **最大的一块**。需要 `#if ENGINE_MINOR_VERSION` 分支 + 属性名映射表；维护成本翻倍，建议 5.8 稳定后再动，且只保 5.6/5.7 |
| 15 | 模块级开关 | 旧引擎上能整体关掉 ST 模块 | `BTForgeStateTree` 现在无条件编译，若项目未启用 StateTree 插件，整个 BTForge 编不过 | 需要在 Build.cs 里探测插件是否启用（`Target.ProjectFile` 解析或 `Plugins` 查询），探测失败要有安全默认值 |
| 16 | 自动化测试（`BTForge.ST.BuildFromFile` → 断言 JSON） | CI 可跑的回归测试 | 目前所有验证靠人工开编辑器 + MCP 调用，慢且不可重复 | 需要一个最小 FSpec，跑 headless `-ExecCmds` + 日志断言；把测试资产放 `Content/Tests/` 而不是 `Content/AI/` |
| 17 | 清理测试残留 | — | `ST_Smoke` / `ST_Smoke2` 是无 schema 的早期产物，留着会让人误以为是有效示例 | 删除即可；注意 `ST_Smoke` 曾被 verify 引用过，删除前确认无引用 |
| 18 | 正式 JSON Schema（STSpec） | MCP 工具入参可精确校验 | 现在 `SpecJson` 是 `object|string`，agent 只能靠描述猜结构 | 写 schema 是纯增益；但 UE 侧工具入参校验器只支持简单类型，可能需要放宽 additionalProperties |
| 19 | `dryRun` | 只校验并回显"将要建立的结构" | 让 agent 在落盘前看到计划，减少失败重试 | 需要把 build 逻辑拆成"解析+校验"和"写入"两阶段，重构成本中等 |
| 20 | 文档：命名规范（`EV_`/`STT_`/`L_STT_`）与 catalog 驱动流程 | 统一资产命名，便于跨项目迁移 | Lyra 的 explorer 示例就是这套命名，团队照抄成本低 | 纯文档；若已有资产命名不同，需接受不一致 |

---

## 建议执行批次

1. **批次 A（P0 全部，1 天内）**：#1 #2 #3 #6 —— 都是"防静默错误"，改动集中在一个文件，回归用现有 smoke spec。
2. **批次 B（自查能力，1 天）**：#7 #10 #13 —— 让 agent 能读回、能看到告警，降低后续所有工作的排错成本。
3. **批次 C（重建与绑定，2–3 天）**：#8 #9 —— 有破坏性和复杂度，单独做，先备份后覆盖，绑定先只支持 Context Data。
4. **批次 D（验证增强，1 天）**：#11 #12 —— 配合 PBZ 那套"收招/惩罚"场景做一次真实用例更划算。
5. **批次 E（工程化）**：#16 #17 #18 #19 #20 随时可插入。
6. **批次 F（版本适配）**：#14 #15 单独排期，等 5.8 侧功能冻结后再启动。

## 每项的验收标准

- 构建器类改动：给出"能通过 / 必须失败"两个 spec，前者 `ok:true`，后者带准确 JSON 路径。
- 验证类改动：一次 `start_verify` 跑出新增 check，并在结果 JSON 里可见对应字段。
- 可移植类改动：至少在 5.8 上 `Result: Succeeded`，且 ST 模块可单独关闭。
