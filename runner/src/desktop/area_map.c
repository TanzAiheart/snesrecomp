#include "area_map.h"
static SnesAreaMapSource s_source;
void SnesAreaMapSetSource(SnesAreaMapSource source) { s_source = source; }
SnesAreaMapSource SnesAreaMapGetSource(void) { return s_source; }
