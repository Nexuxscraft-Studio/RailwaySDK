# Build 003.4 – Unabhängiges mathematisches Review (Klothoiden)

| | |
|---|---|
| Reviewer | Claude Code (Opus 5.5), unterstützt durch die Subagenten RailwayTrack, RailwayCore, RailwayPhysics und RailwayQA |
| Datum | 2026-12-19 |
| Branch / Commit | `feature/build003-04-clothoids` @ `73bee52` (Implementierung `3f3ec78`, Basis `617907c`) |
| Modus | Nur Review. Am produktiven C++-Code wurde nichts geändert, es gab keinen Merge und keine Arbeit an 003.5 |
| Spezifikation | `MATHEMATICS.md` §2–4, `VALIDATION_AND_TESTS.md` §2–3, `IMPLEMENTATION_ROADMAP.md` 003.4, `ARCHITECTURE.md`, `API_SPECIFICATION.md` |

## 1. Ergebnis

**Empfehlung: GO für den Merge von Build 003.4**, mit den Auflagen aus Abschnitt 6.

Es gibt keine Critical- und keine High-Befunde. Die Implementierung setzt den normativen Algorithmus aus MATHEMATICS §4.3 korrekt um. Das zeigt neben dem Code-Review eine unabhängige 50-stellige Referenzrechnung (Abschnitt 3): Sie deckt Fälle ab, die die Automationstests nicht erfassen, und alle Abweichungen liegen auf Rundungsniveau (≤ 1 ulp der Ergebniskoordinate). Die Medium-Befunde betreffen die **Aussagekraft der Tests** und Verträge für spätere Builds, nicht falsche Ergebnisse.

## 2. Prüfumfang und Abgleich mit der Spezifikation

| Prüfpunkt | Befund | Fundstelle |
|---|---|---|
| Gerade | `P = P0 + u·(cos ψ0, sin ψ0)`, gemeinsamer Pfad mit dem Bogen (sinc entfällt) | `TrackAlignment.cpp:252-257` |
| Kreisbogen | Sehnenform `u·sinc(κu/2)` entlang des mittleren Kurses, `Railway::Math::Sinc` mit `FRadians` | `TrackAlignment.cpp:253-257` |
| Klothoide: Kurs | `ψ0 + u(κ0 + c·u/2)` geschlossen, gewrappt auf (−π, π] | `:199-202`, `:269` |
| Klothoide: Krümmung, Rate | `κ0 + c·u`, bei `u == L` exakt `κ1`; Rate `c = (κ1−κ0)/L`, für Gerade/Bogen 0 | `:287`, `TrackHorizontalBuilder.cpp:74-79` |
| Knotenzahl | `N = max(1, ceil(K·L/Θ))`, `K = max(|κ0|,|κ1|)`, Θ = 1 rad | `:219-220` = §4.3 |
| Knoten-Rekursion | `p̃_{k+1} = p̃_k + e^{i(ψ_k−ψ0)}·Q(κ_k, c, h)` relativ zum Elementstart, absolute Richtung je Knoten | `:224-236` = §4.3 |
| Abfrage | `k = min(N−1, ⌊u/h⌋)`, `τ = u − k·h`, `p0 + e^{iψ0}p̃_k + e^{iψ_k}Q(κ_k, c, τ)`; höchstens ein Teilstück | `:239-251` = §4.3 |
| Phase in Q | Relativ zum Knoten. Wegen \|φ(τ)\| ≤ ∫\|κ\| ≤ K·τ gilt \|Phase\| ≤ Θ, auch bei Wendepunkten; die Schranke 2Θ der Spec ist konservativ. Keine großen Argumente in sin/cos | `:199-215` |
| GL-8-Konstanten | Mit 50 Stellen nachgerechnet (Newton auf P₈): alle Ziffern korrekt, Hinweis in L-1 | `TrackConstants.h:20-27` |
| Division durch c | Keine; κ0 = κ1 läuft über denselben Quadraturpfad (stetig für c → 0) | §4.4 erfüllt |
| Validierung | NonFinite, NonPositiveLength, CurvatureSanity (`max|κ| > 1`), ClothoidTooLong (`K·L > 64`), nicht endliche Rate, nicht endlicher Endpunkt | `TrackHorizontalBuilder.cpp:36-84` |
| Stationssummen | Neumaier-kompensierte Präfixe, unverändert gegenüber 003.2 | `:62-71` |

