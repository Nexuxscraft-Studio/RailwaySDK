# Build 004.6 – Fertige Gleise im Editor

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

## 004.7 work in progress

For procedural rails, set Rail Tile Along Meters and Rail Tile Across Meters on the TrackVisual. Both default to 1 m. The existing extrusion computes the longitudinal phase from 3D reference distance before removing whole tiles at chunk boundaries. Keep arbitrary longitudinal rescaling out of the shader. Imported rails retain their own UV policy.

On a fastener definition, add an entry to Material Overrides using the static mesh material slot name. Select a material or material instance and regenerate the preview. Missing and empty entries inherit the mesh material. An unknown populated slot fails visual compilation. Distinct fastener definitions with overrides can add batches even if their material selections match. Empty Rail Mesh Materials entries on imported rails inherit the converted defaults.

The six examples listed above still use 004.6 materials. The screenshots above apply only to 004.6.
