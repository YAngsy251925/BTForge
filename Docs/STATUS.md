# Status, verification matrix, and limitations

> Moved out of the main README. Update this file each release; keep the landing page short.

## Development progress

| Milestone | Status | Notes |
|---|---|---|
| v0 — toolset-based BT builder | ✅ 2026-10-20 | 3 tools registered via Epic's `ToolsetRegistry` (5.8) |
| Cross-version architecture | ✅ 2026-10-23 | Self-contained MCP server; `BTForge` + `BTForgeOfficial` split; UE 5.4–5.8 target |
| UE 5.5 verification | ✅ 2026-10-24 | Blank project compiles with zero source changes; found two 5.8-masked bugs (startup timing, HTTP listener flag) |
| L1 — inspect readback | ✅ 2026-10-27 | Services/decorators/structs readback; crash forensics for reflection pointer arithmetic |
| L2 — write expansion | ✅ 2026-10-27 | `MoveTo`, `RunEQS`; key/reference/enum/struct/array writers |
| L3 — services & decorators | ✅ 2026-10-28 | `Blackboard` decorator, `RunEQS` service; AND semantics via engine-native empty ops |
| L3.5 — Blueprint node classes | ✅ 2026-10-28 | `type` accepts `/Game/..._C` and `/Script/...`; base-class/abstract validation |
| **M1 — EQS builder** | ✅ 2026-10-28 | `UEnvQuery` creation from spec; runtime module split; runtime blackboard context |
| **M2 — catalog + validate-only** | ✅ 2026-10-28 | Capability catalog, dry-run validation for BT and EQS, 8 tools total |
| **M3 — runtime verification** | ✅ 2026-10-29 | In-process PIE: `StartTree(SingleRun/Looped)` + execution timeline sampling; EQS instant query with result assertions; two-call async protocol; 2.2.1 hardens `pass` aggregation, PIE start semantics, EQS valid-item counting and the pawn fixture |
| **M4 — golden path E2E** | ✅ 2026-10-30 | `inspect_references` (reference / content-domain policy, asset + spec mode), `pawnDisplacement` + `expectedMinPawnDisplacement`, `Tools/mcp_m4_goldenpath.py`: catalog → spec → asset → references → PIE, with a broken-build → repair loop and an opt-in nav-meshed movement phase. 11 tools |
| **M5 — native node library** | ✅ 2026-10-30 | 7 parameterized native service/decorator/task classes in `BTForgeRuntime` (ComputeValue, Log, SetValue, UpdateDistance, FloatCompare, DistanceCheck, Chance) + spec aliases exported as the catalog's authoritative tables; `Tools/mcp_m5_nodes.py` verifies every behavior in PIE. 11 tools |
| **M6 — Blueprint node generation (part 1)** | ✅ 2026-10-30 | `create_node_blueprint`: data-only Blueprint node assets (compiled `_C` class + CDO defaults, no event graph), precise parent validation, catalog auto-listing, PIE-verified CDO behavior; `Tools/mcp_m6_bp.py`. 12 tools |
| **M6 — Blueprint node generation (part 2)** | ✅ 2026-10-30 | Constrained event-graph recipes: `RecipeJson` on `create_node_blueprint` synthesizes a fixed K2 graph (AI event → zero-param function call on controller/pawn → task auto-finish), validated at creation, PIE-verified end to end |
| Blueprint recipes — extended surface | ⏳ planned | Constant-argument wiring, decorator condition graphs (function returns), project-class casts |

### Verification matrix (current release)

| Environment | Result |
|---|---|
| UE 5.8, built-in server (`:8090`) | BT core suite PASS; M1/M2 suite **35/35 PASS**; M3 runtime suite **34/34 PASS**; M4 golden path **PASS** (22 checks, 29 with movement); M5 node-library suite **PASS** (8 PIE behavior runs); M6 blueprint-generation suite **PASS** (2 PIE runs) |
| UE 5.8, official MCP server (`:8000`) | M1/M2 suite **35/35 PASS**; M3 runtime suite **34/34 PASS**; M4 golden path **PASS**; M5 + M6 suites **PASS**; 12 tools registered in the official toolset |
| UE 5.5, blank project | compiles with zero source changes; M1/M2 suite **35/35 PASS**; M3 runtime suite **34/34 PASS**; M4 golden path **PASS**; M5 + M6 suites **PASS** |
| UE 5.4 / 5.6 / 5.7 | not yet tested (APIs chosen for stability; no version conditionals) |

---

## Known limitations

- **EQS contexts are class references** (`TSubclassOf<UEnvQueryContext>`). Per-query configuration of a native context (e.g. `BlackboardKey`) needs a Blueprint subclass carrying the class defaults; that subclass generator is still future work (the M6 Blueprint generator only builds BT node assets).
- **EQS parameter arrays are not writable yet** (e.g. `Composite` generator's child generators); non-empty arrays are rejected with a clear error.
- **Blueprint node classes are created, not authored** — `create_node_blueprint` produces data-only nodes plus the constrained `call_function` recipe; free-form event graphs (constant arguments, decorator condition graphs, project-class casts) are future work.
- **Reference policy scope** (M4): built-in engine modules are classified from a documented editor-module list (they expose no runtime-readable host type); plugin *and project* modules use their descriptors, and `IsEditorOnlyObject` backs both up. `/Engine` content is reported as a warning, not an error. Reference lists are capped at 600 entries per scan — the report now flags `summary.truncated` and downgrades the verdict instead of silently stopping.
- **`pass` on a project map can be false from the project's own log errors** (`no_log_errors` counts everything logged during PIE, e.g. Lyra's GameplayCue script errors). The M4 golden path therefore asserts movement evidence on a project map and reports that noise instead of hiding it.
- **`inspect_behavior_tree` still reports scalar params only**; object references inside structs (e.g. `EQSRequest.QueryTemplate`) are reported by `inspect_references` with exact JSON paths.
- **Runtime verification has boundaries** (M3): `start_verify` needs the editor process and runs one session at a time - it refuses to start while another PIE/SIE session is running and only ever stops sessions it started. With `bareGameMode` and no `mapPath` it falls back to the engine template map (project maps such as Lyra assert on a bare GameMode). The fixture spawns an `ADefaultPawn` by default (`fixturePawn`), but navigation tasks still need a NavMesh in the target map. The EQS path is a single synchronous step loop, so asynchronous generators are not exercised.
- **Blueprint node entries in the catalog have no parameter schema** (only native classes do), to avoid loading every Blueprint CDO.
- **Unmounted GameFeature/plugin content may be missing from the catalog** (AssetRegistry sees mounted content; the tool reports a note about this).
- **5.4/5.6/5.7 are untested.** Only 5.5 and 5.8 were available on the development machine.

---

## License

[MIT](LICENSE) — free to use in commercial and personal projects.
