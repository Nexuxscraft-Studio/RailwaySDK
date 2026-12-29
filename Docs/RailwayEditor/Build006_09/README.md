# Build 006.9 – Track Visuals & Terrain Integration: Übersicht

Stand 2026-12-28, Branch `feature/build006-09-track-visuals-terrain-integration`, Basis `8921f6f`.

**Architektur freigegeben am 2026-12-28 (E1–E5, E5 mit Bedingungen).** Teil A (Track Visuals) ist umgesetzt: [Kurzanleitung](../TRACK_VISUALS_QUICKSTART.md), [Prüfbericht](../BUILD006_09_A_VALIDATION.md), [gespeicherte Daten und ältere SDK-Stände](SCHEMA_AND_DOWNGRADE.md). Teil B (Gelände) beginnt erst nach einer weiteren Freigabe. Die übrigen Dokumente beschreiben den Stand der Planung.

| Kennzeichnung | Bedeutung |
|---|---|
| vorhanden | im Code nachgelesen ([Bestandsaufnahme](INVENTORY.md)) |
| vorgeschlagen | alle übrigen Dokumente |
| zu untersuchen | [Plan §7](IMPLEMENTATION_PLAN.md) |

## Dokumente

| Verlangt | Dokument (englisch) |
|---|---|
| 1, 2 Bestand und Lücken | [INVENTORY](INVENTORY.md) |
| 3 Track Visuals und Übergänge | [TRACK_VISUALS](TRACK_VISUALS.md) |
| 4 Terrain Conformance | [TERRAIN_FITTING](TERRAIN_FITTING.md) |
| 5 Nanite | [NANITE](NANITE.md) |
| 6 Editor-Workflow | [EDITOR_WORKFLOW](EDITOR_WORKFLOW.md) |
| 7–10 Risiken, Daten, Reihenfolge, Abnahme | [IMPLEMENTATION_PLAN](IMPLEMENTATION_PLAN.md) |
| 11 Entscheidungen | unten |

## Wichtigste Befunde

1. Schienen, Schwellen, Befestigungen, Bettung und eigene Modelle sind schon weitgehend vorhanden. Es fehlen mehrere Konstruktionen auf einem Gleis, einfache Schotterwerte und saubere Stöße.
2. **Fehler am Gleisstoß:** Jedes Gleis beginnt sein Schwellenraster bei 0. An einem Stoß können zwei Schwellen am selben Ort liegen; verschiedene Bettungen lassen ein offenes Loch.
3. **Fehler beim Gelände:** Die vorhandene Absenkung gräbt in Steigungen zu tief, bei 5 % bis etwa 15 cm, bei 20 % bis etwa 60 cm.
4. Die Geländeanpassung kann heute nur absenken und braucht eine von Hand geschriebene JSON-Datei.
5. Nanite wirkt für Schwellen und Befestigungen bereits. Schienen und Bettung entstehen erst im Spiel; dafür kann Unreal dort kein Nanite erzeugen.

## Empfehlung in Kürze

- Vorhandene Definitionen erweitern. Konstruktionswechsel als kurze Liste im Gleis speichern, ohne das Gleis zu teilen.
- Gelände nur nach *Apply* ändern, nur im eigenen Edit Layer, mit Böschungen für Einschnitt und Damm. Standard ist *Keep Terrain*, auch für Brücken und Tunnel.
- Nanite für wiederkehrende Bauteile nutzen; nichts backen, bevor gemessen wurde.
- Keine neuen Fenster.
- Zwei getrennt prüfbare Teile: A Gleise, danach B Gelände.

## Entscheidungen des Projektinhabers

**Antworten des Projektinhabers vom 2026-12-28**

| Nr. | Antwort |
|---|---|
| E1 | freigegeben. Bestehende Assets müssen im neuen SDK weiter geöffnet und bearbeitet werden können; Schemaänderung und Grenzen beim Downgrade werden dokumentiert |
| E2 | freigegeben, zwei getrennte Pull Requests |
| E3 | freigegeben, keine unbeabsichtigten Änderungen außerhalb des Übergangsbereichs |
| E4 | freigegeben, Stützmauern zurückgestellt |
| E5 | bedingt: zuerst Machbarkeit von Undo/Redo prüfen. Ohne zuverlässiges natives Undo muss die Anpassung über den eigenen Edit Layer vollständig entfernbar und reproduzierbar sein. DGM-Höhen und Handarbeit bleiben erhalten; ein fehlgeschlagenes *Apply* hinterlässt keinen inkonsistenten Zustand |
| E6 | eine angegebene, nicht passende Spurweite wird abgelehnt |
| E7 | feste Fahrbahn mit Dicke, Seiten- und Endflächen |
| E8 | ja, als synthetisch gekennzeichnetes Beispiel |
| E9–E16 | offen, jeweils vor dem betroffenen Schritt |

