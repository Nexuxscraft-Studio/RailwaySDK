# Gelände erzeugen – Kurzanleitung (Build 006.5)

Der Streckenassistent erzeugt aus der Referenzlinie und dem Höhenordner ein normales Unreal Landscape und legt auf Wunsch Licht und Himmel an. Dateien werden nur einmal gewählt.

## Neue Strecke mit Gelände

1. **New Route**: Name, Spurweite, Ursprung ([Streckenassistent](WIZARD_QUICKSTART.md)).
2. **Reference**: KML wählen. **Elevation**: Ordner mit den Höhendaten wählen ([Geodaten](GEODATA_QUICKSTART.md)). Beides wird von selbst geprüft.
3. Unter der Abdeckung steht der Abschnitt **Terrain**. **Together with the route** ist vorgewählt. **Later** legt nur die Strecke mit den Geodaten an.
4. Haben Kacheln Lücken, zeigt der Assistent sie an und fragt nach:
   - **Leave them out**: Nur vollständige Kacheln werden erzeugt (Standard).
   - **Use the part with complete heights**: Auch vollständige Teile unvollständiger Kacheln. Kommen später Dateien dazu, müssen diese Landscapes ersetzt werden.
   - Danach **Generate the terrain with these gaps** anhaken. Ändern sich die Daten, wird neu gefragt.
5. **Level**: **Create default environment** legt Sonne und Himmel an ([Licht und Himmel](ENVIRONMENT_SETUP.md)).
6. **Summary** prüfen, dann **Create Route**. Am Ende öffnet sich die Strecke im Railway Workspace.

![Einstellungen](Build006_05/43_Landscape_Accepted.png)

**Fehlende Höhen werden nie erfunden und der Korridor wird nie von selbst schmaler.**

## Einstellungen

| Einstellung | Standard | Bedeutung |
|---|---|---|
| Breite | 3000 m je Seite | Entfernung von der Linie, die Gelände bekommt |
| Raster | 1 m | fest |
| Material | keines | das Standardmaterial der Engine. Später im Landscape änderbar. Vorhandene Materialien werden nie verändert |
| Advanced | 255 Quads, 4 × 4 Komponenten, Proxy 2 × 2 | nur für erfahrene Nutzer |

Nicht verwechseln: Eine **Quelldatei** ist zum Beispiel 2 × 2 km groß. Eine **Datenkachel** des SDK ist 1020 m groß. Mit den Standardwerten wird daraus ein **Landscape** mit vier **Streaming-Proxies**. Eine **Zelle von World Partition** ist wieder etwas anderes und wird von Unreal eingeteilt.

## Vorhandene Strecke

Strecke öffnen, dann **Generate Landscape** in der Leiste oder **Tools > Railway > Generate Landscape...**. Das Fenster zeigt, was vorhanden ist und was neu entsteht. Fertige Kacheln bleiben. Passen die Geodaten nicht mehr zu den Einstellungen der Strecke, hilft **Take Over Values**. Müssen Landscapes ersetzt werden, fragt das Fenster ausdrücklich: Eigene Bemalung, Splines und Bewuchs dieser Flächen gehen dabei verloren.

## Abbrechen und Fehler

- **Stop** wirkt nach der laufenden Kachel. Fertige Kacheln sind gespeichert.
- Neue Strecke: **Continue** macht weiter, **Undo Creation** entfernt das Angelegte. Nach dem erzeugten Gelände fragt es extra.
- Vorhandene Strecke: **Remove New Terrain...** entfernt das neue Gelände, solange das Fenster offen ist. **Generate** macht später weiter.
- Strg+Z macht die Erzeugung nicht rückgängig. Sie leert den Undo-Verlauf.
- Ersetzte Landscapes kommen nicht zurück. Vorher eine Kopie anlegen.

## Zustand des Geländes

| Im Route Outliner | Bedeutung |
|---|---|
| no geodata | weder Linie noch Höhen zugeordnet |
| geodata present, but no usable elevation data | Linie vorhanden, Höhen fehlen |
| planned, not generated yet | Daten geprüft, Gelände noch nicht erzeugt |
| partly generated | ein Teil fehlt, meist wegen fehlender Höhen |
| generated | alle benötigten Kacheln sind da |
| out of date, inconsistent | Linie, Breite oder Daten wurden danach geändert, oder Landscapes fehlen im Level |
| error | Fehler, der Text nennt ihn |

## Nach dem Öffnen des Levels ist das Gelände weg?

World Partition lädt nur gewählte Bereiche. Im Fenster **World Partition** den Bereich markieren und **Load Region From Selection** wählen. Das Gelände ist gespeichert.

![World Partition](Build006_05/56_WorldPartition.png)

Direkt nach der Erzeugung wird das Gelände am Ursprung von selbst angezeigt.

## Größenordnung

Gemessen auf dem Entwicklungsrechner mit DGM1: rund 1,2 bis 1,7 s und 5,3 MiB je Kachel. Je Kachel reagiert der Editor so lange nicht. Der Assistent prüft Speicher und Festplatte vorher.

Die Bilder zeigen erzeugte Testdaten, keine amtlichen Höhen.
