#include "renderer_gl33.hpp"

#include "shaders_gl33.hpp"

#include <Model/CubismModelMultiplyAndScreenColor.hpp>
#include <Rendering/csmBlendMode.hpp>

#include <algorithm>
#include <cstring>
#include <vector>

namespace fl2d {

namespace {

// Fullscreen quad: position (x,y), uv (u,v).
constexpr float kQuadVertices[] = {
    -1.0f, -1.0f, 0.0f, 0.0f,
     1.0f, -1.0f, 1.0f, 0.0f,
    -1.0f,  1.0f, 0.0f, 1.0f,
     1.0f,  1.0f, 1.0f, 1.0f,
};
constexpr uint16_t kQuadIndices[] = {0, 1, 2, 2, 1, 3};

struct CopyProgram {
    GLuint program = 0;
    GLint tex0 = -1;
    GLint base_color = -1;
};

struct SetupMaskProgram {
    GLuint program = 0;
    GLint tex0 = -1;
    GLint clip_matrix = -1;
    GLint channel_flag = -1;
    GLint base_color = -1;
};

struct DrawableProgram {
    GLuint program = 0;
    GLint matrix = -1;
    GLint clip_matrix = -1;
    GLint flip_v = -1;
    GLint tex0 = -1;
    GLint tex1 = -1;
    GLint blend_tex = -1;
    GLint channel_flag = -1;
    GLint base_color = -1;
    GLint multiply_color = -1;
    GLint screen_color = -1;
    GLint mask_mode = -1;
    GLint is_premultiplied = -1;
    GLint color_blend_mode = -1;
    GLint alpha_blend_mode = -1;
};

struct ShaderCacheGL33 {
    CopyProgram copy;
    SetupMaskProgram setup_mask;
    DrawableProgram standard;
    DrawableProgram blend;

    GLuint mesh_vao = 0;
    GLuint mesh_pos_vbo = 0;
    GLuint mesh_uv_vbo = 0;
    GLuint mesh_ebo = 0;
    size_t pos_capacity = 0;
    size_t uv_capacity = 0;
    size_t idx_capacity = 0;

    GLuint quad_vao = 0;
    GLuint quad_vbo = 0;
    GLuint quad_ebo = 0;
    bool initialized = false;
};

ShaderCacheGL33 g_cache;

GLuint compile_shader(GLenum type, const char* src, std::string& err) {
    GLuint shader = glCreateShader(type);
    if (shader == 0) {
        err = "glCreateShader failed";
        return 0;
    }
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);

    GLint status = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status == GL_FALSE) {
        GLint log_len = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &log_len);
        std::string log(log_len > 0 ? static_cast<size_t>(log_len) : 1, '\0');
        if (log_len > 0) {
            glGetShaderInfoLog(shader, log_len, nullptr, log.data());
        }
        glDeleteShader(shader);
        err = std::string(type == GL_VERTEX_SHADER ? "Vertex" : "Fragment") +
              " shader compile error: " + log;
        return 0;
    }
    return shader;
}

GLuint link_program(const char* vert_src, const char* frag_src, std::string& err) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vert_src, err);
    if (vs == 0) return 0;
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, frag_src, err);
    if (fs == 0) {
        glDeleteShader(vs);
        return 0;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDetachShader(prog, vs);
    glDetachShader(prog, fs);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint status = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &status);
    if (status == GL_FALSE) {
        GLint log_len = 0;
        glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &log_len);
        std::string log(log_len > 0 ? static_cast<size_t>(log_len) : 1, '\0');
        if (log_len > 0) {
            glGetProgramInfoLog(prog, log_len, nullptr, log.data());
        }
        glDeleteProgram(prog);
        err = "Shader program link error: " + log;
        return 0;
    }
    return prog;
}

void upload_buffer(GLenum target, GLuint buffer, const void* data, size_t bytes, size_t& capacity) {
    glBindBuffer(target, buffer);
    if (bytes > capacity) {
        size_t next = std::max(bytes, capacity == 0 ? bytes * 2 : capacity * 2);
        glBufferData(target, static_cast<GLsizeiptr>(next), nullptr, GL_STREAM_DRAW);
        capacity = next;
    } else {
        // Orphan existing storage to avoid GPU pipeline stalls.
        glBufferData(target, static_cast<GLsizeiptr>(capacity), nullptr, GL_STREAM_DRAW);
    }
    if (bytes > 0) {
        glBufferSubData(target, 0, static_cast<GLsizeiptr>(bytes), data);
    }
}

void draw_dynamic_mesh(
    const float* positions,
    const float* uvs,
    int32_t vertex_count,
    const uint16_t* indices,
    int32_t index_count) {
    if (vertex_count <= 0 || index_count <= 0 || !positions || !uvs || !indices) {
        return;
    }
    const size_t pos_bytes = static_cast<size_t>(vertex_count) * 2 * sizeof(float);
    const size_t uv_bytes = static_cast<size_t>(vertex_count) * 2 * sizeof(float);
    const size_t idx_bytes = static_cast<size_t>(index_count) * sizeof(uint16_t);

    glBindVertexArray(g_cache.mesh_vao);
    upload_buffer(GL_ARRAY_BUFFER, g_cache.mesh_pos_vbo, positions, pos_bytes, g_cache.pos_capacity);
    upload_buffer(GL_ARRAY_BUFFER, g_cache.mesh_uv_vbo, uvs, uv_bytes, g_cache.uv_capacity);
    upload_buffer(GL_ELEMENT_ARRAY_BUFFER, g_cache.mesh_ebo, indices, idx_bytes, g_cache.idx_capacity);
    glDrawElements(GL_TRIANGLES, index_count, GL_UNSIGNED_SHORT, nullptr);
}

void draw_quad() {
    glBindVertexArray(g_cache.quad_vao);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
}

void set_culling(bool culling) {
    if (culling) {
        glEnable(GL_CULL_FACE);
    } else {
        glDisable(GL_CULL_FACE);
    }
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
}

// Returns -1 to use the fast standard shader, or >= 0 for Cubism 5.3 color blend mode.
int decode_color_blend_shader_mode(const Csm::csmBlendMode& mode) {
    namespace Core = Live2D::Cubism::Core;
    const int color = mode.GetColorBlendType();
    const int alpha = mode.GetAlphaBlendType();
    if (color == Core::csmColorBlendType_Normal && alpha == Core::csmAlphaBlendType_Over) {
        return -1;
    }
    if (color == Core::csmColorBlendType_AddCompatible ||
        color == Core::csmColorBlendType_MultiplyCompatible) {
        return -1;
    }
    if (color == Core::csmColorBlendType_Normal) {
        return 0;
    }
    if (color >= Core::csmColorBlendType_Add && color <= Core::csmColorBlendType_Color) {
        // Map Core enum 3..17 -> shader enum 1..15.
        return color - 2;
    }
    return 0;
}

