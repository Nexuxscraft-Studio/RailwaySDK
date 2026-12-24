# Review of Build 006.2 (workspace)

2026-12-24, one independent read-only QA review of the code. No critical finding. All points were fixed before the commit.

| # | Finding | Result |
|---|---|---|
| 1 | Position in the viewport kept the old origin after an edit | anchor is registered again on each change; test |
| 2 | Status text stayed in the wrong viewport after a change of the active viewport | follows the active viewport; **not tested** |
| 3 | `OpenRoute` could open the route of a level loaded in the same frame | explicit choice wins; test |
| 4 | Missing terrain data, sources and reference line only visible in the outliner | listed in the validation; test |
| 5 | Sublevel changes not noticed, wrong reason afterwards | level events are used, only valid anchors count; **not tested** |
| 6 | Automatic updates untested | new test `Railway.Editor.AutomaticUpdate` |
| 7 | Outline built up to three times per change | built once, not while a value is dragged |
| 8 | Collapsed rows opened again; "Go to" could stay invisible | state is kept; "Go to" clears the search and shows the panels |
| 9 | Missing null check at editor exit; validator could change the registry while it runs | fixed |
| 10 | Build log entry and status text missing | added |

Found by running the real editor, not by a review: the outliner was unreadable in a saved layout with a narrow left column, the status text covered the axis marker, and tools were ended past the engine context, which would have left viewport settings changed. All fixed.
