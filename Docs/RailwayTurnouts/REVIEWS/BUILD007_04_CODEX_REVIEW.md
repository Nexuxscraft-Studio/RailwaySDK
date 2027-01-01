# Build 007.4 – unabhängiges Codex-Review zu PR #59

**NO-GO für den Merge.** Ein zweiter Engine-Undo kann die einzige Sicherung einer gerade abgelehnten Transaktion verwerfen. Ein bereits fehlerhafter Anschluss darf durch Apply weiter verschoben werden. Zudem kann ein alter freier Einfügeplan in einer anderen Strecke landen. Vor Freigabe sind insbesondere die Datenintegrität und die Wiederherstellung nach Fehlern nachzuweisen.

## Prüfstand und Methode

- Nexuxscraft-Studio/RailwaySDK, Branch `feature/build007-04-track-integration`, Worktree B704. Vor Beginn sauber. Lokaler HEAD, Remote-Branch und `refs/pull/59/head` laut `git ls-remote origin` identisch auf `e2c3bcf6774baee2c73553410af67d3e1431dbc5`.
- Vorgegebene Base `5db39e01d9b28bf6baae30c37beab0d1483c9b13` als gemeinsamer Vorfahr mit HEAD bestätigt. 34 geänderte Dateien, 3581 Einfügungen, 443 Löschungen. `git diff --check 5db39e01 HEAD` Exit 0.
- Grundlagen sind AGENTS.md, Architektur, Roadmap, Buildlog und die einschlägigen Abschnitte von IMPLEMENTATION_ROADMAP, TRACK_INTEGRATION (TI), DECISIONS, VALIDATION_AND_TESTS, Implementierungsbericht sowie Autorenreviews 007.3/4 und Codex-Nachreview 007.3. Abgleich mit Diff, Quelltext, Tests, lokaler UE-5.9-Implementierung und vorhandenen Laufprotokollen.
- Pfade ohne Präfix liegen unter `Plugins/RailwaySDK/Source/RailwayEditor/Private/`. T bezeichnet `RailwayTrack/Private/TrackUnreal/` unter demselben Source-Verzeichnis. Zeilen beziehen sich auf HEAD, historische Logzeilen auf den jeweiligen Lauf. Alle folgenden Reproduktionen sind statisch hergeleitete Testfälle, soweit kein Lauf ausdrücklich genannt ist.

## Critical

Kein Critical-Befund belegt. H1 kann im laufenden Editor Daten verlieren. Eine dauerhafte Überschreibung einer Nutzerdatei wurde weder provoziert noch beobachtet.

## High

### H1 – Zweites Undo verliert den ausstehenden Wiederherstellungszustand

`RailwayTrackHistory.h:85–106,123–143,166–191`, `RailwayTrackEditing.cpp:113–118,747–771`, UE 5.9 `UnrealEd/Private/EditorTransaction.cpp:1698–1732,1774–1776`.

UE ruft Before, Apply und den Abschluss-Callback synchron auf. Die Gegenoperation erfolgt später beim Tick oder vor CanChange. OnBefore leert Saved **vor** IsOurs. Refused und Saved existieren jeweils nur einmal. Die SDK-Sperre verhindert keinen zweiten Aufruf im TransBuffer.

1. Vor dem Split aus `RailwayTurnoutProtectionTests.cpp:212–243` einen unabhängigen Undo-Schritt z. B. für ein Licht anlegen. Nach dem Split wie in OldSteps außerhalb der History eine Weiche ergänzen.
2. Split rückgängig machen. Die Engine hat die Weiche bereits entfernt, das SDK merkt sich die Ablehnung. Ohne Tick oder SDK-Änderung sofort das Licht rückgängig machen.
3. Der zweite Before leert Saved und kehrt zurück. Der nächste Redo-Kontext gehört dem Licht. Settle findet weder die passende ID noch eine Kopie, löscht Refused und meldet trotzdem „Nothing was changed“. Analog mit zwei Redos testen. Bei einer zweiten Geometrietransaktion kann der Zwischenstand selbst zur neuen Sicherung werden.