Abweichungen von der Spezifikation: (a) Ein Knoten belegt 40 B statt der geschätzten 32 B, weil zusätzlich die Knotenkrümmung gespeichert wird (L-3). (b) Elementübergänge werden noch nicht validiert. Das ist laut Header ausdrücklich Scope von 003.7 (M-3).

## 3. Unabhängige Validierung

### 3.1 Methode

- **Referenz:** eine eigene Python-Implementierung (`decimal`, 60 Stellen). Sie verwendet **nicht** `track_reference.py`. Das Integral wird gliedweise als Potenzreihe von `exp(i(a t + b t²))` auf Stücken mit ≤ 0,05 rad Phasenänderung berechnet, mit exakter Rotation über den absoluten Kurs. Die Eingaben werden zuerst auf binary64 gerundet, damit die Referenz genau dieselben Doubles sieht wie der C++-Code.
- **Kontrolle der Referenz:** H5 (u = 30 und 60), H7 und H9 aus VALIDATION_AND_TESTS §3.1 werden auf alle 15 Nachkommastellen reproduziert.
- **Prüfling:** die unveränderten Quellen `TrackAlignment.cpp`, `TrackHorizontalBuilder.cpp` und `TrackTypes.cpp`, kompiliert mit MSVC 14.44 (`/std:c++20 /O2 /fp:precise /W4 /WX`) zusammen mit einem Review-Treiber außerhalb des Repositorys.
- **Nachlauf:** die committeten Kernfälle (`Scripts/TrackCoreMain.cpp`) mit demselben Compiler: `TrackCore: 0 failures`.

### 3.2 Ergebnisse (Fälle ohne Abdeckung durch die Automationstests)

| Fall | κ0 → κ1 [1/m], L [m], Startpose | N | Stationen | max. Positionsfehler [m] | max. Kursfehler [rad] |
|---|---|---|---|---|---|
| H10 innen | 0 → 0,05, 200 | 10 | 0, 13,7, 20, 47,3, 101,01, 140, 199,999, 200 | 1,9e-14 | 7,4e-16 |
| Wendepunkt, viele Stücke | −0,2 → +0,2, 150 | 30 | 9 inkl. Wendepunkt ±0,1 | 5,1e-14 | 4,2e-15 |
| Große Pose | +0,01 → −0,03, 200, P0 = (90000, −90000), ψ0 = 2,9 | 6 | 8 | 1,06e-11 (≤ 1 ulp je Koordinate) | 4,4e-16 |
| K·L = 64 (Grenzfall) | −1 → +1, 64 | 64 | 9 | 2,6e-15 | 2,9e-15 |
| Links-/Rechtskurve | 0 → ∓0,2, 320 | 64 | 6 | 2,5e-14 | 2,2e-15 |
| 5 km, ein Stück | 1e-4 → 1/9000, 5000 | 1 | 4 | 4,3e-13 | 2,5e-17 |
| 5 km, 64 Stücke | 0 → 0,0128, 5000 | 64 | 6 | 4,6e-13 | 4,3e-16 |
| 100 km, 64 Stücke | 0 → 6,4e-4, 1e5, P0 = (1000, 2000), ψ0 = −1 | 64 | 4 | 7,6e-12 (≤ 8 ulp) | 1,4e-15 |
| Δκ = 1e-15 | 0,002 → 0,002 + 1e-15, 100 | 1 | 50, 100 | 8,9e-15 | 7,5e-18 |
| κ0 = κ1 als Klothoide | 0,002 → 0,002, 100 | 1 | 50, 100 | 8,9e-15 | 7,9e-18 |
| Auslauf links, Pose | −0,02 → 0, 120, P0 = (−500, 250), ψ0 = −3,1 | 3 | 4 | 5,6e-14 | 4,2e-16 |

Zusätzliche Eigenschaften, gemessen am C++-Code:

