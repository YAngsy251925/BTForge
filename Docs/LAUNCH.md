# Launch playbook

Current state (measured 2026-11-29 via GitHub traffic API): **8 views / 3 unique visitors in 14 days, 1 referrer (Bing), 1 star, 0 forks.**
That is not a copy problem, it is a distribution problem. Nobody has arrived yet, so nothing on the page has had a chance to convert.

This file is the fix, in order. Do it top to bottom.

---

## 0. Baseline before you change anything

```bash
gh api /repos/YAngsy251925/BTForge/traffic/views
gh api /repos/YAngsy251925/BTForge/traffic/popular/referrers
gh api /repos/YAngsy251925/BTForge --jq '{stars:.stargazers_count,forks:.forks_count}'
```

Write the numbers down. In 7 days, re-run and compare. Without this baseline you will not know whether a channel worked.

---

## 1. Repo settings (5 minutes, no code)

```bash
# Description: lead with what people search for, not the brand name.
gh api -X PATCH /repos/YAngsy251925/BTForge \
  -f description="Deterministic Behavior Tree / Blackboard / EQS authoring for Unreal Engine over MCP — spec in, real .uasset out, verified by a PIE run."

# Homepage: point at the README so the sidebar link is not dead.
gh api -X PATCH /repos/YAngsy251925/BTForge \
  -f homepage="https://github.com/YAngsy251925/BTForge#readme"

# Discussions on: gives visitors somewhere to land besides Issues.
gh api -X PATCH /repos/YAngsy251925/BTForge -F has_discussions=true

# Topics: 20 slots, use them. GitHub topic pages are a real discovery path.
gh api -X PUT /repos/YAngsy251925/BTForge/topics \
  -f "names[]=unreal-engine" -f "names[]=ue5" -f "names[]=behavior-tree" \
  -f "names[]=blackboard" -f "names[]=eqs" -f "names[]=environment-query" \
  -f "names[]=gameplay-ai" -f "names[]=mcp" -f "names[]=model-context-protocol" \
  -f "names[]=ai-agents" -f "names[]=claude" -f "names[]=cursor" \
  -f "names[]=editor-plugin" -f "names[]=cpp" -f "names[]=game-ai" \
  -f "names[]=unreal-mcp" -f "names[]=deterministic" -f "names[]=pix"
```

Then, in the GitHub UI: **Settings → Social preview** → upload a 1280×640 PNG (see `Docs/media/README.md`). This is the card shown whenever the link is pasted into X / Slack / Discord / WeChat — currently it is a blank auto-generated box.

---

## 2. The name

`BTForge` is a fine product name and a poor search term. "BT" reads as BitTorrent / Bluetooth to anyone outside gameplay AI, and GitHub repo search ranks on the repo name first, the description second, the README body barely at all.

| Option | Pros | Cons |
|---|---|---|
| `BTForge` (keep) | brand, short, memorable once known | zero keyword match; nobody searches "btforge" |
| **`unreal-btforge`** ← recommended | brand + engine keyword; still short; redirects keep old links working | slightly less clean |
| `unreal-behavior-tree-mcp` | maximum match for "unreal behavior tree mcp" | generic, indistinguishable from the 10+ repos already using that pattern |

Rename (GitHub keeps redirects from the old name, so links do not break):

```bash
gh api -X PATCH /repos/YAngsy251925/BTForge -f name=unreal-btforge
```

Keep **BT Forge** as the plugin's `FriendlyName` and the README title either way.

---

## 3. Record the demo (the single highest-leverage step)

Follow `Docs/media/README.md`. 60 seconds, five beats, the graph auto-spawn is the money shot.

Rationale: every competing repo in this space is a wall of text describing tool calls. A GIF of a tree appearing and a pawn walking is a different category of evidence, and it is what gets reposted.

---

## 4. Cut a release with real notes

```bash
gh release create v2.8.0 --generate-notes --title "v2.8.0 — StateTree support, 17 tools"
```

A repo whose last push is 3 weeks old and whose newest release is stale reads as abandoned, whatever the README says. If nothing is finished, ship a `v2.8.0-rc` with the demo GIF and the tool table.

---

## 5. Seven days of distribution

One channel per day. Do not blast all of them on day one — you want to fix the page between waves, and cross-posting the same text on the same day reads as spam.