Abnahmekriterium ist die Erhaltung des ursprünglichen Zustands einschließlich Actoren und History-Position auch bei gestapelten Engine-Aufrufen. OldSteps:232–243 und `RailwayTurnoutEditingTests.cpp:897–912` setzen jeweils dazwischen zurück. Zusätzlich prüft IsOurs nur Assets der gerade geöffneten Route. Bei Kontextwechsel mit erhaltener Engine-History fehlt der Nachweis für die alte Route.

### H2 – Bereits defekte Anschlüsse dürfen sich weiter verschlechtern

`RailwayTrackChanging.cpp:47–71,102–120`, `RailwayTrackEditing.cpp:656–673`, `RailwayTrackEditStep.h:136–150`, `RailwayTrackHistory.h:38–39,106,156–162`.

Beispiel mit zwei baubaren Seiten. Ein gerade angeschlossenes Gleis durch externe Änderung um 2 µm vom Toe trennen, Revision aktualisieren. Dann per Apply seine Startposition um einen weiteren Meter vom Toe weg verschieben. BrokenBy akzeptiert jeden bereits vorhandenen Fehler. Finish erkennt dieselbe ConnectionId und unveränderte Anzahl Mehrfachbelegungen. Der Meter zusätzlicher Schaden bleibt unbeanstandet. Der Sonderfall eines überhaupt nicht lesbaren Ports in Zeilen 52–61 greift hier nicht.

Zusätzlich leert CheckJoints nur den Zähler. FHistory übergibt die langlebige Map Broken ohne Reset. Einen Fehler mit ID J vor einem History-Schritt erfassen, J reparieren, dann einen unbekannten alten Schritt mit erneut gerissenem J und unveränderten Weichenarrays anwenden. Der historische Eintrag kann die erneute Beschädigung verdecken. Eine doppelte ConnectionId macht den Vergleich ebenfalls mehrdeutig. Gefordert ist der Vergleich konkreter Enden und ihres Zustands direkt vor dem Schritt. Unabhängige Arbeiten sollen möglich bleiben.

### H3 – Einfügeplan erlaubt falsche Zielroute und ungeprüften Verlust von Restgleisen

`../Public/RailwayTurnoutPlacement.h:27–45`, `RailwayTurnoutEditing.cpp:287–290,398–452`, `RailwayTrackEditStep.h:39–51,116–151`.

- Freie Weiche auf Strecke A planen, auf B mit gültigem Anchor und derselben verfügbaren Definition wechseln, alten Plan ausführen. Er enthält keine Routenidentität. Zeile 415 akzeptiert den freien Plan, TargetAsset wählt B. Bei kopierten, identischen Gleisdaten fehlt auch dem gleisgebundenen Plan eine Herkunftsprüfung.
- Einen gültigen Innenplan für ein offenes Gleis kopieren, Rests, EndAtFrom und EndAtTo leeren. Base und Request unverändert lassen. IsValid prüft nur Problems. Das alte Gleis wird komplett entfernt, es entstehen keine neuen Randanschlüsse, Finish sieht eine baubare freie Weiche. Auch die Stationsmeldungen können auf verschwundene Reste zeigen. Bei bloßem Zurücksetzen von Base droht stattdessen der Zugriff auf ein leeres Optional in Zeile 418. Dieses zweite Szenario setzt einen veränderten C++-Plan voraus. Der Rollback-Test behandelt solche Eingaben ausdrücklich als Prüfgegenstand.
- Die sechs normalen Veraltungsfälle sind sinnvoll abgedeckt (`RailwayTurnoutEditingTests.cpp:474–492`). Bei Remove wird ausschließlich die ID übergeben und neu geplant (`RailwayTurnoutEditing.cpp:458–475,615–627`). Damit wird kein alter Remove-Plan geschrieben. Eine inzwischen geänderte Vorschau wird auch nicht als solche abgewiesen. Nach Vorschau einen Nachbarn trennen und entfernen, dann neues Ergebnis mit der vorherigen Vorschau vergleichen. Vor einer verbindlichen Vorschau muss geklärt sein, ob das zulässig ist.

