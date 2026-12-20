# RailwaySDK 004.4 im Unreal Editor ausprobieren

## Projekt beziehen und kompilieren

Den Editor schließen und PowerShell im vorhandenen Repository mit sauberem Arbeitsbaum öffnen. Für den Draft den Feature-Branch verwenden.

```powershell
git fetch origin
git switch feature/build004-04-production-rail-mesh
git pull --ff-only origin feature/build004-04-production-rail-mesh
```

Nach dem Merge erhältst du die Funktion über den aktuellen master.

```powershell
git fetch origin
git switch master
git pull --ff-only origin master
```

Mit installiertem UE 5.9 und MSVC für Windows x64 den Pfad zur Engine anpassen. Das Editor-Target kompiliert das Runtime-Modul RailwayRendering mit.

```powershell
$UE = 'X:\Pfad\zu\UE_5.9'
$Project = (Resolve-Path .\RailwaySDK.uproject).Path
& "$UE\Engine\Build\BatchFiles\Build.bat" RailwaySDKEditor Win64 Development "-Project=$Project" -WaitMutex
if ($LASTEXITCODE -ne 0) { throw 'Editor-Build fehlgeschlagen' }
& "$UE\Engine\Binaries\Win64\UnrealEditor.exe" $Project
```

## Zwei Schienen im Testlevel anzeigen

1. Ein neues, beleuchtetes Testlevel öffnen. Im Panel **Place Actors** nach **Railway Track Preview Actor** suchen und den Actor in die Szene ziehen. Die Skalierung bei (1, 1, 1) lassen. Bei einer Bodenplatte den Actor etwas anheben, damit die Schienen frei liegen.
2. Den Actor auswählen und im Viewport mit **F** fokussieren. Für den ersten Versuch unter **Railway → Alignment** die Quelle **Source** auf **Preset** und **Preset** auf `Straight100m` stellen. Unter **Visual** muss **Show Rails** aktiv sein. Die Schienen sind nur wenige Zentimeter breit. Für die Kontrolle dicht heranfliegen.
3. Für Meterspur **Override Gauge** aktivieren und **Gauge Meters** auf **1,0 m** setzen. Alternativ **Override Gauge** ausschalten, `GaugeVariants` auswählen und **Gauge Variant** auf **1000 mm** stellen. Dort stehen auch 750, 1435 und 1668 mm zur Wahl. Beide Wege berechnen die Überhöhungsbezugsbreite aus den Schienenmitten des gewählten Profils oder konvertierten Meshes. Nur die Vorschau ohne Visual verwendet dafür G + 65 mm. Bei Inline ohne Override bleibt die eingetragene Bezugsbreite erhalten.
4. **Override Gauge** für die ursprünglichen Presetwerte ausschalten. `Curve1km` zeigt einen Bogen mit Übergängen. Bei `GradeAndCant` entlang der Strecke den Wechsel der Steigung und die gegensinnige Überhöhung vergleichen. `SynthR60` kombiniert Bögen, Übergänge, Höhenprofil und Überhöhung auf 290 m.
5. Unter **Debug** mit **Draw Debug Geometry** die RailwayTrack-Referenz einblenden. Bei aktivem **Debug Only When Selected** den Actor ausgewählt lassen. Zum Prüfen der Meshes die Debugdarstellung wieder ausschalten.
6. **Copy Preset To Inline** übernimmt die aktuellen Werte in **Alignment** und wechselt **Source** auf **Inline**. Dabei werden vorherige Inline-Eingaben ersetzt. Die Geometrie lässt sich jetzt im Details-Panel bearbeiten.
7. Unter **Visual → Sampling** beispielsweise **Max Spacing** von 8 m auf 4 m reduzieren. **Auto Regenerate** aktualisiert die Vorschau bei Änderungen. Für manuelles Arbeiten die Option ausschalten und nach Änderungen **Regenerate** drücken. **Status** auf Fehler oder Warnungen prüfen. Bei einem Skalierungsfehler die Skalierung auf allen Achsen auf 1 setzen.
8. Das Testlevel unter eigenem Namen speichern, erneut öffnen und die Schienen prüfen. **Play** im Editor starten und die Vorschau aus der Nähe ansehen. Die beiden synthetischen Schienen haben keine Kollision. Für einen spielbaren Test einen separaten Boden verwenden. **Esc** beendet PIE.

