# RailwayEditor — selecting track

Status: implemented in Build 006.7.

| Unit | Meaning |
|---|---|
| Segment | one straight, arc or clothoid |
| Section | named range of neighbouring segments of one track, made by the user |
| Track | continuous track without branches |

*Select Unit* in the window Track Snapping chooses what a click picks; with *Section* a click outside of every section picks the segment. The Route Outliner shows Tracks > sections > segments. Viewport and outliner share one selection.

**Mouse:** click, Ctrl + click, Shift + click (continuous range on one track; it starts at the last clicked or last selected item), rectangle, Esc. See [keys](EDITOR_KEYBOARD_SHORTCUTS.md).

**Section:** select neighbouring segments, press **Create Section**, type the name in Route Properties. Sections of a track do not overlap. **Remove Section** removes only the grouping. If a part of a section is deleted, the section shrinks to what is left.

**Route Properties** shows name, construction and values of the selection. Different values appear as *Multiple Values*. *Track Construction* set there changes all selected tracks in one undo step, or none if it does not fit one of them. Geometry values are read-only until 006.8.

Selecting track in the outliner or with Select Track brings Route Properties to the front, also if the clicked track was selected already. It does not while a chain is being laid, or if the panel is closed. After Finish it does, although Lay Track stays on.

A change of the construction only changes `FRailwayStoredTrack::Visual`. Alignment, IDs, connections, heights, cant and the cant reference width stay as they are.

Selected track is drawn in blue. Picking uses bounding boxes and takes the track nearest to the mouse ray within 2 % of the distance from the camera. A rectangle tests points on the track, about 25 m apart or closer in curves; a very short piece between two points can be missed.
