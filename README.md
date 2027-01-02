# RailwaySDK

Reusable C++ railway simulation SDK and Unreal Engine 5 development/test host. The separate, closed-source Selketalbahn Simulator (including the historic T1 / 187 001) is the first planned consumer, not a dependency of the SDK.

**Status (2027-01-02):** Builds 001–005 are functionally complete, with [open points](ROADMAP.md#open-points-of-001005). Build 006 RailwayEditor is merged except for deferred imagery (006.6) and automatic terrain conformance (006.9 B). Build 007 RailwayTurnouts is current: 007.1–007.3 merged; 007.4 in [draft PR #59](https://github.com/Nexuxscraft-Studio/RailwaySDK/pull/59), pending independent re-review and owner approval; 007.5–007.10 follow in order. There is no vehicle or physics simulation yet.

**Platforms:** Unreal Engine 5.9.0, native Linux x64 as the primary development environment (Kubuntu, Clang, Vulkan) and Windows x64 as a maintained target (MSVC, D3D12). First Linux editor build and manual track/terrain smoke checks were reported successful by the owner after three compatibility fixes; complete Linux and post-fix Windows validation are still pending. See [development setup and validation](Docs/DEVELOPMENT_SETUP.md).

## Getting started

1. Clone this repository and install Git LFS (`git lfs install`).
2. Read [AGENTS.md](AGENTS.md), [ARCHITECTURE.md](ARCHITECTURE.md), [ROADMAP.md](ROADMAP.md) and [BUILDLOG.md](BUILDLOG.md).
3. Build the `RailwaySDKEditor` target for your host platform with UE 5.9 (Linux/Clang or Win64/MSVC, C++20), then open `RailwaySDK.uproject`. Follow [platform-specific commands](Docs/DEVELOPMENT_SETUP.md). Do not commit generated IDE, build or cache files.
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
