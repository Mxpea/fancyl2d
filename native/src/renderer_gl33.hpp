#pragma once

#include <glad/glad.h>

#include <CubismFramework.hpp>
#include <Model/CubismModel.hpp>
#include <Rendering/CubismClippingManager.hpp>
#include <Rendering/CubismRenderer.hpp>
#include <Rendering/ICubismOffscreenManager.hpp>
#include <Rendering/ICubismOffscreenRenderTarget.hpp>
#include <Type/csmMap.hpp>
#include <Type/csmVector.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace fl2d {

namespace Csm = Live2D::Cubism::Framework;

struct VertexOverrideHook {
    int32_t drawable_index = -1;
    const float* (*callback)(void* user_data, int32_t drawable_index, const float* original, int32_t vertex_count) = nullptr;
    void* user_data = nullptr;
};

class RenderTargetGL33 {
public:
    RenderTargetGL33();
    ~RenderTargetGL33();

    RenderTargetGL33(const RenderTargetGL33&) = delete;
    RenderTargetGL33& operator=(const RenderTargetGL33&) = delete;
    RenderTargetGL33(RenderTargetGL33&& other) noexcept;
    RenderTargetGL33& operator=(RenderTargetGL33&& other) noexcept;

    bool Create(uint32_t width, uint32_t height, GLint filter = GL_LINEAR, GLint wrap = GL_CLAMP_TO_EDGE);
    void Destroy();

    void BeginDraw(GLint restore_fbo = -1);
    void EndDraw();
    void Clear(float r, float g, float b, float a);

    static void CopyBuffer(const RenderTargetGL33& src, const RenderTargetGL33& dst);

    GLuint GetFbo() const { return fbo_; }
    GLuint GetColorTexture() const { return color_tex_; }
    uint32_t GetWidth() const { return width_; }
    uint32_t GetHeight() const { return height_; }
    bool IsValid() const { return fbo_ != 0 && color_tex_ != 0; }
    GLint GetOldFbo() const { return old_fbo_; }

private:
    GLuint fbo_ = 0;
    GLuint color_tex_ = 0;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    GLint old_fbo_ = 0;
    GLint old_viewport_[4]{0, 0, 0, 0};
};

class OffscreenRenderTargetGL33
    : public Csm::Rendering::ICubismOffscreenRenderTarget<OffscreenRenderTargetGL33, RenderTargetGL33> {
public:
    OffscreenRenderTargetGL33() = default;
    ~OffscreenRenderTargetGL33() override = default;

    void AttachRenderTarget(RenderTargetGL33* rt) { _renderTarget = rt; }
    void ClearRenderTarget() { _renderTarget = nullptr; }
};

class RendererGL33;
class ClippingManagerGL33;

class ClippingContextGL33 : public Csm::Rendering::CubismClippingContext {
public:
    ClippingContextGL33(
        Csm::Rendering::CubismClippingManager<ClippingContextGL33, RenderTargetGL33>* manager,
        Csm::CubismModel& model,
        const Csm::csmInt32* clipping_drawable_indices,
        Csm::csmInt32 clip_count);
    ~ClippingContextGL33() = default;

    Csm::Rendering::CubismClippingManager<ClippingContextGL33, RenderTargetGL33>* GetClippingManager() {
        return owner_;
    }

private:
    Csm::Rendering::CubismClippingManager<ClippingContextGL33, RenderTargetGL33>* owner_ = nullptr;
};

class ClippingManagerGL33
    : public Csm::Rendering::CubismClippingManager<ClippingContextGL33, RenderTargetGL33> {
public:
    Csm::csmUint32 GetMaskGroupCount() const { return _clippingContextListForMask.GetSize(); }
    Csm::csmInt32 GetMaxAtlasMaskCount() const {
        return _renderTextureCount <= 1 ? 36 : 32 * _renderTextureCount;
    }
    bool ExceedsAtlasCapacity() const {
        return static_cast<Csm::csmInt32>(GetMaskGroupCount()) > GetMaxAtlasMaskCount();
    }

    void SetupClippingContext(
        Csm::CubismModel& model,
        RendererGL33* renderer,
        GLint last_fbo,
        const GLint last_viewport[4],
        Csm::Rendering::CubismRenderer::DrawableObjectType object_type);
};

class RendererGL33 : public Csm::Rendering::CubismRenderer {
public:
    RendererGL33(Csm::csmUint32 width, Csm::csmUint32 height);
    ~RendererGL33() override;

    static bool InitializeStatic(std::string& err);
    static void DoStaticRelease();
    static int32_t GetMaxTextureSize();

    void Initialize(Csm::CubismModel* model) override;
    void Initialize(Csm::CubismModel* model, Csm::csmInt32 mask_buffer_count) override;

    void BindTexture(uint32_t model_texture_index, GLuint gl_texture_id);
    GLuint GetBoundTexture(int32_t model_texture_index) const;

    void SetVertexOverrideHook(const VertexOverrideHook& hook) { vertex_hook_ = hook; }
    void ClearVertexOverrideHook() { vertex_hook_ = VertexOverrideHook{}; }

    void PreDraw();
    void DrawMeshGL(const Csm::CubismModel& model, Csm::csmInt32 index);