### H4 – Unlesbare Geometrie außerhalb des direkten Streckenordners kann fehlen

`RailwayTrackEditing.cpp:152–196,738–771`, `RailwayTurnoutProtectionTests.cpp:153–192`.

Registry-Einträge mit bekannter eigener oder unbekannter Route werden geprüft. Bei völlig verlorenem Header bleiben eine nicht rekursive Suche neben der Route und geladene Track-Actor-Referenzen. Ein reines Weichenasset hat keinen solchen Actor. Beispiel in isolierter Kopie mit einer Weiche im Unterordner Geometry und Verbindung zu einem Gleis im Hauptordner. Der Anschluss liegt bei der Weiche. Mit unlesbarem Header, ohne Registry-Eintrag, geladenes Paket oder Actor neu öffnen. Das Gleis erscheint frei und kann erneut belegt werden. Nach Wiederherstellung des Assets droht Doppelbelegung. Der Test erlaubt die Bearbeitung nach Entfernen des letzten Actor-Hinweises ausdrücklich. Umgekehrt kann eine fremde unklassifizierbare Datei im selben Ordner blockieren.

Die Erkennung ist ohne Zuordnungsnachweis unvollständig. Vor Entsperrung braucht es eine belastbare Liste erwarteter Pakete oder eine ausdrücklich festgelegte und durchgesetzte Ablageregel. Ein rekursiver Scan allein löst die Eigentumsfrage nicht.

### H5 – Fehler nach Actor-Änderungen sind nicht vollständig rückrollbar

`RailwayTrackEditing.cpp:774–805,836–896`, `RailwayTrackEditStep.h:26–37,151–179`, `RailwayTurnoutEditing.cpp:426–432`.

Die vier Arrays und der vorherige Dirty-Zustand der berührten Geometriepakete werden gesichert. Nach Beginn der Platzierung wird beim Fehler nur PlaceActors erneut auf dem zurückgesetzten Modell aufgerufen. Dessen Ergebnis wird verworfen. Actor-Identität, ursprüngliche Fehlstellen, Labels, Attachments und Dirty-Flags externer Actor- und Levelpakete fehlen im Backup. Destroy und Attach werden nicht auf Erfolg geprüft.

Repro für einen gezielten Fehlertest in einer separaten Testwelt. Vorher fehlt ein Track-Actor. Beim Split den ersten Spawn gelingen und den zweiten scheitern lassen. Nach Restore kann der vorher fehlende Actor vorhanden bleiben. Alternativ einen überzähligen Actor vor dem Spawn entfernen lassen und dessen Identität vergleichen. Auch ein zweiter Platzierungsfehler darf nicht still bleiben. `RailwayTurnoutEditingTests.cpp:502–524` scheitert vor diesen Actor-Schritten und prüft primär Anzahl und Paket A. Zusätzlich erzeugt die erste freie Platzierung vor FEdit ein registriertes, dirty markiertes Asset. Bei Ablehnung nach diesem Punkt bleibt es leer zurück. Dieses ausdrücklich dokumentierte Verhalten von TargetAsset ist eine weitere Grenze der Atomarität.

## Medium

### M1 – GUID- und Belegungsprüfung ist keine vollständige Schreibsperre

`RailwayTrackEditing.cpp:270–305,656–673,1493–1515`, `RailwayTrackEditStep.h:116–150`, `T/RailwayTrackJoints.cpp:35–58`, `T/RailwayTrackGeometryDefinition.cpp:230–240`.

Twice schützt vorhandene Segment-, Weichen- und Pfadnamen. Elements.Add kann identische Element-GUIDs überschreiben. Die separate Validierung diagnostiziert Konflikte, Finish führt diese Prüfung nicht vollständig aus. Test mit zwei getrennten Assets und je einem gültigen Gleis. Per Apply einem Element die GUID des anderen geben, alle Posen beibehalten, danach Route Validation und Elementauswahl prüfen. Auch eine neue Kollision zwischen Pfad und Fremdgleis im veränderbaren Insert-Plan testen. Gleich viele Doppelbelegungen an anderen Enden passieren den bloßen Summenvergleich.

