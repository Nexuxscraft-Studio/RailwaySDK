# Build 007.4 – unabhängiges Nachreview zu PR #59

**NO-GO für ca82238.** Der neue Stand behebt viele konkrete Fehler des [Erstreviews](BUILD007_04_CODEX_REVIEW.md). Der erfolgreiche Test H5Nested bestätigt zugleich, dass ein fehlgeschlagener SDK-Schritt die fremde äußere Transaktion abbricht. Damit ist die zugesicherte Atomarität nicht gegeben. Weitere Lücken betreffen den History-Fallback und die Prüfung unmittelbar vor dem Schreiben.

## Prüfstand

- Nexuxscraft-Studio/RailwaySDK, feature/build007-04-track-integration, Worktree B704 vor Beginn sauber. Lokaler HEAD, Remote-Branch und refs/pull/59/head per git ls-remote identisch auf `ca822387f46226aec2a80a109bac77247aa3935f`.
- Vorheriger Head `e2c3bcf6774baee2c73553410af67d3e1431dbc5`, Base `5db39e01d9b28bf6baae30c37beab0d1483c9b13` als Vorfahr bestätigt. Ein neuer Commit, 26 Dateien, 2159 Einfügungen, 345 Löschungen. git diff --check für Delta und Gesamt-PR ohne Befund.
- Geprüft wurden Korrekturbericht, Entscheidungen, geänderte Produkt- und Testpfade, lokale UE-5.9-Quellen sowie vorhandene Reports aus B704-Evidence. SDK-Zeilen relativ zu `Plugins/RailwaySDK/Source/RailwayEditor/Private/`, Engine-Zeilen relativ zu `Engine/Source/Editor/UnrealEd/Private/`. Das ursprüngliche Review bleibt als Bewertung des alten Stands erhalten.

## Befunde nach Schweregrad

Kein Critical-Befund. Zwei High- und drei Medium-Befunde. Die beiden ursprünglichen Low-Befunde sind erledigt. N1 ist durch ein Laufprotokoll belegt. N2–N5 sind statisch hergeleitete Gegenbeispiele und wurden nicht als UE-Tests ausgeführt.

### High N1 – Fehlgeschlagener innerer Schritt verwirft die äußere Transaktion (H5)

**Laufbeleg** in `f6-find2.log:2836–2841`. UE meldet „Canceling transaction partially is unsupported. Canceling Somebody else entirely.“ Direkt danach meldet das SDK, dass es die Actoren nicht wiederherstellen konnte. H5Nested endet als Success mit Warnung.

- `RailwayTrackEditStep.h:218–244` überspringt TakeBack bei ActiveCount ungleich 1. Restore ruft dennoch Transaction.Cancel() auf, auch bei Fehlern vor der Actor-Platzierung. Die Aussage im Kommentar, der äußere Schritt laufe weiter, trifft nicht zu.
- UE `ScopedTransaction.cpp:19–23,43–47` reicht den Startindex weiter. `EditorTransaction.cpp:1474–1522` setzt den verschachtelten Index auf null, verwirft den gesamten Eintrag und setzt ActiveCount zurück. Das entfernt auch die Undo-Aufzeichnung fremder Änderungen. Es gibt hier keine automatische Umkehr aller Änderungen des Aufrufers.
- `RailwayTurnoutFindingTests.cpp:594–617` erwartet die Fehlermeldung, vergleicht die Geometriedaten und führt später RestoreActors aus. Der Test prüft weder den Fortbestand der äußeren Transaktion noch die ursprüngliche Actor-Menge direkt nach dem Fehler. Ein später ergänzter zuvor fehlender Actor ist bereits eine Abweichung.

**Abnahme** H5Nested mit eigenem transaktionalem Objekt vor und nach dem verweigerten SDK-Aufruf erweitern. Sowohl einen frühen Finish-Fehler als auch den zweiten fehlgeschlagenen Spawn prüfen. Die äußere Transaktion muss aktiv bleiben und sich anschließend als ein Schritt rückgängig machen und wiederholen lassen. Sofort Actor-Identitäten, Fehlstellen, Anhänge und Dirty-Flags vergleichen. Falls der verschachtelte Fall nicht sicher unterstützt werden kann, vor Beginn der inneren Transaktion und vor jeder Mutation ablehnen. Keine erwartete Komplettstornierung als Erfolg werten.

