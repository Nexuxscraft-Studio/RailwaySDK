# Build 003.8 – mathematisches Review

## Nachprüfung der Korrekturen auf PR #14

**H1 und M1–M3 sind für die reproduzierten Fälle behoben.** Der ursprüngliche Bericht zu 2a33836 folgt unverändert als historischer Befund. Alle vier Fälle sind nun Teil von ProjectionTests.inl. Die lokale C++-Probe wurde mit den neuen MSVC-Objekten erneut ausgeführt und mit den 60-stelligen Referenzrechnungen verglichen.

| Fall | Nachprüfung |
|---|---|
| H1 | Global s = 10 und 5.999999999999845, im Fenster genau das innere Minimum. Auch die gespiegelte Klothoide besteht. |
| M1 | Nur s = 50 beim stationären Maximum am Start. Nur s = 1.5000000000000002e−8 beim zweiten Fall. Zusätzliche Tests beidseits der Einrastgrenze am Anfang und am Gelenk. |
| M2 | s = 1.6087527949772056 für den binären Krümmungswert. Zweite Probe mit κ = 0.01 ergibt 32.175062144549969. |
| M3 | Unverändertes Limit 50, NotConverged mit einem endlichen Kandidaten bei 60000000.846101038 und kleinerem Residuum. |

Die korrigierte Begründung steht in MATHEMATICS §9. Die Nachprüfung gilt für die getesteten Eingaben und Toolchains. Die Konditionierung nahe dem Kreismittelpunkt und die plattformabhängige Rundung bei M3 bleiben zu beachten.

## Ursprüngliches Review

Geprüft wurde Commit 2a33836 auf feature/build003-08-track-projection. **Empfehlung: PR #14 im Entwurf lassen.** Ein High- und drei Medium-Befunde. Kein Critical. Keine Änderung der Implementierung oder der verbindlichen Spezifikation.

## Methode und Grenzen

Eigenständige Gegenrechnung zum C++-Code mit Python Decimal (60 Stellen), ohne Aufruf der produktiven Geometriefunktionen für die Sollwerte. Für ψ = u²/100 wurden die Sinus- und Kosinusreihen mit je 40 Termen gliedweise integriert, Nullstellen durch 160 Bisektionen bestimmt. Für Kreise wurde der Winkel über die Arkustangensreihe berechnet. Die Eingabekoordinaten wurden aus den tatsächlich gerundeten double-Werten übernommen. Die Langstrecke verwendet u = s/10⁷ und eine entsprechend skalierte Phase.

Scripts/Test-TrackCore.ps1 unter x64 MSVC C++20 /O2 /fp:precise /W4 /WX erneut bestanden (0 Fehler). Zusätzliche lokale C++-Proben gegen die frisch gebauten Originalobjekte, gesonderte Kopie mit Iterationsprotokoll. Kein erneuter UE-Lauf. Unabhängigkeit betrifft die Rechenmethode, keine zweite personelle Begutachtung. Alle Einzelfälle verwenden den öffentlichen Builder, Start im Ursprung, Richtung +X, Höhe und Überhöhung null, Q.z = 0, Längen in Metern. Lokale Belege unter Report/Review38 (probe.cpp, oracle.py, results.txt, oracle.txt, trace.txt) sind keine registrierten Regressionstests.

## H1 – Klothoide verliert ein gültiges Minimum

ProjectionInterior.inl, FindInterior, Abtastung vor Newton. L = 10, κ von 0 bis 0.2, Q = (2.9900221750781664, 8.504703336781633), MaxPlanDistance = 10. Das Minimum liegt bei 6.000000000000047, Abstand 8.325. Die Konstruktion verwendet P(6) + 8.325 R(6), damit ist f′(6) ≈ 0.001 > 0.

| s | f(s) |
|---:|---:|
| 5 | −0.08417012749 |
| 5.99999 | −1.00083e−8 |
| 6.00001 | +9.99167e−9 |
| 6.02 | −1.33000e−5 |
| 7.5 | −0.185125745 |

Das Gitter sieht nur die beiden negativen Randwerte. Minimum und anschließendes Maximum liegen in derselben Zelle. Global kommt allein s = 10 zurück. ProjectPointNear mit Hint 6 und Fenster 0.001 meldet NoCandidate trotz des inneren Minimums. Die Ursache liegt vor der Verfeinerung, unabhängig von AABB und Kandidatenlimit.

MATHEMATICS §9 Schritt 2 wird befolgt, seine Vollständigkeitsbehauptung ist damit widerlegt. Empfehlung: vor Freigabe mit dem Owner die Nullstellenisolation präzisieren. Intervalle nur mit belastbarer Schranke auf f oder Monotonienachweis ausschließen, sonst adaptiv unterteilen und unentscheidbare Fälle explizit behandeln. Eine feste Gitterverfeinerung genügt nahe der Evolute grundsätzlich nicht. Global zwei Treffer und im Fenster genau einen prüfen.