| Day | Channel | Angle | Rule to respect |
|---|---|---|---|
| 1 | **r/unrealengine** | "I built a deterministic BT/EQS writer so an agent can author gameplay AI — here's the graph it produced" | read the self-promo rules, flair as *Show Off* / *Plugin*, answer every comment for 24 h |
| 2 | **Epic Developer Community forums** → Programming / Work in Progress | same post, English, link the GIF first | one thread, keep it updated rather than bumping |
| 3 | **Unreal Slackers Discord** → #showcase / #ai | 2 sentences + GIF + link; Discord hates essays | no DM spam, no @everyone |
| 4 | **MCP directories** | submit as a server: `mcp.so`, `glama.ai/mcp`, `smithery.ai`, plus a PR to `punkpeye/awesome-mcp-servers` | follow each directory's submission format; include the `mcpServers` JSON |
| 5 | **X / Bluesky** | 4-tweet thread: problem → GIF → "here's the verify output" → link | quote-tweet your own thread, do not tag Epic |
| 6 | **中文圈**：V2EX `/go/ue`、知乎（"如何让 AI 直接产出可用的行为树"）、B站 5 分钟演示 | 中文长文 + GIF；重点讲"为什么不是又一个 MCP" | V2EX 需避免纯推广语气；知乎先答一个问题再挂链接 |
| 7 | **Show HN**（英文，工作日 8–10 点美东） | title: `Show HN: Deterministic behavior-tree authoring for Unreal Engine over MCP` | HN 必须能点开就跑；第一段只讲问题，不放形容词 |

### Copy-paste: English (Reddit / forums)

> **Title:** I built a deterministic Behavior Tree / EQS writer for UE — an agent writes a JSON spec, you get a real asset, and a PIE run proves it works
>
> Most "Unreal + AI" projects either click around a live editor or put an LLM in the runtime loop. Both are unusable for combat AI: one is unreproducible, the other is unauditable.
>
> So I split it: the agent only writes a spec, a deterministic writer materializes `UBehaviorTree` / `UEnvQuery` / `StateTree` assets, and then three things check it — a dry run with exact JSON paths, an inspector, and a PIE session with assertions (`expected_active_task_seen`, `pawn_moved`, `no_log_errors`, …).
>
> 17 MCP tools, UE 5.4–5.8, works standalone (`:8090`) or through Epic's own `ModelContextProtocol` server on 5.8 (`:8000`).
>
> GIF: spec → asset → graph spawns → pawn moves → checks green.
>
> Repo: <link>. Happy to answer anything about writing assets from the data chain instead of driving the graph editor — that part was the whole fight.

### Copy-paste: 中文（V2EX / 知乎 / B站简介）

> **标题：** 让 AI 直接产出能跑的行为树：确定性写入 + 三重校验
>
> 现在"UE + AI"基本两条路：让助手在编辑器里点，或者把 LLM 放进运行时。前者不可复现，后者不可审计——战斗 AI 两条都不能用。
>
> 所以我把它拆开：agent 只写 JSON 规格，一个确定性写入器把它物化成真实的 `UBehaviorTree` / `UEnvQuery` / `StateTree` 资产，然后三道检查——带精确 JSON 路径的空跑校验、读回器、以及一次真跑 PIE 的断言（`expected_active_task_seen` / `pawn_moved` / `no_log_errors`）。
>
> 17 个 MCP 工具，UE 5.4–5.8，可独立起 server（`:8090`），5.8 上也能挂到 Epic 官方的 `ModelContextProtocol`（`:8000`）。
>
> 演示：规格 → 资产 → 图自动生成 → 角色真的动起来 → checks 全绿。
>
> 仓库：<link>。关于"直接写数据链、不驱动图编辑器"这块的坑，欢迎在评论里问。

---

## 6. What "worked" looks like

| Metric (7 days after posting) | Bad | OK | Good |
|---|---|---|---|
| Unique views | < 50 | 150–400 | > 800 |
| Stars | 0–2 | 8–15 | 40+ |
| Referrers | 1 | 3–4 | 6+ |
| Issues / discussions opened | 0 | 1–3 | 5+ |

- **Views high, stars low** → the page is the problem: fix the first screen, the GIF, the one-liner.
- **Views low everywhere** → the channel was wrong, not the repo: try a narrower community (a specific Discord, a UE AI channel) instead of a bigger one.
- **Stars but no issues** → nobody actually ran it. The quick start is too long or the install is unclear. Cut step count, ship a video of the install.

---

## 7. Do not

- Do not buy stars or use star-exchange repos: it kills the only credibility signal a 1-star repo has.
- Do not post the same text to five subreddits in one hour.
- Do not lead with "AI-powered". Lead with what the thing produces.
- Do not tag Epic Games accounts to ask for attention; if the project is good, `EpicGames/unreal-engine-skills-for-claude-code-plugin` and the MCP directories will pick it up on their own.