Ein konkreter beschädigter Datensatz mit A=Toe, Track=None und leerem B wird von ForEachJoint ausgelassen. Ein weiteres passendes Gleis kann dadurch per Connect an A gebunden werden, während der ungültige Eintrag bestehen bleibt. Der Index nimmt bei mehreren Partnern nur den ersten. Bei zwei vollständigen Toe-Verbindungen wählt Remove einen Nachbarn und entfernt über MoveEnds auch die zweite Verbindung ohne eigene Konfliktmeldung (`RailwayTurnoutEditing.cpp:481–490,537–551,635–649`). Vor einer mehrdeutigen Entfernung explizit trennen lassen. Der Test Limits:981–990 prüft nur das gewollte Entfernen beider durch Disconnect.

### M2 – Namentlich gewählter Startport kann beim Verlegen übergangen werden

`RailwayTrackLaying.cpp:578–586`, `RailwayTrackEditing.cpp:931–943,998–1003,635–645`. Mit bConnect einen gültigen Entwurf ab Port P vorbereiten. P vor Commit belegen, ein weiteres passendes Ende Q am selben Ort offen lassen. LookAt findet P weiterhin. Bei negativem WhyNotConnected entfällt die explizite Verbindung kommentarlos. OpenPairs kann Q wählen oder den Start offen lassen. Über den Commit-Einstieg testen, auch wenn das Werkzeug manche Vorschauen vorher verwirft. TI §5.2 fordert den expliziten Start am gewählten Port.

## Low

- **L1** `EditCore/TrackGeometryEdit.cpp:1024–1025`. Bei Index=SIZE_MAX läuft Index+1 auf null über. Für nichtleere Eingabe folgt ein ungültiger Zugriff. Mit ungültigem Index im Core-Test prüfen. Der derzeitige interne Aufrufer verwendet die letzte Position eines gebauten Gleises.
- **L2** `RailwayTrackEditing.cpp:621` kündigt Weichen weiterhin als zukünftig an. An einem belegten Port Connect versuchen. Die Meldung sollte den belegten Anschluss benennen.

## Architektur und fachliche Prüfung

