# RailwayEditor — imagery licences

Status: technical reading of public terms on 2026-12-24. **This is not legal advice.** Terms change; the owner approved official DOP20 through Cesium ion **subject to the licence check** (ED-O09). The check has two parts: the terms of the exact data set and year, and the ion terms for the plan that is used. It is not done yet.

## 1. The critical question

The plan is to lay track by hand on top of the image. That is tracing (digitising) from imagery. Several providers forbid it, even when viewing is allowed.

| Source | Viewing in the editor | Drawing track from it | Storing or shipping images | Basis |
|---|---|---|---|---|
| Google 2D tiles through ion | with conditions | **forbidden** | forbidden | Google Maps Platform terms 3.2.3; Cesium terms, appendix for Google |
| Bing imagery through ion | allowed with attribution | **not clear**: no rule for tracing found | forbidden | Cesium terms, appendix for Bing |
| Azure Maps imagery through ion | preview service, not for production | unknown, terms could not be read | unknown | Cesium documentation |
| Sentinel-2 through ion | allowed | allowed by EU law (adaptation), notice "contains modified Copernicus Sentinel data [year]" | data allowed; through ion the ion terms apply too | legal notice of the EU Commission. 10 m resolution is too coarse for track |
| **Official orthophoto DOP20 of Saxony-Anhalt, uploaded to an own ion account** | allowed | **allowed**: licence "Datenlizenz Deutschland – Namensnennung 2.0" permits processing and merging | allowed for the data with attribution; the ion service output itself must not be stored | terms of LVermGeo (version 5.0, 01.03.2024) and govdata licence text |
| Official orthophoto from a local folder | allowed | allowed | allowed with attribution | same; later provider |

## 2. Recommendation

Cesium ion stays the standard source as decided. For laying track, the owner uploads official orthophotos to the own ion account and uses that asset. The image is served by ion, projected on the Landscape, and tracing is allowed by the licence of the data. Commercial global imagery is offered for viewing only.

Needs from the owner: approval, download of the orthophotos for the corridor (separate approval, size to be estimated first), upload under the own account, storage quota (10 GB in the free plan). ion states that uploaded data stay the user's and that the user must hold the rights.

Attribution for LVermGeo data: "© GeoBasis-DE / LVermGeo ST", licence name with link, address (URI) of the data set, note when data were changed.

## 3. Rules in the software

1. Each source has `Tracing: allowed / forbidden / unknown`, with link and check date. Unknown is treated like forbidden for guidance.
2. While a forbidden or unknown source is visible, the track tools show "Viewing only". The software does not claim to enforce the law, but it does not lead the user into a breach.
3. When a track is saved, the asset stores the basis. If an image was visible while laying, source, licence and attribution are **required**, filled from the source and confirmed by the user, so that the attribution is not lost. Whether a drawn track is an adaptation of the image data is a legal question for the owner (ED-O20). Field: [TRACK_PERSISTENCE §3](TRACK_PERSISTENCE.md). The track tools learn about a visible image through the neutral interface `IRailwayReferenceSource` of RailwayEditor, not through the imagery module.
4. Attribution and the Cesium ion logo are drawn in the viewport while the image is visible, including screenshots.
5. No download button, no export, no bulk loading, no image in assets.
6. Google tiles must not be shown together with a map of another provider. The overlay shows one source at a time.

## 4. What may be kept

| Kind | Place | Allowed |
|---|---|---|
| visible image | memory, session | yes |
| local cache | not used (ED-O12) | only where the source permits it |
| project metadata: source name, asset number, opacity, offset | user settings | yes |
| track laid by the user | project | yes if the source allows tracing |
| image data in a package or the repository | — | no |
| token | encrypted, per user | never in the project |

## 5. Sources (read on 2026-12-24)

- Cesium: [terms](https://cesium.com/legal/terms-of-service/), [Google appendix](https://cesium.com/legal/terms-for-google/), [Bing appendix](https://cesium.com/legal/terms-for-bing/), [third-party terms](https://cesium.com/legal/third-party-terms/), [prices](https://cesium.com/platform/cesium-ion/pricing/), [quotas](https://cesium.com/learn/ion/optimizing-quotas/)
- Google: [platform terms](https://cloud.google.com/maps-platform/terms), [tile policies](https://developers.google.com/maps/documentation/tile/policies)
- LVermGeo: [conditions](https://www.lvermgeo.sachsen-anhalt.de/de/nutzungsbedingungen.html), [orthophotos](https://www.lvermgeo.sachsen-anhalt.de/de/gdp-digitale-orthophotos.html), [dl-de/by-2-0](https://www.govdata.de/dl-de/by-2-0)
- Copernicus: [Sentinel legal notice](https://sentinels.copernicus.eu/documents/247904/690755/Sentinel_Data_Legal_Notice)

## 6. Open

- Written answer for Bing and Azure if the owner wants to trace from them.
- Accuracy statement for DOP20 of the used year.
- Licence of the HSB Simulator product and its attribution screen (that project).
