# RailwayEditor – Benutzerhandbuch (Build 006.10)

Strecken anlegen, Gleise verlegen und ändern, ohne zu programmieren. Die Bilder zeigen eine **synthetische** Teststrecke.

![Railway-Layout](Build006_10/01_Layout.png)

## Einmal einrichten

1. **Tools > Railway > Open Railway Workspace**. Der *Railway Mode* wird aktiv. Sind noch keine Railway-Fenster offen, erscheinen die vier üblichen: Route Outliner, Route Properties, Track Placement, Track Snapping.
2. **Panels > Reset Railway Layout...** ordnet die Fenster wie im Bild. Der Editor fragt vorher. Ihre bisherige Anordnung wird dabei ersetzt; zum Aufheben erst *No* wählen und **Window > Save Layout** benutzen.

Offene Fenster für New Route, Import Geodata oder Generate Landscape vorher schließen; sonst lehnt der Editor ab, damit keine Arbeit verloren geht.

Ohne den zweiten Schritt bleibt Ihre Anordnung, wie sie ist. Sie wird nie von selbst umgestellt.

## Werkzeugleiste

| Eintrag | Inhalt |
|---|---|
| **Route** | New Route, Open Route, Import Geodata, Generate Landscape, Add Light and Sky, Show Missing Tracks, Close Route |
| **Lay Track** | Gleis verlegen. Nur dabei erscheinen **Finish Track** und **Cancel Placement** |
| **Select Track** | Gleise, Stücke und Abschnitte auswählen |
| **Edit Track** | Auswahl mit Griffen, Zahlen oder im Höhenprofil ändern |
| **Check Route** | Prüft die Strecke und öffnet *Route Validation* |
| **Panels** | Jedes Fenster einzeln ein- und ausblenden, **Show All**, **Reset Railway Layout...** |

Eine graue Schaltfläche nennt ihren Grund, wenn der Mauszeiger darauf steht.

## Fenster

| Fenster | Wofür |
|---|---|
| Route Outliner | Teile der Strecke mit Suche; Doppelklick zeigt den Teil in der 3D-Ansicht |
| Route Properties | Werte der Auswahl. Oben steht immer, **was** ausgewählt ist: ganzes Gleis, Stück, Bereich oder mehrere |
| Track Placement | Werte für neues Gleis; ganz oben *Snap to Terrain* |
| Track Snapping | Einrasten an Gleisenden und am Raster, Verbinden |
| Height Profile | Höhen, Neigungen und Überhöhung; zuerst geschlossen |
| Route Validation | Probleme mit Ursache und nächstem Schritt; **Go to** wählt das Gleis aus und zeigt die Stelle |

- Ein Haken im Menü **Panels** heißt: Das Fenster ist offen. Liegt es hinter einem anderen Tab, holt der erste Klick es nach vorn, der zweite schließt es.
- Ein geschlossenes Fenster öffnet sich nicht von selbst. Nur *Check Route* und Schaltflächen, die ein Fenster nennen, öffnen es.
- Höhenprofil: **Panels > Height Profile**. Content Browser: *Content Drawer* unten links oder Strg + Leertaste.
- Position, Größe, Tabs und geschlossene Fenster merkt sich Unreal für Sie persönlich. In der Strecke steht davon nichts. Der *Railway Mode* selbst wird nach einem Neustart nicht wieder eingeschaltet; **Open Route** schaltet ihn ein.

## Eine Strecke bauen

1. **Route > New Route**: [Assistent](WIZARD_QUICKSTART.md). Oder **Route > Open Route**.
2. **Route > Import Geodata**: [Höhen und Bezugslinie](GEODATA_QUICKSTART.md). Eine KML-Linie ist nur zum Ansehen da. Sie erzeugt kein Gleis, und Gleise rasten nicht an ihr ein.
3. **Route > Generate Landscape** und **Add Light and Sky**: [Landschaft](LANDSCAPE_QUICKSTART.md).
4. **Lay Track**: [Gleise verlegen](TRACK_PLACEMENT_QUICKSTART.md).
5. **Edit Track**: [Gleise ändern und Höhenprofil](TRACK_GEOMETRY_EDITING_QUICKSTART.md).
6. Unter *Construction*: [Gleiskonstruktionen](TRACK_VISUALS_QUICKSTART.md).
7. **Check Route**, dann **Save All**.

## Änderungen übernehmen

Eine Änderung ist zuerst nur eine **Vorschau**. Solange sie offen ist, zeigt eine Leiste in der 3D-Ansicht **Apply** und **Cancel**, auch wenn alle Fenster geschlossen sind. Enter und Esc tun dasselbe.

![Vorschau mit Apply und Cancel in der 3D-Ansicht](Build006_10/02_BarInViewport.png)

Ist etwas nicht möglich, stehen dort Grund und Abhilfe. Das Gleis bleibt dann, wie es war; der Editor korrigiert nichts von selbst.

![Abgelehnte Änderung mit Grund](Build006_10/03_Refused.png)

## Route Properties

Die Gruppen sind *Selection*, *Geometry*, *Elevation*, *Cant*, *Construction*, *Connections* und *Advanced*. Offen sind zuerst nur die ersten beiden; der Editor merkt sich, was Sie aufklappen. Auswahl, Vorschau, Fehlergrund, **Apply** und **Cancel** bleiben oben stehen, auch beim Scrollen.

*A Click Selects* bestimmt, ob ein Klick in der Ansicht ein Stück, einen Abschnitt oder das ganze Gleis wählt.

![Bereich mit eigener Konstruktion](Build006_10/04_Construction.png)

## Height Profile

![Höhenprofil](Build006_10/05_HeightProfile.png)

