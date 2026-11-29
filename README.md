# BT Forge

**Deterministic Behavior Tree / Blackboard / EQS authoring for Unreal Engine, driven by AI agents over MCP.**

Write a JSON spec — or let an LLM write it — and get real, editable `.uasset` files that you can validate, inspect, and prove by actually running them in PIE.

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Unreal Engine](https://img.shields.io/badge/Unreal-5.4%20%E2%80%93%205.8-0e1128.svg)](https://www.unrealengine.com)
[![MCP](https://img.shields.io/badge/protocol-MCP-6f42c1.svg)](https://modelcontextprotocol.io)
[![Tools](https://img.shields.io/badge/MCP%20tools-17-success.svg)](Docs/SPEC.md)
[![Status](https://img.shields.io/badge/status-experimental-orange.svg)](#limitations)

> 中文版：[README.zh-CN.md](README.zh-CN.md) · Spec reference: [Docs/SPEC.md](Docs/SPEC.md) · Status & verification matrix: [Docs/STATUS.md](Docs/STATUS.md)

---

## Why this exists

Behavior Trees and EQS queries are still authored by hand, in an editor, by a person clicking. That is slow, unreviewable in a pull request, and impossible to reproduce.

Putting an LLM in the runtime loop instead is not the answer either: latency, non-determinism, and combat logic that nobody can audit.

BT Forge takes the third option:

- the **agent plans and writes a spec**
- a **deterministic writer** materializes real assets
- a **validator / inspector / PIE run** decides whether it is correct

The result is Gameplay AI that is reviewable, diffable in git, and reproducible from a text file.

## Why not just another "Unreal MCP server"

There are now a dozen MCP servers that let an assistant click around a running editor. BT Forge is deliberately not one of them.

| | Typical editor-control MCP | BT Forge |
|---|---|---|
| **Output** | tool calls against a live session | real `.uasset` files (BT / BB / EQS / node BPs) |
| **Repeatability** | depends on what the editor is doing | same spec → same tree, every time |
| **Correctness** | "the call returned OK" | dry-run validation with exact JSON paths, then runtime assertions |
| **Review** | a chat log | a spec in git + a diffable asset |
| **Scope** | anything, shallowly | Gameplay AI, deeply |

If you want "ask Claude to move a cube", use one of those. If you want "generate a 40-node combat tree across three states and prove it runs", keep reading.

## Demo

A 60-second capture is the single highest-value asset for this repo — it is not recorded yet. What to record, how to record it, and the exact 60-second script: **[Docs/media/README.md](Docs/media/README.md)**.

Once the GIF exists, this section becomes:

```markdown
![BT Forge: spec → asset → PIE verification](Docs/media/demo.gif)
```

## Quick start

### 1. Install the plugin

Copy `BTForge/` into `<YourProject>/Plugins/BTForge/`, then enable **BT Forge** in the Plugins window.

On **UE 5.8+**, optionally also copy `BTForgeOfficial/` alongside it to expose the same tools through Epic's own `ModelContextProtocol` server.

### 2. Start the MCP server

```
BTForge.MCP.StartServer 8090      # built-in server, Streamable HTTP
BTForge.MCP.Status
BTForge.MCP.StopServer
```

Auto-start (optional), in `<Project>/Saved/Config/WindowsEditor/EditorPerProjectUserSettings.ini`:

```ini
[BTForgeMCP]
bAutoStartServer=True
ServerPort=8090
```

### 3. Point your MCP client at it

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

On 5.8 with `BTForgeOfficial`, the same tools are also served at `http://127.0.0.1:8000/mcp`.

### 4. Smoke-test the whole stack

```bash
python BTForge/Tools/mcp_smoke.py            # BT core
python BTForge/Tools/mcp_m1m2_smoke.py       # EQS + catalog + validate-only  (35 checks)
python BTForge/Tools/mcp_m3_smoke.py         # PIE runtime verification       (34 checks)
python BTForge/Tools/mcp_m4_goldenpath.py    # catalog → references → PIE
python BTForge/Tools/mcp_m5_nodes.py         # native node library, 8 PIE runs
python BTForge/Tools/mcp_m6_bp.py            # blueprint node generation
```

Every suite accepts `--official` to run the identical checks through Epic's server at `:8000`.

## The 17 tools

**Behavior Trees + Blackboards**

| Tool | What it does |
|---|---|
| `create_behavior_tree_asset` | create the BT + Blackboard asset pair |
| `build_behavior_tree` | write the tree from a JSON spec |
| `inspect_behavior_tree` | read the tree back, with scalar parameters |
| `validate_behavior_tree` | dry-run the tree + blackboard spec, create nothing |

**EQS**

| Tool | What it does |
|---|---|
| `create_eqs_asset` | create a `UEnvQuery` from a spec |
| `inspect_eqs_asset` | read back options / generators / tests / parameters |
| `validate_eqs_spec` | dry-run an EQS spec |

**StateTree**

| Tool | What it does |
|---|---|
| `get_state_tree_catalog` | available ST struct tasks and conditions, with their writable params |
| `build_state_tree` | write a StateTree from a spec (referencing real BT paths) |
| `inspect_state_tree` | read a StateTree back |
| `validate_state_tree` | dry-run a StateTree spec |

**Discovery, references, and nodes**

| Tool | What it does |
|---|---|
| `get_capability_catalog` | real BT node classes, EQS assets/contexts, spec aliases, parameter JSON shapes |
| `inspect_references` | per-reference content-domain policy: which domain it lives in, whether it survives cook |
| `create_node_blueprint` | generate a node BP (compiled `_C` class + CDO defaults), optionally from a `RecipeJson` |
| `repair_graph` | drop a stale editor graph so it rebuilds from the data chain |

**Verification**

| Tool | What it does |
|---|---|
| `start_verify` | launch a PIE session and actually run the generated BT / EQS / StateTree |
| `get_verify_result` | poll it: `pass` + `checks[]` + execution timeline + final state |

## The loop

```
natural language / design doc
        │  agent reads get_capability_catalog (real class paths, real param shapes)
        ▼
   JSON spec ──► validate_*  (dry run, exact JSON paths, nothing created)
        │            │
        │            └─ error ──► {"ok":false,"error":"<json path>: msg"} ──┐
        ▼                                                                   │
   create_* + build_*  ──►  real .uasset                                    │
        │                                                                   │
        ├─► inspect_*            (is it what I asked for?)                  │
        ├─► start_verify         (does it actually run?)                    │
        └─► get_verify_result ──► pass = AND of checks[] ──► retry ─────────┘
```

`start_verify` is not a smoke test. It asserts `pie_started`, `running_after_start`, `expected_active_task_seen`, `finished_gracefully`, `finished_in_window`, `kept_running_for_duration`, `pawn_moved`, `no_log_errors`, and returns a sample timeline, `activeTasksSeen`, `pawnDisplacement`, and the final blackboard / EQS scores.

## What it refuses to do

"Structurally fine, semantically dead" is the failure mode this project exists to prevent.

- **`externalKeys` need evidence.** You write `{"TargetEnemy": {"writtenBy": "/ShooterCore/Bot/B_AI_Controller_LyraShooter"}}` — not free text. The writer resolves that to a class or blueprint and checks it really binds the key. Unverified claims land in `dataflow.unverifiedExternalKeys[]` instead of being silently accepted.
- **No class paths from memory.** The capability catalog is generated from the project, so the agent picks classes that exist.
- **Cook awareness.** `inspect_references` reports the content domain of every reference, so an editor-only asset reference does not turn into a packaged-build crash.
- **Nothing is created by `validate_*`.** Dry runs are genuinely dry.

## Architecture

```
BTForge/                plugin, UE 5.4 – 5.8
├── BTForgeRuntime/     node/context classes referenced BY generated assets (must exist in cook)
├── BTForgeCore/        editor: BT/BB/EQS/ST writers, catalog, validation
├── BTForgeStateTree/   editor: StateTree writer + catalog
└── BTForgeMCP/         editor: self-contained MCP server (JSON-RPC 2.0, Streamable HTTP)

BTForgeOfficial/        plugin, 5.8+ only: registers the same tools through Epic's ToolsetRegistry
```

**Why a Runtime module?** Generated assets hard-reference node and context classes at cook time. Classes that live only in an Editor module work in PIE and then break in a packaged build. The split follows *who is referenced*, not *who creates*.

**Why two plugins?** Epic's 5.8 toolset API (`UToolsetDefinition`, `ToolsetRegistry`, `ModelContextProtocol`) does not exist on older engines, and Epic's plugin source is `NoRedist`. Keeping the adapter separate means older engines simply do not install it, and the main plugin stays dependency-free.

## Spec, in one screen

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

More — BT, EQS, native node library, Blueprint node recipes: **[Docs/SPEC.md](Docs/SPEC.md)**.

## Compatibility

| Engine | Status |
|---|---|
| 5.8 (Lyra) | verified — built-in server **and** Epic's official `ModelContextProtocol` server |
| 5.5 (blank project) | verified |
| 5.4, 5.6, 5.7 | targeted, no version conditionals, not individually exercised |

## Limitations

- **Editor-only tooling.** Assets are authored in the editor; the Runtime module exists only so cooked builds can load what was authored.
- **Gameplay AI scope.** No level building, no materials, no generic "control the editor".
- **Behavior-Tree-graph quirks are handled by rebuild.** `repair_graph` drops a stale editor graph rather than surgically patching it.
- **Experimental.** The spec schema can change between minor versions; pin a tag if you build on it.

Full list and the per-release verification matrix: **[Docs/STATUS.md](Docs/STATUS.md)**.

## Contributing

Issues and PRs are welcome, especially:

- more node libraries (your own project's BT tasks / EQS tests, with a spec alias)
- ports to 5.6 / 5.7 with a smoke-test log
- failure cases that produced a valid-looking but dead tree — those are the most valuable reports

## License

MIT — see [LICENSE](LICENSE).