- `../RailwayEditor.Build.cs:10–12` macht RailwayDefinitions und RailwayTurnouts wegen der öffentlichen Typen in `../Public/RailwayTurnoutPlacement.h:3–24` öffentlich. RailwayTrack bleibt ohne Rückabhängigkeit zu RailwayTurnouts. EditCore bleibt UE-frei, in SI und mit eigener Gleismathematik. Die neue Indexierung sitzt im Runtime-Modul. Keine Vorwegnahme von Rendering oder Netzsimulation.
- **CutInterval** in `EditCore/TrackGeometryEdit.cpp:878–896,923–973` verwendet dieselben Schnittgrenzen wie Split und schneidet aus dem einmal bereinigten Original. Für gültige Eingabe ergeben die Längen a, b−a, L−b zusammen L. Die Maps beziehen sich auf die tatsächlichen lokalen Endstationen. Randfang 1 µm, Mindeststück 1 mm und Abstand zu Rampen bzw. vertikalen Kurven werden vor dem Ausschneiden geprüft. Bei zwei Schnitten im selben Element behält der vordere Rest die ID, Mitte und hinterer Rest bekommen neue. Bei Schnitt nur am Anfang bleibt die geteilte ID hinten. Ganze Elemente wandern unverändert. Kein mathematischer Fehler im regulären Schnitt gefunden. `Tests/TrackGeometryEditCases.inl:764–843` vergleicht gebaute Teilstücke mit dem Original, Grenzwerte, Map-Abdeckung und Eindeutigkeit. Numerische Stichproben sind kein Beweis für alle Koordinaten.
- **Platzierung** in `RailwayTurnoutEditing.cpp:171–175,205–276,293–346,372–395`. Vorwärts beginnt das Intervall bei Toe, rückwärts bei Toe minus Durchgangslänge. Nur der Pfad wird umgedreht. Hand bleibt relativ zu Toe. Innen, Anfang, Ende, Vollersatz, Verlängerung über offene Enden und reines Berühren sind getrennt behandelt. Kurven, Überhöhung und wechselnde Steigung im Intervall werden abgewiesen. Beim Vollersatz bleibt kein altes Track-Objekt, Remove ohne Nachbarn erzeugt eine neue Track-ID. Somit keine allgemeine ID-Rundreise für C03. Nur Undo stellt die ursprüngliche Identität sicher. Bei bestehenden Resten behält der erste die ID. Track, Rule, Spurweite, Messhöhe und Referenzbreite werden übernommen. `RailwayTrackChangeTools.h:28–51` dreht Section-Grenzen und vergibt für die zweite Hälfte eine neue Section-ID. Stationsmeldungen nennen den Pfad zuerst, danach die Reste. `RailwayTrackRange.cpp:190–203` verwirft Pfadziele.
- **Anschlüsse** in `RailwayTrackEditing.cpp:374–394,583–624` vergleichen alle verfügbaren Zustände einschließlich Breite und Pivot bei Überhöhung am Port. `RailwayTrackEditStep.h:39–109` verschiebt Verbindungen mit ID zwischen den Arrays und legt Portverbindungen bei A ab. Bei nur teilweise baubaren Pfaden können noch einzelne PortStates existieren (`RailwayTrackEditing.cpp:313–317,388–394`). LookAt prüft Problems nicht. Deshalb auch einen defekten Abzweig mit weiterhin lesbarem Toe testen. Der Test Beside:732–752 zerstört beide Pfade. Delete mit Lücke ist bei defekten Pfaden vorgesehen.
- **Entfernen** in `RailwayTurnoutEditing.cpp:119–166,492–575,586–612,624–652`. Das endende Gleis gewinnt, bei Gleichstand Toe. Verschiedene Regeln bzw. nicht kompatible Nachbarn führen zum eigenen Mittelgleis mit Verbindungen. Das entspricht TI §6 und vermeidet ein erzwungenes Join. Im Ring wird einmal angefügt, der zweite Port wird zum neuen Ende und die Gegenverbindung bleibt. Für zwei Assets werden Quelle, Ziel, ggf. zweites Gleis und geänderte Verbindungsassets gesichert. Tests InsertMore:339–397 und Remove um Zeile 808 stützen die Standardfälle.
- **Doppelfunktion eines Nachbargleises**. Ist sein anderes Ende an Diverging angeschlossen, fällt die Verbindung wegen des gelöschten Ports weg, auch wenn dieses Ende auf das neue Ende des behaltenen Gleises abgebildet wird. Die Geometrie geht beim Join ins Ergebnis ein. War es Far, verschwindet seine eigenständige ID. Für gültige Daten kein statischer Hinweis auf eine verbleibende Selbstverbindung in diesem Fall. Testlücke gegenüber einem separaten Siding. Synthetischen Rücklauf von Diverging zu Toe bzw. Through je als Kept und Far über zwei Assets prüfen. Offenes Außenende, Verlauf, Stationen, GUIDs und Undo/Redo vergleichen. Die Zusage „branch stays“ ist hinsichtlich eigener Track-ID hier zu präzisieren.
- **Schema**. `T/RailwayTrackGeometryDefinition.cpp:70,117–134,184–191,230–240` behält Schema 3 und den bisherigen Ladepfad für alte Daten. Die Änderung in ValidateFields ersetzt die lineare Suche. Höhere Schemata blockieren die Bearbeitung über `RailwayTrackEditing.cpp:194–203,738–771`. Files ist im vorliegenden Lauf grün. Kein neuer Nachweis für jede ältere SDK-Version oder externe Schreibwerkzeuge.

### Vier Bedingungen aus 007.3

