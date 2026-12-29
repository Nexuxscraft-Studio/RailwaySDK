# Build 006.10 – Layoutvorschlag

**Am 29.12.2026 vom Projektinhaber mit zwei Änderungen freigegeben** (W2):

1. Das Height Profile ist standardmäßig geschlossen, damit beim normalen Streckenbau möglichst viel Platz bleibt.
2. Apply und Cancel sind dauerhaft sichtbar, sobald eine unbestätigte Gleisänderung vorliegt.

Der geschätzte Anteil der 3D-Ansicht muss im echten Editor nachgemessen werden. **Gemessen: 50,0 % statt vorher rund 21 %, mit geöffnetem Height Profile 32,3 %** (Fenster 1926 × 1086, [Prüfbericht](../BUILD006_10_VALIDATION.md#room-for-the-3d-viewport-w5)).

Umsetzung von 1: Der ganze untere Bereich ist im Standardlayout geschlossen. Bliebe dort nur der Content Browser offen, wäre kein Platz gewonnen. Er ist über den *Content Drawer* von Unreal erreichbar, Route Validation über *Check Route*.
Umsetzung von 2: Eine Leiste in der 3D-Ansicht zeigt Vorschau, Fehlergrund, Apply und Cancel, auch wenn alle Railway-Fenster geschlossen sind.

## Bestand

- 6 Railway-Fenster. *Show Panels* öffnet immer alle sechs, auch die geschlossenen.
- 16 Werkzeuge in einer Zeile. Bei 1920 × 1080 passen *Show Tracks* und *Check Route* nicht mehr hinein.
- Drei Bereiche liegen unter der 3D-Ansicht: Height Profile, Content Browser, Route Validation.
- Die 3D-Ansicht hat rund 21 % des Bildschirms (ausgemessen in `Build006_08/03_HeightProfile.png`, 1920 × 1080: etwa 1308 × 327 Pixel). Vor dem Umbau wird im Editor nachgemessen.
- Doppelt in Height Profile und Route Properties: *Keep Heights / Keep Gradients*, *Split Track Here*, die Vorschau.

## Fenster: drei gemeinsame Bereiche

```text
+--------------------------------------------------------------------------------------+
| Route v | Lay Track  Select Track  Edit Track | (Finish  Cancel) | Check Route | Panels v |
+----------------+---------------------------------------------------+-----------------+
| Route Outliner |                                                   | Route Properties|
| Outliner       |                                                   | Track Placement |
|                |                    3D-Ansicht                     | Track Snapping  |
|                |                                                   | Details         |
|                +---------------------------------------------------+                 |
|                | Height Profile | Route Validation | Content Browser |                 |
+----------------+---------------------------------------------------+-----------------+
```

| Bereich | Tabs, das erste vorn |
|---|---|
| links | Route Outliner, Outliner (Unreal) |
| rechts | Route Properties, Track Placement, Track Snapping, Details (Unreal) |
| unten, zuerst geschlossen | Height Profile, Route Validation, Content Browser (Unreal) |

Jeder Tab bleibt einzeln verschiebbar, abdockbar und schließbar. *Construction Properties* wird kein eigenes Fenster, sondern die Gruppe *Construction* in Route Properties.

Geschätzter Anteil der 3D-Ansicht: rund 36 %, ohne den unteren Bereich rund 53 %.

## Toolbar

| Eintrag | Inhalt |
|---|---|
| *Route* (Menü) | New Route, Open Route, Import Geodata, Generate Landscape, Add Light and Sky, Show Missing Tracks (bisher *Show Tracks*), Close Route |
| direkt | Lay Track, Select Track, Edit Track |
| nur beim Verlegen sichtbar | Finish Track, Cancel Placement |
| direkt | Check Route |
| *Panels* (Menü) | je ein Haken für die sechs Fenster, Show All, Reset Railway Layout |

*Track Settings* und *Snapping* gehen im Menü *Panels* auf. Nachteil: *New Route* und *Open Route* brauchen einen Klick mehr.

## Verhalten

- Ein Werkzeug holt sein Fenster nur nach vorn, wenn es offen ist: Lay Track → Track Placement; Select Track und Edit Track → Route Properties. Geschlossenes bleibt geschlossen.
- *Check Route* und Schaltflächen, die ein Fenster nennen, öffnen dieses Fenster. Das ist ausdrücklich verlangt (W3). *Go to* in Route Validation öffnet nichts mehr.
- *Open Railway Workspace* öffnet alle Fenster nur beim ersten Mal, danach die zuletzt benutzten.

## Inhalt der Fenster

**Route Properties:** oben fest Auswahl, Vorschau, Fehlergrund, Apply, Cancel. Darunter zum Scrollen: Selection, Geometry, Elevation, Cant, Construction, Connections, Advanced. Offen sind zuerst nur Selection und Geometry.

**Track Placement:** *Snap to Terrain* steht als eigene Zeile ganz oben, mit dem Hinweis, dass sich das Landscape nie ändert.

**Track Snapping:** Gleisenden, Raster, Verbindung.

**Height Profile**, links neben der Zeichnung:

1. fest: Vorschau in Kurzform mit Apply, Cancel und Fehlergrund
2. *Selected Point*: immer sichtbar, ohne Auswahl mit Hinweis
3. *Heights from Terrain*: Grenzen und Suggest
4. *View*: Vertical Exaggeration, Terrain, Beside the Track; zuerst eingeklappt

*Whole Track* liegt in *View* und bleibt zusätzlich über F erreichbar.

## Was nur noch einmal vorkommt (L3)

| Element | Ort | Grund |
|---|---|---|
| Keep Heights / Keep Gradients | Route Properties | gilt für jede Änderung am Gleis |
| Split Track Here | Route Properties, Taste S | gehört zum markierten Ort, nicht zum Höhenprofil |
| Vorschau | Leiste in der 3D-Ansicht; ausführlich in Route Properties, Kurzform im Height Profile | die Leiste ist immer da; die Fenster können auf einem anderen Bildschirm liegen |

## Persönliches Layout

Unreal speichert Position, Größe, Docking und geschlossene Tabs selbst; das wird genutzt und mit einem Neustart geprüft.

Ein vorhandenes Layout wird **nie automatisch** umgestellt. Die neue Anordnung kommt nur über *Panels > Reset Railway Layout*, nach einer Rückfrage. Dabei wandern auch Outliner, Details und Content Browser. Die Unreal-Funktion zum Laden eines Layouts ist für Plugins nicht zugänglich; der technische Weg wird deshalb vor dem Einbau erprobt. Lassen sich die Unreal-Fenster nicht zuverlässig mit verschieben, werden nur die Railway-Fenster zurückgesetzt und das wird gemeldet.
