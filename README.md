# RailwaySDK

Reusable C++ railway simulation SDK and Unreal Engine 5 development/test host. The separate HSB Simulator (Selketalbahn, historic T1 / 187 001) is the first planned consumer, not a dependency of the SDK.

**Status:** Build 001 documentation and agent setup; no Unreal project, SDK code or validated simulation is present yet. Target: UE 5.9 as agreed, with exact installed version and compatible compiler to be verified locally.

## Getting started

1. Clone this repository and install Git LFS (`git lfs install`).
2. Read [AGENTS.md](AGENTS.md), [ARCHITECTURE.md](ARCHITECTURE.md), [ROADMAP.md](ROADMAP.md) and [BUILDLOG.md](BUILDLOG.md).
3. Create/import a blank C++ desktop project named RailwaySDK at the repository root, not in a nested duplicate folder. Keep existing Git history. Do not copy generated IDE/build/cache files.
4. Work on a feature branch, report real build/test evidence, and submit a PR for owner review.

The planned reusable plugin lives at `Plugins/RailwaySDK/`; the root Unreal project is only a development and test host. HSB content will live in its own project.

## Coding agents

Codex: `.codex/config.toml`, `.codex/agents/`; Claude Code: `CLAUDE.md`, `.claude/agents/`. Both follow the same [project rules](AGENTS.md) and [agent responsibilities](Docs/AGENT_ROLES.md). No credentials or model subscriptions are configured here.

This repository is public. Do not commit credentials, proprietary Unreal Engine source, unlicensed assets or restricted data. A software license has not yet been selected; public visibility is not an open-source license.

For Build 003.10 see [validation](Docs/RailwayTrack/FINAL_VALIDATION.md), [editor quickstart](Docs/RailwayTrack/EDITOR_QUICKSTART.md) and [benchmarks](Docs/RailwayTrack/BENCHMARKS.md).
