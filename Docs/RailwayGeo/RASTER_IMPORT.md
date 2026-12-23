# RailwayGeo 005.5 raster workflow

Win64 x64, UE 5.9. Only open trusted local files. Read the
[dependency notes](../../Plugins/RailwaySDK/ThirdParty/libgeotiff/README.md)
before distributing an editor. Before calling UE LibTiff the reader checks the
same byte buffer used for hashing and decoding. It limits the directory to
512 sorted entries and 16 MiB of tag data, with at most 1,048,576 values
per entry. Compressed and decoded blocks are capped at 64 MiB each.
These checks do not replace maintenance of the engine codecs.

## Editor

1. Map a local folder under Editor Preferences > Plugins > Railway Geo Data.
   Keep the original data outside Git. Open Tools > Railway > Import Terrain Raster.
2. Select a route with a geographic definition. Add files below the same DataRoot.
   Use one horizontal and vertical CRS and one provenance record per batch.
   XYZ uses zero-based X/Y/Z columns, whitespace, no header and a .xyz suffix.
   ASC uses one row per line, north first. Corner headers define the lower left
   cell edge, centre headers identify the lower left sample.
3. Probe. Check embedded EPSG codes, sample steps in CRS units and absolute
   elevation ranges. For missing references supply authority EPSG, numeric
   code, appropriate kind and AssignedByUser. Never infer the datum from
   a product name. For the [Gernrode control](GERNRODE.md) use projected
   25832 and vertical 7837, Normal. Geographic data uses longitude then latitude.
   Explicitly accept the 1 m approximation only when appropriate. For ellipsoidal
   input use the route datum's 3D EPSG code (4937 or 4979), height kind
   Ellipsoidal in the separate vertical field. Conversion requires a registered
   operation and the local GCG2016 grid and hash where applicable.
4. Choose route XY bounds and step in metres. A corridor source and feature ID
   replace the bounds with the line envelope. Half width applies on each side.
   Margin extends it for interpolation. Optional geographic bounds further clip
   the selection in the route geographic datum. Rerun Probe. The text shading
   shows sparse samples of the target, with blanks for invalid cells. Query Z
   reads the last successful preview at Query Meters. Results are relative to
   the route origin. An invalid neighbourhood gives NoData.
5. Supply a unique definition ID, /Game subfolder, provider, product, licence,
   attribution, acquisition and download dates and licence reviewer and date.
   Import saves the editor source. To persist processed heights, first create a
   RailwayTerrainDataAsset through Content Browser > Data Asset. Select it as
   Terrain Output before Import. This replaces its tiles. Save All after
   updating. Load terrain reads the selected asset and queries the saved grid.
6. Reimport Existing uses the selected source's saved settings, files and route.
   Select the destination terrain asset again to regenerate it. Changes use
   editor transactions. Save All persists them. Source-only imports keep the
   raw data external. Reload or reimport after editing the route or corridor.

## Data contract and limits

- Offline 005.3 route frame and PROJ, 005.4 feature corridors. No track edit.
  The editor projects each target point and its four corners. Downsampling by
  at least two uses footprint overlap weights. Otherwise it uses bilinear
  interpolation. Nearest is available on the C++ grid. Missing data never
  substitutes for a zero elevation.
- TIFF supports a single top-left MinIsBlack band, signed/unsigned 8/16/32-bit
  or Float32/64, strips or tiles, uncompressed, LZW, Deflate and PackBits
  when available. Model scale plus tiepoint or a diagonal affine matrix.
  Rotation, shear, custom CRS keys, multiple images and vertical offsets fail.
  PixelIsArea defaults when no raster type is stated. No sidecar lookup.
- 256 MiB per file, 16 million cells per text grid and target, 32 million
  combined source cells checked after each decode. TIFF decoder ceiling
  64 million samples, 64 MiB block. File hashing reads the whole file.
  Cancellation is cooperative during parsing and resampling. File reads,
  hashing, packing and saving are synchronous.
- Arrange Files from highest to lowest priority before importing. The
  first valid sample wins, including across resolutions. NoData lets
  a later file supply the value. Aligned tiles can complete the four
  corners of the interpolation stencil. All aligned shared points are
  compared before cropping. For a difference strictly above 1 cm,
  RAS-OVERLAP lists both relative paths and the largest difference for
  the pair. Import continues without averaging. Reimport preserves order.
  Missing coverage remains masked.
- L0 route grid axes point toward increasing X and Y. Extents are padded to
  multiples of 1020 intervals with invalid cells. Inline v1 tiles store
  little-endian origin, step, indices, side, level, binary64 Z and byte mask.
  Each repeated edge comes from a single grid. UnpackRaster checks headers,
  order, SHA-256, bounds, mask and seams. Move the result into FRouteHeightField
  for immutable queries. Runtime hash verification currently uses Windows CNG.
  Survey accuracy is unknown in the snapshot. Metric route positions go
  through existing RouteToWorld for engine space.