| Eigenschaft | Ergebnis | Toleranz / Erwartung |
|---|---|---|
| Positionssprung an Knoten (`nextafter` links/rechts), H10 / Wendepunkt-30 / K·L = 64 / 5 km-64 | 7,1e-14 / 6,1e-14 / 1,6e-14 / 1,9e-12 m | Positionskontinuität: rundungsbegrenzt, ≈ 4e-16·L |
| Kurssprung an Knoten | ≤ 2,5e-14 rad | Kurs geschlossen, stetig |
| Spiegelsymmetrie 0 → ±0,2, L = 320, 3201 Stationen | **0** (bitgleich) | 4·ε·L = 2,8e-13 m |
| Knotenzahl bei K·L = 1 / 1+1ulp / 63 / 64 | 1 / 2 / 63 / 64 | §4.3 |
| Kette 1000 × 77,7 m (77,7 km), lokale Station am Elementmittelpunkt | 5,8e-12 m Abweichung zum Einzelelement | Stationsrundung bei s ≈ 7,8e4 |
| Länge 1e-300 mit κ1 = 1 / Länge 4,9e-324 (subnormal) | gebaut / `NonFinite` (Rate unendlich) | definiert, kein UB |
| Länge 1e300 mit κ = 0 bzw. K·L = 10 | gebaut, N = 1 bzw. 10 | definiert |
| Startkurs 1e18 rad | gebaut, exakt gewrappt (`std::remainder`) | siehe L-6 |

**Fazit:** Alle Toleranzen aus VALIDATION_AND_TESTS §2 werden für Elemente bis 5 km mit einem Faktor ≥ 20 eingehalten, meist ≥ 1000. Einzige formale Überschreitung: Bei der großen Pose liegt der euklidische Fehler mit 1,06e-11 m knapp über der absoluten Klothoidentoleranz von 1e-11 m. Das ist aber exakt die Darstellungsgrenze von double bei |x| ≈ 9e4 m (ulp = 1,46e-11 m), keine Ungenauigkeit des Algorithmus. Daraus folgt M-4 für die Toleranzpolitik.

## 4. Architekturprüfung

| Thema | Bewertung |
|---|---|
| Engine-Unabhängigkeit | `TrackCore/` bindet nur die Standardbibliothek und das header-only `RailwayMath.h` ein. Die Standalone-Kompilierung mit MSVC außerhalb von UBT war im Review erfolgreich |
| Präzision / Einheiten | Durchgehend `double` und SI (m, rad, 1/m, 1/m²). Kein Mischen von Grad/Radiant oder m/cm. `FRadians` wird korrekt an `Sinc` übergeben |
| RailwayCore / RailwayDefinitions | `TTrackScalar` ist bewusst getrennt von `Units::TQuantity`, weil dieser Typ keinen Default-Konstruktor hat; das ist begründet und kommentiert. Die Abbildung von RailwayDefinitions-Assets auf `FHorizontalElementDesc` ist noch nicht vorhanden (Scope 003.8/003.9) |
| Thread-Sicherheit | Die Alignment ist nach dem Build unveränderlich (`shared_ptr<const>`), es gibt keine veränderlichen Caches, die Serial ist atomar und der Cursor gehört dem Aufrufer. Parallele const-Abfragen sind sicher. Ein Stresstest **wurde nicht ausgeführt** |
| Speicher | Höchstens 65 Knoten × 40 B = 2,6 KB je Klothoide (gemessen mit `sizeof`) |
| Komplexität | Build O(n + ΣN). Abfrage O(1) mit Cursor, sonst O(log n), plus höchstens 8 sin/cos-Paare. Keine Allokation in Abfragen |
| Erweiterbarkeit | Höhenprofil und Überhöhung sind unabhängig (eigene Schichten, gleiche Stationsbasis). Bloss- oder Sinus-Übergänge brauchen einen Typ-Switch in `Turn`, `IntegratePiece`, `EvaluateHeading` und `EvaluateCurvature` (L-4). Das Knotenlayout (lokale Position, absolute Richtung, κ) trägt diese Typen ohne Änderung am Datenvertrag |

## 5. Befunde

### Critical

Keine.

### High

Keine.

### Medium

