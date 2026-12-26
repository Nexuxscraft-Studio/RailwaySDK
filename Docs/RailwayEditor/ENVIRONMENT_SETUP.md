# Licht und Himmel – Create default environment (Build 006.5)

Damit ein neues Level nicht schwarz ist, legt RailwayEditor auf Wunsch eine einfache Tagesstimmung an. Es sind normale Unreal-Akteure ohne Verbindung zum SDK. Sie dürfen frei geändert oder gelöscht werden.

## Verwenden

- **Neue Strecke:** Seite **Level**, Option **Create default environment**. Für neue Level ist sie vorgewählt.
- **Vorhandenes Level:** **Add Light and Sky** in der Leiste oder unter **Tools > Railway**. Es braucht kein Gelände.

![Option](Build006_05/44_Environment.png)

## Was entsteht

Alle Akteure liegen im Outliner-Ordner `Environment` und sind immer geladen, auch mit World Partition.

| Akteur | Einstellung |
|---|---|
| Sun (Directional Light) | beweglich, 40° über dem Horizont, atmosphärische Sonne |
| SkyAtmosphere | Werte der Engine |
| SkyLight | beweglich, Echtzeit-Aufnahme. Folgt der Sonne ohne Build |
| VolumetricClouds | Wolkenmaterial der Engine |
| HeightFog | Dichte 0,005, ein Viertel des Engine-Werts |

Das ist kein Wetter- oder Tageszeitsystem.

## Schutz vorhandener Beleuchtung

- Gibt es einen der fünf Teile schon, wird er nicht verändert und nicht noch einmal angelegt.
- Nicht geladene Akteure werden mitgezählt.
- Enthält das Level ein eigenes Himmelssystem, etwa einen Blueprint mit Himmel und Licht, wird nichts angelegt.
- Schlägt ein Teil fehl, werden die Teile dieses Laufs wieder entfernt.
- **Undo Creation** entfernt nur Akteure, die der Assistent angelegt hat und die niemand geändert hat.

## Grenzen

- Ein Himmel, der nur aus einem normalen Mesh besteht (Sky Dome), wird nicht erkannt.
- Licht in nicht geladenen Level Instances oder in Blueprints, deren Klasse es nicht verrät, wird nicht erkannt. Das Fenster nennt dann die Zahl der nicht geladenen Objekte. Eigenes Licht vorher laden.
- **Add Light and Sky** speichert die neuen Akteure sofort. Strg+Z nimmt sie wieder heraus; danach das Level speichern.