Die Bezeichnungen orientieren sich an den englischen Property-Namen. Unreal kann je nach Sprache und Anzeigeeinstellung Leerzeichen und Übersetzungen verwenden. Das Level speichert die Eingaben. Die Meshes entstehen beim Laden erneut.

## Eigene Profile testen

1. Im Content Browser unter `/Game/Railway` über **Miscellaneous → Data Asset** eine `RailwayRailProfileDefinition` anlegen. Eine eindeutige `DefinitionId` und einen `DisplayName` setzen.
2. Das Asset speichern und über **Import Rail Profile (CSV/JSON)** die [synthetische CSV](Reference/SYNTH_RailA.csv) auswählen. Sie enthält nur LOD0. Weitere Regeln stehen in der [Importanleitung](PROFILE_IMPORT.md). Bei realen Daten in `Provenance` die synthetische Kennzeichnung entfernen und Quelle und Lizenz eintragen.
3. Für manuelle Eingabe zuerst `MaterialRegionNames` anlegen. Unter `Lods[0].Outline` die rechte Schiene gegen den Uhrzeigersinn in Metern eingeben. X zeigt nach außen, Y nach oben. Der Ursprung liegt auf der Lauffläche. Punkt 0 ist hart und wird am Ende nicht wiederholt. `MaterialRegion` indiziert das Material der ausgehenden Kante. Für LOD0 gilt `MaxDeviationMeters = 0`.
4. Im Kontextmenü **Validate Assets** ausführen. Für einen Negativtest zwei aufeinanderfolgende Punkte identisch setzen, erneut validieren und die Änderung rückgängig machen.
5. Eine `RailwayTrackVisualDefinition` mit eigener ID und Anzeigename anlegen und das Profil unter `RailProfile` auswählen. Zum synthetischen Test passen `RailInclinationRadians = 0.02499479361892016` und `SeatPadThicknessMeters = 0.005`. Optionale Assets sind `RailwaySleeperDefinition` mit Meshvarianten und positiven Nennmaßen, `RailwayFastenerDefinition` mit Mesh und Sitzversatz sowie `RailwayTrackbedDefinition` mit streng zunehmendem X in `TopSurface` und frei wählbarer Höhe. Bei Schwellen `SleeperSpacingMeters` setzen, im synthetischen Test 0.65.
6. In einer neuen Testkarte am Preview-Actor `SynthR60` wählen. Unter **Visual** die kombinierte Definition zuweisen und **Regenerate** drücken. Bei aktiver automatischer Aktualisierung wird die Vorschau nach Änderungen an referenzierten Definitionen beim nächsten Tick neu erzeugt. **Status** zeigt das kompilierte Asset oder den Fehlerpfad. Im Modus `ProceduralProfile` verwendet die Vorschau das kompilierte Profil für Abtastung und Extrusion. Bei `SynthR60` liegt die erste Chunk-Grenze bei etwa 200 m.
7. Assets und Testkarte speichern, schließen, neu öffnen und Referenzen prüfen. Ein leeres `Visual` verwendet bei Inline-Daten gegebenenfalls `Alignment.Track.VisualDefinition`, sonst die bisherige Vorschau. Die Editorprüfung ohne Alignment verwendet synthetisch G = 1 m, e = 1.05 m und Messtiefe 0.014 m. Die Vorschau prüft mit den tatsächlichen Alignment-Werten.

## Importierte 3D-Schienen testen

