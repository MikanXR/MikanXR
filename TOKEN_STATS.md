<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# AI Token Usage

<!-- AI_USAGE_BADGES:BEGIN -->
![AI tokens](https://img.shields.io/badge/AI_tokens-51M_out_%2F_16B_read-blueviolet) ![API-equiv. cost](https://img.shields.io/badge/API--equiv._cost-~$9.4k-green)
(cost is the API-equivalent at list prices, see [TOKEN_STATS.md](TOKEN_STATS.md))
<!-- AI_USAGE_BADGES:END -->

MikanXR has made heavy use of Claude Code since July 2026, across whichever Claude models were current at the time. This document records the API token usage of that work and what those tokens would cost at list prices. It also derives an order-of-magnitude estimate of the electricity and water the inference consumed.

## How the numbers are collected

Claude Code writes one JSONL transcript per session under `~/.claude/projects/`, plus a transcript per subagent, and every assistant record carries the exact token counts the API metered. Those transcripts are local to one machine and are pruned on a retention timer, so they are a collection source rather than a source of truth.

The source of truth is `docs/ai-usage.json`, a committed ledger holding per-session, per-model counters. `tools/token_stats.py` scans the transcripts, folds them into that ledger, and renders the badges above and the generated block below from the ledger alone.

```bash
python tools/token_stats.py
```

Three properties make that safe to run at any cadence.

- Counters only ever grow. A session is merged with `max(stored, scanned)` per class, so a pruned or partially rotated transcript cannot erase recorded history, and a resumed session grows correctly.

- Attribution is automatic. A session counts toward MikanXR when the working directory recorded in its transcript is this repository or one of its worktrees. Everything else lands in the ledger's `excluded` map, and the script prints what it excluded and why while it runs. That map is authoritative and hand-editable, which is how a session the rule wrongly claimed gets retired: add its id with `"reason": "manual"`, run `python tools/token_stats.py --render`, and its counters are deleted for good, since later scans never re-add an excluded id. Work on a sibling project that happened to start from this directory is excluded that way, so the same session is never counted in two repositories.

- A forked session or a side chat starts with a copy of its parent's history. Copied records keep the parent's session id, and a session counts only the records that carry its own, so each request is counted once.

- Rendering is a pure function of the ledger. Running the script twice with no new sessions produces no diff, and `python tools/token_stats.py --check` re-renders from the ledger and fails if the published files have drifted. CI runs that check on every push, which is the only part of this that can run off the developer's machine.

The ledger stores no absolute paths. Session ids are opaque, and the script refuses to write any string that looks like a filesystem location, so the file carries no drive letter, home directory, or user name.

The token counts are exact, because they are what the API metered. The cost is those counts at list prices. Everything under "Energy and water methodology" is an estimate.

## Cost estimate

The cost column prices each model's counters at Anthropic's first-party list prices per token class: input, cache writes at each of the two cache lifetimes, cache reads, and output. The price table sits at the top of `tools/token_stats.py` with the date it was read, and a model missing from it stops the render, so a new model cannot go unpriced.

It is an API-equivalent figure, a way to read the token counts in human terms. It is not what the work was billed, since most of it ran under a subscription. Fast mode and batch pricing are ignored, and Claude Haiku 5.5 is priced at its rate for prompts up to 100,000 tokens because the ledger holds no per-request prompt size.

## Energy and water methodology

Anthropic publishes no per-token energy figures, so the estimate chains public reference points with stated assumptions. Treat the result as order-of-magnitude.

**Step 1: reduce the token classes to one.** The API meters classes that cost very different amounts of compute: fresh input, cache writes at each of the two cache lifetimes, cache reads, and output. They fold into "weighted output-equivalent tokens" using Anthropic's standard price ratios as the compute proxy, since pricing is the closest public signal of relative serving cost. The table is fixed and applies to every model. Some newer models discount cache reads further, which the cost above follows and this table deliberately does not, so the energy estimate does not move when pricing does.

| Token class | Standard price relative to base input | Weight in output-equivalent tokens |
|---|---|---|
| Output | 5 | 1 |
| Input | 1 | 1/5 |
| Cache write (1 hour) | 2 | 2/5 |
| Cache write (5 minute) | 1.25 | 1/4 |
| Cache read | 0.1 | 1/50 |

Note the consequence: cache reads dominate the weighted total even at 2 percent weight, because agentic coding re-reads the growing conversation context on every call. That is real work, attention over the cached context, and should not be dropped.

**Step 2: energy per weighted token.** Public anchors: Google reported the median Gemini Apps text prompt at 0.24 Wh (Aug 2025 technical report), Epoch AI estimated roughly 0.3 Wh for a typical GPT-4o query, and Sam Altman quoted 0.34 Wh for an average ChatGPT query. A Microsoft study of inference at production scale ([Oviedo et al.](https://arxiv.org/abs/2509.20241), published in Joule in 2026) puts the median query to a frontier-scale model at 0.31 Wh, with an interquartile range of 0.16 to 0.60 Wh. A median chat prompt is a few hundred output-equivalent tokens, which lands those figures near 1 Wh per 1000 weighted tokens. The models used here are larger than what serves a median consumer prompt, so the central assumption is 2 Wh per 1000 weighted tokens, with 0.5 and 6 as low and high bounds. These constants sit at the top of `tools/token_stats.py`. Correct them as better data appears.

**Step 3: water per kWh.** Onsite datacenter cooling runs about 1.1 L/kWh, consistent with Google's reported fleet WUE and their 0.26 mL figure for the 0.24 Wh prompt above. Including the water footprint of electricity generation raises it to roughly 3 L/kWh on a typical US grid mix.

**Where the estimate is weakest.** Three simplifications carry most of the uncertainty.

- Cache reads are about 70 percent of the weighted total, and their weight comes from a price ratio. Public measurement work has not yet established what a cached prefix costs in energy.

- One energy rate covers every model. Measurement work models energy per token as a function of model size and treats input and output tokens separately, as in [Greenpixie's AI token methodology](https://arxiv.org/abs/2609.33965). That paper does not publish the per-model figures a size-aware rate would need.

- Measured energy per token varies several-fold with hardware and serving configuration, none of which is known here.

**What the estimate excludes:** model training, which is generally estimated to be small per query relative to inference at scale but is not zero, datacenter construction, the dev machine running Claude Code and the local builds, and the GPU time spent on the depth, lighting, and tracking model work this project exists for. It also cannot know Anthropic's actual serving efficiency, batching, or datacenter locations, which is why the range spans an order of magnitude.

## Why not an off-the-shelf impact library

[EcoLogits](https://github.com/genai-impact/ecologits) was evaluated for this. It wraps live provider SDK calls and attaches an impact estimate to each response, which is a good fit for an application calling a model API directly. It does not fit here: the usage being measured comes from Claude Code transcripts rather than from calls this repository makes, there is no offline entry point that accepts recorded token counts, and it reports energy and greenhouse gas rather than water. The arithmetic above is small enough to state in full, which also makes its assumptions easy to check and to correct.

<!-- TOKEN_STATS:BEGIN -->
Generated by `tools/token_stats.py` from `docs/ai-usage.json`, covering 153 sessions through 2026-12-29.

## Per-session usage

| Session | Dates | Models | API calls | Output | Cache read |
|---|---|---|---|---|---|
| ARKit streaming to MikanXR plan | 2026-07-12 to 2026-07-30 | claude-opus-5, claude-sonnet-5 | 2,766 | 2,381,531 | 1,281,281,484 |
| AngelScript vs Lua for Mikan | 2026-07-17 | claude-sonnet-5 | 5 | 1,799 | 179,616 |
| Sensor grain effect for CG compositing | 2026-07-17 | claude-sonnet-5 | 89 | 94,566 | 9,492,484 |
| Efficient Claude integration for MikanXR | 2026-07-18 | claude-sonnet-5 | 18 | 10,089 | 909,205 |
| Lua script HTTP endpoint registration | 2026-07-18 | claude-sonnet-5 | 270 | 222,891 | 45,431,122 |
| EditorWindow boilerplate refactoring | 2026-07-18 | claude-sonnet-5 | 31 | 21,707 | 3,178,012 |
| MCP server integration for MikanXR | 2026-07-22 | claude-sonnet-5 | 44 | 47,681 | 2,531,945 |
| DySample depth upsampling integration | 2026-07-25 to 2026-07-26 | claude-opus-4-8 | 413 | 465,090 | 124,537,340 |
| GStreamer event bus polling in MikanGStreamerVideoDevice | 2026-07-26 | claude-opus-4-8 | 74 | 68,142 | 8,041,655 |
| SteamVR device disconnection crash | 2026-07-26 | claude-opus-4-8 | 17 | 17,023 | 1,003,214 |
| Stencil alignment with natural features | 2026-07-27 | claude-opus-4-8 | 172 | 188,751 | 25,466,083 |
| Orthographic viewport and distance ruler | 2026-07-27 | claude-opus-4-8 | 283 | 286,166 | 69,661,824 |
| Light channel flashing in Unreal | 2026-07-27 | claude-opus-4-8 | 4 | 2,721 | 139,217 |
| MikanXR plugin request timeout handling | 2026-07-28 | claude-opus-4-8 | 59 | 91,292 | 7,807,160 |
| Doctor command | 2026-07-29 | claude-opus-4-8 | 11 | 16,111 | 659,186 |
| Mikan Claude documentation structure | 2026-08-03 | claude-fable-5 | 234 | 203,137 | 22,075,805 |
| V-RGBX CUDA device index error | 2026-08-20 to 2026-08-22 | claude-opus-5 | 483 | 394,118 | 202,001,155 |
| Depth-derived proxy geometry | 2026-08-22 to 2026-08-23 | claude-fable-5, claude-opus-5 | 405 | 413,662 | 156,858,320 |
| Depth-derived proxy geometry | 2026-08-22 | claude-fable-5, claude-opus-5 | 280 | 260,280 | 61,559,385 |
| Claude.md and reference docs review | 2026-08-23 | claude-opus-5 | 186 | 114,065 | 40,476,672 |
| Mikan automation server framework | 2026-08-23 | claude-fable-5, claude-opus-5 | 521 | 416,068 | 139,625,509 |
| Rendering order and line depth issues | 2026-08-25 | claude-fable-5 | 185 | 201,264 | 53,748,099 |
| MikanXR UI styling from MikanTrack | 2026-08-25 to 2026-08-26 | claude-fable-5, claude-opus-5, claude-sonnet-5 | 1,461 | 1,002,817 | 405,110,458 |
| 3D mesh generation for AR occlusion | 2026-08-25 to 2026-08-30 | claude-fable-5, claude-opus-5 | 119 | 162,599 | 25,002,129 |
| CompositorNodeGraph undo/redo support | 2026-08-26 to 2026-08-27 | claude-fable-5, claude-opus-5 | 652 | 679,670 | 330,111,098 |
| Fix CefShutdown ordering in App::shutdown | 2026-08-27 | claude-fable-5 | 28 | 15,538 | 1,768,221 |
| Spout logging window management | 2026-08-27 | claude-opus-5 | 143 | 78,634 | 22,165,034 |
| Lua component binding architecture | 2026-08-28 | claude-opus-5 | 16 | 9,632 | 1,374,637 |
| iPhone ARKit merge conflicts | 2026-08-28 | claude-opus-5 | 83 | 44,199 | 8,694,207 |
| List agents | 2026-08-28 to 2026-08-30 | claude-opus-5 | 1,599 | 1,278,581 | 822,545,213 |
| Project Outliner tree view panel | 2026-09-01 to 2026-09-03 | claude-fable-5, claude-opus-5 | 591 | 522,130 | 271,776,496 |
| MikanGStreamer shutdown crash | 2026-09-03 | claude-opus-5 | 53 | 40,416 | 5,099,965 |
| Project-level scripting refactor | 2026-09-03 | claude-fable-5-1, claude-opus-5, claude-sonnet-5 | 271 | 337,847 | 59,139,649 |
| Lua procedural light generation | 2026-09-04 to 2026-09-07 | claude-fable-5-1, claude-opus-5, claude-sonnet-5 | 1,144 | 1,077,907 | 338,762,427 |
| MikanXR_UEClientSource compositor rendering | 2026-09-06 | claude-fable-5-1, claude-opus-5 | 59 | 124,228 | 10,330,520 |
| MikanXR stencil model data fetch optimization | 2026-09-07 | claude-opus-5 | 251 | 150,108 | 59,424,531 |
| MikanXR cross-platform rendering | 2026-09-07 | claude-opus-5 | 24 | 25,638 | 2,022,014 |
| CEF browser window interactivity | 2026-09-07 to 2026-09-08 | claude-opus-5 | 637 | 414,758 | 296,648,741 |
| MikanXR camera position persistence | 2026-09-08 | claude-opus-5 | 272 | 145,965 | 72,989,508 |
| Fix missing CEF localization labels | 2026-09-08 | claude-opus-5 | 49 | 26,890 | 3,617,494 |
| QuadShape depth sorting in compositor | 2026-09-08 | claude-fable-5-1 | 108 | 91,524 | 18,501,042 |
| Node graph editor for materials | 2026-09-08 to 2026-09-10 | claude-fable-5-1, claude-opus-5 | 647 | 984,719 | 197,204,436 |
| Project outliner layout changes | 2026-09-10 to 2026-09-12 | claude-fable-5-1, claude-opus-5 | 260 | 307,805 | 87,869,814 |
| Project asset management system | 2026-09-12 to 2026-09-13 | claude-fable-5-1, claude-opus-5, claude-sonnet-5 | 719 | 736,874 | 169,164,630 |
| MikanXR energy/water usage badging | 2026-09-13 | claude-opus-5 | 92 | 71,886 | 12,649,567 |
| Localization contribution workflow | 2026-09-13 | claude-opus-5 | 228 | 142,145 | 49,805,181 |
| Component name prefixes standardization | 2026-09-13 to 2026-09-14 | claude-fable-5-1, claude-opus-5 | 477 | 374,480 | 121,260,677 |
| MikanXR crash dump handler | 2026-09-14 to 2026-09-15 | claude-fable-5-1, claude-opus-5 | 268 | 322,925 | 53,951,375 |
| Mikan automation server toggle | 2026-09-15 | claude-opus-5 | 165 | 67,121 | 26,463,080 |
| FileVideoSourceComponent with pose tracking | 2026-09-15 to 2026-09-16 | claude-fable-5-1, claude-opus-5 | 793 | 989,823 | 229,212,093 |
| Lua script reusability architecture | 2026-09-16 | claude-fable-5-1, claude-sonnet-5 | 299 | 465,899 | 54,262,826 |
| Stage transform space assumptions | 2026-09-16 to 2026-09-17 | claude-opus-5 | 208 | 106,400 | 53,168,441 |
| USB camera interaction issues | 2026-09-17 to 2026-09-18 | claude-opus-5 | 414 | 184,661 | 140,254,095 |
| Restore spout2 plugin and uassets | 2026-09-21 | claude-opus-5 | 13 | 6,547 | 658,740 |
| Scene rendering visibility in editor | 2026-09-21 | claude-opus-5 | 753 | 408,465 | 378,357,955 |
| Mikan frame capture queue and sync flag | 2026-09-21 to 2026-09-22 | claude-fable-5-1, claude-opus-5 | 254 | 313,647 | 81,340,191 |
| VSM vs CSM shadow maps in UE5 | 2026-09-21 | claude-opus-5 | 1 | 6,891 | 25,185 |
| Spout2 rendering thread ensure failure | 2026-09-22 to 2026-09-23 | claude-opus-5 | 27 | 18,823 | 1,652,831 |
| Unreal client render target resolution | 2026-09-24 to 2026-09-25 | claude-opus-5 | 633 | 367,100 | 322,232,141 |
| C++ reflection: refureku vs custom clang solution | 2026-09-24 to 2026-09-25 | claude-opus-5 | 450 | 318,161 | 177,917,729 |
| Light and set design resources | 2026-10-07 | claude-opus-5-5 | 1 | 2,248 | 25,317 |
| Stash, pull, and restore files | 2026-10-13 | claude-opus-5-5, claude-sonnet-5-5 | 28 | 6,560 | 1,567,655 |
| 3D mesh reconstruction from video | 2026-10-13 to 2026-10-14 | claude-fable-5-1, claude-opus-5-5 | 854 | 621,994 | 268,292,715 |
| Virtual shadow map performance in Unreal5 | 2026-10-13 to 2026-10-14 | claude-fable-5-1 | 2 | 6,290 | 80,202 |
| Captures implementation plan | 2026-10-15 | claude-fable-5-1 | 156 | 541,968 | 71,309,349 |
| TSDF depth mesh texture and bounds | 2026-10-15 | claude-fable-5-1, claude-opus-5-5 | 154 | 263,731 | 51,286,084 |
| MikanXR network discovery | 2026-10-15 | claude-opus-5-5, claude-sonnet-5-5 | 129 | 73,838 | 20,223,583 |
| GitHub Actions Ubuntu 26 migration | 2026-10-15 | claude-opus-5-5 | 7 | 2,520 | 401,929 |
| MikanClient API protocol design | 2026-10-16 to 2026-10-17 | claude-fable-5-1, claude-opus-5-5 | 254 | 128,860 | 37,029,641 |
| Mikan project switch crash | 2026-10-16 | claude-opus-5-5 | 37 | 16,661 | 4,040,036 |
| Stencil mesh GLB/texture fetching | 2026-10-17 to 2026-10-19 | claude-opus-5-5, claude-sonnet-5-5 | 409 | 271,764 | 135,395,956 |
| Still Camera recording stop button unresponsive | 2026-10-18 | claude-opus-5-5 | 18 | 6,006 | 1,243,513 |
| Session mode runtime switching PR | 2026-10-26 to 2026-10-27 | claude-fable-5-1 | 86 | 93,730 | 14,651,381 |
| UE5 performance drop on moving geometry | 2026-10-26 | claude-fable-5-1 | 2 | 6,597 | 56,378 |
| MikanARStreamer compositor output streaming | 2026-10-26 to 2026-10-27 | claude-fable-5-1, claude-opus-5-5 | 1,086 | 1,122,941 | 275,037,029 |
| Compositor graphs show video when no client renders | 2026-10-27 | claude-fable-5-1 | 57 | 60,219 | 11,081,627 |
| Update the Unreal and Unity clients to the JSON-RPC client API | 2026-10-27 | claude-fable-5-1 | 80 | 64,092 | 15,015,060 |
| MikanXR client API integration update | 2026-10-27 | claude-opus-5-5 | 350 | 200,472 | 110,977,733 |
| OpenRPC Inspector URL configuration | 2026-10-27 | claude-opus-5-5 | 19 | 6,851 | 1,356,912 |
| MikanXR_UE | 2026-10-27 to 2026-10-28 | claude-opus-5-5 | 225 | 125,532 | 49,528,380 |
| Silhouette masking with edge detection | 2026-10-28 | claude-opus-5-5 | 591 | 404,859 | 269,294,894 |
| iPhone occlusion coverage feedback | 2026-10-29 to 2026-10-30 | claude-opus-5-5 | 869 | 874,923 | 421,916,621 |
| iPhone occlusion coverage feedback | 2026-10-29 | claude-opus-5-5 | 131 | 179,147 | 35,318,939 |
| iPhone occlusion coverage feedback | 2026-10-29 | claude-opus-5-5 | 172 | 259,684 | 54,090,477 |
| Mikan FileVideoSourceSystem error | 2026-10-29 | claude-opus-5-5 | 61 | 20,517 | 6,009,657 |
| Real-time garbage matting with ML | 2026-10-29 to 2026-10-31 | claude-fable-5-1, claude-opus-5-5, claude-sonnet-5-5 | 1,101 | 1,286,869 | 299,886,589 |
| MikanStudio feature set discussion | 2026-10-30 to 2026-11-05 | claude-fable-5-1, claude-opus-5-5, claude-sonnet-5-5 | 4,207 | 4,632,809 | 743,557,289 |
| Matte sidecar file compression | 2026-10-30 | claude-opus-5-5 | 110 | 83,069 | 17,762,344 |
| HTTP compositor setup boilerplate | 2026-11-05 | claude-opus-5-5 | 32 | 11,718 | 2,680,170 |
| Compositor dockable window | 2026-11-05 to 2026-11-06 | claude-fable-5-1, claude-opus-5-5, claude-sonnet-5-5 | 728 | 525,448 | 124,171,733 |
| MikanXR client API integration with VRChat | 2026-11-06 | claude-fable-5-1 | 7 | 9,939 | 547,748 |
| Imguizmo integration plan | 2026-11-06 | claude-fable-5-1 | 250 | 304,351 | 46,792,887 |
| MikanXR prior works disclosure | 2026-11-07 | claude-opus-5-5 | 22 | 14,480 | 2,025,534 |
| Light-survival resolve decodes its fraction ahead of the sRGB target's encode | 2026-11-07 | claude-fable-5-1 | 68 | 88,363 | 15,556,376 |
| Live2D/VRM rendering with shadows in MikanXR | 2026-11-16 | claude-fable-5-2, claude-opus-5-5 | 112 | 62,735 | 13,201,395 |
| MikanTrack token usage metrics | 2026-11-17 to 2026-11-18 | claude-fable-5-2 | 64 | 69,467 | 11,952,715 |
| MikanXR script load error | 2026-11-21 to 2026-11-22 | claude-opus-5-5 | 166 | 78,496 | 26,738,171 |
| MikanXR: first release run | 2026-11-22 | claude-fable-5-2 | 78 | 32,692 | 8,628,325 |
| Weblate localization integration | 2026-11-23 to 2026-11-24 | claude-fable-5-2 | 194 | 150,411 | 31,068,539 |
| btw: how did I apply for the libre plan? | 2026-11-23 | claude-fable-5-2 | 1 | 415 | 212,940 |
| Weblate Libre plan request for MikanXR | 2026-11-23 to 2026-12-07 | claude-fable-5-2 | 211 | 138,334 | 42,421,873 |
| Skip docs folder in build checks | 2026-11-23 | claude-fable-5-2 | 25 | 10,614 | 2,050,722 |
| MikanXR component hierarchy refactor | 2026-11-26 to 2026-11-27 | claude-fable-5-2, claude-opus-5-5 | 622 | 519,885 | 243,322,502 |
| Pipeline UI for MikanXR | 2026-11-27 | claude-fable-5-2, claude-opus-5-5 | 551 | 410,835 | 109,638,489 |
| Mikan code quality review | 2026-11-28 to 2026-11-30 | claude-fable-5-2, claude-opus-5-5 | 960 | 705,662 | 246,185,506 |
| Linux MikanXR Spout2 replacement | 2026-11-29 | claude-fable-5-2 | 60 | 44,375 | 7,280,431 |
| macOS texture sharing alternatives | 2026-11-29 | claude-fable-5-2 | 1 | 2,336 | 38,649 |
| MikanTrack/MikanXR shared code extraction | 2026-11-29 to 2026-12-04 | claude-fable-5-2, claude-opus-5-5 | 961 | 852,419 | 257,176,939 |
| Tracy profiler integration in MikanXR | 2026-12-02 | claude-fable-5-2, claude-opus-5-5 | 135 | 118,003 | 22,056,131 |
| MikanXR remote testing on Linux | 2026-12-02 | claude-fable-5-2, claude-opus-5-5 | 257 | 162,071 | 64,974,129 |
| MikanXR code documentation tools | 2026-12-04 | claude-fable-5-2, claude-opus-5-5 | 205 | 181,300 | 48,676,811 |
| btw: how should doxygen be expected to be installed? Should this... | 2026-12-04 | claude-fable-5-2 | 6 | 3,727 | 970,871 |
| MikanXR Spout2 collaboration via VDO | 2026-12-05 to 2026-12-09 | claude-fable-5-2, claude-opus-5-5, claude-sonnet-5-5 | 3,242 | 3,021,680 | 857,980,708 |
| btw: Setting the TURN key environment variables | 2026-12-06 | claude-fable-5-2 | 1 | 319 | 284,155 |
| btw: Can you elaborate on this. This means in theory anyone that... | 2026-12-06 | claude-fable-5-2 | 1 | 1,952 | 700,965 |
| btw: I was noticing my MikanXR org settings on GitHub was using... | 2026-12-06 | claude-fable-5-2 | 4 | 2,328 | 3,240,265 |
| btw: Can you remind me again, with this new work, how would the... | 2026-12-06 to 2026-12-07 | claude-fable-5-2 | 4 | 4,023 | 270,248 |
| btw: Can you explain a bit more here about the trade offs betwee... | 2026-12-07 to 2026-12-08 | claude-fable-5-2 | 41 | 18,054 | 6,897,604 |
| btw: can you explain how the depth GPU atlasing works? It sounds... | 2026-12-08 | claude-fable-5-2 | 13 | 26,534 | 7,013,310 |
| btw: I don't have a PC that has an AMD GPU, but I do have a Stea... | 2026-12-08 | claude-fable-5-2 | 8 | 5,305 | 4,561,553 |
| Plan the tracked camera for remote clients | 2026-12-09 | claude-fable-5-2, claude-opus-5-5 | 428 | 393,928 | 79,469,321 |
| btw: I was trying to remember why the desktop VDO ninja desktop... | 2026-12-09 | claude-fable-5-2 | 2 | 652 | 1,170,464 |
| Plan preview stages for remote texture sources | 2026-12-09 | claude-fable-5-2, claude-opus-5-5 | 210 | 153,282 | 42,341,809 |
| MacOS port planning proposal | 2026-12-09 to 2026-12-11 | claude-fable-5-2, claude-opus-5-5 | 2,864 | 2,294,211 | 559,720,735 |
| btw: As part of the step 2 bundle work, should we make a new app... | 2026-12-09 | claude-fable-5-2 | 19 | 10,051 | 4,786,752 |
| MikanTap macOS port plan | 2026-12-11 to 2026-12-12 | claude-fable-5-2, claude-opus-5-5 | 775 | 709,357 | 159,508,232 |
| Rename Remote Spout source to Remote Shared | 2026-12-11 | claude-fable-5-2 | 93 | 47,692 | 16,660,233 |
| btw: Sudo command clarification | 2026-12-12 | claude-fable-5-2 | 1 | 1,181 | 41,705 |
| Mikan Blender plugin for character rendering | 2026-12-12 to 2026-12-17 | claude-fable-5-2, claude-opus-5-5, claude-sonnet-5-5 | 430 | 420,476 | 90,652,479 |
| Build Installer step necessity | 2026-12-12 | claude-fable-5-2 | 29 | 15,867 | 3,528,916 |
| Mikan Blender plugin for character rendering (fork) | 2026-12-13 to 2026-12-14 | claude-fable-5-2, claude-opus-5-5, claude-sonnet-5-5 | 3,342 | 2,833,685 | 626,735,175 |
| btw: SIFT tracking cleanup vs Blender camera tracking | 2026-12-13 | claude-fable-5-2 | 4 | 1,862 | 887,263 |
| Mikan Blender plugin for character rendering (fork 2) | 2026-12-13 | claude-fable-5-2 | 6 | 6,263 | 1,245,213 |
| Mikan Blender plugin for character rendering (fork 2) | 2026-12-14 to 2026-12-17 | claude-fable-5-2, claude-opus-5-5, claude-sonnet-5-5 | 7,340 | 6,025,096 | 1,482,629,495 |
| btw: Shadow buffer rendering cost | 2026-12-14 | claude-fable-5-2 | 1 | 1,282 | 259,601 |
| btw: Mikan Shot importer for Blender | 2026-12-14 | claude-fable-5-2 | 9 | 3,072 | 2,992,907 |
| btw: Occlusion matte in Blender | 2026-12-15 | claude-fable-5-2 | 5 | 3,084 | 1,124,190 |
| btw: Store it, show it later recommendation | 2026-12-16 | claude-fable-5-2 | 1 | 551 | 222,789 |
| MikanXR plan bible audit | 2026-12-16 | claude-opus-5-5 | 51 | 77,517 | 8,572,937 |
| Fix crash when switching projects during load | 2026-12-16 | claude-fable-5-2 | 121 | 112,377 | 27,759,567 |
| btw: Playback feature status | 2026-12-16 | claude-fable-5-2 | 12 | 5,849 | 2,457,500 |
| Shinjitai support in Mochiy Pop One | 2026-12-16 | claude-fable-5-2 | 5 | 5,104 | 427,140 |
| Chair rotation workflow | 2026-12-17 | claude-fable-5-2 | 381 | 350,396 | 92,233,433 |
| btw: Stencil to image alignment | 2026-12-17 | claude-fable-5-2 | 68 | 149,514 | 16,524,391 |
| btw: Camera intrinsics setup for test project | 2026-12-17 | claude-fable-5-2 | 9 | 7,062 | 1,683,310 |
| MikanXR wireframe rendering cleanup | 2026-12-17 to 2026-12-18 | claude-fable-5-2 | 120 | 138,331 | 30,689,750 |
| CAM_PRGS depth stencil geometry mismatch | 2026-12-20 to 2026-12-26 | claude-opus-5-5 | 117 | 55,442 | 21,440,697 |
| Debug OpenRPC schema assert on unsupported accessor type | 2026-12-26 | claude-opus-5-5 | 94 | 33,596 | 13,442,881 |
| SHP_SlidePanel electric blue glow effect | 2026-12-26 | claude-opus-5-6 | 18 | 23,461 | 3,854,734 |
| macOS build failures on GitHub Actions | 2026-12-27 to 2026-12-29 | claude-haiku-5-5, claude-opus-5-6 | 80 | 45,228 | 12,223,722 |
| Finish the macOS shared texture loopback fix | 2026-12-27 | claude-fable-5-2, claude-opus-5-6 | 33 | 19,071 | 4,684,089 |
| AI disclosure markup for MikanXR | 2026-12-28 to 2026-12-29 | claude-fable-5-2, claude-haiku-5-5 | 114 | 92,064 | 17,271,196 |
| MikanXR repository migration | 2026-12-29 | claude-opus-5-6 | 27 | 42,792 | 5,969,627 |

## Totals per model

| Model | API calls | Input | Cache write | Cache read | Output | Weighted | API-equiv. cost |
|---|---|---|---|---|---|---|---|
| claude-fable-5 | 2,282 | 10,513 | 8,304,398 | 687,609,210 | 2,301,629 | 19,176,684 | $959 |
| claude-fable-5-1 | 8,180 | 269,193 | 52,788,728 | 2,529,012,653 | 11,795,145 | 82,702,420 | $2,238 |
| claude-fable-5-2 | 11,727 | 26,480 | 45,743,887 | 3,074,631,533 | 11,299,714 | 89,981,961 | $1,754 |
| claude-haiku-5-5 | 10 | 24 | 85,545 | 121,650 | 13,886 | 37,710 | $0 |
| claude-opus-4-8 | 1,033 | 15,661 | 4,592,961 | 237,315,679 | 1,135,296 | 7,529,115 | $188 |
| claude-opus-5 | 10,243 | 33,906 | 37,530,399 | 3,691,470,762 | 7,069,446 | 94,726,225 | $2,368 |
| claude-opus-5-5 | 19,315 | 38,930 | 73,942,593 | 3,873,970,298 | 13,846,134 | 111,674,495 | $1,459 |
| claude-opus-5-6 | 123 | 314 | 887,606 | 22,052,422 | 107,074 | 903,227 | $14 |
| claude-sonnet-5 | 4,432 | 42,093 | 23,079,794 | 1,495,425,503 | 3,484,388 | 41,866,481 | $419 |
| claude-sonnet-5-5 | 501 | 1,008 | 2,296,023 | 16,557,090 | 311,313 | 1,220,679 | $11 |
| **total** | 57,846 | 438,122 | 249,251,934 | 15,628,166,800 | 51,364,025 | **449,819,001** | **$9,410** |

## Energy and water estimate

| Scenario | Wh per 1k weighted tokens | Energy | Water (onsite cooling) | Water (incl. generation) |
|---|---|---|---|---|
| low | 0.5 | 225 kWh | 247 L | 675 L |
| central | 2.0 | 900 kWh | 990 L | 2,699 L |
| high | 6.0 | 2,699 kWh | 2,969 L | 8,097 L |
<!-- TOKEN_STATS:END -->
