/* A map of the area the player is in, for the Android app's corner map
 * (AreaMap.java, docs/ANDROID_APP.md). The title makes the picture, one pixel
 * per tile, from its own map data; the framework draws and scales it. */
#ifndef SNES_AREA_MAP_H
#define SNES_AREA_MAP_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { kSnesAreaMapMax = 256, kSnesAreaMapMarkers = 128 };  /* largest side; most markers */
enum { kSnesAreaMark_Entrance, kSnesAreaMark_Chest, kSnesAreaMark_Hidden };
enum {
  kSnesAreaMap_Visible,             /* 1 while there is a map to show */
  kSnesAreaMap_W, kSnesAreaMap_H,   /* the picture */
  kSnesAreaMap_X, kSnesAreaMap_Y,   /* the player in it */
  kSnesAreaMap_Facing,              /* 0 up, 1 right, 2 down, 3 left */
  kSnesAreaMap_Wraps,               /* 1 for a world map that goes round */
  kSnesAreaMap_Markers,             /* how many x, y, kind triples */
  kSnesAreaMap_Version,             /* changes whenever the picture does */
  kSnesAreaMap_InfoCount
};

/* Called from the UI thread about ten times a second, so the title locks what
 * its emulation thread writes. Always fills info and markers; pixels (ARGB,
 * w * h) only when the version is not `known`. Returns the version. */
typedef int (*SnesAreaMapSource)(int32_t info[kSnesAreaMap_InfoCount], uint32_t *pixels, int pixel_cap,
                                 int32_t *markers, int marker_cap, int known);
void SnesAreaMapSetSource(SnesAreaMapSource source);
SnesAreaMapSource SnesAreaMapGetSource(void);

#ifdef __cplusplus
}
#endif
#endif
