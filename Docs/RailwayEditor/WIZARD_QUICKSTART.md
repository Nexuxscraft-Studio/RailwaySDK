# Streckenassistent – Kurzanleitung (Build 006.3, ergänzt in 006.4)

Der Assistent legt eine Strecke mit allen nötigen Dateien und einem Level an. Von Hand muss nichts erstellt werden. Gelände, Gleise und Luftbilder erzeugt er noch nicht.

## Starten

**New Route** in der Leiste des Railway Mode, oder **Tools > Railway > New Route**. Gibt es Entwürfe oder eine unterbrochene Erstellung, werden sie zuerst angeboten.

## Seiten

| Seite | Was einzugeben ist |
|---|---|
| 1 General | Name und Art: echter Ort oder synthetische Teststrecke. ID und Ordner ergeben sich aus dem Namen. Standardspurweite wählen. Ort/Region und Autor sind freiwillig |
| 2 Origin | Breite, Länge, Höhe und Herkunft der Höhe. Dezimalzahlen mit Punkt |
| 3 Reference | freiwillig: Datei mit dem Streckenverlauf ([Geodaten](GEODATA_QUICKSTART.md)) |
| 4 Elevation | freiwillig: Ordner mit Höhendaten. Breite des Geländes je Seite, Standard 3000 m |
| 5 Level | nichts nötig. Standard ist ein neues World-Partition-Level |
| 6 Imagery | nichts nötig. Nur eine Notiz für später |
| 7 Summary | prüfen, dann **Create Route** |
| 8 Create | Fortschritt und Bericht |

![Ursprung](Build006_03/02_Origin.png)

Für eine synthetische Strecke genügen Name und Standardspurweite.

## Standardspurweite

- Zur Wahl stehen 750, 900, 1000 und 1435 mm. Unter **Other gauge** geht jeder Wert von 100 bis 3000 mm, zum Beispiel 760.
- Sie ist nur die Voreinstellung für neu angelegte Gleise. Eine Strecke darf Gleise mit verschiedenen Spurweiten enthalten.
- Später ändern: Strecken-Asset öffnen, **Default Gauge Meters** (dort in Metern, zum Beispiel 0.75). Vorhandene Gleise ändern sich dadurch nicht.
- Strecken aus älteren Versionen haben den Wert 0, also „nicht festgelegt“. Sie bleiben ohne Eingriff gültig.

Der Autor steht im Strecken-Asset und ist für alle lesbar, die die Strecke bekommen.

## Ursprung und Höhe

- Der Ursprung ist der Nullpunkt der Strecke, zum Beispiel der erste Bahnhof. **Nach dem Erstellen ist er gesperrt.**
- Für Deutschland wählt der Assistent die Koordinatensysteme selbst: ETRS89, UTM-Zone nach der Länge, Höhen in DHHN2016 (NHN).
- GPS-Geräte zeigen oft die ellipsoidische Höhe. Sie liegt in Deutschland etwa 35 bis 50 m über der Höhe über NHN. Der Assistent rechnet nichts um und rät keine Höhe.
- Ist die Höhe geschätzt, geht es mit einer Warnung weiter. Für eine endgültige Strecke zuerst eine amtliche Höhe besorgen.
- Außerhalb Deutschlands: **Advanced** öffnen und die EPSG-Codes suchen.

## Abbrechen und später weitermachen

- Bis **Create Route** entsteht nichts im Projekt.
- Beim Seitenwechsel wird ein Entwurf gespeichert (`Saved/RailwayEditor/Drafts`, nur auf diesem Rechner). **Cancel** fragt, ob er bleiben soll.
- Bricht die Erstellung ab, gibt es drei Wege: **Continue**, **Undo Creation** (zeigt vorher die Liste der Dateien) und **Keep Files**.
- Strg+Z entfernt eine erstellte Strecke nicht. Nach dem Abschluss ist sie normaler Inhalt des Projekts.

## Schutz vorhandener Inhalte

- Vorhandene Dateien werden nie überschrieben. Ein belegter Name ist ein Fehler.
- Ein bestehendes Level braucht eine Bestätigung. Es kommt nur ein Akteur hinzu, der Streckenanker.
- Hat das offene Level ungespeicherte Änderungen, fragt der Editor vorher.
- **Undo Creation** löscht nur Dateien dieses Laufs, die seitdem unverändert sind.

## Danach

Die Strecke ist im Arbeitsbereich geöffnet, die Kamera steht beim Ursprung.

1. Ein neues Level ist leer und dunkel: **Window > Env. Light Mixer** legt Himmel und Licht an.
2. Geodaten nachträglich: **Tools > Railway > Import Geodata...**.
3. Gelände: **Tools > Railway > Terrain Corridor**. Linie, Breite und Dateien sind dort schon eingetragen.

![Arbeitsbereich nach dem Erstellen](Build006_03/09_Workspace.png)

Keine Zugangsschlüssel in Name, Beschreibung oder Notizen eintragen: Diese Texte werden gespeichert.

Die Bilder zeigen vorläufige Testdaten bei Gernrode. Die Höhe 204 m hat kein bestätigtes Höhensystem.