### High N2 – Fallback sichert eine später betroffene zweite Route nicht (H1)

`RailwayTrackHistory.h:90–112,166–171,188–195,243–273`, UE `EditorTransaction.cpp:1721–1726`. Der erste abgelehnte Schritt behält seine Sicherung. Bei jedem weiteren Schritt überspringt OnBefore wegen IsWaiting die Sicherung vollständig. Pending erhält nur ID und Richtung. Wenn Redo nicht mehr möglich ist, enthält Data weiterhin nur die Assets der ersten betroffenen Route. Die Meldung behauptet dennoch, sämtliche Gleise und Weichen seien wiederhergestellt.

**Repro** Zwei getrennte Routen A und B mit geladenen Assets im selben Level. Zuerst B teilen, danach A teilen. Jeweils anschließend außerhalb der History eine Weiche im betreffenden Asset hinzufügen und Revision aktualisieren. Ohne Tick Undo für A und sofort UndoTransaction(false) für B ausführen. Die Engine entfernt die Redo-Einträge. Beim Settle kann die Kopie A retten, für B fehlt sie. Die zweite externe Weiche kann verloren bleiben. Den Fall zusätzlich mit normalem zweiten Undo und anschließendem neuen fremden Schritt prüfen.

**Abnahme** Beide Routen direkt nach Settle mit dem Zustand vor der Folge vergleichen, einschließlich ihrer Anschlüsse. Die erste Sicherung je neu betroffenem Asset muss erhalten bleiben. H1Stacked und H1OtherRoute testen diese Eigenschaften bisher getrennt (`RailwayTurnoutFindingTests.cpp:138–164,168–204`). Der bisherige Ein-Routen-Fall mit Licht ist behoben.

### Medium N3 – Alte Insert-Vorschau umgeht die neue Prüfung auf Mehrfachbelegung (H3/M1)

`RailwayTurnoutEditing.cpp:69–71,400–402,430–442,463–477`, `RailwayTrackEditing.cpp:352–365,410–417`, `RailwayTrackJointCheck.h:113–125`.

**Repro** Am Start eines Gleises mit genau einem passenden Nachbarn einen Einfügeplan für Station 0 erstellen. Danach außerhalb der History einen zweiten passenden Nachbarn mit eigener ConnectionId am selben Start anhängen, ersten Eintrag unverändert lassen und Revision aktualisieren. Der Index liefert weiterhin den ersten Partner. Ein frischer Plan wird durch WhyNotClear abgewiesen. Der alte Plan bleibt unverändert versiegelt und SameJoint sieht dieselbe erste Verbindung. MoveEnds überträgt beide Verbindungen auf Toe. WhyWorse akzeptiert dieselbe ID-Menge an einem beliebigen früher doppelt belegten Ende. Dadurch kann eine neue Weiche mit doppelt belegtem Toe entstehen.

**Abnahme** Beide Randrichtungen testen. Alte und frisch berechnete Pläne müssen bei dieser Mehrdeutigkeit vor dem Schreiben scheitern. Die bestehenden Tests H3Plan und InsertAtHalf ändern entweder den Plan selbst oder stellen den Defekt bereits vor der Planung her (`RailwayTurnoutFindingTests.cpp:318–380,679–689`).

### Medium N4 – Cache lässt eine neu hinzugekommene unlesbare Datei bis zum nächsten Scan durch (H4)

`RailwayContentFiles.cpp:8–16,28–39,54–57`, `RailwayTrackEditing.cpp:158–167,810–816`, `../Public/RailwayTrackEditing.h:165–171`. Die rekursive Suche schließt die ursprüngliche Ordnerlücke für bereits vorhandene unbekannte Dateien. CanChange fordert mit Reread(false) jedoch keinen aktuellen Scan an. Ein negativer Scan gilt für das Zwanzigfache seiner Laufzeit. 8 ms reine Scanzeit ergäben etwa 160 ms, bei großen Projekten entsprechend mehr. Es gibt keinen festen Höchstwert.

**Repro** In einer isolierten gespeicherten Teststrecke einen sauberen Scan durchführen. Innerhalb des Cachefensters eine neue, nicht registrierte synthetische Datei mit unlesbarem Header in Geometry ablegen und unmittelbar Split aufrufen, ohne vorheriges Reread(true). Mit erzwungenem Scan vergleichen. Der vorhandene Test erzwingt vor jedem Versuch einen Scan (`RailwayTurnoutFindingTests.cpp:411–429`). Für eine stabile Regression die Zeit kontrollieren. Auch ein fehlgeschlagener Verzeichnisdurchlauf wird derzeit nicht ausgewertet. Für die Schreibfreigabe muss ein unvollständiges oder veraltetes Ergebnis erkennbar sein. Die Entscheidung über ein Paketverzeichnis bleibt beim Owner.