void apply_channel_flag(GLint loc, ClippingContextGL33* clip) {
    if (loc < 0 || !clip) return;
    auto* color = clip->GetClippingManager()->GetChannelFlagAsColor(clip->_layoutChannelIndex);
    glUniform4f(loc, color->R, color->G, color->B, color->A);
}

void load_drawable_uniforms(DrawableProgram& dp) {
    dp.matrix = glGetUniformLocation(dp.program, "u_matrix");
    dp.clip_matrix = glGetUniformLocation(dp.program, "u_clipMatrix");
    dp.flip_v = glGetUniformLocation(dp.program, "u_flipV");
    dp.tex0 = glGetUniformLocation(dp.program, "s_texture0");
    dp.tex1 = glGetUniformLocation(dp.program, "s_texture1");
    dp.blend_tex = glGetUniformLocation(dp.program, "s_blendTexture");
    dp.channel_flag = glGetUniformLocation(dp.program, "u_channelFlag");
    dp.base_color = glGetUniformLocation(dp.program, "u_baseColor");
    dp.multiply_color = glGetUniformLocation(dp.program, "u_multiplyColor");
    dp.screen_color = glGetUniformLocation(dp.program, "u_screenColor");
    dp.mask_mode = glGetUniformLocation(dp.program, "u_maskMode");
    dp.is_premultiplied = glGetUniformLocation(dp.program, "u_isPremultiplied");
    dp.color_blend_mode = glGetUniformLocation(dp.program, "u_colorBlendMode");
    dp.alpha_blend_mode = glGetUniformLocation(dp.program, "u_alphaBlendMode");
}

} // namespace

// --- RenderTargetGL33 ---

RenderTargetGL33::RenderTargetGL33() = default;

RenderTargetGL33::~RenderTargetGL33() {
    Destroy();
}

RenderTargetGL33::RenderTargetGL33(RenderTargetGL33&& other) noexcept
    : fbo_(other.fbo_),
      color_tex_(other.color_tex_),
      width_(other.width_),
      height_(other.height_),
      old_fbo_(other.old_fbo_) {
    std::memcpy(old_viewport_, other.old_viewport_, sizeof(old_viewport_));
    other.fbo_ = 0;
    other.color_tex_ = 0;
    other.width_ = 0;
    other.height_ = 0;
}

RenderTargetGL33& RenderTargetGL33::operator=(RenderTargetGL33&& other) noexcept {
    if (this != &other) {
        Destroy();
        fbo_ = other.fbo_;
        color_tex_ = other.color_tex_;
        width_ = other.width_;
        height_ = other.height_;
        old_fbo_ = other.old_fbo_;
        std::memcpy(old_viewport_, other.old_viewport_, sizeof(old_viewport_));
        other.fbo_ = 0;
        other.color_tex_ = 0;
        other.width_ = 0;
        other.height_ = 0;
    }
    return *this;
}

bool RenderTargetGL33::Create(uint32_t width, uint32_t height, GLint filter, GLint wrap) {
    if (width == 0 || height == 0) {
        return false;
    }
    Destroy();

    glGenTextures(1, &color_tex_);
    glBindTexture(GL_TEXTURE_2D, color_tex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8,
                 static_cast<GLsizei>(width), static_cast<GLsizei>(height),
                 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glBindTexture(GL_TEXTURE_2D, 0);

    GLint prev_draw = 0;
    GLint prev_read = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);

    glGenFramebuffers(1, &fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_tex_, 0);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(prev_draw));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(prev_read));

    if (status != GL_FRAMEBUFFER_COMPLETE) {
        Destroy();
        return false;
    }

    width_ = width;
    height_ = height;
    return true;
}

void RenderTargetGL33::Destroy() {
    if (color_tex_ != 0) {
        glDeleteTextures(1, &color_tex_);
        color_tex_ = 0;
    }
    if (fbo_ != 0) {
        glDeleteFramebuffers(1, &fbo_);
        fbo_ = 0;
    }
    width_ = 0;
    height_ = 0;
}

void RenderTargetGL33::BeginDraw(GLint restore_fbo) {
    if (!IsValid()) return;
    if (restore_fbo < 0) {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &old_fbo_);
    } else {
        old_fbo_ = restore_fbo;
    }
    glGetIntegerv(GL_VIEWPORT, old_viewport_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
}

void RenderTargetGL33::EndDraw() {
    if (!IsValid()) return;
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(old_fbo_));
    glViewport(old_viewport_[0], old_viewport_[1], old_viewport_[2], old_viewport_[3]);
}

void RenderTargetGL33::Clear(float r, float g, float b, float a) {
    glClearColor(r, g, b, a);
    glClear(GL_COLOR_BUFFER_BIT);
}

void RenderTargetGL33::CopyBuffer(const RenderTargetGL33& src, const RenderTargetGL33& dst) {
    GLint prev_draw = 0;
    GLint prev_read = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, src.fbo_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst.fbo_);
    glBlitFramebuffer(
        0, 0, static_cast<GLint>(src.width_), static_cast<GLint>(src.height_),
        0, 0, static_cast<GLint>(dst.width_), static_cast<GLint>(dst.height_),
        GL_COLOR_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(prev_draw));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(prev_read));
}

// --- ClippingContextGL33 & ClippingManagerGL33 ---

ClippingContextGL33::ClippingContextGL33(
    Csm::Rendering::CubismClippingManager<ClippingContextGL33, RenderTargetGL33>* manager,
    Csm::CubismModel&,
    const Csm::csmInt32* clipping_drawable_indices,
    Csm::csmInt32 clip_count)
    : CubismClippingContext(clipping_drawable_indices, clip_count),
      owner_(manager) {}