1. **Aufrufer umgestellt.** Suche nach `ConnectionAt(` im SDK-Source ohne Tests ergibt nur Deklaration und Definition. HeightProfile, Properties, Laying, Changing und Editing verwenden typisierte Enden. Split, Join, Reverse, Delete, Apply, Connect, Disconnect und Verlegen haben Schutzpfade. Die Suche nach Array-Schreibzugriffen ergab keinen weiteren regulären Editorbefehl zum direkten Umschreiben der Weichendaten außerhalb der Editierlogik. History schreibt im Ausnahmefall direkt. H2, H3 und M1/M2 begrenzen den Schutz innerhalb der Pfade.
2. **Unlesbare Assets nur teilweise abgedeckt**, siehe H4.
3. **Historische Schritte nur teilweise abgesichert**, siehe H1/H2. Die Kopierlösung ohne Redo umfasst vier Arrays und Schema, keine beliebigen weiteren Transaktionsobjekte oder ursprünglichen Dirty-Flags. Wenn PlaceActors dabei scheitert, folgt nur ein Loghinweis vor der Erfolgsaussage.
4. **Messungen vorhanden**, Grenzen siehe unten. Die Voraussetzungen für die ersatzlose Freigabe der entfernten globalen Sperre sind insgesamt nicht erfüllt.

## Spezifikationsabweichungen und Owner-Entscheidungen

| Punkt | Bewertung |
|---|---|
| E1 | `RailwayTurnoutEditing.cpp:140–147`. Merge an Section-Grenzen auszulassen schützt die abschnittsfreie Mitte. Fachlich sinnvoll. Als ausdrückliche Ausnahme zu TI §6 festhalten, einschließlich der verbleibenden Elementgrenze. |
| E2 | Zeilen 244–253. Gründe ohne Station und nächstzulässige Position erfüllen TI §9 nur teilweise. Eine spätere UI allein liefert die Berechnung nicht. Verschiebung nach 007.6 bestätigen lassen. |
| E3 | Zeilen 293–309. Die berechnete Mittellinie bei überhöhtem Abzweig vermeidet eine Umdeutung der Höhen. Abweichung vom übernommenen Pivot bleibt relevant bei LowRail und Steigung. Schienenhöhen beider Hände und Anschluss mit abweichender Referenz testen. Der Bericht nennt etwa 1 mm Überhöhung bei 1 % im synthetischen Beispiel und eine Einschränkung beim geraden Weiterverlegen. Keine allgemeine Messgarantie. |
| E4 | TI §4.2 beschreibt die Warnung für einen Rest unter Schwellenabstand ausdrücklich. Sie fehlt. Die Einstufung als optional im Bericht ist keine Freigabe. Geringes Risiko für Geometrie, relevant für Konstruktion und Benutzerhinweis. |
| E5 | `../Public/RailwayTurnoutPlacement.h:11–25`, `RailwayTurnoutEditing.cpp:429–455`. Kein gezeichneter Abzweig im Auftrag. Späteres Verlegen erzeugt eine zweite Transaktion. TI §§4.4 und 7 sind für diesen Fall offen. Eine gemeinsame Undo-Einheit muss vor einer entsprechenden Werkzeugfreigabe nachgewiesen oder die Spezifikation geändert werden. |

TI-O1 und TI-O4 sind laut DECISIONS bestätigt. **TI-O2 und TI-O3 bleiben offen.** Remove für durchgehendes Gleis und Delete für Lücke sind implementierte Varianten. Die Tastenbelegung und das Verhalten bei Änderungen mit angeschlossenem Abzweig einschließlich „Disconnect and continue“ sind nicht freigegeben. Verschieben und Aktualisieren gehören zu 007.9. VT-O1/VT-O4 sind als durchgeführte Verfahren ohne separate Bestätigung dokumentiert. Keine der fünf Abweichungen wird durch dieses Review genehmigt.

## Prüfungen und tatsächliche Ergebnisse

