# Gleise ändern und Höhenprofil – Kurzanleitung (Build 006.8)

Gelegtes Gleis lässt sich ändern, ohne es zu löschen: mit Zahlen, mit Griffen in der Ansicht und im Höhenprofil. Programmieren ist nicht nötig. Die Bilder zeigen eine **synthetische** Teststrecke.

![Ausgewählter Bogen mit Griffen, Höhenprofil und Werten](Build006_08/01_CurveSelected.png)

## So läuft jede Änderung

1. **Edit Track** drücken und ein Gleisstück anklicken.
2. Einen Wert in **Route Properties** eintragen, einen Griff ziehen oder das **Height Profile** benutzen.
3. Es erscheint eine **Vorschau**. Der Kasten *Preview of …, not applied yet* nennt das Gleis und die Wirkung: wie weit das Ende wandert, welche anderen Stücke sich bewegen, welche Neigungen sich ändern.
4. **Apply** und **Cancel** stehen in der 3D-Ansicht und oben in Route Properties. **Apply** oder Enter übernimmt alles in einem Schritt. **Cancel** oder Esc verwirft es. Vorher ist nichts geändert.

Grün: möglich. Gelb: möglich mit Hinweis. Rot: nicht möglich, der Grund steht dabei. Blau: ausgewählt. Mehrere Änderungen lassen sich in einer Vorschau sammeln. Eine nicht mögliche Eingabe ändert die Vorschau nicht; der Grund steht im Kasten.

![Abgelehnt mit Grund](Build006_08/08_Refused.png)

## Was sich mitbewegt

| Schalter | Wirkung |
|---|---|
| *Start Stays* | Alles hinter dem Stück bewegt sich mit |
| *End Stays* | Alles davor bewegt sich mit |
| *Both Ends Stay* | Beide Enden bleiben mit Höhe und Neigung. Das geht nur bei Gerade – Bogen – Gerade; die Geraden gleichen aus. Sonst wird abgelehnt, auch wenn das ganze Gleis nur eine einzige Neigung hat |
| *Keep Heights* | Höhenpunkte behalten ihre Höhe, Neigungen ändern sich |
| *Keep Gradients* | Neigungen bleiben, spätere Höhen ändern sich |
| *Transitions follow* | Übergangsbögen passen sich an den neuen Radius an |

Verbundenes Gleis wird nie still verschoben. Würde eine Verbindung aufgehen, wird die Änderung abgelehnt.

## Griffe

Weiße Quadrate an den Enden ändern die Länge, der Griff in der Bogenmitte ändert den Radius, die Griffe an den senkrechten Linien ändern die Höhe.

![Radius ziehen](Build006_08/02_DragRadius.png)

## Höhenprofil

![Höhenprofil: Punkt ziehen](Build006_08/03_HeightProfile.png)