void ClippingManagerGL33::SetupClippingContext(
    Csm::CubismModel& model,
    RendererGL33* renderer,
    GLint last_fbo,
    const GLint last_viewport[4],
    Csm::Rendering::CubismRenderer::DrawableObjectType object_type) {
    Csm::csmInt32 using_clip_count = 0;
    for (Csm::csmUint32 i = 0; i < _clippingContextListForMask.GetSize(); ++i) {
        ClippingContextGL33* cc = _clippingContextListForMask[i];
        CalcClippedTotalBounds(model, cc, object_type);
        if (cc->_isUsing) {
            ++using_clip_count;
        }
    }
    if (using_clip_count <= 0) {
        return;
    }

    glViewport(0, 0,
               static_cast<GLsizei>(_clippingMaskBufferSize.X),
               static_cast<GLsizei>(_clippingMaskBufferSize.Y));

    _currentMaskBuffer = (object_type == Csm::Rendering::CubismRenderer::DrawableObjectType_Offscreen)
        ? renderer->GetOffscreenMaskBuffer(0)
        : renderer->GetDrawableMaskBuffer(0);
    _currentMaskBuffer->BeginDraw(last_fbo);
    renderer->PreDraw();

    SetupLayoutBounds(using_clip_count);

    if (_clearedMaskBufferFlags.GetSize() != static_cast<Csm::csmUint32>(_renderTextureCount)) {
        _clearedMaskBufferFlags.Clear();
        for (Csm::csmInt32 i = 0; i < _renderTextureCount; ++i) {
            _clearedMaskBufferFlags.PushBack(false);
        }
    } else {
        for (Csm::csmInt32 i = 0; i < _renderTextureCount; ++i) {
            _clearedMaskBufferFlags[i] = false;
        }
    }

    constexpr Csm::csmFloat32 kMargin = 0.05f;
    for (Csm::csmUint32 clip_idx = 0; clip_idx < _clippingContextListForMask.GetSize(); ++clip_idx) {
        ClippingContextGL33* cc = _clippingContextListForMask[clip_idx];
        if (!cc->_isUsing) {
            continue;
        }

        Csm::csmRectF* all_rect = cc->_allClippedDrawRect;
        Csm::csmRectF* layout_bounds = cc->_layoutBounds;

        RenderTargetGL33* mask_buffer =
            (object_type == Csm::Rendering::CubismRenderer::DrawableObjectType_Offscreen)
                ? renderer->GetOffscreenMaskBuffer(cc->_bufferIndex)
                : renderer->GetDrawableMaskBuffer(cc->_bufferIndex);

        if (_currentMaskBuffer != mask_buffer) {
            _currentMaskBuffer->EndDraw();
            _currentMaskBuffer = mask_buffer;
            _currentMaskBuffer->BeginDraw(last_fbo);
            renderer->PreDraw();
        }

        _tmpBoundsOnModel.SetRect(all_rect);
        _tmpBoundsOnModel.Expand(all_rect->Width * kMargin, all_rect->Height * kMargin);
        if (_tmpBoundsOnModel.Width <= 0.0f || _tmpBoundsOnModel.Height <= 0.0f) {
            continue;
        }

        const Csm::csmFloat32 scale_x = layout_bounds->Width / _tmpBoundsOnModel.Width;
        const Csm::csmFloat32 scale_y = layout_bounds->Height / _tmpBoundsOnModel.Height;

        CreateMatrixForMask(false, layout_bounds, scale_x, scale_y);
        cc->_matrixForMask.SetMatrix(_tmpMatrixForMask.GetArray());
        cc->_matrixForDraw.SetMatrix(_tmpMatrixForDraw.GetArray());

        if (object_type == Csm::Rendering::CubismRenderer::DrawableObjectType_Offscreen) {
            Csm::CubismMatrix44 inv_mvp = renderer->GetMvpMatrix().GetInvert();
            cc->_matrixForDraw.MultiplyByMatrix(&inv_mvp);
        }

        if (!_clearedMaskBufferFlags[cc->_bufferIndex]) {
            glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            _clearedMaskBufferFlags[cc->_bufferIndex] = true;
        }

        for (Csm::csmInt32 i = 0; i < cc->_clippingIdCount; ++i) {
            const Csm::csmInt32 mask_drawable = cc->_clippingIdList[i];
            if (model.GetDrawableVertexCount(mask_drawable) <= 0 ||
                model.GetDrawableVertexIndexCount(mask_drawable) <= 0) {
                continue;
            }
            renderer->IsCulling(model.GetDrawableCulling(mask_drawable) != 0);
            renderer->SetClippingContextBufferForMask(cc);
            renderer->DrawMeshGL(model, mask_drawable);
        }
    }

    _currentMaskBuffer->EndDraw();
    renderer->SetClippingContextBufferForMask(nullptr);
    glViewport(last_viewport[0], last_viewport[1], last_viewport[2], last_viewport[3]);
}

// --- RendererGL33 ---

RendererGL33::RendererGL33(Csm::csmUint32 width, Csm::csmUint32 height)
    : CubismRenderer(width, height) {}

RendererGL33::~RendererGL33() {
    CSM_DELETE_SELF(ClippingManagerGL33, drawable_clip_manager_);
    CSM_DELETE_SELF(ClippingManagerGL33, offscreen_clip_manager_);
    drawable_clip_manager_ = nullptr;
    offscreen_clip_manager_ = nullptr;
    model_render_targets_.clear();
    drawable_masks_.clear();
    offscreen_masks_.clear();
    offscreen_list_.clear();
    offscreen_pool_.clear();
}

bool RendererGL33::InitializeStatic(std::string& err) {
    if (g_cache.initialized) {
        return true;
    }

    g_cache.copy.program = link_program(shaders::kVertCopy, shaders::kFragCopy, err);
    if (!g_cache.copy.program) { DoStaticRelease(); return false; }
    g_cache.copy.tex0 = glGetUniformLocation(g_cache.copy.program, "s_texture0");
    g_cache.copy.base_color = glGetUniformLocation(g_cache.copy.program, "u_baseColor");

    g_cache.setup_mask.program = link_program(shaders::kVertSetupMask, shaders::kFragSetupMask, err);
    if (!g_cache.setup_mask.program) { DoStaticRelease(); return false; }
    g_cache.setup_mask.tex0 = glGetUniformLocation(g_cache.setup_mask.program, "s_texture0");
    g_cache.setup_mask.clip_matrix = glGetUniformLocation(g_cache.setup_mask.program, "u_clipMatrix");
    g_cache.setup_mask.channel_flag = glGetUniformLocation(g_cache.setup_mask.program, "u_channelFlag");
    g_cache.setup_mask.base_color = glGetUniformLocation(g_cache.setup_mask.program, "u_baseColor");

    g_cache.standard.program = link_program(shaders::kVertStandard, shaders::kFragStandard, err);
    if (!g_cache.standard.program) { DoStaticRelease(); return false; }
    load_drawable_uniforms(g_cache.standard);

    g_cache.blend.program = link_program(shaders::kVertBlend, shaders::kFragBlend, err);
    if (!g_cache.blend.program) { DoStaticRelease(); return false; }
    load_drawable_uniforms(g_cache.blend);

    // Dynamic mesh VAO with separate position & UV VBOs + EBO.
    glGenVertexArrays(1, &g_cache.mesh_vao);
    glGenBuffers(1, &g_cache.mesh_pos_vbo);
    glGenBuffers(1, &g_cache.mesh_uv_vbo);
    glGenBuffers(1, &g_cache.mesh_ebo);

    glBindVertexArray(g_cache.mesh_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_cache.mesh_pos_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, g_cache.mesh_uv_vbo);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_cache.mesh_ebo);

    // Static fullscreen quad VAO.
    glGenVertexArrays(1, &g_cache.quad_vao);
    glGenBuffers(1, &g_cache.quad_vbo);
    glGenBuffers(1, &g_cache.quad_ebo);

    glBindVertexArray(g_cache.quad_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_cache.quad_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVertices), kQuadVertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                          reinterpret_cast<const void*>(2 * sizeof(float)));
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_cache.quad_ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kQuadIndices), kQuadIndices, GL_STATIC_DRAW);

    glBindVertexArray(0);
    g_cache.initialized = true;
    return true;
}