**Eigene Prüfungen.** Git- und Diff-Prüfung wie oben, statische Kontrollflussanalyse einschließlich der Engine-Callbacks, Aufrufer- und Schreibstellensuche, Auswertung der JSON-Reports und ausgewählter Logs. Zusätzlich ein eigenständiges, speicherinternes JavaScript-Modell der ID-Verteilung von CutInterval. Für n=1…6 Elemente der Länge 4 alle ganzzahligen Paare 0 ≤ a < b ≤ 4n durchlaufen, Teilstücke anhand der überdeckten Elemente bilden, IDs an inneren Schnitten wie in Zeilen 967–971 neu vergeben. **770/770** Kombinationen ohne doppelte ID und ohne verschwundene Original-ID. Kein Aufruf der C++-Funktion und kein numerischer Geometrietest.

**Vorhandene Fremdläufe** aus B704-Evidence, jeweils `index.json`, Summen und passende Logauszüge. Die Zahlen trennen normale Erfolge und Erfolge mit Warnungen. `c9.log` meldet Succeeded, `core-track.txt` 0 failures, `core-turnout.txt` 29/29, beide Core-Skripte Exit 0. c9-Build und c9-new liegen zeitlich vor den letzten Commits. Eine zweifelsfreie Bindung der Binärdatei an den vollständigen Head-Hash fehlt. Der Wrapper test.sh endet selbst mit Exit 0, daher sind Einzelresultate maßgeblich.

| NullRHI-Lauf | Erfolg | mit Warnung | Fehler |
|---|---:|---:|---:|
| c9-new – TurnoutEditing | 9 | 1 | 0 |
| c9-edit – darunter GeometryEdit.CutIntervals | 38 | 0 | 0 |
| c9-files – darunter Ends, Files, Unreadable, OldSteps, Scale | 29 | 5 | 0 |
| c9-core – Track, Turnouts, Rendering | 90 | 5 | 0 |
| c8-tools | 14 | 0 | 0 |
| c8-save | 7 | 2 | 1 |
| c8-flat einzeln | 1 | 0 | 0 |
| wizard | 2 | 7 | 0 |
| scale-alone und scale-base | je 1 | 0 | 0 |

Die Matrix aus `RailwayTurnoutEditingTests.cpp:193–255` kombiniert vier Positionen, zwei Richtungen, Hände und Steigungen. Limits:939–990 prüft 78 Kombinationen und Disconnect. History prüft sieben Schritte zweimal über zwei Assets. Das sind starke Nachweise für reguläre Daten. Die Zustandsvergleiche und Actor-Zählungen belegen weder Paketbytegleichheit noch Actor-Identität. Frühere Entwicklungsstände enthalten auch zwei Access Violations im Beside-Test (`c3-r.log:2555–2557`, `c4-r.log:2524–2528`), Fehler bei Section und Überhöhung in c5-r sowie Range-Fehler in c7-new. Die späteren grünen Fälle belegen den jeweiligen Lauf. Aus den alten Stacks folgt keine gesicherte aktuelle Absturzursache.

### Terrain und Wizard

- c7-save und c7-tools melden Fehler bei TracksLeaveIt, FlatTerrain und Profile.Terrain. c7-save enthält fehlgeschlagene Dateioperationen am Corridor-Paket. Die dokumentierte gemeinsame Projektnutzung ist ein Störfaktor. `RailwayTerrainTestTools.h:49–53` vergleicht nach Purge den Content-Bestand mit dem vorherigen Stand. Gleichzeitige Änderungen können diesen Vergleich beeinflussen.
- In c8-save bestanden TracksLeaveIt und Profile.Terrain. `c8-save.log:2588` und der JSON-Report zeigen bei FlatTerrain vier Restpfade bis zur Datei `Corridor_Wizard_Test_F912C0BD.uasset`. c8-flat bestand separat. Das belegt einen abweichenden Endbestand. Welcher Prozess oder Mechanismus ihn verursacht hat, bleibt ungeklärt.
- Die drei früheren Logs `B703-Evidence/codex-wizard{,-base,-master}.log` zeigen jeweils ExistingLevel, Faults und Window als fehlgeschlagen und enthalten 6/4/4 Treffer für Error Code 32. Im aktuellen Wizard-Lauf bestanden alle neun, sieben mit Warnungen. Kein Nachweis einer Behebung und kein belegter Kausalzusammenhang mit der Turnout-Integration. Für die Diagnose nur seriell in isolierten Kopien mit Zeitstempeln und Dateioperationen vergleichen.

