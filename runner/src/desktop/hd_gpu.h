#ifndef SNESRECOMP_HD_GPU_H
#define SNESRECOMP_HD_GPU_H
#include "snes/hd_jobs.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct SnesHdGpu SnesHdGpu;
typedef struct SnesHdGpuImage { uint32_t texture; unsigned width, height; bool visible_samples; } SnesHdGpuImage;
typedef struct SnesHdGpuStats {
  uint64_t frames, uploaded_bytes, upload_gpu_ns, draw_gpu_ns;
  unsigned requested_width, requested_height, output_width, output_height;
  size_t source_gpu_bytes, target_bytes;
  bool gpu_timestamps;
  uint64_t timed_frame; /* frame associated with the most recent ready timestamps */
} SnesHdGpuStats;
/* Requires a current desktop OpenGL3.3 context. Missing GPU support returns
 * NULL; all platforms retain the portable frame/ROI consumer. */
SnesHdGpu *SnesHdGpuCreate(void);
/* With another fragment shader, such as a pack's (tools/mode7_pack/looks.glsl).
 * SnesHdLook and the art need one that knows them; the built-in one does not. */
SnesHdGpu *SnesHdGpuCreateWith(const char *fragment);
/* Draw once with every program so deferred driver compiles happen now, not on
 * the first Mode 7 frame. Returns the number of programs drawn. */
unsigned SnesHdGpuWarm(SnesHdGpu *gpu);
/* Camera rows draw on GL3.3; register jobs too. */
bool SnesHdGpuSupportsAffine(const SnesHdGpu *gpu);
/* Camera rows match the portable consumer exactly only in double precision
 * (GL4, not Apple). In single precision a sample within 2/65536 of a texel
 * edge may take the neighbouring texel. */
bool SnesHdGpuAffineExact(const SnesHdGpu *gpu);
void SnesHdGpuDestroy(SnesHdGpu *gpu);
void SnesHdGpuReset(SnesHdGpu *gpu);
/* Replacement art for Mode 7 maps (mode7_art.h), or NULL. Stays the caller's
 * and must outlive the renderer or the next call. `soft`: 0 for
 * all of it, 1 for the soft variant, 2 for the softer and 3 for the softest one. */
struct SnesMode7Art;
void SnesHdGpuSetArt(SnesHdGpu *gpu, struct SnesMode7Art *art, int soft);
/* What to redraw, by part of the picture. A map look of 0 keeps the native
 * dots, 1 redraws them, 2 with the art. `sky` is the same for rows under a 2x2
 * mosaic (SnesHdCaptureSetMosaic). `sprites`: 0 as they are, 1 with rounded
 * corners (each dot keeps one of the sprite's colours), 2 the art's figures.
 * `beams`: with a `sky` of 1, blend this many of the map's dots each way along
 * the view, never sideways, so rows of dots join into beams (0: off; OpenGL ES
 * camera rows only). `light` turns a fixed colour that changes in steps from row to row into an
 * even fade. The default is {2, 0, 2, false}. */
typedef struct SnesHdLook { int map, sky, sprites; bool light; int beams; } SnesHdLook;
void SnesHdGpuSetLook(SnesHdGpu *gpu, SnesHdLook look);
/* No full-resolution staging image. Allocation belongs to the host; this
 * helper chooses bounded dimensions before the host creates its target. */
bool SnesHdGpuAdmit(SnesHdGpu *gpu, unsigned native_width,
    unsigned native_height, unsigned scale, size_t target_budget,
    unsigned *width, unsigned *height);
/* Draw into the caller's current framebuffer. OpenGL state is restored;
 * logical image row0 occupies texture row0. Context ownership stays local.
 * A window-sized target evaluates exactly the visible texel centers of the
 * requested raster, equivalent to a full raster followed by nearest sampling.
 * Filters/presets that inspect neighboring texels should use the full target. */
bool SnesHdGpuDraw(SnesHdGpu *gpu, const SnesHdFrame *frame,
    unsigned scale, unsigned output_width, unsigned output_height);
/* Optional native/foreground planes belong to this presentation, leaving
 * the published frame immutable (OSD, volume bar and host UI are local). */
bool SnesHdGpuDrawLayers(SnesHdGpu *gpu, const SnesHdFrame *frame,
    unsigned scale, unsigned width, unsigned height,
    const uint32_t *native, size_t native_pitch,
    const uint32_t *overlay, size_t overlay_pitch);
/* Shared bounded offscreen target for desktop presenters. visible_samples
 * gives the same nearest-filtered result using only window-sized storage. */
bool SnesHdGpuRender(SnesHdGpu *gpu, const SnesHdFrame *frame, unsigned scale,
    unsigned display_width, unsigned display_height, bool visible_samples,
    size_t budget, const uint32_t *native, size_t native_pitch,
    const uint32_t *overlay, size_t overlay_pitch, SnesHdGpuImage *image);
/* Nonblocking timestamp collection in normal use. wait=true is for bounded
 * benchmark/QA only, never the interactive presentation loop. */
bool SnesHdGpuReadStats(SnesHdGpu *gpu, bool wait, SnesHdGpuStats *stats);
#ifdef __cplusplus
}
#endif
#endif