void RendererGL33::DoStaticRelease() {
    auto del_prog = [](GLuint& p) {
        if (p != 0) {
            glDeleteProgram(p);
            p = 0;
        }
    };
    if (glad_glDeleteProgram) {
        del_prog(g_cache.copy.program);
        del_prog(g_cache.setup_mask.program);
        del_prog(g_cache.standard.program);
        del_prog(g_cache.blend.program);
    }
    if (glad_glDeleteBuffers) {
        if (g_cache.mesh_pos_vbo) glDeleteBuffers(1, &g_cache.mesh_pos_vbo);
        if (g_cache.mesh_uv_vbo) glDeleteBuffers(1, &g_cache.mesh_uv_vbo);
        if (g_cache.mesh_ebo) glDeleteBuffers(1, &g_cache.mesh_ebo);
        if (g_cache.quad_vbo) glDeleteBuffers(1, &g_cache.quad_vbo);
        if (g_cache.quad_ebo) glDeleteBuffers(1, &g_cache.quad_ebo);
    }
    if (glad_glDeleteVertexArrays) {
        if (g_cache.mesh_vao) glDeleteVertexArrays(1, &g_cache.mesh_vao);
        if (g_cache.quad_vao) glDeleteVertexArrays(1, &g_cache.quad_vao);
    }
    g_cache = ShaderCacheGL33{};
}

void RendererGL33::Initialize(Csm::CubismModel* model) {
    Initialize(model, 1);
}

void RendererGL33::Initialize(Csm::CubismModel* model, Csm::csmInt32 mask_buffer_count) {
    if (mask_buffer_count < 1) {
        mask_buffer_count = 1;
    }

    model_render_targets_.clear();
    if (model->IsBlendModeEnabled()) {
        // Ping-pong targets (0 = drawing target, 1 = snapshot copy for blend shaders).
        model_render_targets_.resize(2);
        for (auto& rt : model_render_targets_) {
            rt.Create(_modelRenderTargetWidth, _modelRenderTargetHeight, GL_LINEAR, GL_CLAMP_TO_EDGE);
        }
    }

    CSM_DELETE_SELF(ClippingManagerGL33, drawable_clip_manager_);
    drawable_clip_manager_ = nullptr;
    drawable_masks_.clear();
    if (model->IsUsingMasking()) {
        drawable_clip_manager_ = CSM_NEW ClippingManagerGL33();
        drawable_clip_manager_->Initialize(*model, mask_buffer_count, DrawableObjectType_Drawable);
        const auto sz = drawable_clip_manager_->GetClippingMaskBufferSize();
        drawable_masks_.resize(static_cast<size_t>(mask_buffer_count));
        for (auto& rt : drawable_masks_) {
            rt.Create(static_cast<uint32_t>(sz.X), static_cast<uint32_t>(sz.Y), GL_LINEAR, GL_CLAMP_TO_EDGE);
        }
    }

    CSM_DELETE_SELF(ClippingManagerGL33, offscreen_clip_manager_);
    offscreen_clip_manager_ = nullptr;
    offscreen_masks_.clear();
    if (model->IsUsingMaskingForOffscreen()) {
        offscreen_clip_manager_ = CSM_NEW ClippingManagerGL33();
        offscreen_clip_manager_->Initialize(*model, mask_buffer_count, DrawableObjectType_Offscreen);
        const auto sz = offscreen_clip_manager_->GetClippingMaskBufferSize();
        offscreen_masks_.resize(static_cast<size_t>(mask_buffer_count));
        for (auto& rt : offscreen_masks_) {
            rt.Create(static_cast<uint32_t>(sz.X), static_cast<uint32_t>(sz.Y), GL_LINEAR, GL_CLAMP_TO_EDGE);
        }
    }

    const Csm::csmInt32 offscreen_count = model->GetOffscreenCount();
    const size_t total = static_cast<size_t>(model->GetDrawableCount() + offscreen_count);
    sorted_object_indices_.assign(total, 0);
    sorted_object_types_.assign(total, DrawableObjectType_Drawable);

    offscreen_list_.clear();
    if (offscreen_count > 0) {
        offscreen_list_.resize(static_cast<size_t>(offscreen_count));
        for (Csm::csmInt32 i = 0; i < offscreen_count; ++i) {
            offscreen_list_[static_cast<size_t>(i)].SetOffscreenIndex(i);
        }
        SetupParentOffscreens(model, offscreen_count);
    }

    CubismRenderer::Initialize(model, mask_buffer_count);
}

void RendererGL33::SetupParentOffscreens(const Csm::CubismModel* model, Csm::csmInt32 offscreen_count) {
    for (Csm::csmInt32 idx = 0; idx < offscreen_count; ++idx) {
        OffscreenRenderTargetGL33* parent_offscreen = nullptr;
        const Csm::csmInt32 owner_index = model->GetOffscreenOwnerIndices()[idx];
        Csm::csmInt32 parent_index = model->GetPartParentPartIndex(owner_index);
        while (parent_index != Csm::CubismModel::CubismNoIndex_Parent) {
            for (Csm::csmInt32 i = 0; i < offscreen_count; ++i) {
                const Csm::csmInt32 other_idx = offscreen_list_[static_cast<size_t>(i)].GetOffscreenIndex();
                if (model->GetOffscreenOwnerIndices()[other_idx] == parent_index) {
                    parent_offscreen = &offscreen_list_[static_cast<size_t>(i)];
                    break;
                }
            }
            if (parent_offscreen != nullptr) {
                break;
            }
            parent_index = model->GetPartParentPartIndex(parent_index);
        }
        offscreen_list_[static_cast<size_t>(idx)].SetParentPartOffscreen(parent_offscreen);
    }
}

void RendererGL33::BindTexture(uint32_t model_texture_index, GLuint gl_texture_id) {
    if (textures_.size() <= model_texture_index) {
        textures_.resize(model_texture_index + 1, 0);
    }
    textures_[model_texture_index] = gl_texture_id;
}

GLuint RendererGL33::GetBoundTexture(int32_t model_texture_index) const {
    if (model_texture_index < 0 || static_cast<size_t>(model_texture_index) >= textures_.size()) {
        return 0;
    }
    return textures_[static_cast<size_t>(model_texture_index)];
}