1. Für den Test ein **synthetisches** gerades Segment der rechten Schiene als FBX oder glTF importieren. Die beiden offenen Enden müssen deckungsgleich sein. X zeigt in Fahrtrichtung, Y nach außen und Z nach oben. Im Static Mesh Editor prüfen, ob der Import die Achsen oder die Länge verändert hat. Bei einem Meter Modelllänge erwartet Unreal 100 cm. Hinweise zur Vorbereitung stehen im [Authoring Guide](CUSTOM_RAIL_MESH_AUTHORING.md).
2. Unter `/Game/Railway` eine `RailwayRailMeshDefinition` mit eigener ID und Anzeigename anlegen. Unter **Conversion** das Static Mesh zuweisen, LOD 0 und die Modellachsen prüfen. Für Zentimeter gilt `SourceUnitsToMeters = 0.01`. Der Import benötigt kein **Allow CPU Access**.
3. Über **Detect** den Anker bestimmen oder `ReferencePointMeters` in Metern auf die Mitte der Lauffläche setzen. Bei einer schmalen oder stark gewölbten Schiene die Erkennungstiefe prüfen. **Convert** ausführen. In **Summary** die Segmentlänge, Materialnamen und Meldungen kontrollieren. Bei einem Fehler die Quelle oder Achsen korrigieren und erneut konvertieren. Nach einem Reimport ebenfalls neu konvertieren. Asset speichern und **Validate Assets** ausführen.
4. In der bisherigen `RailwayTrackVisualDefinition` das neue Asset unter `RailMesh` zuweisen und `RailGeometryMode` auf `CustomStaticMesh` stellen. Materialüberschreibungen verwenden die Slotnamen des Modells. Mit `ExactClip` und Phase 0 beginnen. Die Längsposition bezieht sich auf die räumliche Gleisachse. In Bögen dehnen sich äußere und stauchen sich innere Schienen.
5. Am Preview-Actor die Definition zuweisen und **Regenerate** drücken. Mit 1.000 mm Spurweite auf `Straight100m`, `Curve1km`, `GradeAndCant` und `SynthR60` die Übergänge aus der Nähe ansehen. Auf `ProceduralProfile` zurückschalten, regenerieren und die Lage der Fahrkanten vergleichen. Anschließend wieder `CustomStaticMesh` einstellen, die Assets speichern und nach erneutem Öffnen prüfen.

Dieser Ablauf beschreibt die manuelle Prüfung. Der jeweilige Teststand steht im [Buildlog](../../BUILDLOG.md).

Bei aktivierter Debuganzeige zeigt **Rail Mesh Cut Planes** die Abtastschnitte in Magenta, Segmentgrenzen in Orange und Chunk-Grenzen in Cyan. **Gauge Anchors** verbindet den Profilursprung mit dem Spurweitenmesspunkt. **Rail Mesh Source Frame** zeigt die drei Modellachsen am Anfang. **Rail Mesh Stretch Warnings** markiert gemeldete Stationen in Rot. Bei großen Strecken diese Anzeigen gezielt einschalten.

## 004.6 – Bettung einrichten

1. Im Content Browser eine RailwayTrackbedDefinition anlegen. Unter TopSurface die offene Oberkante von links nach rechts in Metern eintragen. X wächst streng, Y ist die Höhe. Die Breite ergibt sich aus den X-Werten. Ein Plateau mit zwei weiteren äußeren, tieferen Punkten bildet Schotterschultern und Böschungen. Links und rechts dürfen unterschiedliche Breiten und Neigungen haben.
2. Für die Auflage auf Schwellen Datum = SleeperBottom wählen. Y = 0 liegt an der Schwellenunterkante. Ein positiver Wert kleiner als die Schwellenhöhe bettet die Schwelle teilweise ein. Bei RunningSurface liegt Y = 0 an der Fahrfläche. Der vertikale Abstand zur Schwellenunterkante beträgt dann Auflagertiefe inklusive Zwischenlage plus Schwellenhöhe.
3. Für das Plateau Track wählen, für überhöhungsfreie Böschungsfüße Level. Beide folgen der Längsneigung. Für eine flache feste Fahrbahn genügen zwei Track-Punkte. MaterialRegion bestimmt den Slot für das jeweils nach rechts anschließende Segment. Die UV-Kachellängen in Metern einstellen.
4. Das Asset in RailwayTrackVisualDefinition unter Trackbed zuweisen. Ein leeres Feld deaktiviert die Bettung. Am RailwayTrackPreviewActor Visual zuweisen, Show Trackbed setzen und Regenerate drücken. Schienen, Schwellen und Befestigungen lassen sich einzeln einblenden. Bei Warnungen Auflage, Nennmaße und Bezugspunkte prüfen.

[Beispiele und Prüfergebnisse](BUILD004_06_VALIDATION.md)
