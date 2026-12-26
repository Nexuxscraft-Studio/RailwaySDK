# RailwaySDK

Reusable C++ railway simulation SDK and Unreal Engine 5 development/test host. The separate HSB Simulator (Selketalbahn, historic T1 / 187 001) is the first planned consumer, not a dependency of the SDK.

**Status:** Builds 001–005 (Core, Definitions, Track, Rendering, Geo) are functionally complete, with [open points](ROADMAP.md#open-points-of-001005). Build 006 RailwayEditor is in progress: specification ([Docs/RailwayEditor](Docs/RailwayEditor/ARCHITECTURE.md)), workspace ([quickstart](Docs/RailwayEditor/WORKSPACE_QUICKSTART.md)), route wizard ([quickstart](Docs/RailwayEditor/WIZARD_QUICKSTART.md)), geodata import ([quickstart](Docs/RailwayEditor/GEODATA_QUICKSTART.md)) and terrain with light and sky ([quickstart](Docs/RailwayEditor/LANDSCAPE_QUICKSTART.md)). Target: Unreal Engine 5.9, Win64. There is no vehicle or physics simulation yet.

## Getting started

1. Clone this repository and install Git LFS (`git lfs install`).
2. Read [AGENTS.md](AGENTS.md), [ARCHITECTURE.md](ARCHITECTURE.md), [ROADMAP.md](ROADMAP.md) and [BUILDLOG.md](BUILDLOG.md).
3. Open `RailwaySDK.uproject` with UE 5.9 and build the `RailwaySDKEditor` target (Visual Studio 2022, C++20). Do not commit generated IDE, build or cache files.
4. Work on a feature branch, report real build/test evidence, and submit a PR for owner review.

The reusable plugin lives at `Plugins/RailwaySDK/`; the root Unreal project is only a development and test host. HSB content will live in its own project.

## Coding agents

Codex: `.codex/config.toml`, `.codex/agents/`; Claude Code: `CLAUDE.md`, `.claude/agents/`. Both follow the same [project rules](AGENTS.md) and [agent responsibilities](Docs/AGENT_ROLES.md). No credentials or model subscriptions are configured here.

This repository is public. Do not commit credentials, proprietary Unreal Engine source, unlicensed assets or restricted data.

## License

Geodata that you import keeps the licence of its provider; the MIT License does not cover it.

RailwaySDK is open source under the [MIT License](LICENSE). Third-party parts keep their own licences and copyright notices, see [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES.md). Unreal Engine is subject to the Unreal Engine EULA.

The Selketalbahn Simulator is a separate project. Its game content (route, vehicles, sounds, textures and other assets) is not part of this repository and is not covered by the MIT License of the SDK.

For Build 003.10 see [validation](Docs/RailwayTrack/FINAL_VALIDATION.md), [editor quickstart](Docs/RailwayTrack/EDITOR_QUICKSTART.md) and [benchmarks](Docs/RailwayTrack/BENCHMARKS.md).
