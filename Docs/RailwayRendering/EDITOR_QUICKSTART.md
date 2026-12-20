# RailwaySDK 004.2 im Unreal Editor ausprobieren

## Projekt beziehen und kompilieren

Den Editor schließen und PowerShell im vorhandenen Repository mit sauberem Arbeitsbaum öffnen. Für den Draft den Feature-Branch verwenden.

```powershell
git fetch origin
git switch feature/build004-02-rendering-foundation
git pull --ff-only origin feature/build004-02-rendering-foundation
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
3. Für Meterspur **Override Gauge** aktivieren und **Gauge Meters** auf **1,0 m** setzen. Alternativ **Override Gauge** ausschalten, `GaugeVariants` auswählen und **Gauge Variant** auf **1000 mm** stellen. Dort stehen auch 750, 1435 und 1668 mm zur Wahl.
4. **Override Gauge** für die ursprünglichen Presetwerte ausschalten. `Curve1km` zeigt einen Bogen mit Übergängen. Bei `GradeAndCant` entlang der Strecke den Wechsel der Steigung und die gegensinnige Überhöhung vergleichen. `SynthR60` kombiniert Bögen, Übergänge, Höhenprofil und Überhöhung auf 290 m.
5. Unter **Debug** mit **Draw Debug Geometry** die RailwayTrack-Referenz einblenden. Bei aktivem **Debug Only When Selected** den Actor ausgewählt lassen. Zum Prüfen der Meshes die Debugdarstellung wieder ausschalten.
6. **Copy Preset To Inline** übernimmt die aktuellen Werte in **Alignment** und wechselt **Source** auf **Inline**. Dabei werden vorherige Inline-Eingaben ersetzt. Die Geometrie lässt sich jetzt im Details-Panel bearbeiten.
7. Unter **Visual → Sampling** beispielsweise **Max Spacing** von 8 m auf 4 m reduzieren. **Auto Regenerate** aktualisiert die Vorschau bei Änderungen. Für manuelles Arbeiten die Option ausschalten und nach Änderungen **Regenerate** drücken. **Status** auf Fehler oder Warnungen prüfen. Bei einem Skalierungsfehler die Skalierung auf allen Achsen auf 1 setzen.
8. Das Testlevel unter eigenem Namen speichern, erneut öffnen und die Schienen prüfen. **Play** im Editor starten und die Vorschau aus der Nähe ansehen. Die beiden synthetischen Rechteckschienen haben keine Kollision. Für einen spielbaren Test einen separaten Boden verwenden. **Esc** beendet PIE.

Die Bezeichnungen orientieren sich an den englischen Property-Namen. Unreal kann je nach Sprache und Anzeigeeinstellung Leerzeichen und Übersetzungen verwenden. Das Level speichert die Eingaben. Die Meshes entstehen beim Laden erneut.