**M-1 – Teilstücke mit Knotenindex ≥ 1 und Startposen ≠ 0 sind nur durch einen Selbstkonsistenztest abgesichert**
- Datei: `Private/Tests/TrackClothoidCases.h:36-46, 79, 106`
- Ursache: Von den Referenzfällen H5–H9 und dem 5000-m-Fall hat **jeder nur N = 1**. H10 (N = 10) wird nur bei `u = L` geprüft, und dieser Pfad gibt Knotendaten zurück, ohne ein Teilstück zu integrieren. Alle Referenzfälle beginnen bei Pose 0. T-H-KNOTS vergleicht gegen den internen Cache, mit τ ≈ 1e-14. Mutationen wie „`E.K0` statt Knotenkrümmung im Teilstück“, „Teilstück mit Startrichtung statt Knotenrichtung rotiert“, „falsches h bei der Abfrage“ oder „Startpose ignoriert“ erkennt deshalb **nur** T-H-SUBSTATION (Zeile 106). Das ist ein Selbstkonsistenztest ohne unabhängigen Sollwert. Codex' Vergleich mit 41 Stationen (BUILDLOG) lief über einen temporären Treiber und ist nicht committet.
- Lösung: Die literalen Referenzwerte aus Anhang A als Tests aufnehmen: H10 an Innenstationen, den Wendepunktfall −0,2 → +0,2 über L = 150 (N = 30), K·L = 64 (N = 64), 5 km mit N = 64 und einen Klothoidenfall mit Pose ≠ 0. Dazu den 1000-m-Fall (N = 7) und den 400-m-Fall (N = 14) aus `track_reference.py`. Ergänzend eine implementierungsunabhängige Identität: Bei antisymmetrischer Krümmung (κ0 = −κ1) ist die Kurve punktsymmetrisch zum Mittelpunkt, also gilt für jede Pose `P(s) + P(L−s) = P(0) + P(L)`. Ein Beispiel: `Spiral(−1/30, 1/30, 400)` mit N = 14 an s ∈ {37,3; 137,3; 199,9}, Toleranz ≈ 2e-11 m. Diese Identität erkennt alle oben genannten Mutationen ohne externe Sollwerte.

**M-2 – Einseitige Krümmung und Rate an Klothoidenübergängen sind nicht getestet**
- Datei: `Private/Tests/TrackClothoidCases.h` (fehlt); Logik in `TrackAlignment.cpp:138-145, 176, 287`
- Ursache: Die Logik ist korrekt (`Before` liefert bei `u = L` exakt κ1, `After` liefert κ0 des Folgeelements), getestet ist aber nur der Übergang Bogen–Gerade (003.3). Für Klothoiden fehlen Before/After-Prüfungen von κ und dκ/ds an den Übergängen Gerade–Klothoide und Klothoide–Bogen. Ebenso fehlt die Prüfung, dass die Rate für Gerade und Bogen genau 0 ist. Spurführung, Fahrzeugdynamik und Ruckberechnung hängen direkt an diesen Werten.
- Lösung: Die Kette J1 (VALIDATION §3.x: Gerade – Klothoide – Bogen – Klothoide – Gerade) mit abgeleiteten Posen aufbauen. An jedem Übergang κ und Rate für `Before` und `After` mit literalen Sollwerten prüfen.

**M-3 – Positions- und Kurskontinuität zwischen Elementen wird nicht erzwungen**
- Datei: `Private/TrackCore/TrackHorizontalBuilder.cpp:28-87`
- Ursache: Jedes Element trägt seine explizite Startpose, und Lücken oder Knicke werden stillschweigend akzeptiert. Das ist im Header als 003.7-Scope dokumentiert und der Builder ist intern, also **kein aktiver Fehler**. Es ist aber das größte Risiko für spätere Fahrzeugphysik: Ein Kursknick von 1e-6 rad erzeugt einen unphysikalischen Querimpuls.
- Lösung: In 003.7 `PositionGap` (1e-6 m) und `HeadingKink` (1e-9 rad) verpflichtend als Fehler einführen, bevor eine öffentliche oder asset-basierte Build-Funktion entsteht. Zusätzlich die Stationen von Krümmungssprüngen mit Δκ abfragbar machen, damit ein Integrator mit festem Schritt dort unterteilen oder den Impuls explizit anwenden kann (siehe auch ARCHITECTURE G2).

