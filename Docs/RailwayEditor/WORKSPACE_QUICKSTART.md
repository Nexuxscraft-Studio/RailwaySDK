# Railway-Arbeitsbereich – Kurzanleitung (Build 006.10)

Der Arbeitsbereich zeigt die geöffnete Strecke, ihre Werte und ihre Probleme. Neue Strecken legt der [Assistent](WIZARD_QUICKSTART.md) an. Gleise: [Kurzanleitung](TRACK_PLACEMENT_QUICKSTART.md). Alles im Überblick: [Benutzerhandbuch](EDITOR_USER_GUIDE.md). Das Luftbild folgt in einem späteren Build.

![Arbeitsbereich mit synthetischer Teststrecke](Build006_10/01_Layout.png)

## Öffnen

1. **Tools > Railway > Open Railway Workspace**. Das aktiviert den *Railway Mode*. Sind noch keine Railway-Fenster offen, erscheinen Route Outliner, Route Properties, Track Placement und Track Snapping.
2. **Route > Open Route** wählen und eine *Railway Route Definition* öffnen. Das zugeordnete Level wird mit geöffnet; vorher fragt der Editor nach ungespeicherten Änderungen. Danach ist der *Railway Mode* aktiv und zeigt die Koordinaten der Kamera. Enthält ein Level genau eine Strecke, wird sie auch beim normalen Öffnen des Levels geöffnet.

Die Streckendefinition ist der Einstieg in eine Strecke. Ihr Feld **Level** steht im Asset Editor und in Route Properties ganz oben, darunter **Open Route** und **Use Open Level**. Der Assistent trägt das Level selbst ein.

![Level einer Strecke im Asset Editor](Build006_05/60_Route_Level.png)

### Ältere Strecken ohne Level

Strecken, die vor dieser Änderung in Build 006.5 entstanden sind, haben noch kein Level. Sie bleiben benutzbar und werden nicht von selbst geändert. Zwei Wege:

- **Open Route**: Wenn genau ein gespeichertes Level die Strecke enthält, bietet der Editor es an. *Ja* öffnet und trägt es ein, *Nein* öffnet nur die Strecke, *Abbrechen* ändert nichts.
- Das richtige Level öffnen, die Strecke im Route Outliner auswählen und **Use Open Level** drücken. Das geht nur mit einem gespeicherten Level, das die Strecke genau einmal enthält.

Danach die Strecke speichern. Strg+Z nimmt die Zuordnung zurück.

## Fenster

| Fenster | Inhalt |
|---|---|
| Route Outliner | Teile der Strecke mit Suche. Doppelklick zeigt die Strecke im Viewport |
| Route Properties | Werte des ausgewählten Teils. Nach dem Öffnen ist die Strecke selbst ausgewählt. Änderungen sind mit Strg+Z rückgängig zu machen und müssen gespeichert werden |
| Track Placement, Track Snapping | Werte für den Gleisbau |
| Height Profile | Höhen, Neigungen und Überhöhung ([Kurzanleitung](TRACK_GEOMETRY_EDITING_QUICKSTART.md)) |
| Route Validation | Probleme mit Ursache und nächstem Schritt. **Go to** zeigt die Stelle |

Die Fenster lassen sich frei verschieben. Das Menü **Panels** blendet jedes einzeln ein und aus. **Panels > Reset Railway Layout...** ordnet alle für den Streckenbau an, nach einer Rückfrage. Unreal merkt sich Ihre Anordnung.

## Gut zu wissen

- Auswählen, Verschieben und Kamera funktionieren wie im normalen Auswahlmodus.
- Eine graue Schaltfläche nennt den Grund, wenn der Mauszeiger darauf steht.
- Während *Play In Editor* ist die Strecke schreibgeschützt.
- **Route > Close Route** ändert weder Assets noch Level.
- Einstellungen: **Editor Preferences > Plugins > Railway Editor**.
- Die bisherigen Importfenster bleiben unter **Tools > Railway**.
