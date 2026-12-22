# GeoTIFF dependency notices

Win64 x64 uncooked only. Source subset of https://download.osgeo.org/geotiff/libgeotiff/libgeotiff-1.7.4.tar.gz
(SHA-256 c598d04fdf2ba25c4352844dafa81dde3f7fd968daa7ad131228cd91e9d3dc47).
Retain LICENSE and all source copyright notices. Version substitutions in geotiff.h.in
are 1,7,4,0,1740,1.7.4. Use geo_config.h.in unchanged as geo_config.h and
libxtiff/xtiffio.h here. The Railway_geo_*.c wrappers compile the reader sources
against existing PROJ headers and UE 5.9 LibTiff (4.2.0 headers, libtiff-COPYRIGHT).
UE supplies the archives including zlib and libjpeg-turbo. Do not redistribute
editor binaries without owner review of engine and transitive notices (GEO-O11).

Use trusted local input only. This engine version lacks per-open allocation limits.
RailwayGeo validates directory layout, tag and block budgets and dimensions
before TIFFClientOpen. The same read-only buffer backs validation and decode.
This resource check does not isolate native codecs from untrusted input.