Die ursprünglichen Fragen:

**Vor dem Beginn nötig**

| Nr. | Frage | Empfehlung | Folge der Alternative |
|---|---|---|---|
| E1 | Mehrere Konstruktionen in einem Gleis oder weiter Gleis teilen? | in einem Gleis; das Speicherformat steigt auf Version 2. Alte Strecken bleiben lesbar; ältere SDK-Stände zeigen neu gespeicherte Gleise an, können sie aber nicht bearbeiten | Teilen spart Arbeit, erzeugt aber neue IDs und Verbindungen und erschwert spätere Änderungen |
| E2 | Zwei Teile mit eigenem Pull Request (A Gleise, B Gelände)? | ja | ein großer Merge, später prüfbar |
| E3 | Dürfen an bestehenden Gleisstößen einzelne Schwellen verschoben, ergänzt oder weggelassen werden? | ja, nur an Stößen | doppelte Schwellen bleiben |
| E4 | Umfang der Geländeanpassung (ED-O13, ED-O14)? | Einschnitt und Damm mit Böschungen im Landscape; nur Absenken bleibt wählbar; Stützmauern später | nur Absenken: Gleise über dem Gelände schweben weiter |
| E5 | *Apply* ohne Strg + Z? Zurück geht es über geänderte Einstellungen und erneutes *Apply*. Die Geländeerzeugung löscht heute auch den übrigen Undo-Verlauf; ob sich das bei *Apply* vermeiden lässt, wird zuerst erprobt | ja, mit Hinweis vorher | verlässliches Strg + Z für große Gelände ist mit Unreal nicht zugesichert |

**Bis zum jeweiligen Schritt nötig**

| Nr. | Frage | Empfehlung | Schritt |
|---|---|---|---|
| E6 | Falsche Spurweite einer Konstruktion ablehnen oder nur warnen (ED-O17)? | ablehnen, wenn sie angegeben ist | A2 |
| E7 | Feste Fahrbahn: Dicke und Seitenflächen genug, oder importierte 3D-Platten? | Dicke und Seitenflächen | A3 |
| E8 | Stahlschwelle als erfundenes, klar gekennzeichnetes Beispiel? | ja, ohne Vorbildmaße | A8 |
| E9 | Soll *Snap to Terrain* nach einer Anpassung das natürliche oder das angepasste Gelände lesen? | das natürliche, wie das Höhenprofil. Nachteil: Neben einem Damm rastet neues Gleis auf dem dort verdeckten alten Boden ein | B5 |
| E10 | Handarbeit im Layer `Artist` auf der Gleisfläche und den neuen Böschungen: Anpassung oder Handarbeit bestimmt? | die Anpassung, auch bei jedem weiteren *Apply*. Die Handarbeit bleibt gespeichert und wirkt überall dort, wo die Anpassung nichts ändert | B3 |
| E11 | Böschungen und Grenzwerte: Vorgaben oder immer selbst eingeben? | selbst eingeben, keine stillen Vorgaben | B6 |
| E12 | Darf *Apply* die betroffenen Geländedateien selbst speichern, wie die Geländeerzeugung heute? | ja, nach Hinweis | B4 |
| E13 | Nanite nur für Bauteile (Option B)? Welche Bildrate, Auflösung und welcher PC gelten als Ziel? | Option B; Ziel nennt der Projektinhaber | Messung |
| E14 | Branch und Worktree `example-material-usage-flags` löschen? | ja, nach einem Blick auf die Nanite-Einstellung von `Timber` | jederzeit |
| E15 | Damm vor einer Brücke: läuft er als Böschung unter der Brücke aus, oder endet er senkrecht am Widerlager? | beides wählbar, Böschung als Anfangswert | B3 |
| E16 | Bleibt zwischen zwei Gleisen eine Stufe, für die eine Stützmauer nötig wäre: *Apply* ablehnen oder nach Bestätigung erlauben? | nach Bestätigung erlauben, mit Stationen und Höhe | B3 |

## Prüfung

Vier Fachuntersuchungen (Rendering, Gelände, Geometrie, Editor) und danach eine unabhängige QA-Prüfung der Entwürfe: kein kritischer, neun hohe und neun mittlere Befunde, alle eingearbeitet. Die korrigierten Regeln für überlappende Gleise und für Schwellen an Stößen wurden mit kleinen Rechnungen außerhalb von Unreal geprüft; das ersetzt keinen Test im Editor. Eine zweite QA-Runde nach den Korrekturen fand nicht statt.

## Nicht in diesem Build

Weichen, Brücken- und Tunnelbauwerke, Stützmauern, Cesium und Luftbild, gebackene Gleise, Kollision der Gleise, zufällig verschobene Schwellen, UI-Überarbeitung (006.10).
