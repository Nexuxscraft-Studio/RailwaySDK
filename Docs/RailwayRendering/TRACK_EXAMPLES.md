# Build 004.7 – Gleise im Editor

1. Git LFS laden, Editor neu starten und im Content Browser **Show Plugin Content** aktivieren.
2. **Railway Track Preview Actor** im beleuchteten Level auswählen oder platzieren. Die Skalierung bleibt bei 1. Unter **Visual** eines der folgenden Assets aus **RailwaySDK Content → Examples → Track → Visuals** zuweisen. Die vier Sichtbarkeitsschalter sind standardmäßig eingeschaltet.
3. **Regenerate** drücken. Die Statuszeile zeigt „Ready“ und den Assetnamen. Bei aktivierter automatischer Aktualisierung genügt das Zuweisen.
4. Die Trassierung bestimmt die Spurweite. Für den geraden Vergleich **Source = Preset**, **Preset = Gauge Variants**, **Override Gauge = aus** und die passende Spurweite einstellen. Für eine vorhandene Trassierung bleibt deren Spurweite erhalten.

Alle Namen liegen unter `/RailwaySDK/Examples/Track/Visuals/`. Der erste Test benötigt keine manuelle Materialzuweisung.

| Data Asset | Schiene | Schwelle | Bettung |
|---|---|---|---|
| DA_SYNTH_TrackVisual_1000_Ballast | Profil | Holz | Grau |
| DA_SYNTH_TrackVisual_1435_Ballast | Profil | Holz | Grau |
| DA_SYNTH_TrackVisual_1000_CustomRail | Import | Holz | Grau |
| DA_SYNTH_TrackVisual_1435_CustomRail | Import | Holz | Grau |
| DA_SYNTH_TrackVisual_1435_Slab | Profil | Beton | Betonplatte |
| DA_SYNTH_TrackVisual_1000_NoBed | Profil | Holz | Keine |
| DA_SYNTH_TrackVisual_1000_Ballast_Wood | Profil | Holz | Braun |
| DA_SYNTH_TrackVisual_1435_Ballast_Concrete | Profil | Beton | Grau |

## Eigene Materialien und Diagnose

Für eigene Varianten das Visual und die zu ändernden gemeinsamen Definitionen duplizieren, eindeutige Definition IDs vergeben und die Kopien verknüpfen. Unter **Rail Materials** stehen RunningBand, Steel (übriger Kopf), Web und Foot für das synthetische Profil bereit. Die letzten drei verwenden anfangs dieselbe rostige Instanz. Importierte Schienen verwenden **Rail Mesh Materials** mit den ursprünglichen Slotnamen. Ein leerer Eintrag behält das konvertierte Material bei. Das importierte Beispiel besitzt einen einzigen Stahlslot.

**Material Override** in der Schwelle ersetzt alle Slots. **Material Overrides** in der Befestigung ersetzt nur ausdrücklich belegte, vorhandene Slotnamen. **Materials** in der Bettung folgt der Reihenfolge der Regionen. Materialien und Material Instances sind zulässig.

**Rail Tile Along Meters** und **Rail Tile Across Meters** steuern die Profiltextur. Die Bettung besitzt eigene Kachellängen. Im TrackDistance-Modus ist die Länge im importierten Schienen-Asset maßgeblich. Für beliebige Maßstäbe die Meterwerte ändern. Nach dem Abzug ganzer Kacheln je Chunk erhalten nur ganzzahlige Wiederholungsfaktoren im Shader die Phase garantiert.

Unter **Debug** schaltet **Surface Debug** zwischen Off, UV (UV0-Phase) und Regions (UV1.x) um. Die Farben gelten für die erzeugten Schienen und die Bettung. Bei Importen entspricht UV1 dem Autorenkanal. **Debug Forced Lod** wählt mit −1 die automatische Umschaltung und mit 0, 1 oder 2 eine feste Stufe. Nach dem Test Off und −1 einstellen und regenerieren. Instanzmeshes nutzen ihre eigenen LODs.

[Validierung und Aufnahmen von 004.7](BUILD004_07_VALIDATION.md)

---

## Archiv 004.6 – damalige Materialien und Vergleichsaufnahmen

1. Nach dem Checkout mit Git LFS den UE-5.9-Editor neu starten. Im Content Browser unter Settings **Show Plugin Content** aktivieren. Unter **RailwaySDK Content → Examples → Track → Visuals** liegen die sechs fertigen Assets.
2. **Railway Track Preview Actor** im beleuchteten Level platzieren. Skalierung 1 beibehalten und etwa einen Meter Abstand zum Boden lassen, damit die Böschung sichtbar bleibt.
3. Unter Alignment **Source = Preset**, **Preset = Gauge Variants**, **Override Gauge = aus** und die Spurweite aus der Tabelle wählen.
4. Das Asset auf **Visual** ziehen. **Show Rails**, **Show Sleepers**, **Show Fasteners** und **Show Trackbed** eingeschaltet lassen. **Regenerate** drücken. Status zeigt Ready und den Assetnamen. Bei NoBed bleibt die Bettung absichtlich leer.

Alle Pfade beginnen mit `/RailwaySDK/Examples/Track/`. Die Namen verlinken die UE-Aufnahmen der 100-m-Geraden.