### Performance und Reproduzierbarkeit

`RailwayTurnoutScaleTests.cpp:8–30,40–94`, `scale-alone.log:2489–2494`, `scale-base.log:2494–2496`. Ein synthetisches Asset, je drei Gleise und Verbindungen pro Weiche, 200 m Raster, Actoren vor der Änderung erzeugt. Bestwert aus drei Messungen, Insert und Remove je einmal. Zeiten in ms.

| Weichen | Suche / Index inkl. Aufbau | OpenPairs Base / neu | Validierung Route Base / neu | Plan | Insert / Remove |
|---:|---:|---:|---:|---:|---:|
| 50 | 0,086 / 0,029 | 0,341 / 0,180 | 13,15 / 15,17 | 0,37 | 30,8 / 31,1 |
| 200 | 1,222 / 0,119 | 1,344 / 0,746 | 53,25 / 55,77 | 0,58 | 123,5 / 120,1 |
| 800 | 19,407 / 0,519 | 5,228 / 3,046 | 223,63 / 231,73 | 2,33 | 504,1 / 489,1 |

Beim 16-fachen Umfang steigt die Gesamtsuche etwa um Faktor 226, der Index um 18. Der Nutzen der Indexierung ist plausibel. Die neue Asset-Validierung braucht bei 800 Weichen 30,97 gegenüber 29,46 ms. Ein belastbarer Rückschluss auf kleine Regressionen ist ohne Streuung unmöglich. Im zweiten Lauf c9-files lagen Route und Index bei 255,90 und 0,776 ms. Rund eine halbe Sekunde pro Änderung ist interaktiv spürbar. Die Daten stützen annähernd lineares Wachstum der gemessenen Änderungen in diesem Raster. Sie belegen keine allgemeine Linearität. OpenPairs prüft lokale Kandidaten, PlaceActors durchsucht Assets, History serialisiert ganze Bestände. Dichte Knoten, viele Assets, lange History, Speicherverbrauch und kalte Caches fehlen. Keine gesicherte Aufteilung der Zeit auf einzelne Ursachen.

Für eine Wiederholung denselben UE-5.9-Development-Build, Hardware, Last, Commit und Testpatch der Base protokollieren. `UnrealEditor-Cmd.exe RailwaySDK.uproject -unattended -nop4 -NullRHI -nosound -NoSplash -culture=en -ExecCmds="Automation RunTests Railway.Editor.Turnouts.Scale;Quit" -TestExit="Automation Test Queue Empty"` aus dem Projekt mit eigenem ReportExportPath starten. Getrennte Aufwärmphase, mehrere unabhängige Läufe, Median und p95 sowie dichte und verteilte Mehr-Asset-Szenarien vorsehen. Für fokussierte Nachtests Filter durch `Railway.Editor.Turnouts.OldSteps` oder `Railway.Editor.TurnoutEditing` ersetzen. Die oben beschriebenen zusätzlichen Fehlerfälle sind vorher als eigene Tests erforderlich.

### Nicht durchgeführt und Freigabe

Kein eigener UE-Build, kein erneuter NullRHI- oder Core-Lauf. Die vorhandenen grünen Tests decken die entscheidenden Gegenbeispiele nicht ab. Keine Fehlerinduktion an realen Dateien, keine Actor-Spawn-Injektion, kein manueller Editor-, Streaming-, D3D12-, Shipping-, Cook-, Paket- oder historischer Komplettlauf. Keine Änderung an Landscape, Testdaten, Sollwerten oder Produktivcode.

**NO-GO für PR #59 auf diesem Head.** Vor erneuter Freigabe H1–H5 korrigieren und gezielt nachweisen, M1/M2 mit Negativtests absichern und Owner-Entscheidungen einschließlich der Abweichungen dokumentieren. Der Projektleiter entscheidet über das weitere Vorgehen. Kein Merge, Push oder Beginn von 007.5.
