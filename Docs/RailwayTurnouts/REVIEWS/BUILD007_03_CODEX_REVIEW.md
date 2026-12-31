# Unabhängiges Codex-Review zu Build 007.3

**Merge-Empfehlung — NO-GO für den geprüften Stand.** Vor dem Merge sollten die Fehler M1–M4 behoben und gezielt getestet werden. Für H1 braucht es Schutz vor dem Überschreiben oder eine ausdrückliche Risikoentscheidung des Owners. Die vier Voraussetzungen für 007.4 bleiben davon getrennt.

## Umfang und Methode

[PR #58](https://github.com/Nexuxscraft-Studio/RailwaySDK/pull/58), Draft, Branch `feature/build007-03-turnout-definitions`, Worktree B703. GitHub bestätigt HEAD `7e33a818d430209a49f51249c5a10cd81ec44959` und Basis master `197986b996b030050719b330cafdc04cd03aeb40` (= origin/master). Der lokale master steht noch auf `1c00531`. Sein Diff umfasst 97 Dateien einschließlich 007.1/2. Maßgeblich für 007.3 sind alle 48 PR-Dateien (+4189/−109), einschließlich der Fixtures vor dem Implementierungscommit. Keine erneute Abnahme der bereits gemergten Mathematik.

Statische Prüfung von Datenverträgen, Lade-, Schreib-, Validierungs- und Aufrufpfaden sowie Tests und Artefakten. Grundlage waren AGENTS.md, Architektur, Roadmap, Buildlog, Turnout-Entscheidungen, Spezifikationen, Implementierungsbericht und beide Vorreviews. Quellpfade unten relativ zu `Plugins/RailwaySDK/Source/`. Zeilen beziehen sich auf HEAD. Reproduktionen sind aus dem Code abgeleitet, soweit kein vorhandener Lauf angegeben ist.

## Critical

Kein kritischer Fehler nachgewiesen. Keine Hinweise auf eine automatische Umschreibung bestehender Dateien beim Laden.

## High

### H1 — Zukünftige Versionen können überschrieben werden

**Schutzlücke belegt, tatsächlicher Verlust neuer Felder in diesem Build ein bedingtes Risiko.** `RailwayDefinitions/Private/RailwayTurnoutDefinition.cpp:87–109`, `RailwayDefinitions/Private/RailwayDefinitionValidation.cpp:90`, `RailwayTurnouts/Private/TurnoutUnreal/RailwayTurnoutConversion.cpp:100–108`, `RailwayEditor/Private/RailwayTurnoutTests.cpp:628–643`.

Der Test setzt die Definition auf Schema 3 und speichert sie erfolgreich. Nach dem Laden bleiben Versionszahl und bekannte Werte erhalten. Die Ablehnung bei Validate und Konvertierung verhindert dieses Schreiben nicht. Für Geometrie prüft der Test CanEdit, das ebenfalls kein allgemeiner Paketschutz ist. DD-O5 regelt das Speichern unterstützter Strecken und erteilt keine Freigabe zum Verwerfen zukünftiger Daten.

Reproduktion für einen Verlustnachweis an einer isolierten Kopie mit zusätzlichem Feld und bekanntem Kontrollwert im neueren SDK. In 007.3 laden, ein bekanntes Feld ändern, Paket speichern und im neueren SDK den Kontrollwert prüfen. Unbekannte Daten können fehlen, obwohl die höhere Versionsnummer erhalten bleibt. Der vorhandene Test simuliert nur die Nummer. Die dokumentierte Rückspeicherung in 006.10 ist ein Analogiefall. Keine Messung dieses konkreten Zukunftsfalls. Auch gemeinsames Speichern mit anderen Objekten im Paket berücksichtigen. Bis zur Klärung solche Pakete schreibgeschützt halten.

## Medium

### M1 — Fehler einer geänderten Definition gehen in der Routenprüfung verloren

**Statisch nachgewiesen.** `RailwayTurnouts/Private/TurnoutUnreal/RailwayTurnoutConversion.cpp:74–77,243–259,268–289,332–337`, `RailwayTurnouts/Private/TurnoutCore/TurnoutPlan.cpp:33–46`, `RailwayDefinitions/Private/RailwayTurnoutDefinition.cpp:131–137`.

Gültige Weiche mit 1 m Spurweite platzieren bzw. als Testobjekt erzeugen. Danach nur RadiusMeters der Definition auf 0,4 m setzen. Das Feld ist positiv. Der gespeicherte Plan bleibt verwendbar. Der neue Plan scheitert an RadiusInvalid, bevor DefinitionChanged erzeugt wird. CheckTurnout übernimmt aus Difference ausschließlich DefinitionChanged und GaugeDiffers. Damit fehlt der Fehler in der Routenprüfung, selbst wenn die separate Definitionsprüfung ihn meldet. Bei fehlgeschlagenem Vergleich dessen Ursache oder explizit den nicht durchgeführten Vergleich ausgeben. Gespeicherte Pfade unverändert lassen.

### M2 — Der Layoutvalidator meldet bei fehlenden Pflichtdaten Erfolg

**Durch den vorhandenen Test belegt.** `RailwayRenderingEditor/Private/RailwayTurnoutValidator.cpp:13–33,54–56`, `RailwayTurnouts/Private/TurnoutUnreal/RailwayTurnoutConversion.cpp:293–303`. Leere Definition direkt an ValidateLoadedAsset übergeben. CheckLayout verwirft die Fehler aus Known und liefert nur NotChecked. Der Validator ruft AssetPasses auf und liefert Valid. Der Test verlangt genau dieses Ergebnis. Ein Aufrufer, der nur den Status liest, sieht Erfolg ohne Berechnung. Die separate Objektvalidierung erkennt die Pflichtfehler (`RailwayDefinitions/Private/RailwayTurnoutDefinition.cpp:253–267`). Kein Nachweis, dass die kombinierte UE-Prüfung insgesamt besteht. Für vollständig ausgefallene Layoutprüfung NotValidated oder Invalid testen. Fehlende optionale Radsatzdaten dürfen weiterhin als Teilprüfung offenbleiben.

### M3 — Doppelte Belegung über zwei reine Gleisassets bleibt unentdeckt

**Statisch nachgewiesen.** `RailwayTrack/Private/TrackUnreal/RailwayTrackGeometryDefinition.cpp:206–226`, `RailwayEditor/Private/RailwayTrackEditing.cpp:1257–1273,1286–1295,1352–1367,1418–1420`, `RailwayTrack/Private/TrackUnreal/RailwayTrackJoints.cpp:11–31`.

In Asset A das Ende von X mit Y verbinden, in Asset B dasselbe Ende von X mit Z. Unterschiedliche Verbindungs-IDs und passende Geometrie, keine Weiche. Pro Asset kommt jeder Anschluss einmal vor. Die routenweite Zählung endet vorzeitig bei !bAny. Die Einzelvergleiche bestehen. JointAt liefert vertragsgemäß den ersten Partner, die Mehrdeutigkeit bleibt ohne Fehlermeldung. Das widerspricht der pauschalen Aussage zu Altdateien in BUILD007_03_IMPLEMENTATION.md §3 E5. Auch ohne Weichen über alle Assets zählen und diesen Fall testen.

### M4 — Element-IDs werden nur innerhalb eines Assets auf Eindeutigkeit geprüft

**Statisch nachgewiesen.** `Docs/RailwayTurnouts/TRACK_INTEGRATION.md:62`, `RailwayTrack/Private/TrackUnreal/RailwayTrackGeometryDefinition.cpp:156–168,195–203`, `RailwayEditor/Private/RailwayTrackEditing.cpp:214–236,1305–1324`.

Einem Pfadelement in B die gültige ElementId eines Gleiselements in A geben. Alle Segment-, Pfad- und Weichen-IDs verschieden lassen. Die lokalen GUID-Mengen sind getrennt. Die Routenprüfung vergleicht nur FNames. Update indiziert nur Gleise. Eine laut Vertrag verbotene Mehrdeutigkeit bleibt bestehen. Keine aktuelle Verschiebung eines Gleises nachgewiesen. Routenweiten GUID-Abgleich einschließlich Pfaden testen.

## Low

### L1 — Die Zählung verwendet Anzeigetext als Identität

**Statisch nachvollziehbarer Randfall.** `RailwayEditor/Private/RailwayTrackEditing.cpp:1352–1365`, `RailwayTrack/Private/TrackUnreal/RailwayTrackJoints.cpp:5–9`, `RailwayTrack/Public/TrackUnreal/RailwayTrackJoints.h:22–27`. In einem Editor mit erhaltener Groß-/Kleinschreibung dasselbe Gleis als TrackA und tracka in verschiedenen Assets referenzieren, mit einer Weiche in der Route. Gleiche FNames können unterschiedliche Anzeigetexte ergeben. Der FString-Schlüssel kann die Belegung aufteilen. Bei M3 den typisierten Endpunkt als Schlüssel verwenden.

### L2 — Determinismus ist nur teilweise belegt

**Nachweislücke.** `RailwayEditor/Private/RailwayTurnoutTestTools.h:16–50`, `RailwayEditor/Private/RailwayTurnoutTests.cpp:547–609`, `RailwayDefinitions/Public/RailwayTurnoutDefinition.h:405`. Der Vergleich erfasst reflektierte Werte, Double-Bits und Textdarstellung. FText wird auf ToString reduziert. Die Materials-Map wird im gezeigten Dateifall nicht mit mehreren Einträgen befüllt. Zwei logisch gleiche Maps in umgekehrter Einfügereihenfolge speichern und normalisierte Inhalte vergleichen. Keine Aussage über identische Paketbytes oder Textidentitäten möglich. Neue GUIDs beim Erzeugen sind beabsichtigt.

## Information und Architektur

- **Migration und Bestand.** `RailwayDefinitions/Private/RailwayTurnoutDefinition.cpp:87–123` unterscheidet Dateiladen und Duplikat. Radius und Winkel bleiben, Typ und Länge werden historisch gespeichert, Herkunft bleibt klärungsbedürftig. `RailwayEditor/Private/RailwayTurnoutTests.cpp:131–208` deckt die Kopie im selben Paket ab. `RailwayTrack/Private/TrackUnreal/RailwayTrackGeometryDefinition.cpp:68–75,111–136` hebt alte Geometrie ohne Neuberechnung der IDs auf 3. Zukünftige Versionen bleiben beim Laden unter der Voraussetzung erhalten, dass die bisherigen Custom-Version-GUIDs mitgeführt werden. Keine Prüfung mit einem echten zukünftigen SDK.
- **Anschlüsse.** `RailwayTrack/Private/TrackCore/TrackEnds.cpp:7–29`, `RailwayTrack/Private/TrackUnreal/RailwayTrackJoints.cpp:35–97`, `RailwayEditor/Private/RailwayTrackEditing.cpp:1328–1349,1391–1415`. Start nach außen umgekehrt, Vorzeichenwechsel für Krümmung, Neigung und Überhöhung. Meter und Radiant, Umrechnung in cm für die Anzeige. Spurweite, bei Überhöhung auch Bezug und Drehpunkt geprüft. Lokale Prüfung von Besitzerport, Partnerwahl, Selbstverbindung und ungültigen Enden in `RailwayTrack/Private/TrackUnreal/RailwayTrackGeometryDefinition.cpp:214–244`. JointAt ist eine Suche mit erstem Treffer, kein Gültigkeitsnachweis. ConnectionAt stimmt nur für reine Gleisverbindungen überein.
- **Module.** `RailwayTurnouts/RailwayTurnouts.Build.cs:7–11`, `RailwayEditor/RailwayEditor.Build.cs:12`, `RailwayRenderingEditor/RailwayRenderingEditor.Build.cs:10`. Kein neuer Zyklus oder Editor-Modul im Laufzeitkern gefunden. Track kennt Turnouts als Daten ohne Abhängigkeit zum Turnouts-Modul. Konvertierung nutzt MakeTurnoutPlan, MakeAlignments und CompileTurnout. Die unabhängige Profilmessung in `RailwayTurnouts/Private/TurnoutCore/RailSection.cpp:8–31` hat einen Vergleichstest gegen Rendering. Keine kopierte Weichenberechnung gefunden.

### Neun bestätigte Entscheidungen

| Entscheidung | Bewertung und Beleg |
|---|---|
| DD-O5 | Schema 3 auch ohne Weichen, GeometryDefinition.cpp:68–71,129–135 und Files-Test ab 608. Rückweg über Sicherung bewusst erforderlich. |
| DD-O2 | Platzierungsabhängige Antriebsseite, RailwayTrackGeometryDefinition.h:211–213 und Files-Test:602. |
| DD-O3 | Altwerte als Information, RailwayTurnoutDefinition.cpp:112–123,249–250. |
| TI-O4 | Zwei Arrays, RailwayTrackGeometryDefinition.h:302–309. Prüfung mit M3 eingeschränkt. |
| PI-O1 | JointAt in RailwayTrack vorhanden, RailwayTrackJoints.cpp:11–33. Umstellung der Aufrufer offen. |
| RS-O6 | Main, Through, Diverging in RailwayTurnoutConversion.cpp:195–215 geprüft. |
| REN-O1 | Optionales BladeProfile, RailwayDefinitions/Public/RailwayTurnoutDefinition.h:336. |
| REN-O3 | Box als Standard und Imported als Quelle, gleicher Header:128–145, RailwayTurnoutDefinition.cpp:193–204. |
| REN-O6 | Zusätzliches RailProfile, gleicher Header:332, RailwayTurnoutConversion.cpp:134–143. |

Die drei REN-Punkte sind Datenverträge. Priorität und sichtbare Ausführung sind erst mit Rendering prüfbar.

## Sperre und vier Voraussetzungen für 007.4

Die Sperre für geladene Daten beibehalten. In `RailwayEditor/Private/RailwayTrackEditing.cpp:575–595,746,829,851,868,963,1016,1035,1057,1088,1158` und `RailwayEditor/Private/RailwayTrackChanging.cpp:78,127,265,325` führen alle 14 Gleismutationen über CanChange zu CanEdit. Guard (`RailwayEditor/Private/RailwayTurnoutTests.cpp:649–698`) prüft Ablehnungsgrund, Daten beider Assets, Undo-Zähler und anschließende Freigabe. Kein allgemeiner Schreibschutz für C++, Paketspeicherung oder Engine-Transaktionen.

1. **Offen, vor Entsperrung erforderlich.** ConnectionAt verbleibt in RailwayEditor/Private in RailwayTrackEditing.cpp:380,462,480,769, RailwayTrackChanging.cpp:219,230,312, RailwayTrackLaying.cpp:228,240,337,617,665,677, RailwayHeightProfile.cpp:445–446 und RailwayTrackProperties.cpp:325. Ein Portpartner kann frei erscheinen. Alle fünf Aufrufergruppen mit gemischten Verbindungen prüfen.
2. **Offen, konkreter Umgehungspfad.** RailwayTrackEditing.cpp:139–152,575–580. Weichenasset mit passendem Registry-Tag, dessen GetAsset fehlschlägt, neben einem lesbaren Gleisasset. Null wird entfernt. Die Sperre sieht nur die übrigen Objekte. Fehlendes Tag wird ebenfalls übersprungen. Ladefehler zugeordneter Assets melden und Änderung verhindern. Kein realer Datenabriss beobachtet.
3. **Offen, bedingtes Risiko.** RailwayTrackGeometryDefinition.cpp:138–143. Vor der Weiche Transaktion erzeugen, Weiche außerhalb dieser Transaktion hinzufügen, dann Undo/Redo. PostEditUndo aktualisiert den Änderungsstand ohne CanEdit. Guard prüft keinen solchen Altstapel. Vor Freigabe nachweisen, dass weder Pfade noch Partner verloren gehen.
4. **Offen, Aufwand belegt, Laufzeit unbekannt.** RailwayTrackGeometryDefinition.cpp:206–213 verwendet lineares Contains je Ende, insgesamt quadratisch. Mit wachsender Zahl eindeutiger Anschlüsse messen. Die Rendering-Läufe belegen keine Validierungszeit einer großen Route.

## Testnachweise und Grenzen

Fremdläufe unter B703-Evidence, unabhängig anhand der Dateien geprüft. Die Logs tragen keinen von mir verifizierten eindeutigen Bezug des Binärstands zum Commit.

| Nachweis | Ergebnis |
|---|---|
| review-build4.log | RailwaySDKEditor Win64 Development, -DisableAdaptiveUnity, 22/22, Succeeded |
| core-Turnout.out und B703/Report/TurnoutCore-7eb689fe-9643-4558-aa9b-77bf06eabe00/TurnoutCoreValues.csv | 29/29, 15.746 Bedingungen, 1.150 Werte plus Kopfzeile, Exit 0 |
| core-Track.out | 0 Fehler, Exit 0 |
| review-editor.log und review-editor/index.json | NullRHI 61/61, davon 4 mit Warnungen, Exit 0. Files, Joints, OldTracks und RouteSchemaMigration betreffen u. a. fehlende Testreferenzen und Mount-Pfade. |
| review-core.log und review-core/index.json | NullRHI 95/95, davon 5 mit Warnungen im Rendering, Exit 0 |
| review-red2.log und review-editor.log | Migration zunächst fehlgeschlagen, im letzten Lauf erfolgreich |
| old-read.log und newer/*_seen.txt | RailwaySchema.Read 1/1 am Vortag. Je 860 gelesene Zeilen für NewerTracks und NewerTracksPlain in den jeweiligen Ausgangsdaten wiedergefunden. Kein erneuter 006.10-Lauf am finalen Stand. |

Die beiden Bestandstests bleiben aussagekräftig. `RailwayEditor/Private/RailwayTrackVisualTests.cpp:692,739` ändert nur zwei Sollversionen von 2 auf 3. `RailwayDefinitions/Private/Tests/RailwayDefinitionTests.cpp:190–278` ersetzt entfallene Felder, behält Roundtrip und Nullwinkelablehnung und erweitert Grenzfälle einschließlich NaN und Inf. Alte Werte werden separat durch Migration geprüft. OldTracks prüft gespeicherte Werte und Frames, Files prüft beide Hände, Referenzen und Versionen. Diese Tests schließen H1 und M1–M4 nicht aus.

**Selbst ausgeführt** wurden Git-Vergleiche einschließlich `git diff --check origin/master HEAD` ohne Beanstandung, statische Aufruf- und Datenflussprüfung, SHA-256-Abgleich aller drei neuen uassets mit ihren LFS-OIDs, JSON- und Logauswertung sowie CSV- und Textabgleich. Keine eigenen Produkt- oder Buildläufe. Die Befunde folgen aus den Kontrollflüssen oder vorhandenen Tests. Die oben beschriebenen zusätzlichen Fälle sind Testvorschläge.

**NOT RUN** — Unreal, NullRHI, D3D12, grafischer Editor, Kompilierung, Core-Skripte, historische Regression, Shipping, Cooking, Packaging, Lastmessung, echtes Zukunftsschema und beschädigte Produktionspakete. Keine Änderungen an Code, Assets oder master, kein Merge. Weitere Schritte warten auf Owner-Freigabe.

---

## Gezieltes Nachreview vom 31.12.2026

**GO für den Merge von PR #58 bei `97ef7f8`.** Diese Empfehlung ersetzt das NO-GO für `7e33a81`. Die verbleibenden Einschränkungen betreffen die Vollständigkeit einzelner Fehlermeldungen und die Reichweite der Testaussagen. Keine davon lässt eine Route mit den untersuchten GUID-Kollisionen insgesamt als fehlerfrei erscheinen.

### Geprüfter Bereich

- Vorheriger Prüfstand `7e33a818d430209a49f51249c5a10cd81ec44959`.
- Berichtscommit `7fe9f04096535304e4c0e89b9a9bfaf28a1b3846` änderte ausschließlich diese Datei.
- Korrekturcommit `97ef7f8c45b2377856c8b086fe522f01eea23e69`. Gegen den Berichtscommit 12 Dateien, +240/−39. Beide Vergleichsbereiche enthalten dieselben Produkt- und Teständerungen. Die 415 Zeilen von B703-Evidence/codex-fixes.patch stimmen nach Zeilenendennormalisierung mit dem Plugin-Diff überein.

Die folgenden Zeilen beziehen sich auf den Korrekturcommit. Quellpfade wie oben. Im Folgenden bezeichnet „Tests“ die Datei `RailwayEditor/Private/RailwayTurnoutTests.cpp`.

### Einzelbewertung

| ID | Status | Prüfung und Ergebnis |
|---|---|---|
| H1 | **Behoben** | `RailwayDefinitions/Private/RailwayDefinitionValidation.cpp:86–96`, Tests:701–748. Der gemeinsame Serializer setzt bei einer höheren als der klassenspezifisch unterstützten Version einen Archivfehler. Der Linker bedingt nur die Protokollierung. Aktuelle und ältere Versionen passieren die Schranke. |
| M1 | **Behoben** | `RailwayTurnouts/Private/TurnoutUnreal/RailwayTurnoutConversion.cpp:333–344`, Tests:381–389. Scheitert der Vergleich, werden NotCompared und die bisher fehlenden Invalid-/Unsupported-Ursachen übernommen. Bereits vorhandene Meldungen werden nach Code und Text unterdrückt. Im Log stehen sowohl der Vergleichsausfall als auch der zu kleine Radius 0,4 m. |
| M2 | **Behoben** | `RailwayRenderingEditor/Private/RailwayTurnoutValidator.cpp:28–39,60–62,84`. NotChecked für das gesamte Layout führt zu AssetFails und Invalid. Einzelne optionale Prüfungen wie der fehlende Radsatz bleiben ausdrücklich ungeprüft. Pflichtfeld-Details liefert weiterhin die Objektvalidierung. |
| M3 | **Behoben** | `RailwayEditor/Private/RailwayTrackEditing.cpp:1224,1284–1315,1338–1344`, Tests:472–515. Die Prüfung läuft auch ohne Weichen über beide Verbindungslisten aller geladenen Geometrieassets. WholeRoute prüft den fehlerfreien Ausgangszustand, zwei einzeln gültige Assets mit gemeinsam belegtem Ende und das erfolgreiche Trennen. |
| M4 | **Teilweise behoben** | `RailwayEditor/Private/RailwayTrackEditing.cpp:1317–1337`, Tests:516–530. Die neuen Fälle Gleis/Gleis und Gleis/Pfad werden erkannt. Der frühe Rücksprung nach dem ersten Konflikt kann weitere beteiligte Gleise verdecken. Siehe unten. |
| L1 | **Behoben** | `RailwayTrack/Public/TrackUnreal/RailwayTrackJoints.h:24–31`, `RailwayTrack/Private/TrackUnreal/RailwayTrackGeometryDefinition.cpp:206–214`. TSet und routenweite TMap verwenden FRailwayJointEnd. Hash und Gleichheit beruhen auf denselben FNames und dem Gleisende bzw. Port. ToString dient der Ausgabe. Kein eigener Test mit abweichender Großschreibung. |
| L2 | **Teilweise behoben** | Tests:650–659 und `RailwayEditor/Private/RailwayTurnoutTestTools.h:16–50`. Zwei Materialreferenzen in Reihenfolge SlotB, SlotA durchlaufen den Dateiroundtrip. Das erweitert den Werterhaltungsnachweis. Ein zweiter Aufbau in umgekehrter Reihenfolge mit normalisiertem Vergleich fehlt. Keine Aussage über Paketbytes, lokalisierte Textidentität oder kanonische Map-Reihenfolge. |

**H1 im Detail.** Die Fixtures ersetzen genau einen Versionsmarker auf der Platte und werden neu geladen. Für Geometrie 4 und Definition 3 prüft Files jeweils abgewiesenes Überschreiben nach Änderung des Anzeigenamens und unveränderten Dateihash. Zusätzlich erzeugt der Test ein In-Memory-Duplikat in einem neuen Paket und speichert über ein zweites reguläres Objekt mit Public-/Standalone-Flags. Der Vorgang scheitert und hinterlässt keine neue Datei. Dadurch wird auch das reguläre Objekt im selben Paket am Speichern gehindert, was die gemeinsame Datei schützt. Die Ausnahme für PPF_Duplicate erlaubt das Kopieren im Speicher. Beim späteren regulären Schreiben greift der Schutz erneut.

Die grünen Fälle Migration, VisualFiles und Files stützen den positiven Speicherpfad für migrierte und aktuelle Daten. Kein Hinweis auf eine neue Sperre gültiger älterer Assets in eigenständigen Paketen. Nicht separat nachgewiesen sind ein bestehendes gemischtes Paket beim Überschreiben, ein allein gespeichertes Duplikat und jede weitere Unterklasse. Die Tests simulieren die Versionsnummer, keine echten unbekannten Felder. Der Schutz setzt voraus, dass die höhere Nummer beim Laden erhalten bleibt und das Objekt beim Paketspeichern serialisiert wird. Transaktionen, Cooking und nicht persistente Archive sind ausgenommen.

**M4 im Detail.** Statisches Gegenbeispiel in Verarbeitungsreihenfolge A, B, C mit verschiedenen Segmentnamen und den Element-GUIDs A=[g1], B=[g1,g2], C=[g2]. In B führt g1 zur Meldung und zum return in Zeile 1332. Dadurch gelangt g2 nicht in OwnerOf. C bleibt ohne Meldung. Die Route hat bereits einen Fehler, nach Korrektur von g1 wird g2 sichtbar. Das begrenzt die Diagnose bei Mehrfachschäden. Als Folgetest alle drei Assets verwenden und die Erfassung weiterer GUIDs auch nach einer Meldung prüfen. Kein eigener Lauf dieses Randfalls.

### Red-Green und Wizard

Vorhandene Fremdläufe in B703-Evidence anhand von index.json und zugehörigen Logs geprüft.

- **Rot** — codex-red enthält 11 erfolgreiche und vier fehlgeschlagene Tests. Files zeigt für beide Typen unerwarteten Speichererfolg, abweichenden Dateihash und zugelassene Kopie im gemischten Paket. ChangedDefinition, TurnoutValidator und WholeRoute scheitern an den neuen Erwartungen. WholeRoute meldet alle drei fehlenden Diagnosen für M3/M4.
- **Grün** — codex-editor2 enthält 60 Erfolge und fünf Erfolge mit Warnungen, codex-core2 90 und fünf. Beide NullRHI-Läufe enden mit Exit 0. Die vier zuvor roten Tests sind einzeln als erfolgreich ausgewiesen. codex-build4.log:69 meldet Succeeded. Die Läufe liegen vor dem Commit. Der passende Patch stützt die Zuordnung, ein Binärnachweis per Commit-Hash fehlt. Für L1 und L2 liegt kein isolierter Rotnachweis vor.
- **Testpräzision** — ChangedDefinition prüft HasErrors und NotCompared, aber keinen konkreten Radius-Fehlercode. Die letzte Assertion liest T statt des an CheckTurnout übergebenen Placed (Tests:374–389). Die tatsächliche Fehlermeldung ist im grünen Log nachvollziehbar. Ein gezielter Vergleich von Placed vor und nach dem Aufruf wäre aussagekräftiger.
- **Wizard auf master bestätigt** — codex-wizard, codex-wizard-base und codex-wizard-master zeigen jeweils 6/9 Erfolge und dieselben Ausfälle ExistingLevel, Faults und Window. Der B703-Reflog belegt den Checkout der PR-Basis `197986b996b030050719b330cafdc04cd03aeb40` von 09:20:20 bis 09:22:19 Ortszeit. In diesem Fenster liegen der erfolgreiche Build codex-master.log:69 und der Wizard-Lauf 09:21:27–09:22:18. Alle drei Laufprotokolle enthalten Error Code 32 bei Dateioperationen. Einzelne Folgefehler unterscheiden sich. Der verantwortliche Prozess und eine gemeinsame Ursache aller Assertions sind ungeklärt. Die drei Ausfälle sind ohne 007.3 reproduzierbar. Kein belegter Zusammenhang mit dem Korrekturcommit und kein Merge-Hindernis für diesen PR. Diese Einordnung bezieht sich ausschließlich auf die drei genannten Tests.

**Eigene Prüfung** umfasste Diff, git diff --check, Quell- und Testanalyse, Patchvergleich, Reflog und Auswertung der Protokolle. Keine neuen Builds oder Testläufe, keine Wizard-Reparatur, keine Codeänderungen. Die Freigabeempfehlung gilt ausschließlich für den geprüften PR-Stand. Die Voraussetzungen für das spätere Aufheben der Bearbeitungssperre bleiben separat offen.
