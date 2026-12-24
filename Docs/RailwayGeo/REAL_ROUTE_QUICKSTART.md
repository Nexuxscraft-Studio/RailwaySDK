# Schnellanleitung: kleines Testgebiet mit echten DGM-Daten

Von der Route bis zum Testgleis auf echtem Gelände (Build 005.10). Die Schritte
wurden als automatisierte Editor-Tests ausgeführt.
**Status: Import und Geländeerzeugung (Schritte 1 bis 8) am 24.12.2026 vom Projektinhaber von Hand geprüft. Erneutes Öffnen und Testgleis stehen aus.**
Ausführliche Regeln: [TERRAIN_STREAMING_QUICKSTART](TERRAIN_STREAMING_QUICKSTART.md).

## Vorbereitung

- DGM-Dateien außerhalb von Projekt und Git ablegen. Welche Kacheln:
  [Datenanforderungen](SELKETALBAHN_DATA_REQUIREMENTS.md).
- *Editor Preferences > Plugins > Railway Geo Data*: einen Data Root auf diesen Ordner anlegen.
- Ein gespeichertes World-Partition-Level mit registriertem `RailwayRouteAnchor`
  ([EDITOR_QUICKSTART](EDITOR_QUICKSTART.md)).

## Ablauf

1. **Route auswählen:** den `RailwayRouteAnchor` im Level anklicken.
2. **KML importieren:** *Tools > Railway > Import Geo Vector Reference*. Route,
   Datei und Data Root wählen, Herkunft und Lizenz eintragen, *Probe*, dann
   *Import*. Bei WGS 84 zusätzlich *Accept WGS84/ETRS89 Approximation*.
   Es entsteht nur eine Referenzlinie, niemals ein Gleis.
3. **Korridor öffnen:** *Tools > Railway > Terrain Corridor...*, *Use Selected
   Anchor*, *New Manifest*. Unter *Reference* die importierte KML wählen.
4. **Breite einstellen:** *Half Width Meters* gilt je Seite. Standard 3000 m;
   für den Test 100 bis 300 m.
5. **Planen:** *Plan Tiles*. Das geht ohne DGM-Dateien.
6. **DGM wählen:** *Add DGM Folder...*. Anbieter, Lizenz und Quellenvermerk
   eintragen: `(c) GeoBasis-DE / LVermGeo ST`, `dl-de/by-2-0`. *Vertical Crs* auf
   EPSG 7837 (Normalhöhe) setzen, denn sie steht nicht in den geprüften Dateien.
7. **Abdeckung prüfen:** *Analyse Coverage*. Grün: vollständig, gelb: teilweise,
   rot: keine Daten. Danach *Estimate*.
8. **Erzeugen:** *Generate and Save...*. Unvollständige Kacheln werden abgelehnt.
   Bei sehr kleinen Dateien wie im Test: *No Data* auf *Skip Incomplete Blocks* und
   *Quads Per Section* auf 15 (Blöcke von 60 m). Mit vollständigen Kacheln 255 lassen.
9. **Speichern:** das Level einmal speichern.
10. **Neu öffnen:** ein anderes Level öffnen, dann wieder dieses.
11. **World Partition prüfen:** *Window > World Partition > World Partition Editor*.
    Bereich markieren und laden. Anker und Gleis bleiben auch ohne Gelände da.
12. **Testgleis:** siehe unten.

![Planer](Build005_10/plan_small.png)

## Testgleis platzieren

1. *Railway Track Preview Actor* in das Level ziehen.
2. Location und Rotation **genau vom RailwayRouteAnchor übernehmen** (Rechtsklick
   auf die Werte, *Copy*, *Paste*), Skalierung 1. Nicht frei verschieben: Die Lage
   kommt aus den Gleisdaten, sonst passen Gleis und Gelände nicht zusammen.
3. *Is Spatially Loaded* ausschalten.
4. *Source* auf *Inline*. Unter *Alignment* Startposition, Richtung, Elemente und
   Höhenpunkte in Metern im Route-Frame eintragen. Höhe = NHN-Höhe minus
   Ursprungshöhe der Route. *Gauge Meters* 1,0.
5. *Visual*: `DA_SYNTH_TrackVisual_1000_Ballast_Wood`.

![Testgleis](Build005_10/track_close.jpg)

Das Gleis passt sich dem Gelände nicht an. Ragt Gelände ins Gleisbett, senkt die
Ebene `RailwayConformance` es ab. Dafür braucht der Korridor unter *Trackbed
Footprint* eine JSON-Datei. Einen Export-Knopf gibt es noch nicht. Aufbau, Werte in
Metern:

```json
{"format":"RailwayTrackbedFootprint","version":1,"units":"m","frame":"route",
 "polyline":[[740,234,-15.5],[890,234,-18.4]],
 "leftHalfWidth":3.3,"rightHalfWidth":3.3,"undersideOffset":0.675,"sourceHash":"Test"}
```

`polyline` ist die Schienenoberkante und sollte 2 m über beide Gleisenden
hinausgehen. `undersideOffset` ist der Abstand bis zur Unterkante des Gleisbetts.
Aufgefüllt wird nichts: Unter einem Gleis über einer Senke bleibt ein Spalt.

## Wenn etwas nicht stimmt

| Beobachtung | Ursache |
|---|---|
| Alles rot | falscher Data Root oder Daten einer anderen Gegend |
| `Missing or conflicting CRS` | unter *Elevation data > Source Sets > Index [0] > Vertical Crs* alle fünf Felder setzen: `EPSG`, `7837`, `Vertical`, `Normal`, `Assigned by User` |
| `Incomplete or unsafe Provenance` | im selben Eintrag unter *Provenance* fehlt ein Pflichtfeld, oder ein Datum ist nicht `JJJJ-MM-TT` |
| Dateien erscheinen mehrfach | Ordner mehrfach hinzugefügt: überzählige *Source Sets* löschen |
| `No data root is selected` | Feld *Data Root* ist leer: Schlüssel eintragen, zum Beispiel `DGM1` |
| `The file entry is empty` | leere Zeile in der Dateiliste: Datei wählen oder Zeile löschen |
| `'...' is outside data root` | Datei liegt in einem anderen Ordner als der Data Root |
| `'...' was not found in data root` | Dateiname falsch oder Datei verschoben |
| *Generate* wird abgelehnt | Kachel unvollständig, Lizenz fehlt oder Quellen geändert: neu analysieren |
| Gleis liegt weit neben dem Gelände | Transform nicht vom Anker übernommen |
| Schwellen grau im Spiel | bekanntes fehlendes Material-Flag der Beispielmaterialien |
| Gelände fehlt im Editor | Region im World-Partition-Fenster laden |
