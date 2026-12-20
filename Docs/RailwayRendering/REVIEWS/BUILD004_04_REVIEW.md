# Build 004.4 implementation review

The project roles shared a working tree. Independent RailwayQA reviewed source changes separately from the implementers. Its second inspection found the four initial High findings addressed. QA did not run the suite. The lead ran the builds and tests in an isolated project copy.

| Area | Finding | Disposition |
|---|---|---|
| Rendering | One failed chunk destroyed other components | Accumulate local reports, retain valid meshes and skip failed intervals. |
| Deformation | Missing diagonal estimate after subdivision | Evaluate quarter points and angular-rate bound across triangle edges, report tolerance warnings. |
| Definitions and Editor | Incorrect crown could pass without a running-surface check | Validate top height and distance to outline. Runtime reports the installed running-surface mismatch. Artist overrides remain possible. |
| Track and Core | Hash omitted frame limits needed by mitres | Include both sides at endpoints. |
| Editor | Integer U period enforced for TrackDistance | Restrict that check to imported U. |
| Physics | Visual data influencing simulation | No such coupling found. RailwayTrack owns alignment queries. |
| Long routes | Coincident prefix stations and excessive budget estimates | Collapse coincident output rings within RailwayTrack station tolerance. Sweep source edge endpoints to count simultaneous crossings. |

Later benchmark, debug and automation changes were verified by the lead. A separate final cross-review of those changes is NOT RUN. See [validation](../BUILD004_04_VALIDATION.md) for remaining gates.
