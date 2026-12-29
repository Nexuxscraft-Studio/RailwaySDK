# Gleise verlegen – Kurzanleitung (Build 006.7)

Gleise entstehen per Mausklick aus Geraden, Bögen und Übergangsbögen. Programmieren ist nicht nötig. Die Bilder zeigen eine **synthetische** Teststrecke.

![Bogen mit Übergangsbogen in der Vorschau](Build006_07/02_PreviewCurveWithTransitions.png)

## Erstes Gleis

1. **Route > Open Route** und eine Strecke wählen. Am besten zuerst eine **Kopie** der Strecke benutzen.
2. **Lay Track** drücken. Die Werte stehen rechts in den Fenstern **Track Placement** und **Track Snapping**. Sind sie nicht zu sehen, holt das Menü **Panels** sie nach vorn.
3. Links klicken: Startpunkt. Maus bewegen: Die Vorschau zeigt Länge, Richtung, Höhe und Neigung.
4. Nochmals klicken: Das Gleis ist gelegt, das nächste Stück beginnt an seinem Ende.
5. **Finish Track** oder Enter beendet das Gleis.
6. Strecke und Level speichern (**Save All**).

Grün: möglich. Gelb: möglich mit Hinweis. Rot: nicht möglich, der Grund steht neben der Maus.

## Einstellungen, die man oft braucht

| Ziel | Einstellung |
|---|---|
| Bogen | *Geometry* = Curve. Strg + Mausrad ändert den Radius |
| Bogen durch den Mauszeiger | *Radius Mode* = Through Mouse |
| Übergangsbögen von selbst | *Automatic Transition Curves* und *Transition Length* |
| einzelner Übergangsbogen | *Geometry* = Transition |
| dem Gelände folgen | *Snap to Terrain*. *Elevation Offset* ist die Schienenoberkante über dem Gelände |
| feste Höhe | *Snap to Terrain* aus, *Height From* = Elevation. Alt + Mausrad ändert sie |
| feste Neigung | *Gradient* und *Gradient Lock*. Umschalt + Mausrad ändert die Neigung |
| Überhöhung | *Cant*, nur im Bogen; braucht Übergangsbögen |
| Parallelgleise | *Enable Parallel Track Placement*, Anzahl, Abstand, Seite – vor dem ersten Stück |
| Aussehen von neuem Gleis | *Track Construction (new track)* |

Ein neues Gleis braucht zuerst eine Richtung. Es beginnt daher mit einer Geraden, an einem Gleisende oder mit *Set Start Direction*.

Mit *Snap to Terrain* liegen die Klickpunkte auf dem Gelände. Dazwischen bleibt das Gleis gleichmäßig und kann über oder unter dem Boden liegen. Das Gelände wird nie verändert. Damm und Einschnitt formen Sie [selbst mit den Landscape-Werkzeugen](EDITOR_USER_GUIDE.md#gleis-und-gelände).

KML-Linien sind nur zum Ansehen da. Gleise rasten nicht an ihnen ein.

![Parallelgleise](Build006_07/06_PreviewParallel.png)

## Verbinden

Nahe an einem Gleisende rastet die Maus ein. Passen Lage, Richtung, Höhe, Neigung, Überhöhung und Spurweite, wird verbunden (*Auto Connect*). Bei *Manual Connect* bestätigt **Connect Ends** oder die Taste C. Weichen folgen in Build 007.

## Auswählen und Ändern

**Select Track**, dann klicken. Strg + Klick fügt hinzu, Umschalt + Klick wählt bis hierher, Ziehen wählt mit einem Rechteck. Nebeneinanderliegende Stücke werden mit **Create Section** zu einem benannten Abschnitt. Name und Aussehen stehen in Route Properties, Entf löscht. Strg+Z und Strg+Y gelten für jeden Schritt.

Alle Tasten: [EDITOR_KEYBOARD_SHORTCUTS](EDITOR_KEYBOARD_SHORTCUTS.md).

## Handprüfung

Mit einer Kopie der Strecke:

1. Strecke mit **Open Route** öffnen.
2. **Lay Track** drücken.
3. Erstes gerades Stück: zwei Klicks auf dem Gelände.
4. Zwei weitere Stücke anhängen, ohne neu zu beginnen.
5. *Geometry* = Curve, mit Strg + Mausrad den Radius ändern, klicken.
6. *Automatic Transition Curves* aus- und einschalten und die Vorschau vergleichen. Schon gelegtes Gleis darf sich nicht ändern.
7. *Snap to Terrain* aus- und wieder einschalten.
8. *Elevation* und *Gradient* ändern, auch mit dem Mausrad.
9. **Finish Track**, dann zwei Parallelgleise mit einer Geraden und einem Bogen legen.
10. Zwei freie Enden verbinden.
11. *Track Construction (new track)* wählen und ein Stück legen. Schon gelegtes Gleis ändert sich dadurch nicht.
12. **Select Track**: ein Stück wählen, aus drei Stücken einen Abschnitt machen und benennen.
13. Mit Strg, Umschalt und Rechteck mehrere Teile wählen, das Aussehen gemeinsam ändern: Nach dem Anklicken liegt *Route Properties* vorn, dort *Track Construction (whole track)* wählen. Es gilt für das ganze Gleis. *Clear* in der Liste führt zurück zu einfachen Schienen.
14. Mehrmals Strg+Z und Strg+Y. Gleis, Outliner und Auswahl müssen zusammenpassen.
15. **Save All**, Editor beenden, neu starten, **Open Route**: Alles muss unverändert da sein.
16. **Play** drücken und das Gleis ansehen, dann beenden. *Route Validation* prüfen.

Bitte bei Auffälligkeiten die Nummer des Schritts, die Meldung und ein Bildschirmfoto notieren.