**M-4 – Die Toleranzpolitik berücksichtigt den Koordinatenbetrag nicht**
- Datei: `Docs/RailwayTrack/VALIDATION_AND_TESTS.md` §2 (Klothoide L ≤ 1 km: 1e-11 m)
- Ursache: Die absolute Toleranz 1e-11 m liegt unter der Auflösung von double ab |x| ≳ 4,5e4 m (ulp 7,3e-12 m; bei 9e4 m: 1,46e-11 m). Ein korrekt gerundetes Ergebnis würde einen künftigen Test mit großer Pose (wie T-H-STRAIGHT-OFFSET, aber für Klothoiden) scheitern lassen (gemessen: 1,06e-11 m bei ≤ 1 ulp). Routenlokale Koordinaten im Bereich von 10–100 km sind realistisch.
- Lösung: Toleranz `max(Tol_abs, 4·ulp(max(|x|, |y|)))` für Positionsvergleiche, oder die Tests in Elementkoordinaten (relativ zu P0) vergleichen. Toleranzen im Spec-Dokument entsprechend ergänzen; keine Anpassung des Algorithmus.

### Low

**L-1 – Literal des äußeren GL-8-Knotens ergibt nicht das nächstgelegene double**
- Datei: `Public/TrackCore/TrackConstants.h:21-22`
- Ursache: Der exakte Wert 0,96028985649753623168… liegt fast genau zwischen zwei doubles. Das 17-stellige Literal `0.96028985649753623` rundet auf das untere double, korrekt gerundet wäre das obere (Abstand 1 ulp = 1,1e-16). Die anderen sieben Konstanten ergeben das nächstgelegene double. Auswirkung: relativ ~1e-16, messtechnisch nicht nachweisbar. T-H-GL besteht.
- Lösung: Literale mit 20 oder mehr signifikanten Stellen angeben (z. B. `0.96028985649753623168`), damit jede Konstante korrekt gerundet ist.

**L-2 – Teststärke im Detail**
- Datei: `Private/Tests/TrackClothoidCases.h:34, 117`
- Ursache: (a) Zeile 34 berechnet die Soll-Rate mit derselben Formel wie die Implementierung. (b) Der Test für ClothoidTooLong (Zeile 117) verwendet κ0 = −1, κ1 = 0. Eine fehlerhafte Prüfung, die nur |κ0| auswertet, bleibt daher unentdeckt. (c) Spiegelsymmetrie wird für Klothoiden nur indirekt geprüft (H5/H5L je gegen die Tabelle bei 1e-11), nicht mit 4·ε·L.
- Lösung: (a) literale Sollraten (z. B. H5: 0,005/60 = 8,333…e-5); (b) zusätzlich `Spiral(0, -1, nextafter(64, 65))` → `ClothoidTooLong`; (c) H5 gegen H5L direkt mit 4·ε·L vergleichen (gemessen: bitgleich).

**L-3 – Interne Strukturen in öffentlichen Headern; Knotengröße**
- Datei: `Public/TrackCore/TrackElements.h:16-36`
- Ursache: `FHorizontalElement` und `FClothoidKnot` sind Laufzeit-Interna, liegen aber unter `Public/` und binden Konsumenten an das Layout. Ein Knoten belegt 40 B statt der in ARCHITECTURE §168 geschätzten 32 B; die Krümmung je Knoten ist redundant (`κ0 + c·u_k`), und `Knots[N].Curvature` wird nie gelesen.
- Lösung: Die Strukturen nach `Private/TrackCore/` verschieben oder als „internal contract“ kennzeichnen. Die ARCHITECTURE-Schätzung auf 40 B korrigieren oder auf die Knotenkrümmung verzichten (Abwägung: ein Multiply-Add pro Abfrage).