    RenderTargetGL33* GetDrawableMaskBuffer(Csm::csmInt32 index);
    RenderTargetGL33* GetOffscreenMaskBuffer(Csm::csmInt32 index);
    OffscreenRenderTargetGL33* GetCurrentOffscreen() const { return current_offscreen_; }

    void SetClippingContextBufferForMask(ClippingContextGL33* clip) { clip_for_mask_ = clip; }
    ClippingContextGL33* GetClippingContextBufferForMask() const { return clip_for_mask_; }

    void SetClippingContextBufferForDrawable(ClippingContextGL33* clip) { clip_for_drawable_ = clip; }
    ClippingContextGL33* GetClippingContextBufferForDrawable() const { return clip_for_drawable_; }

    void SetClippingContextBufferForOffscreen(ClippingContextGL33* clip) { clip_for_offscreen_ = clip; }
    ClippingContextGL33* GetClippingContextBufferForOffscreen() const { return clip_for_offscreen_; }

    const RenderTargetGL33* CopyModelRenderTarget();
    const RenderTargetGL33* CopyRenderTarget(const RenderTargetGL33& src);

protected:
    void DoDrawModel() override;
    void SaveProfile() override {}
    void RestoreProfile() override {}
    void BeforeDrawModelRenderTarget() override;
    void AfterDrawModelRenderTarget() override;

private:
    void DrawObjectLoop(GLint last_fbo, const GLint last_viewport[4]);
    void RenderObject(Csm::csmInt32 object_index, Csm::csmInt32 object_type);
    void DrawDrawable(Csm::csmInt32 drawable_index);
    void AddOffscreen(Csm::csmInt32 offscreen_index);
    void DrawOffscreen(OffscreenRenderTargetGL33* current_offscreen);
    void DrawOffscreenGL(const Csm::CubismModel& model, OffscreenRenderTargetGL33* offscreen);
    void SubmitDrawToParentOffscreen(Csm::csmInt32 object_index, DrawableObjectType object_type);
    void SetupParentOffscreens(const Csm::CubismModel* model, Csm::csmInt32 offscreen_count);
    RenderTargetGL33* AcquireOffscreenBuffer(uint32_t width, uint32_t height);
    void ReleaseOffscreenBuffers();

    void BuildStaticMeshBuffers(const Csm::CubismModel& model);
    void DestroyMeshBuffers();
    void UploadFramePositions(const Csm::CubismModel& model);

    void UseProgram(GLuint program);
    void UseVao(GLuint vao);
    void UseTexture(int unit, GLuint tex);
    void SetCullEnabled(bool enabled);
    void SetBlendFunc(GLenum src_c, GLenum dst_c, GLenum src_a, GLenum dst_a);

    bool IsGeneratingMask() const { return clip_for_mask_ != nullptr; }

    struct DrawableMeshSlice {
        GLint base_vertex = 0;
        int32_t vertex_count = 0;
        size_t index_offset_bytes = 0;
        int32_t index_count = 0;
    };

    struct GlDrawCache {
        GLuint program = 0;
        GLuint vao = 0;
        GLuint tex[3]{0, 0, 0};
        GLenum active_unit = 0;
        int cull_enabled = -1;
        GLenum blend_src_c = 0;
        GLenum blend_dst_c = 0;
        GLenum blend_src_a = 0;
        GLenum blend_dst_a = 0;
        int std_matrix_mode = 0;
        int std_flip_v = -1;
        int std_premultiplied = -1;
        int blend_matrix_mode = 0;
        int blend_flip_v = -1;
        int blend_premultiplied = -1;

        void Reset() { *this = GlDrawCache{}; }
        void InvalidateTextureUnit0() {
            tex[0] = 0;
            active_unit = GL_TEXTURE0;
        }
    };

    GLuint mesh_vao_ = 0;
    GLuint mesh_pos_vbo_ = 0;
    GLuint mesh_uv_vbo_ = 0;
    GLuint mesh_ebo_ = 0;
    std::vector<DrawableMeshSlice> mesh_slices_;
    std::vector<float> frame_positions_;
    size_t total_vertices_ = 0;
    GlDrawCache draw_cache_{};

    std::vector<GLuint> textures_;
    std::vector<RenderTargetGL33> model_render_targets_;
    std::vector<RenderTargetGL33> drawable_masks_;
    std::vector<RenderTargetGL33> offscreen_masks_;
    std::vector<OffscreenRenderTargetGL33> offscreen_list_;

    struct OffscreenPoolEntry {
        RenderTargetGL33 target;
        bool in_use = false;
    };
    std::vector<std::unique_ptr<OffscreenPoolEntry>> offscreen_pool_;

    ClippingManagerGL33* drawable_clip_manager_ = nullptr;
    ClippingManagerGL33* offscreen_clip_manager_ = nullptr;
    ClippingContextGL33* clip_for_mask_ = nullptr;
    ClippingContextGL33* clip_for_drawable_ = nullptr;
    ClippingContextGL33* clip_for_offscreen_ = nullptr;

    OffscreenRenderTargetGL33* current_offscreen_ = nullptr;
    GLint current_fbo_ = 0;
    GLint model_root_fbo_ = 0;

    std::vector<Csm::csmInt32> sorted_object_indices_;
    std::vector<Csm::csmInt32> sorted_object_types_;

    VertexOverrideHook vertex_hook_{};
};

} // namespace fl2d
