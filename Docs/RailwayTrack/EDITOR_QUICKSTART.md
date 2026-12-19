# RailwayTrack in the Development Editor

## See the J1 alignment

1. Build RailwaySDKEditor Win64 Development. Open RailwaySDK.uproject in UE 5.9. For an image, launch the editor with `-RailwayTrackCapture` and GPU rendering enabled. Give each editor a separate free MCP port via `-ModelContextProtocolPort=<port>`.
2. Enter `Automation RunTests Railway.Track.Debug.J1` in the editor console. Check the Output Log for the test result. The test creates and destroys a private preview world. Your level viewport stays unchanged.
3. With the capture switch, check the timestamp and open `Saved/RailwayTrack-J1.png` under the project directory. Another run overwrites this file. For a separate, unattended GPU run use the [tested PowerShell command](VALIDATION_AND_TESTS.md#build-0039-unreal-verification).
4. Follow the white running surfaces along the 370 m route. Expect cyan straights, magenta transitions and a yellow arc. Look for uninterrupted rails at 100, 160, 210 and 270 m. The profile rises from 10 to 17.4 m. Cant reaches 55 mm on the arc. RGB axes indicate forward, right and up. The yellow projection line starts at the query (185, 4, 16) m. The coloured pixel check alone cannot detect incorrect geometry.

## Definitions and custom geometry

In the Content Browser, create a Data Asset of class Railway Track Definition and open it to edit Track Type, Rail Profile, Sleeper Type and Superstructure. This stores metadata. There is no shipped J1 alignment asset, placeable track actor or alignment asset editor. The J1 fixture lives in `Private/Tests/TrackDebugTests.cpp`.

For custom geometry, C++ must host `FRailwayAlignmentData` from `TrackUnreal/RailwayTrackData.h`. Supply unique element GUIDs, segment ID, gauge dimensions, horizontal elements, elevation and cant points covering the route. Use metres and radians. See `Private/Tests/TrackConversionTests.cpp` for the adapter and `TrackDebugTests.cpp` for construction. Check conversion errors and the builder report before drawing.

Call `Railway::Track::Unreal::DrawTrackDebug` on the game thread with a valid world, compiled alignment and rigid unit-scale route transform. The optional query uses local metres. Lifetime zero lasts one frame. Redraw after changing settings. Shipping excludes the drawing API.

For example, enter `Railway.Track.Debug.Curvature 1` and `Railway.Track.Debug.Cant 1` to show the comb and exaggerated cant on the next custom draw. Use 0 to hide them. The other switches share the same prefix and default to 1 (`Centreline`, `Rails`, `Boundaries`, `Frames`, `Projection`). J1 temporarily sets its own layer switches. These commands do not spawn geometry.