**L-4 – Typannahme „lineare Krümmung“ ist nicht gekapselt**
- Datei: `Private/TrackCore/TrackAlignment.cpp:199-215, 250, 269, 287`
- Ursache: `Turn`, `IntegratePiece`, `EvaluateHeading` und `EvaluateCurvature` setzen eine konstante Rate `E.Rate` voraus. Bei einem künftigen Bloss-Element wäre `HorizontalRate = E.Rate` still falsch.
- Lösung: Bei der Einführung weiterer Übergangstypen (MATHEMATICS §4.7) in allen drei Auswertern nach Typ verzweigen; dκ/ds geschlossen aus κ'(v)/L berechnen. Jetzt als bekannte Einschränkung dokumentieren.

**L-5 – Klothoide mit κ0 = κ1**
- Datei: `Private/TrackCore/TrackHorizontalBuilder.cpp:45-50`, `TrackAlignment.cpp:290-298`
- Ursache: Wird als Klothoide akzeptiert (spezifikationskonform: der Typ, nicht c, bestimmt die Methode, und der Fall ist mit 8,9e-15 m genau). `GetArcRadius` liefert dafür aber `InvalidInput`. Das ist ein Autoren-Grenzfall, der in 003.7 als Warnung sinnvoll wäre.
- Lösung: Verhalten in der API-Spezifikation dokumentieren; optional als Validierungswarnung (nicht als Fehler) melden.

**L-6 – Unplausible, aber endliche Eingaben werden akzeptiert**
- Datei: `Private/TrackCore/TrackHorizontalBuilder.cpp:36-43`
- Ursache: Ein Startkurs von 1e18 rad oder eine Startposition von 1e308 m wird gebaut. Das Wrapping ist exakt, deshalb keine Fehlfunktion, aber ein Zeichen für korrupte Daten. `PlanPosition` setzt außerdem nicht-leere Knoten voraus (`Knots.size() − 1`); der Builder garantiert das, die Funktion ist intern.
- Ursache (2), `TrackAlignment.cpp:239-251`: `PlanPosition` prüft seine Vorbedingungen nicht. Leere Knoten lassen `size() − 1` überlaufen (Lesezugriff außerhalb der Grenzen). Ein NaN-Wert oder u < −h macht `static_cast<size_t>(U/H)` zu undefiniertem Verhalten, und u > L extrapoliert still. Heute ist das nur über den Builder und die geklemmte `LocalStation` erreichbar, also nicht aktiv. RailwayCore stuft es als Medium ein; ich bewerte es wegen der fehlenden Erreichbarkeit als Low, es muss aber vor jedem weiteren Aufrufer (Projektion 003.8) behoben sein.
- Lösung: In 003.7 Plausibilitätsgrenzen für Pose und Kurs (z. B. |ψ0| ≤ 4π, |P0| ≤ 1e7 m) als Sanity-Fehler ergänzen. In `PlanPosition` NaN zurückgeben, wenn `Knots.size() < 2`, `!isfinite(U)` oder U außerhalb von [0, L] liegt; dann greifen die bestehenden Endlichkeitsprüfungen. Für jeden Fall einen Regressionstest.

**L-7 – Toleranz von T-H-KNOTS skaliert nicht mit L; τ leicht außerhalb von [0, h]**
- Datei: `VALIDATION_AND_TESTS.md` §3.1 (T-H-KNOTS, 1e-12 m)
- Ursache: Gemessen sind die Knotensprünge rundungsbegrenzt, ≈ 4e-16·L (5 km: 1,9e-12 m). Die feste Schranke von 1e-12 m gilt nur für H10 und wäre für lange Elemente zu eng.
- Ursache (2): An Knotennachbarn wird τ = u − k·h durch Rundung minimal negativ (RailwayTrack: bis −1,8e-16·L) oder minimal größer als h. GL-8 ist dort glatt fortsetzbar, das Ergebnis bleibt stetig (Knotensprünge oben gemessen).
- Lösung: Die Kontinuitätstoleranz als `max(1e-12 m, 16·ε·L)` formulieren, bevor T-H-KNOTS auf längere Fälle ausgedehnt wird. Das τ-Verhalten im Code kommentieren; ein Klemmen ist nicht nötig.

