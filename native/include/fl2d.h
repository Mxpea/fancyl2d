#ifndef FL2D_H_
#define FL2D_H_

#include <stdint.h>

#if defined(_WIN32)
  #if defined(FL2D_BUILDING_DLL)
    #define FL2D_API __declspec(dllexport)
  #else
    #define FL2D_API __declspec(dllimport)
  #endif
#elif defined(__GNUC__) || defined(__clang__)
  #define FL2D_API __attribute__((visibility("default")))
#else
  #define FL2D_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* 28-byte packed configuration struct (no internal padding). */
typedef struct Fl2dConfig {
    float scale;
    float follow;
    float sway;
    float blinks_per_minute;
    int32_t idle;
    int32_t interactive;
    int32_t auto_crop;
} Fl2dConfig;

/**
 * Initialize GLAD (using the host context's proc loader), dynamically load
 * Live2DCubismCore, and start Cubism Framework.
 * Must be called on the render thread with an active OpenGL 3.3+ Core context.
 * Returns 0 on success, non-zero on error (check fl2d_last_error()).
 */
FL2D_API int32_t fl2d_init(void* gl_get_proc_address, const char* core_lib_path);

/**
 * Load a model's files and decode textures on the CPU.
 * Performs ZERO OpenGL calls; safe to invoke on a background thread.
 * Returns an opaque handle on success, or NULL on error.
 */
FL2D_API void* fl2d_create_model(const char* model_dir, const char* model_json_name);

/**
 * Probe a model's canvas and cropped aspect ratios without decoding textures.
 * Performs ZERO OpenGL calls; safe to invoke on a background thread.
 * Returns 0 on success, non-zero on error (check fl2d_last_error()).
 */
FL2D_API int32_t fl2d_probe_aspect_ratio(
    const char* model_dir,
    const char* model_json_name,
    float* out_canvas_aspect,
    float* out_cropped_aspect);

/**
 * Update runtime configuration for a model instance.
 */
FL2D_API void fl2d_set_config(void* handle, const Fl2dConfig* config);

/**
 * Return the model's logical framing aspect ratio (width / height).
 * When auto_crop is non-zero and cached static crop bounds exist, returns
 * the padded cropped bounding-box aspect ratio; otherwise returns the full
 * canvas aspect ratio. Performs zero OpenGL calls; returns 0.0f if invalid.
 */
FL2D_API float fl2d_get_aspect_ratio(void* handle, int32_t auto_crop);

/**
 * Start entrance inertia pose offset (from_x, from_y in {-1, 0, 1}).
 */
FL2D_API void fl2d_start_entrance(void* handle, int32_t from_x, int32_t from_y, int32_t duration_ms);

/**
 * Create or resize the model's offscreen RGBA8 framebuffer and texture.
 * Also performs lazy GL upload of decoded model textures on first call.
 * Must be called on the render thread.
 * Returns the OpenGL texture ID, or 0 on error.
 */
FL2D_API uint32_t fl2d_resize_fbo(void* handle, int32_t width, int32_t height);

/**
 * Advance motion, expression, look, breath, physics, entrance inertia, blink,
 * and click-reaction timers by delta_seconds (clamped to [0, 0.1]).
 */
FL2D_API void fl2d_update(void* handle, float delta_seconds);

/**
 * Set normalized look target coordinates in [-1.0, 1.0].
 */
FL2D_API void fl2d_set_dragging(void* handle, float x, float y);

/**
 * Perform hit testing in normalized element coordinates [-1.0, 1.0] and
 * trigger a matching Tap motion/expression, or fall back to squash+blink
 * reaction when interactive mode is enabled.
 * Returns 1 if a hit or reaction was triggered, 0 otherwise.
 */
FL2D_API int32_t fl2d_on_tap(void* handle, float x, float y);

/**
 * Unconditionally trigger the squash+blink click reaction (ignoring HitAreas
 * and the interactive config flag).
 * Returns 1 if triggered, 0 otherwise.
 */
FL2D_API int32_t fl2d_trigger_reaction(void* handle);

/**
 * Play a loaded motion at kPriorityNormal.
 * - If group is NULL: plays a random valid motion across non-"Idle" groups
 *   (falling back to "Idle" if only "Idle" exists), avoiding immediate repeat.
 * - If group is non-NULL (including "" for the unnamed group) and index < 0:
 *   plays a random valid motion in that group, avoiding immediate repeat.
 * - If group is non-NULL and index >= 0: plays the motion at that exact
 *   .model3.json slot index in the group.
 * Returns 1 if a motion was started, 0 otherwise.
 */
FL2D_API int32_t fl2d_play_motion(void* handle, const char* group, int32_t index);

/**
 * Apply a loaded expression by name.
 * - If name is NULL or empty: plays a random expression, avoiding immediate repeat.
 * - Otherwise applies the named expression.
 * Returns 1 if started, 0 otherwise.
 */
FL2D_API int32_t fl2d_set_expression(void* handle, const char* name);

/**
 * Render the model (including clipping masks and blend offscreens) into its
 * offscreen FBO. Saves and restores all modified OpenGL state.
 * Performs progressive texture upload on the first frame(s).
 * Must be called on the render thread.
 * Returns 0 on success, 1 if progressive texture upload is still pending,
 * or negative on error (check fl2d_last_error()).
 */
FL2D_API int32_t fl2d_render(void* handle);

/**
 * Destroy a model instance and release its GL and CPU resources.
 * Must be called on the render thread if GL resources were initialized.
 */
FL2D_API void fl2d_destroy_model(void* handle);

/**
 * Release shared shader/GL resources, dispose Cubism Framework, and unload
 * Live2DCubismCore. Call on the render thread after destroying all models.
 */
FL2D_API void fl2d_shutdown(void);

/**
 * Return the last error message recorded on the calling thread. Never NULL.
 */
FL2D_API const char* fl2d_last_error(void);

#ifdef __cplusplus
}
#endif

#endif /* FL2D_H_ */