- Das Fenster ist zuerst geschlossen: **Panels > Height Profile**. Die Bilder zeigen den Stand von 006.8; seit 006.10 sind die Werte links in *Selected Point*, *Heights from Terrain* und *View* gegliedert ([Benutzerhandbuch](EDITOR_USER_GUIDE.md#height-profile)).
- *Vertical Exaggeration* (früher *Heights x*) streckt nur das Bild.
- Weiß oder grün: das Gleis. Darunter das Gelände; schraffiert sind Auftrag und Einschnitt, nur zur Information. Das Landscape ändert sich nicht. Ohne Geländedaten bleibt eine Lücke.
- Darunter Bänder für Neigung, Geraden und Bögen, Überhöhung.
- Doppelklick setzt einen Punkt, Ziehen verschiebt ihn, Entf löscht ihn. Links stehen Station, Höhe, Neigung davor und danach, Länge und Radius der Ausrundung als Zahlen.
- **Constant Gradient** macht zwischen dem ersten und letzten ausgewählten Punkt eine gleichmäßige Neigung.
- Überhöhung: Punkte im unteren Band. Plus hebt die linke Schiene, minus die rechte. Rampen, die nicht zu einem Übergangsbogen passen, werden gemeldet.

**Heights from Terrain** schlägt Höhen nahe am Gelände vor. Größte Neigung und Ausrundungsradius tragen Sie selbst ein; es gibt keine Vorgabe. Lücken im Gelände werden nicht überbrückt, sondern gemeldet. Der Vorschlag gilt zwischen zwei ausgewählten Höhenpunkten oder für das ganze Gleis, die Enden behalten ihre Höhe. Er ist nur eine Vorschau.

![Vorschlag aus dem Gelände](Build006_08/04_FromTerrain.png)

## Teilen, verbinden, umkehren

- **Split Track Here** oder die Taste S teilt am markierten Ort. Lage, Höhe und Überhöhung bleiben gleich, beide Teile sind verbunden.
- **Join Tracks** macht aus zwei ausgewählten Gleisen eines. Darüber steht, ob es passt, und die größte Verschiebung. Passt etwas nicht, wird es benannt und nichts erzwungen.
- **Reverse Track** dreht die Fahrtrichtung um. Das Gleis bleibt liegen, die Station zählt vom anderen Ende.

![Geteiltes Gleis](Build006_08/05_Split.png)

![Umgekehrtes Gleis](Build006_08/07_Reversed.png)

Alle Tasten: [EDITOR_KEYBOARD_SHORTCUTS](EDITOR_KEYBOARD_SHORTCUTS.md).

## Handprüfung für die Abnahme

Bitte mit einer **Kopie** der Strecke. Der Projektinhaber hat die Prüfung am 28.12.2026 als bestanden gemeldet.

| Nr. | Tun | Erwartung |
|---|---|---|
| 1 | **Open Route**, Strecke wählen | Strecke und Gleise erscheinen |
| 2 | **Edit Track**, ein Bogenstück anklicken | Stück blau, Griffe sichtbar, Werte in Route Properties |
| 3 | *Length* ändern, **Apply**. *Radius* ändern, **Apply**. Danach den Radius mit dem Griff ziehen, Enter | Vorschau nennt die Wirkung; Schienen und Schwellen folgen nach dem Übernehmen |
| 4 | *Start Elevation* oder den Höhengriff ändern, dann *Gradient* | Höhe und Neigung wie eingegeben |
| 5 | Unten **Height Profile** ansehen, Maus darin bewegen | Der Ort wird in der Ansicht markiert, und umgekehrt |
| 6 | Doppelklick auf die Gleislinie, den Punkt ziehen, dann seine Höhe als Zahl eingeben | Punkt folgt, Zahl und Bild stimmen überein |
| 7 | *Vertical Curve* oder *Vertical Radius* eintragen, sehr großen Wert versuchen | Ausrundung erscheint; zu lange wird mit Grund abgelehnt |
| 8 | Doppelklick ins Band *Cant mm*, Wert eintragen, **Apply** | Rampe im Band; gelber Hinweis, wenn sie nicht zum Übergangsbogen passt |
| 9 | Ort anklicken, **Split Track Here** | Zwei Gleise, das Bild ändert sich nicht |
| 10 | Beide auswählen (Strg + Klick im Outliner), **Join Tracks** | Wieder ein Gleis |
| 11 | **Reverse Track** | Gleis liegt gleich, das Profil läuft andersherum |
| 12 | Mehrmals Strg+Z und Strg+Y | Gleis, Outliner und Profil passen immer zusammen |
| 13 | **Save All** | Keine ungespeicherten Dateien |
| 14 | Editor beenden und neu starten | – |
| 15 | **Open Route** | Alles ist unverändert da und lässt sich weiter ändern |
| 16 | **Play** drücken, Gleis ansehen, beenden | Geändertes Gleis wird gezeigt; Ändern ist währenddessen gesperrt |

Bitte bei Auffälligkeiten die Nummer des Schritts, die Meldung und ein Bildschirmfoto notieren.