**L-8 – Weitere Hygiene-Punkte (RailwayCore, RailwayTrack)**
- `Scripts/Test-TrackCore.ps1:6-7`: Der Boundary-Scan erfasst nur sechs Muster. Es fehlen u. a. `FString`, `FName`, `TSharedPtr`, `FMath`, `int32`, `TEXT`, `ensure`, `UCLASS`/`USTRUCT`/`GENERATED` und Includes aus `Engine/`, `Misc/` und `HAL/`. Die `*Cases.h`-Header werden nicht gescannt. Der eigentliche Schutz ist die Standalone-Kompilierung ohne UE-Includepfad, die im Review erfolgreich war. Lösung: Regex erweitern und die Test-Header einbeziehen.
- `TrackHorizontalBuilder.h:24`: `GetKnots` verwendet `.at()`, was ohne Exceptions (UE) terminiert. Lösung: als test-only kennzeichnen oder einen leeren Span bei ungültigem Index liefern.
- `TrackConstants.h:19`: `K_GL8Weights` ist mit fester Größe 8 deklariert statt mit `K_ClothoidQuadratureOrder`. Lösung: Konstante verwenden oder `static_assert`.
- `RailwayTrack.Build.cs:7`: Engine, CoreUObject und RailwayDefinitions stehen als öffentliche Abhängigkeiten, obwohl TrackCore sie nicht nutzt. Lösung: auf privat umstellen, soweit der Adapter sie nicht öffentlich braucht.
- `VALIDATION_AND_TESTS.md` §3.1, H10: Der Tabellenwert y = 52,231959934603659 weicht vom 60-stelligen Wert 52,2319599346036527 um 6e-15 m ab (zwei unabhängige Referenzen übereinstimmend). Das liegt weit unter der Toleranz; bei Gelegenheit korrigieren.
- ARCHITECTURE D-14: Die Wortreihenfolge der Abbildung FGuid → `FTrackElementId{Hi, Lo}` ist nicht festgelegt. Sie muss vor der Persistenz in 003.7 spezifiziert werden.

## 6. Auflagen für das GO

1. Vor oder unmittelbar nach dem Merge, spätestens vor 003.7: M-1 und M-2 als zusätzliche Tests mit literalen, unabhängigen Sollwerten umsetzen (Codex).
2. M-3 als verpflichtenden Scope von 003.7 im Roadmap-Dokument festhalten.
3. M-4, L-7: Toleranzpolitik in `VALIDATION_AND_TESTS.md` ergänzen (Owner-Freigabe, da Spezifikationsänderung).
4. Die BUILDLOG-Zeile „Final mathematical Claude review NOT RUN“ durch einen Verweis auf dieses Dokument ersetzen.

## 7. Nicht ausgeführte Prüfungen

| Prüfung | Status | Reproduktion |
|---|---|---|
| UE-Build `RailwaySDKEditor` (UBT) | **NOT RUN** im Review | `Build.bat RailwaySDKEditor Win64 Development "-Project=$PWD/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE` |
| UE-Automationstests `Railway.Track.*` (29/29 laut BUILDLOG) | **NOT RUN** im Review; nur Codex' Angabe | `./Scripts/Test-RailwayCore.ps1 -Editor "<engine>/Binaries/Win64/UnrealEditor-Cmd.exe" -IncludeTrack` |
| `Scripts/Test-TrackCore.ps1` als Skript (inkl. Boundary-Scan) | **NOT RUN** als Skript. Dieselben Quellen und `TrackCoreMain.cpp` wurden mit identischen Compiler-Flags manuell kompiliert und ausgeführt: `TrackCore: 0 failures` | x64 VS 2022 Developer PowerShell, `./Scripts/Test-TrackCore.ps1` |
| Andere Compiler/libm (Clang, GCC, Linux) | **NOT RUN** | Toleranzen sind für ≤ 1 ulp Abweichung pro sin/cos ausgelegt |
| Thread-Stresstest paralleler const-Abfragen | **NOT RUN** (nur Code-Analyse) | — |
| Performance-Messung (Ziel ≤ 400 ns Frame mit Klothoide) | **NOT RUN** | gehört zu 003.10 |
| `track_reference.py` erneut ausgeführt | **NOT RUN**; stattdessen eine unabhängige eigene Referenz (Abschnitt 3.1), die die Spec-Werte H5/H7/H9 reproduziert | `python -I track_reference.py` im Ordner `Docs/RailwayTrack/Reference` |
| Mutationstests (tatsächlich ausgeführt) | **NOT RUN**; die Mutationsanalyse von RailwayQA war gedanklich | — |

