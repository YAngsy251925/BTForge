# BT Forge

**面向 Unreal Engine 的确定性行为树 / 黑板 / EQS 构建器，通过 MCP 供 AI agent 驱动。**

模型（或人）写一份 JSON 规格，得到**真实、可编辑的 `.uasset`**——能校验、能读回、还能真的在 PIE 里跑一遍来证明它对。

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Unreal Engine](https://img.shields.io/badge/Unreal-5.4%20%E2%80%93%205.8-0e1128.svg)](https://www.unrealengine.com)
[![MCP](https://img.shields.io/badge/protocol-MCP-6f42c1.svg)](https://modelcontextprotocol.io)
[![Tools](https://img.shields.io/badge/MCP%20tools-17-success.svg)](Docs/SPEC.md)
[![Status](https://img.shields.io/badge/status-experimental-orange.svg)](#局限)

> English: [README.md](README.md) · 规格参考：[Docs/SPEC.md](Docs/SPEC.md) · 状态与验证矩阵：[Docs/STATUS.md](Docs/STATUS.md)

---

## 为什么做这个

行为树和 EQS 到现在还是**人在编辑器里一节点一节点搭出来的**：慢、没法进 code review、也没法复现。

那把 LLM 放进运行时循环呢？也不行——延迟、不确定、战斗逻辑没法审计。

BT Forge 走第三条路：

- **agent 负责规划、写规格**
- **确定性写入器**把规格物化成真实资产
- **校验器 / 读回器 / PIE 运行**负责判断对错

结果：Gameplay AI 可审查、能进 git diff、能从一份文本复现。

## 和"又一个 Unreal MCP server"有什么不同

现在 GitHub 上已经有十来个"让助手在编辑器里点来点去"的 MCP server。BT Forge 故意不是那一个。

| | 常见的编辑器控制型 MCP | BT Forge |
|---|---|---|
| **产物** | 对活动会话的工具调用 | 真实 `.uasset`（BT / BB / EQS / 节点蓝图） |
| **可复现** | 取决于编辑器当时状态 | 同一份 spec → 同一棵树 |
| **正确性** | "调用返回 200" | 空跑校验（带精确 JSON 路径）+ 运行期断言 |
| **可评审** | 一段聊天记录 | git 里的 spec + 可 diff 的资产 |
| **范围** | 什么都能点，但都很浅 | 只做 Gameplay AI，但做得深 |

想"让 Claude 挪个方块"，用那些更合适。想"生成一棵跨三个状态的 40 节点战斗树并证明它能跑"，往下看。

## 演示

这个仓库最值钱的资产是一段 60 秒录屏——**目前还没录**。录什么、怎么录、60 秒脚本：[Docs/media/README.md](Docs/media/README.md)。

录好之后，把这一节换成：

```markdown
![BT Forge: spec → 资产 → PIE 验证](Docs/media/demo.gif)
```

## 快速开始

### 1. 装插件

把 `BTForge/` 复制到 `<YourProject>/Plugins/BTForge/`，在插件窗口启用 **BT Forge**。

**UE 5.8+** 可再复制一份 `BTForgeOfficial/`，让同一批工具通过 Epic 官方的 `ModelContextProtocol` server 暴露。

### 2. 起 MCP server

```
BTForge.MCP.StartServer 8090      # 内置 server，Streamable HTTP
BTForge.MCP.Status
BTForge.MCP.StopServer
```

可选自启，写进 `<Project>/Saved/Config/WindowsEditor/EditorPerProjectUserSettings.ini`：

```ini
[BTForgeMCP]
bAutoStartServer=True
ServerPort=8090
```

### 3. 把 MCP 客户端指过来

```json
{
  "mcpServers": {
    "btforge": {
      "type": "http",
      "url": "http://127.0.0.1:8090/mcp"
    }
  }
}
```

5.8 + `BTForgeOfficial` 时，同一批工具也在 `http://127.0.0.1:8000/mcp`。

### 4. 冒烟测试

```bash
python BTForge/Tools/mcp_smoke.py            # BT 核心
python BTForge/Tools/mcp_m1m2_smoke.py       # EQS + 能力目录 + 空跑校验（35 项）
python BTForge/Tools/mcp_m3_smoke.py         # PIE 运行验证（34 项）
python BTForge/Tools/mcp_m4_goldenpath.py    # 目录 → 引用 → PIE
python BTForge/Tools/mcp_m5_nodes.py         # 原生节点库，8 次 PIE
python BTForge/Tools/mcp_m6_bp.py            # 蓝图节点生成
```

每个套件都支持 `--official`，把同一批检查跑在 Epic 的 `:8000` 上。

## 17 个工具

**行为树 + 黑板**

| 工具 | 作用 |
|---|---|
| `create_behavior_tree_asset` | 创建 BT + 黑板资产对 |
| `build_behavior_tree` | 按 JSON 规格写入行为树 |
| `inspect_behavior_tree` | 读回树结构与标量参数 |
| `validate_behavior_tree` | 空跑校验（不创建任何资产） |

**EQS**

| 工具 | 作用 |
|---|---|
| `create_eqs_asset` | 按规格创建 `UEnvQuery` |
| `inspect_eqs_asset` | 读回 Option / Generator / Test / 参数 |
| `validate_eqs_spec` | 空跑校验 EQS 规格 |

**StateTree**

| 工具 | 作用 |
|---|---|
| `get_state_tree_catalog` | 可用的 ST struct 任务与条件，含每个节点可写的参数 |
| `build_state_tree` | 按规格写 StateTree（引用真实存在的 BT 路径） |
| `inspect_state_tree` | 读回 StateTree |
| `validate_state_tree` | 空跑校验 StateTree 规格 |

**发现、引用与节点**

| 工具 | 作用 |
|---|---|
| `get_capability_catalog` | 工程里真实的 BT 节点类、EQS 资产/context、规格别名与参数 JSON 形状 |
| `inspect_references` | 每个引用所在的内容域，以及能否进 cook |
| `create_node_blueprint` | 生成节点蓝图（编译出的 `_C` 类 + CDO 默认值），可选 `RecipeJson` |
| `repair_graph` | 丢弃陈旧编辑器图，让它下次从数据链重建 |

**验证**

| 工具 | 作用 |
|---|---|
| `start_verify` | 起 PIE 会话，真正跑一遍生成的 BT / EQS / StateTree |
| `get_verify_result` | 轮询结果：`pass` + `checks[]` + 执行时间线 + 终态 |

## 反馈闭环

```
自然语言 / 设计文档
        │  agent 先读 get_capability_catalog（真实类路径、真实参数形状）
        ▼
   JSON spec ──► validate_*  （空跑，精确 JSON 路径，什么都不创建）
        │            │
        │            └─ 出错 ──► {"ok":false,"error":"<json path>: msg"} ──┐
        ▼                                                                  │
   create_* + build_*  ──►  真实 .uasset                                   │
        │                                                                  │
        ├─► inspect_*            （写出来的是我要的吗？）                    │
        ├─► start_verify         （它真能跑吗？）                            │
        └─► get_verify_result ──► pass = checks[] 全部为真 ──► 重试 ────────┘
```

`start_verify` 不是冒烟测试。它断言 `pie_started`、`running_after_start`、`expected_active_task_seen`、`finished_gracefully`、`finished_in_window`、`kept_running_for_duration`、`pawn_moved`、`no_log_errors`，并返回采样时间线、`activeTasksSeen`、`pawnDisplacement`、终态黑板 / EQS 评分。

## 它拒绝做什么

"结构正确、语义悬空"是本项目专门要挡住的失败模式。

- **`externalKeys` 要证据。** 写 `{"TargetEnemy": {"writtenBy": "/ShooterCore/Bot/B_AI_Controller_LyraShooter"}}`，而不是一句自由文本；写入方会被解析成类/蓝图并核实它真的绑了这个键，未通过验证的进 `dataflow.unverifiedExternalKeys[]`，不会被默默吞掉。
- **不许凭记忆写类路径。** 能力目录是从工程里生成的，agent 只能用真实存在的类。
- **Cook 感知。** `inspect_references` 报告每个引用的内容域，避免"编辑器里好好的、打包就崩"。
- **`validate_*` 绝不创建东西。** 空跑是真的空跑。

## 架构

```
BTForge/                插件，UE 5.4 – 5.8
├── BTForgeRuntime/     被生成的资产引用的节点/context 类（必须进 cook）
├── BTForgeCore/        编辑器：BT/BB/EQS/ST 写入器、能力目录、校验
├── BTForgeStateTree/   编辑器：StateTree 写入器与目录
└── BTForgeMCP/         编辑器：自带 MCP server（JSON-RPC 2.0，Streamable HTTP）

BTForgeOfficial/        插件，仅 5.8+：通过 Epic 的 ToolsetRegistry 暴露同一批工具
```

**为什么有 Runtime 模块？** 生成的资产在 cook 期硬引用节点/context 类。只放在 Editor 模块里的类在 PIE 能跑，打包就断。切分依据是"谁被引用"，不是"谁创建"。

**为什么两个插件？** Epic 5.8 那套 toolset API 在老引擎上不存在，而且 Epic 的插件源码是 `NoRedist`。把适配层单独放一个插件：老引擎干脆不装，主插件保持零依赖、可分发。

## 一屏看懂 spec

```jsonc
{
  "assetPath": "/Game/AI/BT_Pressure",
  "blackboard": { "keys": [{ "name": "TargetEnemy", "type": "Object" }] },
  "tree": {
    "root": {
      "type": "Selector",
      "children": [
        { "type": "Sequence", "children": [
            { "type": "MoveTo", "params": { "BlackboardKey": "TargetEnemy" } },
            { "type": "Wait",   "params": { "WaitTime": 0.5 } }
        ]},
        { "type": "RunEQS", "params": { "QueryTemplate": "/Game/AI/EQS/EQS_FindCover" } }
      ]
    }
  }
}
```

BT / EQS / 原生节点库 / 蓝图节点配方，全套在 **[Docs/SPEC.md](Docs/SPEC.md)**。

## 兼容性

| 引擎 | 状态 |
|---|---|
| 5.8（Lyra） | 已验证——内置 server **与** Epic 官方 `ModelContextProtocol` server 双端点 |
| 5.5（空白工程） | 已验证 |
| 5.4 / 5.6 / 5.7 | 面向，无版本条件编译，未逐个实测 |

## 局限

- **只在编辑器侧。** 资产在编辑器里生成；Runtime 模块只是为了 cook 后能加载。
- **只做 Gameplay AI。** 不建关卡、不做材质、不做"通用编辑器遥控"。
- **行为树图靠重建。** `repair_graph` 是丢弃陈旧图重建，而不是精细修补。
- **实验态。** spec schema 可能在 minor 版本之间变化，要长期用请钉 tag。

完整清单与每个版本的验证矩阵：**[Docs/STATUS.md](Docs/STATUS.md)**。

## 参与

Issue 和 PR 都欢迎，尤其这几类：

- 更多节点库（你工程里的 BT task / EQS test，加一个 spec 别名）
- 5.6 / 5.7 的移植，附冒烟测试日志
- **"看起来合法、跑起来是死的树"这类失败案例**——这类报告最有价值

## 许可

MIT，见 [LICENSE](LICENSE)。