| Visuals/ | Gauge Variant | Schiene | Bettung |
|---|---|---|---|
| [DA_SYNTH_TrackVisual_1000_Ballast](TrackExamples/DA_SYNTH_TrackVisual_1000_Ballast.png) | 1000 mm | Profil | Schotter |
| [DA_SYNTH_TrackVisual_1435_Ballast](TrackExamples/DA_SYNTH_TrackVisual_1435_Ballast.png) | 1435 mm | Profil | Schotter |
| [DA_SYNTH_TrackVisual_1000_CustomRail](TrackExamples/DA_SYNTH_TrackVisual_1000_CustomRail.png) | 1000 mm | Import | Schotter |
| [DA_SYNTH_TrackVisual_1435_CustomRail](TrackExamples/DA_SYNTH_TrackVisual_1435_CustomRail.png) | 1435 mm | Import | Schotter |
| [DA_SYNTH_TrackVisual_1435_Slab](TrackExamples/DA_SYNTH_TrackVisual_1435_Slab.png) | 1435 mm | Profil | Platte |
| [DA_SYNTH_TrackVisual_1000_NoBed](TrackExamples/DA_SYNTH_TrackVisual_1000_NoBed.png) | 1000 mm | Profil | keine |

Die Zahl im Namen empfiehlt die Spurweite. Das Alignment bestimmt sie. Die beiden Ballast- und CustomRail-Paare verwenden je identische Einstellungen und dieselben Bauteile.

## Herkunft und Abmessungen

Aus den synthetischen Testbeständen 004.3–004.6 wurden passende Pakete im Editor übernommen und neu verknüpft. Die früheren /Game/Railway/Test-Pakete werden nicht benötigt. Die Visuals basieren auf SYNTH_Procedural und SYNTH_Custom. Das alte SYNTH_NoBed enthielt keine vollständige Schwellenbaugruppe. Flat und Asymmetric bleiben Testfälle.

| Plugin-Pfad relativ zum gemeinsamen Stamm | Grundlage und Funktion |
|---|---|
| Rails/DA_SYNTH_Profile | SYNTH_Profile, SyntheticRailA mit RunningBand und Steel |
| Rails/DA_SYNTH_Converted | SYNTH_Converted, nach dem Pfadwechsel mit dem SDK neu konvertiert |
| Meshes/SM_SYNTH_RailA | SYNTH_RailA, 2 m entlang +X, 100 mm hoch, 100 mm Fußbreite, Oberkante z = 0. Beide Schienenquellen haben 50 mm Kopfbreite in 14 mm Messtiefe. |
| Sleepers/DA_SYNTH_Sleeper und Meshes/SM_SYNTH_Sleeper | SYNTH_TieDef und SYNTH_Sleeper, quer 2 m × längs 220 mm × hoch 150 mm, Ursprung oben mittig, Raster 625 mm |
| Fasteners/DA_SYNTH_Clip und Meshes/SM_SYNTH_Clip | SYNTH_ClipDef und SYNTH_Clip, 146 × 258 × 56 mm (X/Y/Z), Ursprung unten am Sitz, Offset (0,0), eine Baugruppe je Schienenfuß |
| Trackbeds/DA_SYNTH_Ballast | SYNTH_Ballast, 3 m Krone, 75 mm Einbettung ab Schwellenunterkante, 500 mm Abfall über je 800 mm, Gesamtbreite 4,6 m |
| Trackbeds/DA_SYNTH_Slab | SYNTH_Slab, 2,6 m breit, bündig mit Schwellenunterkante |
| Materials/Guide, Materials/TemperedSteel, Materials/Zinc | Wiederverwendete Importmaterialien der Befestigung |
| Materials/MI_SYNTH_Crown, Materials/MI_SYNTH_Steel, Materials/MI_SYNTH_Timber, Materials/MI_SYNTH_Ballast, Materials/MI_SYNTH_Slab | Neue Farbvarianten von /Engine/BasicShapes/BasicShapeMaterial. Das Importmodell besitzt nur einen Stahlslot. |

## Nachweis unter UE 5.9 auf Windows

Nach dem Speichern in separaten Editorprozessen ohne die ursprünglichen Testpakete geprüft. DataValidation mit `-run=DataValidation -AssetPaths=/RailwaySDK/Examples/Track -NullRHI` erfasste 23 Assets, davon 12 im RailwayVisualValidator. Keine Fehler oder Warnungen.

`Scripts/Test-RenderGPU.ps1 -Editor UnrealEditor-Cmd.exe` mit dem Editor im PATH startet GPU- und PIE-Test. RR-GPU-01 platziert den nativen Actor, setzt Preset, Gauge Variant und Visual, ruft Regenerate auf und speichert unter Saved/RailwayGPU. Alle sechs Fälle erreichten Ready. Je 161 Schwellen und 322 Baugruppen lagen auf dem Sollraster bei z = −100 mm und seitlich bei 0 bzw. ±e/2 (Toleranz 0,1 mm). Die profilabhängige Bezugsbreite e betrug 1,050 bzw. 1,485 m (Importabweichung ca. 3 nm). RR-UE-PIE-01 bestand als separater allgemeiner Rauchtest.

Synthetische Anschauungsmodelle ohne reale Bauartfreigabe. Die Bettungen sind offene Oberflächen. Die Platte hat keine Unterseite. Die Tests verwenden die Editor-API und prüfen keine manuelle Mausbedienung oder paketierte Auslieferung.