void RendererGL33::PreDraw() {
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);

    glEnable(GL_BLEND);
    glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
}

void RendererGL33::BeforeDrawModelRenderTarget() {
    if (model_render_targets_.empty()) {
        return;
    }
    for (auto& rt : model_render_targets_) {
        if (rt.GetWidth() != _modelRenderTargetWidth || rt.GetHeight() != _modelRenderTargetHeight) {
            rt.Create(_modelRenderTargetWidth, _modelRenderTargetHeight, GL_LINEAR, GL_CLAMP_TO_EDGE);
        }
    }
    model_render_targets_[0].BeginDraw();
    glViewport(0, 0, static_cast<GLsizei>(_modelRenderTargetWidth), static_cast<GLsizei>(_modelRenderTargetHeight));
    model_render_targets_[0].Clear(0.0f, 0.0f, 0.0f, 0.0f);
}

void RendererGL33::AfterDrawModelRenderTarget() {
    if (model_render_targets_.empty()) {
        return;
    }
    model_render_targets_[0].EndDraw();

    const GLuint tex = model_render_targets_[0].GetColorTexture();
    CubismTextureColor base_color = GetModelColor();
    base_color.R *= base_color.A;
    base_color.G *= base_color.A;
    base_color.B *= base_color.A;

    glUseProgram(g_cache.copy.program);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glUniform1i(g_cache.copy.tex0, 0);
    glUniform4f(g_cache.copy.base_color, base_color.R, base_color.G, base_color.B, base_color.A);
    glDisable(GL_CULL_FACE);
    glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    draw_quad();
    glUseProgram(0);
}

void RendererGL33::DoDrawModel() {
    if (!g_cache.initialized) {
        return;
    }

    BeforeDrawModelRenderTarget();

    GLint last_fbo = 0;
    GLint last_viewport[4]{0, 0, 0, 0};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &last_fbo);
    glGetIntegerv(GL_VIEWPORT, last_viewport);

    if (drawable_clip_manager_ != nullptr) {
        PreDraw();
        const auto sz = drawable_clip_manager_->GetClippingMaskBufferSize();
        for (Csm::csmInt32 i = 0; i < drawable_clip_manager_->GetRenderTextureCount(); ++i) {
            auto& rt = drawable_masks_[static_cast<size_t>(i)];
            if (rt.GetWidth() != static_cast<uint32_t>(sz.X) || rt.GetHeight() != static_cast<uint32_t>(sz.Y)) {
                rt.Create(static_cast<uint32_t>(sz.X), static_cast<uint32_t>(sz.Y), GL_LINEAR, GL_CLAMP_TO_EDGE);
            }
        }
        if (IsUsingHighPrecisionMask()) {
            drawable_clip_manager_->SetupMatrixForHighPrecision(*GetModel(), false, DrawableObjectType_Drawable);
        } else {
            drawable_clip_manager_->SetupClippingContext(*GetModel(), this, last_fbo, last_viewport, DrawableObjectType_Drawable);
        }
    }

    if (offscreen_clip_manager_ != nullptr) {
        PreDraw();
        const auto sz = offscreen_clip_manager_->GetClippingMaskBufferSize();
        for (Csm::csmInt32 i = 0; i < offscreen_clip_manager_->GetRenderTextureCount(); ++i) {
            auto& rt = offscreen_masks_[static_cast<size_t>(i)];
            if (rt.GetWidth() != static_cast<uint32_t>(sz.X) || rt.GetHeight() != static_cast<uint32_t>(sz.Y)) {
                rt.Create(static_cast<uint32_t>(sz.X), static_cast<uint32_t>(sz.Y), GL_LINEAR, GL_CLAMP_TO_EDGE);
            }
        }
        if (IsUsingHighPrecisionMask()) {
            offscreen_clip_manager_->SetupMatrixForHighPrecision(*GetModel(), false, DrawableObjectType_Offscreen, GetMvpMatrix());
        } else {
            offscreen_clip_manager_->SetupClippingContext(*GetModel(), this, last_fbo, last_viewport, DrawableObjectType_Offscreen);
        }
    }

    PreDraw();
    DrawObjectLoop(last_fbo, last_viewport);
    ReleaseOffscreenBuffers();
    AfterDrawModelRenderTarget();
}

void RendererGL33::DrawObjectLoop(GLint last_fbo, const GLint last_viewport[4]) {
    (void)last_viewport;
    const Csm::csmInt32 drawable_count = GetModel()->GetDrawableCount();
    const Csm::csmInt32 offscreen_count = GetModel()->GetOffscreenCount();
    const Csm::csmInt32 total_count = drawable_count + offscreen_count;
    const Csm::csmInt32* render_order = GetModel()->GetRenderOrders();

    current_offscreen_ = nullptr;
    current_fbo_ = last_fbo;
    model_root_fbo_ = last_fbo;

    if (sorted_object_indices_.size() < static_cast<size_t>(total_count)) {
        sorted_object_indices_.resize(static_cast<size_t>(total_count), 0);
        sorted_object_types_.resize(static_cast<size_t>(total_count), DrawableObjectType_Drawable);
    }

    for (Csm::csmInt32 i = 0; i < total_count; ++i) {
        const Csm::csmInt32 order = render_order[i];
        if (order < 0 || order >= total_count) {
            continue;
        }
        if (i < drawable_count) {
            sorted_object_indices_[static_cast<size_t>(order)] = i;
            sorted_object_types_[static_cast<size_t>(order)] = DrawableObjectType_Drawable;
        } else {
            sorted_object_indices_[static_cast<size_t>(order)] = i - drawable_count;
            sorted_object_types_[static_cast<size_t>(order)] = DrawableObjectType_Offscreen;
        }
    }

    for (Csm::csmInt32 i = 0; i < total_count; ++i) {
        RenderObject(
            sorted_object_indices_[static_cast<size_t>(i)],
            sorted_object_types_[static_cast<size_t>(i)]);
    }

    while (current_offscreen_ != nullptr) {
        SubmitDrawToParentOffscreen(current_offscreen_->GetOffscreenIndex(), DrawableObjectType_Offscreen);
    }
}

void RendererGL33::RenderObject(Csm::csmInt32 object_index, Csm::csmInt32 object_type) {
    if (object_type == DrawableObjectType_Drawable) {
        DrawDrawable(object_index);
    } else if (object_type == DrawableObjectType_Offscreen) {
        AddOffscreen(object_index);
    }
}

