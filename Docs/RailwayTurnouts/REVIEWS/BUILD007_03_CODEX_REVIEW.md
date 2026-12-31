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