### Medium N5 – Historischer Schritt kann eine neue Element-GUID-Kollision erzeugen (M1)

`RailwayTrackEditStep.h:133–144` prüft doppelte IDs bei normalen Änderungen. `RailwayTrackHistory.h:198–230` prüft bei unbekanntem Zustand Schema, Weichen und Anschlüsse. Die ID-Prüfung fehlt. `RailwayTrackJointCheck.h:62–70,97–126` enthält keine Element- oder Section-GUIDs.

**Repro** Zwei Geometrieassets derselben Route und eine unbeteiligte Weiche verwenden. In A per Apply die Element-ID g durch eine neue eindeutige ID ersetzen, ohne die Pose zu ändern. In B außerhalb der History die nun freie g einem Element geben und Revision aktualisieren. Undo des Schritts in A stellt g wieder her. B bleibt unverändert, alle Anschlüsse passen. Eine nachgelagerte Route Validation kann jetzt die doppelte g melden. Apply berührt nur die geänderten Assets (`RailwayTrackChanging.cpp:114–127`). Als Kontrolle denselben Konflikt direkt per Apply erzeugen, wie in `RailwayTurnoutFindingTests.cpp:636–645`.

**Abnahme** Die neue Kollision nach Undo und spiegelbildlich nach Redo verhindern. Bestehende unabhängige Schäden sollen weiterhin andere Arbeiten erlauben.

## Abgleich aller neun ursprünglichen Findings

| ID | Bewertung am neuen Head |
|---|---|
| H1 | Gestapelte Schritte mit verfügbarer Gegenoperation und Wechsel der offenen Route verbessert. N2 bleibt offen. |
| H2 | Ursprünglicher Fall behoben. Frische Zustände pro Schritt, komponentenweiser Vergleich mit Rundungsspielraum und Schutz bei fehlender Gegenseite in RailwayTrackJointCheck.h:19–60 und RailwayTrackChanging.cpp:52–78. H2Worse und H2History grün. |
| H3 | Fremde Route, geändertes Asset, fehlende Base und manipulierte Reste geschützt. RailwayTurnoutPlanSeal.h:10–79 und RailwayTurnoutEditing.cpp:419–442. N3 betrifft Änderungen außerhalb des Plans. Remove plant anhand der ID neu. Gaps.RemovePreview dokumentiert die weiterhin unverbindliche Vorschau. |
| H4 | Unterordner und andere gemountete Content-Ordner erfasst. N4 bleibt. Die pauschale Blockade bei unbekannten Dateien kann fremde Routen betreffen. |
| H5 | Eigenständige Actor-Rollbacks und verworfene Erstassets deutlich verbessert. N1 ist ein belegter Blocker. |
| M1 | Direkte Kollisionen, mehrdeutige Auswahl, halbe Verbindungen und mehrfach geschnittene Sections besser geschützt. N3 und N5 bleiben. |
| M2 | Behoben. RailwayTrackEditing.cpp:1058–1070 verweigert bei bConnect einen unpassenden gewählten Start vor der automatischen Partnersuche. M2Start prüft auch den absichtlich offenen Fall. |
| L1 | Behoben. EditCore/TrackGeometryEdit.cpp:1024 schützt auch SIZE_MAX und Listen unter zwei Elementen. |
| L2 | Behoben. RailwayTrackEditing.cpp:675–685 und RailwayTrackLaying.cpp:208–214,229,339 benennen Partner und Abhilfe. Die geänderte Textassertion in RailwayTrackEditingTests.cpp:332 folgt der gewünschten Meldung. Keine geometrische Toleranz wurde dafür geändert. |

Die zusätzlichen Rücklauf-, LowRail-, Teildefekt- und RemovePreview-Fälle sind grün. Der Rollback-Test setzt nach absichtlicher Planbeschädigung das Siegel neu, sodass er die späten Prüfungen weiterhin erreicht (RailwayTurnoutEditingTests.cpp:328). Die neuen Hilfen bleiben im Editor. Kein neues Dateischema und keine neue Runtime-Abhängigkeit im Delta. Die direkte Nutzung von TransBuffer-Interna macht den Vertrag mit der Engine-Version besonders wichtig.

