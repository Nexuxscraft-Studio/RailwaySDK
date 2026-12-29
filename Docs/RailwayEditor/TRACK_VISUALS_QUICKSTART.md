# Gleiskonstruktionen – Kurzanleitung (Build 006.9, Teil A)

Ein Gleis kann auf seiner Länge mehrere Konstruktionen haben, zum Beispiel Holzschwellen, dann Stahlschwellen, dann feste Fahrbahn. Es muss dafür nicht geteilt werden. Lage, Höhe, Überhöhung, Spurweite und Verbindungen ändern sich dabei nie.

Alle mitgelieferten Konstruktionen sind **erfundene Beispiele** (*SYNTH*), keine vermessenen Vorbilder.

![Bereich, Konstruktion und Übergang in Route Properties](Build006_09/images/01_Range.png)

## Eine andere Konstruktion in einem Bereich

1. **Select Track** oder **Edit Track**, Gleis anklicken.
2. Bereich wählen, einer von drei Wegen:
   - unten im **Height Profile** in der Zeile mit den Stationen ziehen,
   - Gleisstücke anklicken (Umschalt + Klick nimmt alle dazwischen) und **Selected Segments** drücken,
   - bei *Range (m)* zwei Stationen eintragen.
3. In Route Properties die Gruppe *Construction* aufklappen und bei **Track Construction** eine Konstruktion wählen. Sie erscheint sofort. Strg+Z nimmt sie zurück.

Ohne Bereich gilt die Auswahl für das ganze Gleis. **Remove Range** hebt den Bereich auf. *Applies To* zeigt immer, worauf die Auswahl wirkt. *Constructions of This Track* listet alle Teile; ein Klick darauf wählt den Teil aus.

## Weicher Übergang im Schotter

*Transition Length (m)* gilt für den Wechsel am **Anfang** des Bereichs. 0 ist ein Wechsel an einer Stelle. Ein größerer Wert formt den Schotter über diese Länge um, je zur Hälfte davor und dahinter; der kleinste ist 0,1 m. Das geht nur zwischen zwei Bettungen der Form *Ballast*. Schienen und Schwellen wechseln immer an der Stelle selbst.

![Schotter geht in anderen Schotter über](Build006_09/images/02_Blend.png)

## Eigene Konstruktion

1. Bereich oder Gleis wählen, **Make Own Copy** drücken. Die Kopie wird im Ordner der Strecke gespeichert.
2. *Construction Values* aufklappen und Werte ändern: Schwellenabstand, Schiene, Schwelle, Befestigung, Breite, Höhe, Neigung und Tiefe der Bettung, Material.

- *Used by* nennt, wie viele Gleise sich mit ändern.
- Konstruktionen des Plugins sind geschützt. Deshalb zuerst die Kopie.
- Strg+Z nimmt die Verwendung der Kopie zurück, nicht die Datei.
- Hat eine Bettung einen freien Querschnitt, erscheint **Use Simple Ballast Form**. Damit wird sie zu einfachem Schotter.

## Feste Fahrbahn

Eine Bettung der Form *Slab* hat Oberseite, Seiten, Unterseite und Enden. Beispiel: `DA_SYNTH_TrackVisual_1435_Slab_Solid`. Übergänge zu Schotter sind immer ein Wechsel an einer Stelle.

![Schotter endet an fester Fahrbahn](Build006_09/images/03_Slab.png)

## Spurweite

Eine Konstruktion kann angeben, für welche Spurweite sie gemacht ist (*Made for Gauge*). Passt das Gleis nicht dazu, wird sie mit Grund abgelehnt und die alte bleibt. Das Gleis wird nie geändert. 0 heißt: nicht angegeben.

## Gleisstöße

An Verbindungen und Wechseln liegen keine Schwellen mehr aufeinander, und Bettungen enden geschlossen. In **bestehenden Strecken** können dadurch an Stößen einzelne Schwellen fehlen oder dazukommen. Gleise in verschiedenen Gleis-Assets werden nicht aneinander angepasst; **Check Route** nennt sie.

![Stoß zweier Gleise mit verschiedener Konstruktion](Build006_09/images/04_Joint.png)

## Vor dem Speichern lesen

Strecken aus 006.7 und 006.8 öffnen ohne Umwandlung. **Wer eine Strecke mit 006.9 speichert, kann sie mit 006.8 nur noch ansehen, nicht ändern**; dort sieht man nur die erste Konstruktion. Vorher eine Kopie sichern. Einzelheiten: [gespeicherte Daten](Build006_09/SCHEMA_AND_DOWNGRADE.md) (englisch).

## Handprüfung für die Abnahme

Bitte mit einer **Kopie** der Strecke. Noch nicht ausgeführt.

| Nr. | Tun | Erwartung |
|---|---|---|
| 1 | **Open Route**, Strecke aus 006.8 | Alles wie vorher; nur an Stößen können Schwellen anders liegen |
| 2 | Gleis anklicken, im Height Profile in der Zeile der Stationen ziehen | Bereich in Ansicht, Profil und *Range (m)* gleich |
| 3 | *Track Construction* → `1000_Steel` (oder passend zur Spurweite) | Nur der Bereich ändert sich |
| 4 | Zwei benachbarte Gleisstücke wählen, **Selected Segments**, andere Konstruktion | Wechsel genau an den Grenzen der Stücke |
| 5 | Konstruktion mit falscher Spurweite wählen | Abgelehnt mit Grund, die alte bleibt |
| 6 | Zwischen `1000_Timber` und `1000_Steel` *Transition Length* 5 eintragen, dann 10000 | Schotter läuft weich über; zu lang wird abgelehnt, die größte Länge steht dabei |
| 7 | **Make Own Copy**, Schwellenabstand und Bettungsbreite ändern | Nur Gleise mit dieser Kopie ändern sich |
| 8 | Mehrmals Strg+Z und Strg+Y | Bild, Liste und Werte passen immer zusammen |
| 9 | **Split Track Here** im Bereich, dann **Join Tracks**, dann **Reverse Track** | Jede Konstruktion bleibt an ihrem Ort |
| 10 | Stoß und Wechsel aus der Nähe ansehen, auch von unten | Keine doppelten Schwellen, keine offenen Bettungen, kein Flimmern |
| 11 | Länge oder Radius im Gleis ändern, **Apply** | Wechsel wandern mit |
| 12 | **Save All**, Editor neu starten, **Open Route** | Alles unverändert |
| 13 | **Play** nahe am Gleis | Gleiches Bild wie im Editor. Gleis weiter als 2 km vom Spieler wird nicht geladen |
| 14 | Fenster schmal und niedrig ziehen | *Apply* und *Cancel* bleiben erreichbar, der Rest lässt sich scrollen |

Bitte bei Auffälligkeiten die Nummer, die Meldung und ein Bildschirmfoto notieren.
