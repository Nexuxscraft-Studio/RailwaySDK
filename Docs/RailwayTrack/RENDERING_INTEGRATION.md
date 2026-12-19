# RailwayRendering integration review for Build 004

The [public alignment interface](../../Plugins/RailwaySDK/Source/RailwayTrack/Public/TrackCore/TrackAlignment.h) supports a synthetic rail and sleeper prototype. The host must supply a successful build, matching gauge metadata, asset dimensions and snap anchors. This is a source review. No mesh generation, LOD transition or draw cost was tested.

| Consumer | Public inputs and constraints |
|---|---|
| Chunk boundaries | Enumerate GetElementCount and GetElement. Use StartStation, Id and GetHorizontalLength for the final endpoint. FindElementAtStation resolves Before and After at a joint. Profile and cant interval indices appear in frames, but their complete breakpoint lists are unavailable through the compiled interface. |
| Rail sections | EvaluateTrackFrame returns pivot-adjusted Origin, uncanted ReferencePoint and Basis.T/R/U in route coordinates. Use EvaluateLeftRail and EvaluateRightRail for running surfaces and EvaluateRail with ERailReference::GaugePoint for gauge anchors. Transform each authored section around its matching anchor. |
| Gauge and cant | Preserve FTrackAlignmentDesc::GaugeParams with the alignment. There is no public compiled gauge getter. Gauge, GaugeMeasurementDepth and CantReferenceWidth serve different purposes. Frame.Cant.Height is in metres, positive for left rail up. Angle is in radians. The basis already includes cant. |
| Sleepers and fastenings | Choose distances from a common origin using integer multiples of spacing up to GetLength3D. Convert with DistanceToStation. StationToDistance maps chunk boundaries back to this grid. Distance follows the 3D reference line, so individual rail lengths can differ. Place fastenings at the same station using asset seat offsets. |
| Ballast | Define the cross-section, shoulder dimensions and vertical datum in rendering data. Choose ReferencePoint for the underlying profile or Origin for a pivot-following section. |
| Sequential sampling | Use a separate FTrackCursor per traversal or EvaluateTrackFrames with caller-owned buffers. Hold the alignment alive through all jobs and check query status before reading results. |

## Proposed Build 004 checks

1. On J1, include exact element boundaries in each sampling resolution. Share a canonical section at each chunk seam. Assign sleepers to half-open distance ranges to prevent duplicates.
2. Refine long spans using midpoint rail deviation and changes in heading, pitch and cant. Compare both joint limits before sharing normals. Curvature or cant gradient can jump. Check seam positions and shading independently at different resolutions.
3. On a pitched, canted fixture, verify both gauge anchors and sleeper orientation. Basis.T follows the reference tangent. For individual rail surface normals, compare against adjacent rail samples.
4. Keep double precision metres until the Unreal adapter. Validate rigid placement with IsValidRouteToWorld and apply ToUnrealPosition once for centimetres. Use ToUnrealDirection for axes. Check the same seam from both chunk origins.

For a host receiving only compiled alignments, consider a read-only gauge accessor in a future API review. Keep private geometry caches independent of mesh lifetime.
