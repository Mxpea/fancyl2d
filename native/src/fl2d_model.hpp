#pragma once

#include "fl2d.h"
#include "renderer_gl33.hpp"

#include <CubismFramework.hpp>
#include <Id/CubismId.hpp>
#include <Math/CubismMatrix44.hpp>
#include <Model/CubismUserModel.hpp>
#include <Motion/ACubismMotion.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <vector>

namespace fl2d {

namespace Csm = Live2D::Cubism::Framework;

void free_stbi_pixels(uint8_t* ptr) noexcept;

struct StbiPixelDeleter {
    void operator()(uint8_t* ptr) const noexcept {
        if (ptr) {
            free_stbi_pixels(ptr);
        }
    }
};

struct PendingTexture {
    uint32_t index = 0;
    int width = 0;
    int height = 0;
    std::unique_ptr<uint8_t[], StbiPixelDeleter> stbi_pixels;
    std::vector<uint8_t> resized_pixels;

    uint8_t* data() noexcept {
        return resized_pixels.empty() ? stbi_pixels.get() : resized_pixels.data();
    }

    const uint8_t* data() const noexcept {
        return resized_pixels.empty() ? stbi_pixels.get() : resized_pixels.data();
    }

    void release() noexcept {
        stbi_pixels.reset();
        std::vector<uint8_t>().swap(resized_pixels);
    }
};

struct HitAreaEntry {
    std::string name;
    Csm::CubismIdHandle drawable_id = nullptr;
};

struct InertiaChannel {
    int32_t param_index = -1;
    float min_val = 0.0f;
    float max_val = 0.0f;
    float default_val = 0.0f;
    float amount = 0.0f;
};

class FancyL2DModel : public Csm::CubismUserModel {
public:
    FancyL2DModel();
    ~FancyL2DModel() override;

    // CPU-only load. Safe to call on a background thread; makes ZERO GL calls.
    bool LoadFromDisk(
        const char* model_dir_utf8,
        const char* model_json_name_utf8,
        std::mutex& framework_mutex,
        std::string& err);

    // Lightweight CPU-only load for aspect ratio probing (skips textures/motions/physics).
    bool LoadForMetricsProbe(
        const char* model_dir_utf8,
        const char* model_json_name_utf8,
        std::mutex& framework_mutex,
        std::string& err);

    void SetConfig(const Fl2dConfig& config);
    float GetAspectRatio(bool auto_crop) const;
    void StartEntrance(int32_t from_x, int32_t from_y, int32_t duration_ms);
    void SetDragging(float x, float y) override;
    void Update(float delta_seconds);
    int32_t OnTap(float x, float y);
    int32_t TriggerReaction();
    int32_t PlayMotion(const char* group, int32_t index);
    int32_t SetExpression(const char* name);

    // Render-thread only (caller must hold GlStateGuard).
    uint32_t ResizeFbo(int32_t width, int32_t height, std::string& err);
    // Returns 0 on success, 1 while progressive texture upload is still pending, -1 on error.
    int32_t Render(std::string& err);
    void DestroyGlResources();

private:
    int32_t EnsureGlResourcesProgressive(std::string& err);
    Csm::CubismMatrix44 ComputeMvp(float* out_bottom_offset_px = nullptr) const;
    bool StartMotionEntry(const std::string& group, size_t index, Csm::ACubismMotion* motion, Csm::csmInt32 priority);
    bool StartRandomMotion(const std::string& group, Csm::csmInt32 priority);
    bool StartExpression(const std::string& name);
    bool StartRandomExpression();
    float NextBlinkInterval();
    void ApplyInertiaChannel(const InertiaChannel& ch, float value);
    void UpdateEntranceState();
    void ComputeStaticCropBounds();
    static const float* LegwearVertexHook(void* user_data, int32_t drawable_index, const float* original, int32_t vertex_count);

    Fl2dConfig config_{1.0f, 0.65f, 0.0f, 15.0f, 1, 0, 0};

    // CPU assets pending upload on the render thread.
    std::vector<PendingTexture> pending_textures_;
    size_t next_texture_upload_ = 0;
    std::vector<GLuint> uploaded_textures_;
    bool gl_initialized_ = false;
    bool textures_uploaded_ = false;
    bool gl_upload_failed_ = false;

    // Model offscreen target.
    RenderTargetGL33 fbo_;
    int32_t fbo_width_ = 0;
    int32_t fbo_height_ = 0;

    // Loaded motions & expressions (owned, deleted in destructor).
    std::map<std::string, std::vector<Csm::ACubismMotion*>> motions_;
    std::map<std::string, Csm::ACubismMotion*> expressions_;
    std::vector<HitAreaEntry> hit_areas_;
    std::string last_random_motion_group_;
    int32_t last_random_motion_index_ = -1;
    std::string last_random_expression_;

    // Canvas info from csmReadCanvasInfo.
    float canvas_width_px_ = 1.0f;
    float canvas_height_px_ = 1.0f;
    float origin_x_px_ = 0.5f;
    float origin_y_px_ = 0.5f;
    float pixels_per_unit_ = 1.0f;

    // Cached static auto-crop bounding box (model units, with safety padding).
    bool has_crop_bounds_ = false;
    float crop_center_x_ = 0.0f;
    float crop_center_y_ = 0.0f;
    float crop_width_u_ = 1.0f;
    float crop_height_u_ = 1.0f;

    // Animation state matching web/main.js and web/entrance-inertia.js.
    double elapsed_time_ = 0.0;
    double sway_time_ = 0.0;
    double click_started_ = -100.0;
    double blink_started_ = -100.0;
    double next_blink_ = 100.0;
    std::vector<int32_t> eye_param_indices_;
    std::mt19937 rng_;

    // Entrance inertia state.
    double entrance_started_ = -100.0;
    double entrance_duration_ = 1.0;
    int32_t entrance_dir_x_ = 0;
    int32_t entrance_dir_y_ = 0;
    float leg_x_ = 0.0f;
    float leg_y_ = 0.0f;
    int32_t leg_drawable_index_ = -1;
    std::vector<float> leg_moved_vertices_;
    InertiaChannel head_roll_;
    InertiaChannel head_pitch_;
    InertiaChannel arm_l_;
    InertiaChannel arm_r_;

    // Last drag input.
    float drag_x_ = 0.0f;
    float drag_y_ = 0.0f;
    bool has_model_ = false;
    mutable std::mutex state_mutex_;
};

} // namespace fl2d
