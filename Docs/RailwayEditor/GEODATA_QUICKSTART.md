# Geodaten importieren – Kurzanleitung (Build 006.4)

Der Assistent prüft eine Referenzlinie und einen Ordner mit Höhendaten und ordnet beides der Strecke zu. Jede Datei wird nur einmal gewählt. Das Gelände selbst entsteht danach in einem eigenen Schritt.

## Was gebraucht wird

| Daten | Formate |
|---|---|
| Referenzlinie | KML, KMZ, GeoJSON, GPX, CSV mit bekannten Spalten |
| Höhen | GeoTIFF, ASC, XYZ |

ZIP-Archive bitte vorher entpacken. LiDAR (LAS, LAZ) wird erkannt, aber nicht unterstützt.

Die Rohdaten bleiben in ihrem Ordner. Sie gehören nicht in das Projekt und nicht in Git.

## Neue Strecke

1. **New Route**, Name, Spurweite und Ursprung eingeben ([Streckenassistent](WIZARD_QUICKSTART.md)).
2. Seite **Reference**: **Choose File...** und die Datei wählen. Die Prüfung startet von selbst.
   - Enthält die Datei mehrere Linien, die passenden anhaken.
   - KML ist immer WGS 84, die Strecke meist ETRS89. Beides darf hier gleichgesetzt werden (Unterschied etwa 1 m). Der Assistent fragt einmal danach.
3. Seite **Elevation**: **Add Folder...** und den Ordner mit den Höhendaten wählen. Unterordner werden mitgelesen.
4. Fehlt das Höhensystem, zeigt der Assistent den Text des Anbieters (`.meta`), falls einer daneben liegt. **Use These Values** übernimmt ihn. Sonst das System unter **Height system** wählen.
5. Unter **Where is the data from?** die Herkunft angeben. Für DGM1 aus Sachsen-Anhalt gibt es eine Vorlage. Die Daten von Download und Prüfung trägt nur der Benutzer ein.
6. Abdeckung ansehen, weiter bis **Summary**, dann **Create Route**.

![Abdeckung](Build006_04/27_Elevation_Coverage.png)

## Was die Zeichen bedeuten

| Zustand | Bedeutung |
|---|---|
| Not checked yet, Being checked | noch nicht geprüft, wird geprüft |
| Valid | wird verwendet |
| Partly suitable | wird verwendet, hat aber Lücken |
| Invalid | wird nicht verwendet, der Grund steht darunter |
| Not needed | doppelt oder außerhalb des Korridors |

Karte: grün vollständig, gelb teilweise, rot ohne Höhen, grau nicht geprüft, weiß die Linie. Ein Klick auf eine Kachel zeigt Einzelheiten.

**Fehlende Höhen werden nicht erfunden.** Mit Lücken kann es weitergehen. Der Assistent nennt die Breite, bis zu der die Daten vollständig sind, und das benötigte Gebiet in den Koordinaten der Dateien.

## Vorhandene Strecke

Strecke öffnen, dann **Tools > Railway > Import Geodata...**. Das Fenster hat dieselben Felder. Der Ursprung bleibt gesperrt. Vorhandene Linie und Quellen bleiben, solange nichts anderes gewählt wird.

Während des Imports bitte nichts an der Strecke ändern. Passiert es doch, bleibt die Änderung erhalten und der Import wird abgelehnt.

## Abbrechen und Fehler

- Vor **Create Route** entsteht im Projekt nichts.
- Neue Strecke: **Stop** hält zwischen zwei Schritten an. Danach **Continue**, **Undo Creation** oder **Keep Files**.
- Vorhandene Strecke: Entweder wird alles gespeichert, oder die Dateien sind wie vorher. Stürzt der Editor genau beim Speichern ab, kann ein Rest bleiben. Die Prüfung meldet ihn, ein neuer Import behebt ihn.

| Meldung | Hilfe |
|---|---|
| Datenordner auf diesem Rechner unbekannt | Ordner noch einmal wählen |
| Höhensystem unbekannt | beim Anbieter nachsehen, nicht raten |
| Datei nennt ein anderes System als gewählt | Auswahl mit **Clear** entfernen, die Angabe der Datei gilt |
| Daten liegen woanders | Ursprung und Linie vergleichen, sonst andere Dateien |
| Datei seit der Prüfung geändert | **Check Files** |

## Danach

**Tools > Railway > Terrain Corridor** erzeugt das Gelände. Linie, Breite und Dateien sind dort schon eingetragen. Ab Build 006.5 übernimmt das der Assistent.

## Lizenz

Die MIT-Lizenz des SDK gilt nicht für Geodaten. Für DGM1 aus Sachsen-Anhalt gilt „Datenlizenz Deutschland – Namensnennung – Version 2.0“ (dl-de/by-2-0). Der Quellenvermerk steht in den Assets und muss bei einer Veröffentlichung genannt werden.

Die Bilder zeigen erzeugte Testdaten, keine amtlichen Höhen.