## Anhang A – Unabhängige Referenzwerte für neue Tests

Zwei voneinander unabhängige 60-stellige Python-Referenzen (Reviewer und RailwayTrack-Subagent, unterschiedliche Reihenentwicklungen) stimmen bei allen Werten auf ≤ 4e-15 m überein. Alle Werte stammen direkt aus der 60-stelligen Referenz des Reviewers und sind auf 17 signifikante Stellen gerundet. Die Stationen sind die binary64-Werte der angegebenen Dezimalzahlen; daher z. B. ψ(13,7) = 0.023461249999999999. ψ ist auf (−π, π] gewrappt, Startpose (0, 0), ψ0 = 0, außer wo angegeben. Die letzte Spalte ist die gemessene Abweichung des MSVC-Kompilats.

| Fall | u [m] | x [m] | y [m] | ψ [rad] | C++-Abweichung [m] |
|---|---|---|---|---|---|
| H10: 0 → 0,05, L = 200 (N = 10) | 13,7 | 13.699245929771487 | 0.10713549605449143 | 0.023461249999999999 | 1,1e-15 |
| | 47,3 | 46.931401804265556 | 4.3847544092883620 | 0.27966124999999998 | 8,4e-16 |
| | 101,01 | 85.771683500520164 | 38.203768178816037 | 1.2753775125000002 | 9,1e-15 |
| | 199,999 | 36.819646308794558 | 52.232918865969464 | −1.2832353070545864 | 1,9e-14 |
| | 200 | 36.819929947006837 | 52.231959934603653 | −1.2831853071795862 | 1,7e-14 |
| Wendepunkt: −0,2 → +0,2, L = 150 (N = 30) | 37,31 | −4.5778903454637444 | 3.1594947603665695 | 0.67723344051291927 | ≤ 4e-14 |
| | 75,000001 | 21.731294728665166 | −15.089825619801269 | −1.2168146928204126 | ≤ 4e-14 |
| | 112,4 | 47.811869825081093 | −33.517559053457859 | 0.64819864051292006 | ≤ 4e-14 |
| Pose: −0,03 → +0,05, L = 200, P0 = (90000, −90000), ψ0 = 2,9 | 73,125 | 89961.837952589324 | −89942.368329370159 | 1.7757031250000000 | ≤ 1 ulp |
| | 131,7 | 89938.872607820680 | −89889.654828421778 | 2.4179779999999999 | 1 ulp (1,4e-11) |
| | 200 | 89889.928294697689 | −89907.140574562388 | −1.3831853071795862 | ≤ 1 ulp |
| K·L = 64: −1 → +1, L = 64 (N = 64) | 17,77 | 0.81587134054170494 | 0.98795679397120274 | −0.26967782314082686 | 4,4e-16 |
| | 63,5 | −13.029948347347286 | −8.5878291565277160 | −0.49609375000000000 | 2,4e-15 |
| 5 km: 0 → 0,0128, L = 5000 (N = 64) | 1234,567 | 840.57084488816711 | 609.32938088218859 | 1.9509192671859201 | 1,1e-13 |
| | 5000 | 595.92608311590955 | 488.09476467555357 | 0.58407346410206915 | 3,5e-13 |

Toleranzempfehlung für diese Tests: 1e-11 m (L ≤ 1 km), 1e-10 m (5 km), beim Posefall `max(1e-11, 4·ulp)` gemäß M-4 oder ein Vergleich von P − P0.

Die Review-Skripte (Referenz `ref.py`, C++-Treiber, Fallliste) liegen nicht im Repository. Sie können bei Bedarf als `Docs/RailwayTrack/Reference/` ergänzt werden.

### 003.8 — L-6, PlanPosition (closed)

003.7 already rejects missing clothoid knots, non-finite local station and stations outside [0,L] before indexing. 003.8 also rejects non-positive/non-finite length and underflowed knot spacing before division. AlignmentBuilderTests extends the existing missing-knot, NaN and range regressions to both infinities. Invalid local queries return a NaN pair.
