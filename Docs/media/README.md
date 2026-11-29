# Demo assets

The repo has no images today. For a visual product (a tree appearing in an editor, then a pawn actually moving), that is the single biggest conversion loss. This file is the recording spec so it takes 20 minutes, not a weekend.

## What to record (60 s, one take, no talking)

| Time | Screen | Why |
|---|---|---|
| 0–8 s | Editor with an **empty** `/Game/AI/` folder + your agent window showing a 5-line natural-language request | establishes "from nothing" |
| 8–22 s | `validate_behavior_tree` returning ok, then `build_behavior_tree`; the asset appears in the content browser | the write is real |
| 22–38 s | Double-click the BT asset — the graph **auto-spawns** from the data chain | the "wait, that's a real tree" moment. This is the money shot |
| 38–52 s | `start_verify` → PIE opens, the pawn navigates/chases, then `get_verify_result` with `checks[]` all green | proof, not claims |
| 52–60 s | `git diff` on the spec file, ~15 lines | reviewability |

## How

- **Capture**: OBS (1080p, 60 fps) or ShareX. Record the whole window, no desktop clutter, dark editor theme.
- **Speed**: play at 1×; do not speed-ramp the graph spawn — that is the moment people need to see clearly.
- **Convert** (keep under 8 MB, GitHub renders it inline):

```bash
ffmpeg -i demo.mp4 -vf "fps=15,scale=1280:-1:flags=lanczos" -loop 0 demo.gif
# still too big? drop to fps=12, scale=960, or split into two GIFs
```

- **Fallbacks**: if the GIF exceeds 8 MB, also keep `demo.mp4` and link it; add 3 PNG stills (`01-spec.png`, `02-graph.png`, `03-verify.png`) — stills alone already beat a text-only README.
- **Social preview**: make a 1280×640 PNG from the graph screenshot with the title text, upload it in *Settings → Social preview*. This is what shows up when the link is shared on X/Slack/Discord.

## Where the files go

```
Docs/media/demo.gif          ← 60 s recording
Docs/media/demo.mp4          ← if the GIF is too heavy
Docs/media/01-spec.png       ← stills (optional but cheap)
Docs/media/02-graph.png
Docs/media/03-verify.png
Docs/media/social-preview.png
```

Then in `README.md`, replace the **Demo** section body with:

```markdown
![BT Forge: spec → asset → PIE verification](Docs/media/demo.gif)
```