void RendererGL33::DrawDrawable(Csm::csmInt32 drawable_index) {
    if (!GetModel()->GetDrawableDynamicFlagIsVisible(drawable_index)) {
        return;
    }

    SubmitDrawToParentOffscreen(drawable_index, DrawableObjectType_Drawable);

    ClippingContextGL33* clip = (drawable_clip_manager_ != nullptr)
        ? (*drawable_clip_manager_->GetClippingContextListForDraw())[drawable_index]
        : nullptr;

    if (clip != nullptr && IsUsingHighPrecisionMask() && clip->_isUsing) {
        GLint prev_vp[4]{0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, prev_vp);
        const auto sz = drawable_clip_manager_->GetClippingMaskBufferSize();
        glViewport(0, 0, static_cast<GLsizei>(sz.X), static_cast<GLsizei>(sz.Y));
        PreDraw();

        RenderTargetGL33* mask_rt = GetDrawableMaskBuffer(clip->_bufferIndex);
        mask_rt->BeginDraw(current_fbo_);
        glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        for (Csm::csmInt32 i = 0; i < clip->_clippingIdCount; ++i) {
            const Csm::csmInt32 mask_drawable = clip->_clippingIdList[i];
            if (GetModel()->GetDrawableVertexCount(mask_drawable) <= 0 ||
                GetModel()->GetDrawableVertexIndexCount(mask_drawable) <= 0) {
                continue;
            }
            IsCulling(GetModel()->GetDrawableCulling(mask_drawable) != 0);
            SetClippingContextBufferForMask(clip);
            DrawMeshGL(*GetModel(), mask_drawable);
        }

        mask_rt->EndDraw();
        SetClippingContextBufferForMask(nullptr);
        glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
        PreDraw();
    }

    if (clip != nullptr && !clip->_isUsing) {
        clip = nullptr;
    }

    SetClippingContextBufferForDrawable(clip);
    IsCulling(GetModel()->GetDrawableCulling(drawable_index) != 0);
    DrawMeshGL(*GetModel(), drawable_index);
}

void RendererGL33::SubmitDrawToParentOffscreen(Csm::csmInt32 object_index, DrawableObjectType object_type) {
    if (current_offscreen_ == nullptr || object_index == Csm::CubismModel::CubismNoIndex_Offscreen) {
        return;
    }

    const Csm::csmInt32 current_owner = GetModel()->GetOffscreenOwnerIndices()[current_offscreen_->GetOffscreenIndex()];
    if (current_owner == Csm::CubismModel::CubismNoIndex_Offscreen) {
        return;
    }

    Csm::csmInt32 target_parent = Csm::CubismModel::CubismNoIndex_Parent;
    if (object_type == DrawableObjectType_Drawable) {
        target_parent = GetModel()->GetDrawableParentPartIndex(object_index);
    } else if (object_type == DrawableObjectType_Offscreen) {
        target_parent = GetModel()->GetPartParentPartIndex(GetModel()->GetOffscreenOwnerIndices()[object_index]);
    } else {
        return;
    }

    while (target_parent != Csm::CubismModel::CubismNoIndex_Parent) {
        if (target_parent == current_owner) {
            return;
        }
        target_parent = GetModel()->GetPartParentPartIndex(target_parent);
    }

    DrawOffscreen(current_offscreen_);
    SubmitDrawToParentOffscreen(object_index, object_type);
}

RenderTargetGL33* RendererGL33::AcquireOffscreenBuffer(uint32_t width, uint32_t height) {
    for (auto& entry : offscreen_pool_) {
        if (!entry.in_use) {
            if (entry.target.GetWidth() != width || entry.target.GetHeight() != height) {
                entry.target.Create(width, height, GL_LINEAR, GL_CLAMP_TO_EDGE);
            }
            entry.in_use = true;
            return &entry.target;
        }
    }
    offscreen_pool_.emplace_back();
    auto& entry = offscreen_pool_.back();
    entry.target.Create(width, height, GL_LINEAR, GL_CLAMP_TO_EDGE);
    entry.in_use = true;
    return &entry.target;
}

void RendererGL33::ReleaseOffscreenBuffers() {
    for (auto& entry : offscreen_pool_) {
        entry.in_use = false;
    }
    for (auto& off : offscreen_list_) {
        off.ClearRenderTarget();
    }
}

void RendererGL33::AddOffscreen(Csm::csmInt32 offscreen_index) {
    if (current_offscreen_ != nullptr && current_offscreen_->GetOffscreenIndex() != offscreen_index) {
        bool is_parent = false;
        const Csm::csmInt32 owner = GetModel()->GetOffscreenOwnerIndices()[offscreen_index];
        Csm::csmInt32 parent = GetModel()->GetPartParentPartIndex(owner);
        const Csm::csmInt32 cur_owner = GetModel()->GetOffscreenOwnerIndices()[current_offscreen_->GetOffscreenIndex()];
        while (parent != Csm::CubismModel::CubismNoIndex_Parent) {
            if (parent == cur_owner) {
                is_parent = true;
                break;
            }
            parent = GetModel()->GetPartParentPartIndex(parent);
        }
        if (!is_parent) {
            SubmitDrawToParentOffscreen(offscreen_index, DrawableObjectType_Offscreen);
        }
    }

    OffscreenRenderTargetGL33* offscreen = &offscreen_list_[static_cast<size_t>(offscreen_index)];
    RenderTargetGL33* rt = AcquireOffscreenBuffer(_modelRenderTargetWidth, _modelRenderTargetHeight);
    offscreen->AttachRenderTarget(rt);

    OffscreenRenderTargetGL33* old_offscreen = offscreen->GetParentPartOffscreen();
    offscreen->SetOldOffscreen(old_offscreen);

    GLint old_fbo = (old_offscreen != nullptr && old_offscreen->GetRenderTarget() != nullptr)
        ? static_cast<GLint>(old_offscreen->GetRenderTarget()->GetFbo())
        : model_root_fbo_;

    rt->BeginDraw(old_fbo);
    glViewport(0, 0, static_cast<GLsizei>(_modelRenderTargetWidth), static_cast<GLsizei>(_modelRenderTargetHeight));
    rt->Clear(0.0f, 0.0f, 0.0f, 0.0f);

    current_offscreen_ = offscreen;
    current_fbo_ = static_cast<GLint>(rt->GetFbo());
}

