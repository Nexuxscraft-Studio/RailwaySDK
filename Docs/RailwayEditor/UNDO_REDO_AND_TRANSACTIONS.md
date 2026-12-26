# RailwayEditor — undo, redo and transactions

Status: proposal (ED-P10); built for tracks in 006.7, see §6.

## 1. Classes of actions

| Action | Undo | How |
|---|---|---|
| edit of track, profile, cant, visual | yes | one `FScopedTransaction` when accepted, `Modify()` on the geometry asset |
| mouse move, hover, preview, camera, selection | no | not a change. Selection may use the engine's own selection undo only for actors |
| place or move the track actor | yes | normal actor transaction |
| split into two tracks | yes | one transaction, same or two assets |
| create assets | no | atomic writer with rollback (exists); journal of the wizard |
| Landscape generation, conformance | no | batch, saves packages, resets the undo buffer (exists); "remove" or "update" is the way back |
| import settings in the manifest | until the next plan or check | `Modify()` on the manifest. Settings and tile results are in the same asset, so an older undo would bring back old results. Plan, check and generation therefore close the undo history of the manifest |
| imagery on, opacity, source | no | user setting |
| token | no | — |

## 2. Rules

1. Exactly one transaction per finished action; its text names the action and the track.
2. No transaction is open while the mouse moves or while a worker runs. An aborted action leaves no entry.
3. Only authored data are transacted. Meshes, previews and render components are transient and non-transactional (exists in RailwayRendering).
4. After undo or redo the subsystem compares the alignment hash, rebuilds the changed range and checks the selection. IDs that no longer exist leave the selection.
5. Before a step that resets the undo buffer, the user is asked. After it, the menu says why Undo is empty.
6. While a generation is running, Undo is blocked with `UTransBuffer::SetUndoBarrier` before the first batch and removed afterwards; the panel says why. `FEditorUndoClient` cannot refuse an undo.
7. PIE: no editing.

## 3. Hook

Data assets get `PostEditUndo`; the subsystem also listens to `FEditorDelegates` / `GEditor->RegisterForUndo` (`FEditorUndoClient`). One place reacts, not every tab.

## 4. Several assets in one action

All assets are checked for write access and source control first, then changed in one transaction. If one cannot be changed, nothing changes.

## 5. Tests

Random sequence of 100 edits with undo and redo by hash; undo after save; undo after a map change (must be empty or harmless); cancel at every state of every tool; split over two assets; undo with a closed tab; undo while the preview is active cancels the preview first.

## 6. Tracks (006.7)

One undo step each: a confirmed segment, a segment with all its parallels and connections, delete, create or remove a section, connect, disconnect, name, construction of one or several tracks, Show Tracks. The step contains the geometry asset and the actors. Settings, mouse, preview and selection make no step.

After undo and redo the tracks are read again, IDs that no longer exist leave the selection, and a chain ends if its track is gone. A restored actor builds its meshes again.

Exception: the first geometry asset of a route is created outside the history. Undo leaves it empty and unsaved.

Tested: single, continuous and parallel segments, deletion, sections, connections, shared construction, refused steps (data and "changed" mark as before), undo of a deletion with visible meshes. Not tested: random sequences of 100 edits as proposed in §5.