## M1 – Endpunktregeln erzeugen zusätzliche Treffer

TrackProjection.cpp, Start- und Endprüfung, MATHEMATICS §9 Schritt 3. Bogen L = 50, κ = 0.01.

- Q = (0,150), Limit 151. Geliefert werden 50 und 0. Bei 0 gilt f = 0 und f′ = −0.5. Die Entfernung fällt ins Element hinein, der Anfang ist ein striktes einseitiges Maximum.
- Q = (1.5e−9,90), Limit 100. Geliefert werden 0 und 1.5e−8. Am Start gilt f = −1.5e−9, τ = 1.9e−9. Das echte Minimum liegt 15 δ vom Anfang entfernt. Die Schranke auf |f| ist nur notwendig für Stationsnähe, nicht hinreichend.

Die Tests entsprechen der wörtlichen Ungleichung, verletzen aber die Definition lokaler Minima. Der gleiche Schluss aus τ ist an Gelenken zu prüfen. Einseitiges Wachstum und tatsächliche Wurzellage absichern. Sonderregeln für Kreismittelpunkt und entgegengesetzte Gelenkableitungen separat erhalten. Keine pauschale Distanzverschmelzung.

## M2 – Stationsfehler nahe dem Kreismittelpunkt

ProjectionInterior.inl, atan2 mit 1 − κ·Querabstand. L = 2.5, κ = 0.2, Q = (1e−8,4.99999997), Limit 10. Abstand vom Mittelpunkt ≈ 3.16e−8, damit außerhalb der Ambiguous-Schwelle. Ergebnis 1.6087527866505327. Für den binären κ-Eingabewert ergibt atan2(x, 1/κ − y)/κ hochpräzise 1.6087527949772055, Abweichung 8.33e−9. Auch gegen den idealen Radius 5 beträgt sie 5.55e−9. Das API-Ziel 1e−9 für Punkte innerhalb 10 m wird verfehlt.

Die kleine radiale Komponente verliert durch Rundung des Produkts vor der Subtraktion signifikante Stellen. FMA und kompensierte lokale Komponenten prüfen, Konditionierung bei Rotation und Translation separat quantifizieren. Keine Ausweitung des Ambiguous-Radius ohne Spezifikationsentscheidung.

## M3 – NotConverged erreicht, letzter statt bester Schätzwert

ProjectionInterior.inl, Newton-Schleife und Report. Synthetischer Grenzfall mit L = 100000000, κ von 0 bis 2e−8, Q = (59227052.133103833,7133623.9705907116), Limit 10. Keine Reduzierung des Iterationslimits. Originalcode liefert reproduzierbar ETrackStatus::NotConverged, Count = 1, Abstand 0.93589682082002779. Der Statuspfad funktioniert. Die extreme Länge dient der Reproduktion, nicht als typisches Streckenmodell.

| Iteration vor Update | u | f |
|---|---:|---:|
| 46, 48, 50 | 60000000.846101038 | +4.64225e−9 |
| 47, 49 | 60000000.846101031 | −1.06160e−8 |

Ein ULP beträgt 7.45058e−9 m, mehr als das Schrittkriterium 1e−10. Newton wechselt zwischen den beiden benachbarten Zahlen. Nach Schritt 50 wird der untere Wert zurückgegeben. Referenz 60000000.8461010390283, der obere Wert ist näher und hat auch das kleinere Residuum. Die API fordert den besten Schätzwert. Empfehlung: bei erschöpftem Budget beide Klammerenden und den letzten Schritt auswerten, den besten gültigen Wert deterministisch wählen und NotConverged beibehalten. Regression auf Status, Anzahl, endliche Felder und Schätzerqualität ergänzen. Andere Compiler können einen anderen Rundungspfad nehmen.

## Weitere geprüfte Eigenschaften

Für die Gerade folgt u aus der orthogonalen Komponente entlang der Tangente. Die vorzeichenbehaftete Kreisformel berücksichtigt beide Drehsinne. Die Ableitung f′ = 1 + κ(P−Q)·R folgt aus T′ = κR. Bei konstantem Abstand im Kreismittelpunkt ist die Wahl der Umlaufanfänge eine Repräsentantenkonvention gemäß P4. Die bisherige Suite enthält Mehrfachumläufe, P1–P12, Gelenke und Fenster. Im Code beeinflusst der Heap die AABB-Prüfung nicht. Sortierung nach 3D-Abstand und dann Station bleibt von der horizontalen Extremwertsuche getrennt. Das löst die Vollständigkeitslücke H1 nicht.

Vor Freigabe H1 und den Widerspruch der Randregeln klären, alle vier Reproduktionen als Regressionen sichern und Standalone sowie UE erneut prüfen. Kein Merge durchgeführt.