void RendererGL33::DrawOffscreen(OffscreenRenderTargetGL33* current_offscreen) {
    const Csm::csmInt32 offscreen_index = current_offscreen->GetOffscreenIndex();
    ClippingContextGL33* clip = (offscreen_clip_manager_ != nullptr)
        ? (*offscreen_clip_manager_->GetClippingContextListForOffscreen())[offscreen_index]
        : nullptr;

    if (clip != nullptr && IsUsingHighPrecisionMask() && clip->_isUsing) {
        GLint prev_vp[4]{0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, prev_vp);
        const auto sz = offscreen_clip_manager_->GetClippingMaskBufferSize();
        glViewport(0, 0, static_cast<GLsizei>(sz.X), static_cast<GLsizei>(sz.Y));
        PreDraw();

        RenderTargetGL33* mask_rt = GetOffscreenMaskBuffer(clip->_bufferIndex);
        mask_rt->BeginDraw(current_fbo_);
        glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        for (Csm::csmInt32 i = 0; i < clip->_clippingIdCount; ++i) {
            const Csm::csmInt32 mask_drawable = clip->_clippingIdList[i];
            if (GetModel()->GetDrawableVertexCount(mask_drawable) <= 0 ||
                GetModel()->GetDrawableVertexIndexCount(mask_drawable) <= 0) {
                continue;
            }
            IsCulling(GetModel()->GetDrawableCulling(mask_drawable) != 0);
            SetClippingContextBufferForMask(clip);
            DrawMeshGL(*GetModel(), mask_drawable);
        }

        mask_rt->EndDraw();
        SetClippingContextBufferForMask(nullptr);
        glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
        PreDraw();
    }

    if (clip != nullptr && !clip->_isUsing) {
        clip = nullptr;
    }

    SetClippingContextBufferForOffscreen(clip);
    IsCulling(GetModel()->GetOffscreenCulling(offscreen_index) != 0);
    DrawOffscreenGL(*GetModel(), current_offscreen);
}

void RendererGL33::DrawOffscreenGL(const Csm::CubismModel& model, OffscreenRenderTargetGL33* offscreen) {
    RenderTargetGL33* src_rt = offscreen->GetRenderTarget();
    if (!src_rt) {
        return;
    }

    set_culling(IsCulling() != 0);
    src_rt->EndDraw();
    current_offscreen_ = current_offscreen_->GetOldOffscreen();
    current_fbo_ = src_rt->GetOldFbo();

    const Csm::csmInt32 offscreen_index = offscreen->GetOffscreenIndex();
    const Csm::csmBlendMode blend_mode = model.GetOffscreenBlendModeType(offscreen_index);
    const int color_blend_shader_mode = decode_color_blend_shader_mode(blend_mode);
    const bool is_blend = (color_blend_shader_mode >= 0);

    GLenum src_c = GL_ONE, dst_c = GL_ONE_MINUS_SRC_ALPHA, src_a = GL_ONE, dst_a = GL_ONE_MINUS_SRC_ALPHA;
    GLuint blend_tex = 0;
    if (is_blend) {
        src_c = GL_ONE; dst_c = GL_ZERO; src_a = GL_ONE; dst_a = GL_ZERO;
        blend_tex = (current_offscreen_ != nullptr && current_offscreen_->GetRenderTarget() != nullptr)
            ? CopyRenderTarget(*current_offscreen_->GetRenderTarget())->GetColorTexture()
            : CopyModelRenderTarget()->GetColorTexture();
    } else if (blend_mode.GetColorBlendType() == Live2D::Cubism::Core::csmColorBlendType_AddCompatible) {
        src_c = GL_ONE; dst_c = GL_ONE; src_a = GL_ZERO; dst_a = GL_ONE;
    } else if (blend_mode.GetColorBlendType() == Live2D::Cubism::Core::csmColorBlendType_MultiplyCompatible) {
        src_c = GL_DST_COLOR; dst_c = GL_ONE_MINUS_SRC_ALPHA; src_a = GL_ZERO; dst_a = GL_ONE;
    }

    DrawableProgram& dp = is_blend ? g_cache.blend : g_cache.standard;
    glUseProgram(dp.program);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, src_rt->GetColorTexture());
    glUniform1i(dp.tex0, 0);

    ClippingContextGL33* clip = GetClippingContextBufferForOffscreen();
    int mask_mode = 0;
    if (clip != nullptr) {
        mask_mode = model.GetOffscreenInvertedMask(offscreen_index) ? 2 : 1;
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, GetOffscreenMaskBuffer(clip->_bufferIndex)->GetColorTexture());
        glUniform1i(dp.tex1, 1);
        glUniformMatrix4fv(dp.clip_matrix, 1, GL_FALSE, clip->_matrixForDraw.GetArray());
        apply_channel_flag(dp.channel_flag, clip);
    } else {
        Csm::CubismMatrix44 ident;
        ident.LoadIdentity();
        glUniformMatrix4fv(dp.clip_matrix, 1, GL_FALSE, ident.GetArray());
    }
    glUniform1i(dp.mask_mode, mask_mode);
    glUniform1i(dp.is_premultiplied, 1);
    glUniform1f(dp.flip_v, 0.0f);

    if (is_blend) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, blend_tex);
        glUniform1i(dp.blend_tex, 2);
        glUniform1i(dp.color_blend_mode, color_blend_shader_mode);
        glUniform1i(dp.alpha_blend_mode, blend_mode.GetAlphaBlendType());
    }

    Csm::CubismMatrix44 ident;
    ident.LoadIdentity();
    glUniformMatrix4fv(dp.matrix, 1, GL_FALSE, ident.GetArray());

    const float opacity = model.GetOffscreenOpacity(offscreen_index);
    const auto& override_colors = model.GetOverrideMultiplyAndScreenColor();
    const auto mul = override_colors.GetOffscreenMultiplyColor(offscreen_index);
    const auto scr = override_colors.GetOffscreenScreenColor(offscreen_index);
    glUniform4f(dp.base_color, opacity, opacity, opacity, opacity);
    glUniform4f(dp.multiply_color, mul.R, mul.G, mul.B, mul.A);
    glUniform4f(dp.screen_color, scr.R, scr.G, scr.B, scr.A);

    glBlendFuncSeparate(src_c, dst_c, src_a, dst_a);
    draw_quad();

    // Release offscreen pooled RT back to pool.
    for (auto& entry : offscreen_pool_) {
        if (&entry.target == src_rt) {
            entry.in_use = false;
            break;
        }
    }
    offscreen->ClearRenderTarget();
    glUseProgram(0);
    SetClippingContextBufferForOffscreen(nullptr);
    SetClippingContextBufferForMask(nullptr);
}

