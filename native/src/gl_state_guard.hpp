#pragma once

#include <glad/glad.h>

namespace fl2d {

/**
 * RAII guard saving and restoring all OpenGL 3.3 Core state that FancyL2D
 * can modify, including sampler bindings used by Minecraft 26.1.2 Blaze3D.
 */
class GlStateGuard {
public:
    static constexpr int kSavedTextureUnits = 4;

    GlStateGuard();
    ~GlStateGuard();

    GlStateGuard(const GlStateGuard&) = delete;
    GlStateGuard& operator=(const GlStateGuard&) = delete;

private:
    static void set_cap(GLenum cap, GLboolean enabled);

    GLint draw_fbo_ = 0;
    GLint read_fbo_ = 0;
    GLint vao_ = 0;
    GLint array_buffer_ = 0;
    GLint element_array_buffer_ = 0;
    GLint program_ = 0;
    GLint active_texture_ = GL_TEXTURE0;
    GLint tex2d_bindings_[kSavedTextureUnits]{};
    GLint sampler_bindings_[kSavedTextureUnits]{};
    GLint viewport_[4]{};
    GLboolean scissor_test_ = GL_FALSE;
    GLint scissor_box_[4]{};
    GLboolean blend_ = GL_FALSE;
    GLint blend_src_rgb_ = GL_ONE;
    GLint blend_dst_rgb_ = GL_ZERO;
    GLint blend_src_alpha_ = GL_ONE;
    GLint blend_dst_alpha_ = GL_ZERO;
    GLint blend_eq_rgb_ = GL_FUNC_ADD;
    GLint blend_eq_alpha_ = GL_FUNC_ADD;
    GLboolean depth_test_ = GL_FALSE;
    GLboolean stencil_test_ = GL_FALSE;
    GLboolean cull_face_ = GL_FALSE;
    GLint cull_face_mode_ = GL_BACK;
    GLint front_face_ = GL_CCW;
    GLboolean framebuffer_srgb_ = GL_FALSE;
    GLboolean color_mask_[4]{GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    GLfloat clear_color_[4]{0.0f, 0.0f, 0.0f, 0.0f};
    GLint unpack_alignment_ = 4;
    GLint unpack_row_length_ = 0;
    GLint unpack_skip_rows_ = 0;
    GLint unpack_skip_pixels_ = 0;
    GLint pixel_unpack_buffer_ = 0;
};

} // namespace fl2d