| Gruppe | Inhalt |
|---|---|
| Selected Point | Höhe, Neigungen und Ausrundung des gewählten Punkts. Ohne Auswahl steht dort, wie man einen wählt |
| Heights from Terrain | **Suggest** schlägt Höhen nahe am Gelände vor, mit Ihren Grenzen |
| View | **Whole Track** (Taste F), *Vertical Exaggeration*, Gelände anzeigen; zuerst zugeklappt |

*Vertical Exaggeration* streckt nur das Bild. Herauszoomen geht bis zur doppelten Gleislänge. Das begrenzt nur die Ansicht; Neigungen und Radien sind frei. Müssen Höhendaten erst geladen werden, steht das im Fenster, und der Editor bleibt bedienbar.

## Gleis und Gelände

**Gleise verändern nie das Gelände.** Weder Verlegen noch Höhenprofil noch Speichern fasst ein Landscape an. *Snap to Terrain* legt nur die Klickpunkte des Gleises auf das Gelände; ausgeschaltet gilt die eingetragene Höhe.

Damm oder Einschnitt formen Sie selbst:

1. In den **Landscape Mode** wechseln und das Landscape unter dem Gleis wählen.
2. Als Edit Layer **Artist** wählen. `RailwayGenerated` und `RailwayConformance` bitte nicht bearbeiten.
3. Mit *Sculpt*, *Flatten* und *Smooth* formen, dann speichern.
4. Zurück in den *Railway Mode*.

Ändern Sie danach das Höhenprofil, bleibt Ihre Geländeform, wie sie ist. Das automatische Anpassen des Geländes ist zurückgestellt.

## Häufige Fragen

| Frage | Antwort |
|---|---|
| *Apply* ist grau | Der Grund steht daneben und im Tooltip |
| Eine Änderung mit *Both Ends Stay* wird abgelehnt | Unter *Geometry* festlegen, welche Seite sich bewegen darf |
| Kein Punkt im Höhenprofil gewählt | Punkt anklicken; Doppelklick setzt einen neuen |
| Überhöhung im kleinen Höhenprofil nicht zu sehen | Die Zeichnung hat eine eigene Bildlaufleiste |
| Während *Play* geht nichts | Dann ist die Strecke schreibgeschützt |
| Tasten | [EDITOR_KEYBOARD_SHORTCUTS](EDITOR_KEYBOARD_SHORTCUTS.md); gegenüber 006.9 unverändert |

## Handprüfung für die Abnahme

Bitte mit einer **Kopie** der Strecke, möglichst zuerst ohne die Anleitungen oben. Build 006.10 wurde am 29.12.2026 vom Projektinhaber abgenommen; [was dabei bestätigt wurde](BUILD006_10_VALIDATION.md#check-by-hand). Die Liste bleibt für spätere Prüfungen.

| Nr. | Tun | Erwartung |
|---|---|---|
| 1 | Editor starten, **Open Railway Workspace**, **Route > Open Route** | Strecke erscheint, Ihre Fensteranordnung ist unverändert |
| 2 | **Panels > Reset Railway Layout...**, bestätigen | Große 3D-Ansicht, Height Profile geschlossen |
| 3 | Im Menü **Panels** jedes Fenster einzeln schließen und öffnen | Die anderen bleiben, wie sie sind |
| 4 | Alles schließen, dann **Lay Track**, **Select Track**, **Edit Track** drücken | Nichts öffnet sich von selbst |
| 5 | Gerade und Bogen legen, *Snap to Terrain* aus und ein | Gleis wie erwartet, Gelände unverändert |
| 6 | **Edit Track**, Radius ziehen, alle Fenster geschlossen | **Apply** und **Cancel** in der Ansicht sichtbar |
| 7 | Etwas Unmögliches versuchen, zum Beispiel mit *Both Ends Stay* die Länge einer Geraden | Verständlicher Grund und was zu tun ist |
| 8 | Stück, mehrere Stücke, Bereich und ganzes Gleis wählen | Oben in Route Properties steht immer klar, was gilt; Ansicht, Outliner und Profil passen dazu |
| 9 | **Height Profile** öffnen, Punkt wählen, Höhe ändern, weit herauszoomen, **Whole Track** | Gleis geht nie verloren |
| 10 | *Vertical Exaggeration* ändern, Profil sehr niedrig ziehen | Name verständlich, Überhöhungsband erreichbar |
| 11 | **Suggest**, dann **Apply** | Vorschlag nur im Gleis, kein Stocken beim Laden der Höhen |
| 12 | Im Bereich eine andere Konstruktion wählen, **Make Own Copy** | Wie in 006.9 |
| 13 | Im Landscape Mode auf **Artist** formen, danach das Höhenprofil ändern | Geländeform bleibt |
| 14 | Split, Join, Reverse, mehrmals Strg+Z und Strg+Y | Alles passt zusammen |
| 15 | Fenster anders anordnen, **Save All**, Editor neu starten | Ihre Anordnung und die Strecke sind wieder da |
| 16 | **Play**, beenden | Gleis sichtbar |
| 17 | In der Ansicht ein beliebiges Objekt wählen, dann im **Height Profile** auf **Whole Track** klicken und **Entf** drücken | Das Objekt bleibt erhalten |
| 18 | Direkt nach einer Gleisänderung **Suggest** drücken | Vorschlag, oder der Hinweis, dass die Höhen noch gelesen werden |

Die Schritte 9 bis 11, 17 und 18 bitte besonders beachten: Der automatische Test dafür (`Change.Tour`) war unzuverlässig. Nach der Überarbeitung lief er achtmal hintereinander fehlerfrei.

Bitte bei Auffälligkeiten die Nummer, die Meldung und ein Bildschirmfoto notieren.