void RendererGL33::DrawMeshGL(const Csm::CubismModel& model, Csm::csmInt32 index) {
    const GLuint tex = GetBoundTexture(model.GetDrawableTextureIndex(index));
    if (tex == 0) {
        return;
    }

    const int32_t vertex_count = model.GetDrawableVertexCount(index);
    const int32_t index_count = model.GetDrawableVertexIndexCount(index);
    if (vertex_count <= 0 || index_count <= 0) {
        return;
    }

    const float* vertices = model.GetDrawableVertices(index);
    if (vertex_hook_.callback && vertex_hook_.drawable_index == index) {
        vertices = vertex_hook_.callback(vertex_hook_.user_data, index, vertices, vertex_count);
    }
    const float* uvs = reinterpret_cast<const float*>(model.GetDrawableVertexUvs(index));
    const uint16_t* indices = model.GetDrawableVertexIndices(index);

    set_culling(IsCulling() != 0);

    if (IsGeneratingMask()) {
        ClippingContextGL33* mask_clip = GetClippingContextBufferForMask();
        glUseProgram(g_cache.setup_mask.program);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex);
        glUniform1i(g_cache.setup_mask.tex0, 0);

        apply_channel_flag(g_cache.setup_mask.channel_flag, mask_clip);
        glUniformMatrix4fv(g_cache.setup_mask.clip_matrix, 1, GL_FALSE, mask_clip->_matrixForMask.GetArray());

        Csm::csmRectF* rect = mask_clip->_layoutBounds;
        glUniform4f(g_cache.setup_mask.base_color,
                    rect->X * 2.0f - 1.0f,
                    rect->Y * 2.0f - 1.0f,
                    rect->GetRight() * 2.0f - 1.0f,
                    rect->GetBottom() * 2.0f - 1.0f);

        glBlendFuncSeparate(GL_ZERO, GL_ONE_MINUS_SRC_COLOR, GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);
        draw_dynamic_mesh(vertices, uvs, vertex_count, indices, index_count);

        glUseProgram(0);
        SetClippingContextBufferForDrawable(nullptr);
        SetClippingContextBufferForMask(nullptr);
        return;
    }

    const Csm::csmBlendMode blend_mode = model.GetDrawableBlendModeType(index);
    const int color_blend_shader_mode = decode_color_blend_shader_mode(blend_mode);
    const bool is_blend = (color_blend_shader_mode >= 0);

    GLenum src_c = GL_ONE, dst_c = GL_ONE_MINUS_SRC_ALPHA, src_a = GL_ONE, dst_a = GL_ONE_MINUS_SRC_ALPHA;
    GLuint blend_tex = 0;
    if (is_blend) {
        src_c = GL_ONE; dst_c = GL_ZERO; src_a = GL_ONE; dst_a = GL_ZERO;
        blend_tex = (current_offscreen_ != nullptr && current_offscreen_->GetRenderTarget() != nullptr)
            ? CopyRenderTarget(*current_offscreen_->GetRenderTarget())->GetColorTexture()
            : CopyModelRenderTarget()->GetColorTexture();
    } else if (blend_mode.GetColorBlendType() == Live2D::Cubism::Core::csmColorBlendType_AddCompatible) {
        src_c = GL_ONE; dst_c = GL_ONE; src_a = GL_ZERO; dst_a = GL_ONE;
    } else if (blend_mode.GetColorBlendType() == Live2D::Cubism::Core::csmColorBlendType_MultiplyCompatible) {
        src_c = GL_DST_COLOR; dst_c = GL_ONE_MINUS_SRC_ALPHA; src_a = GL_ZERO; dst_a = GL_ONE;
    }

    DrawableProgram& dp = is_blend ? g_cache.blend : g_cache.standard;
    glUseProgram(dp.program);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glUniform1i(dp.tex0, 0);

    ClippingContextGL33* clip = GetClippingContextBufferForDrawable();
    int mask_mode = 0;
    if (clip != nullptr) {
        mask_mode = model.GetDrawableInvertedMask(index) ? 2 : 1;
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, GetDrawableMaskBuffer(clip->_bufferIndex)->GetColorTexture());
        glUniform1i(dp.tex1, 1);
        glUniformMatrix4fv(dp.clip_matrix, 1, GL_FALSE, clip->_matrixForDraw.GetArray());
        apply_channel_flag(dp.channel_flag, clip);
    } else {
        Csm::CubismMatrix44 ident;
        ident.LoadIdentity();
        glUniformMatrix4fv(dp.clip_matrix, 1, GL_FALSE, ident.GetArray());
    }

    if (is_blend) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, blend_tex);
        glUniform1i(dp.blend_tex, 2);
        glUniform1i(dp.color_blend_mode, color_blend_shader_mode);
        glUniform1i(dp.alpha_blend_mode, blend_mode.GetAlphaBlendType());
    }

    glUniform1i(dp.mask_mode, mask_mode);
    glUniform1i(dp.is_premultiplied, IsPremultipliedAlpha() ? 1 : 0);
    glUniform1f(dp.flip_v, 1.0f);
    glUniformMatrix4fv(dp.matrix, 1, GL_FALSE, GetMvpMatrix().GetArray());

    CubismTextureColor base_color;
    if (model.IsBlendModeEnabled()) {
        const float op = model.GetDrawableOpacity(index);
        base_color.A = op;
        if (IsPremultipliedAlpha()) {
            base_color.R = op;
            base_color.G = op;
            base_color.B = op;
        }
    } else {
        base_color = GetModelColorWithOpacity(model.GetDrawableOpacity(index));
    }

    const auto& override_colors = model.GetOverrideMultiplyAndScreenColor();
    const auto mul = override_colors.GetDrawableMultiplyColor(index);
    const auto scr = override_colors.GetDrawableScreenColor(index);
    glUniform4f(dp.base_color, base_color.R, base_color.G, base_color.B, base_color.A);
    glUniform4f(dp.multiply_color, mul.R, mul.G, mul.B, mul.A);
    glUniform4f(dp.screen_color, scr.R, scr.G, scr.B, scr.A);

    glBlendFuncSeparate(src_c, dst_c, src_a, dst_a);
    draw_dynamic_mesh(vertices, uvs, vertex_count, indices, index_count);

    glUseProgram(0);
    SetClippingContextBufferForDrawable(nullptr);
    SetClippingContextBufferForMask(nullptr);
}

RenderTargetGL33* RendererGL33::GetDrawableMaskBuffer(Csm::csmInt32 index) {
    return &drawable_masks_[static_cast<size_t>(index)];
}

RenderTargetGL33* RendererGL33::GetOffscreenMaskBuffer(Csm::csmInt32 index) {
    return &offscreen_masks_[static_cast<size_t>(index)];
}

const RenderTargetGL33* RendererGL33::CopyModelRenderTarget() {
    return CopyRenderTarget(model_render_targets_[0]);
}

const RenderTargetGL33* RendererGL33::CopyRenderTarget(const RenderTargetGL33& src) {
    RenderTargetGL33::CopyBuffer(src, model_render_targets_[1]);
    return &model_render_targets_[1];
}

} // namespace fl2d

// Framework factory hooks.
namespace Live2D { namespace Cubism { namespace Framework { namespace Rendering {

CubismRenderer* CubismRenderer::Create(csmUint32 width, csmUint32 height) {
    return CSM_NEW fl2d::RendererGL33(width, height);
}

void CubismRenderer::StaticRelease() {
    fl2d::RendererGL33::DoStaticRelease();
}

}}}} // namespace Live2D::Cubism::Framework::Rendering
