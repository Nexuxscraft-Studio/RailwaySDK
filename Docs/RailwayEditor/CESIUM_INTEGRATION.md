# RailwayEditor — Cesium integration for imagery

Status: research of 2026-12-24 and proposal. Nothing was compiled against Cesium. Terrain background with Cesium (005.9) stays deferred; see [RailwayGeo CESIUM_INTEGRATION](../RailwayGeo/CESIUM_INTEGRATION.md).

## 1. Compatibility with UE 5.9

| Component | State | Evidence |
|---|---|---|
| Cesium for Unreal 2.32.0 (2026-12-01) | released for UE 5.6, 5.7, 5.8. **No release for 5.9** | [change log](https://cesium.com/learn/cesium-unreal/ref-doc/changes.html), [releases](https://github.com/CesiumGS/cesium-unreal/releases) |
| Cesium for Unreal, main branch | a 5.9 compile fix was merged on 2026-12-07 (pull request 1924) | repository; a source build was **not** tried |
| cesium-native 0.67.0 | Apache-2.0, C++20 (since 0.42.0), CMake and vcpkg, no Unreal dependency | headers read, **not** compiled |
| Cesium ion | web service with account and token | documentation |

`UCesiumRasterOverlay` of the Unreal plugin has an effect only on a Cesium 3D tileset. It cannot draw on a native Landscape. Therefore the plugin itself does not solve ED-B09; only the image access is useful.

### Compile test of cesium-native (ED-O18): needs before the download

Collected on 2026-12-25 from the public release pages. **Nothing was downloaded.** The owner postponed the test on 2026-12-25; it still needs the release of the download.

| Point | Value | Kind |
|---|---|---|
| Version | 0.67.0 (2026-12-01), the version used by Cesium for Unreal 2.32.0 | read |
| Source | Git repository about 64 MB plus one small submodule (`cmake-modules`); no binary release | GitHub repository data |
| Package manager | vcpkg, history about 121 MB | GitHub repository data |
| Extra libraries | about 30 vcpkg packages, among them openssl, curl, draco, ktx, s2geometry, libwebp, libjpeg-turbo, sqlite3, spdlog, glm, blend2d, asmjit | `vcpkg.json` |
| Download in total | below 1 GB | **estimate**, not measured |
| Disk while building | 5 to 10 GB for Debug and Release; 2.1 TB are free on F: | **estimate**, not measured |
| Tools | Visual Studio 2022 with MSVC 14.44 is installed, but without its CMake and vcpkg components. CMake 3.15 or newer must be installed first. nasm is optional | checked on the build machine |
| Licence | Apache-2.0: keep licence and notices. The libraries have their own, mostly permissive licences; they must be checked one by one before anything is shipped | licence of cesium-native read, libraries **not** checked |

The package helper stores its files in the user profile on `C:\` by default. AGENTS.md forbids that, so the test must set `EZVCPKG_BASEDIR` to a folder in the temporary build workspace.

For comparison: Cesium for Unreal 2.32.0 is a download of 1.2 to 1.3 GB per engine version, 250 MB as source, and has no build for UE 5.9.

## 2. What cesium-native offers

`IonRasterOverlay` can be created without a tileset. `activate` returns an activated overlay, `getTile(rectangle, screen pixels)` and `loadTile` deliver `RasterOverlayTile` with an image and a rectangle in Web Mercator or geographic projection, plus credits. No renderer object is required by the interface (`pPrepareRendererResources` may be null). All of this is public API, read in the headers.

## 3. Variants

| | A own cesium-native build | B link through Cesium for Unreal | C own ion client |
|---|---|---|---|
| Engine version | independent | waits for a release | independent |
| Size | several libraries, vcpkg | large plugin, adds visible Cesium actors to the editor | small, Unreal HTTP |
| Sources | all ion types | all ion types | only assets served by ion as tiles |
| Risk | build and ABI (exceptions, runtime library) | version lag | the REST details must be read in the official documentation first; that page could not be loaded in this build |
| Licence | Apache-2.0 plus the libraries in it | same | none |

Recommendation (ED-O07): start 006.6 with a **spike of A**, limited to one test program and one editor module that loads one tile. Pass: compiles with the UE 5.9 toolchain, no symbol conflict with engine libraries, one tile of an own ion asset decoded, no token in any log. If it fails, C. B only with an official 5.9 release. If A and C both fail, 006.6 stops with a documented blocker. A visible Cesium terrain is not a fallback (ED-B10).

## 4. Independence

- Only the plugin `RailwayCesium` contains this code ([MODULE_DEPENDENCIES](MODULE_DEPENDENCIES.md)).
- Other providers use the same interface: official orthophotos from a local folder are the next planned one. They add to Cesium and do not replace it.
- Without the plugin the Imagery panel says "No imagery source installed".

## 5. Token (ED-P11)

| Rule | Implementation |
|---|---|
| safe local storage | encrypted with Windows DPAPI for the current user, file in the user's settings folder outside the project. Encrypting and decrypting from an editor module worked in the probe |
| never in Git, assets or project settings | no `UPROPERTY`, no config entry; `UCesiumIonRasterOverlay::IonAccessToken` is a plain saved property and is **not** used |
| never in logs or messages | the endpoint address of ion contains the token, and cesium-native writes this address to its log on some paths. The adapter needs its own logger that removes query strings and authorisation headers. Test: search all logs and reports for the test token |
| never in screenshots or exports | input field is masked, no "show" button; diagnostics contain only "token present: yes/no" |
| change, remove, test | three buttons; remove deletes the file |
| clear errors | 401 "The token is not valid or was revoked", 403/404 "This token has no access to asset N", 429 "The quota of the account is used up" |

Reference: [ion access tokens](https://cesium.com/learn/ion/cesium-ion-access-tokens/). Recommend to users: own token with the single right `assets:read`, limited to the chosen asset. ion tokens do not expire by themselves.

The agent and automated tests never enter real tokens. Tests use a local fake server and a dummy value.

## 6. Account and costs

Read on the public pages on 2026-12-24; prices change.

- Community: free, for evaluation and individual use, 10 GB storage, 15 GB streaming and 1,000 imagery sessions per month. Commercial from 149 USD per month.
- Global commercial imagery counts sessions; own assets count storage and streaming.
- Use continues above the quota and can cost money. The panel shows the number of requests and bytes in this session and stops at a user limit (default 1 GB per day).
- Including ion in a sold product needs a separate agreement with Cesium. The SDK does not include it: every user has an own account.
- No paid service is booked and no paid call is made by this project without owner approval.

## 7. Errors and offline

| Event | Behaviour |
|---|---|
| no network, timeout | overlay state "offline"; loaded tiles stay; retry after 2, 4, 8 up to 60 s; no dialog |
| token error | no retry; one message with [Change token] |
| quota | stop requests until the user continues |
| endpoint expires | new endpoint request once, then as token error |
| damaged image | tile stays empty, counted in Details |
| plugin missing or wrong version | panel message, editor continues |

No tool of the editor waits for imagery.