## Nachweise und Grenzen

**Eigene Prüfung** Git-Abgleich, Diff, Quell- und Testanalyse, Abgleich mit UE-Quelltext sowie Auswertung der vorhandenen JSON-Reports und Logs. Kein eigener Build oder UE-Testlauf. Die neuen Gegenbeispiele benötigen zusätzliche Testfälle. Eine Wiederholung der unveränderten grünen Gruppen würde diese Lücken nicht schließen.

**Vorhandene Fremdläufe** unter B704-Evidence. r0-h1 enthält 8 Fehler bei 9 Fällen, r0-h23 6 bei 6, r0-h45 7 bei 8. r0-x1.log:2482–2493 zeigt die frühere Optional-Assertion bei InsertTurnout. r0-m1 enthält auch Fehler der frühen Rücklauftests. r1-gaps hat nur DamagedBranch rot, r1-h4 den Dateifall. Diese Läufe sind kein lückenloser Rotnachweis für jede spätere Testvariante.

| Lauf | Erfolg ohne / mit Warnung | Fehler |
|---|---:|---:|
| f6-find1 | 16 / 0 | 0 |
| f6-find2 | 24 / 1 | 0 |
| f6-files einschließlich H4Unreadable und H5SavedRoute | 30 / 6 | 0 |
| f6-turn | 9 / 1 | 0 |
| f6-edit | 37 / 1 | 0 |
| f6-core | 88 / 7 | 0 |
| f6-tools | 14 / 0 | 0 |
| f6-save | 7 / 2 | 1 |

Damit sind **43/43 TurnoutFindings** einschließlich der zwei Dateifälle erfolgreich gemeldet. Die einzige Warnung in f6-find2 betrifft N1. f6.log meldet Succeeded, f4-core-track.txt 0 failures, f4-core-turnout.txt 29/29. Die f6-Läufe liegen vor dem Commit. Keine durch den Hash verifizierte Identität der Binärdatei mit dem finalen Head.

**Terrain und Wizard.** f6-save scheitert an FlatTerrain beim Content-Vergleich. f6-savealone1–3 ergeben 10/10, 10/10 und 8/10. Profile.Terrain scheitert an einer TileCache-Dateioperation, TracksLeaveIt am bitgenauen Layervergleich nach Laden. Dieselben Fehlersymptome stehen in base-terrain1 und base-terrain2 im B703-Projekt. f6-terrain1–4 ergeben zusammen 12/12. Ein Auftreten ohne 007.4 ist damit plausibel belegt. Ursache und möglicher Einfluss auf die Häufigkeit bleiben offen. FlatTerrain bleibt ungeklärt. f4-flat1–4 enthalten jeweils die neun Wizard-Fälle in einer grünen Elfergruppe vor dem finalen Stand.

**Performance.** f6-files.log:2931,3174–3175 nennt 8,35 ms für die Suchschleife sowie bei 800 Weichen 2,98 ms Plan, 504,4 ms Insert, 605,1 ms Remove, 239,87 ms Routenvalidierung und 0,524 ms Index. Die im Korrekturbericht genannten 457/461 ms stammen aus einem früheren Lauf. Einzelmessungen in unterschiedlicher Umgebung belegen weder Beschleunigung noch Regression. Der Suchtest misst 20 Wiederholungen von Reread plus CanEdit. Große Content-Bestände, kalte Caches und die Dauer bis zur sicheren Erkennung einer Änderung sind nicht belegt.

**Nicht durchgeführt** D3D12, Editorfenster, manuelles Undo, neue NullRHI-Läufe, Shipping, Cook, Paketierung, Änderungen an Landschaft oder Nutzerdaten. Für das nächste Nachreview zuerst N1–N5 gezielt mit synthetischen Daten unter NullRHI absichern. Asset-schreibende Fälle seriell und isoliert ausführen.

## Entscheidung

**NO-GO.** N1 und N2 vor Merge beheben, N3–N5 gezielt absichern. TI-O2, TI-O3, E1–E5 und die Frage eines Paketverzeichnisses bleiben ausdrücklich offen. Keine Freigabe für Merge oder Build 007.5. Nur dieser Bericht wurde neu angelegt.
