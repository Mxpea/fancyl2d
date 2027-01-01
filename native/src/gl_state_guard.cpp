#include "gl_state_guard.hpp"

namespace fl2d {

namespace {

constexpr GLenum kGlPixelUnpackBuffer = 0x88EC;
constexpr GLenum kGlPixelUnpackBufferBinding = 0x88EF;

} // namespace

void GlStateGuard::set_cap(GLenum cap, GLboolean enabled) {
    if (enabled == GL_TRUE) {
        glEnable(cap);
    } else {
        glDisable(cap);
    }
}

GlStateGuard::GlStateGuard() {
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_fbo_);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fbo_);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao_);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array_buffer_);
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &element_array_buffer_);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program_);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active_texture_);

    for (int i = 0; i < kSavedTextureUnits; ++i) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i));
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex2d_bindings_[i]);
        glGetIntegerv(GL_SAMPLER_BINDING, &sampler_bindings_[i]);
        // Unbind host sampler objects so MC 26.1.2's sampler settings cannot
        // override our texture filtering/wrapping parameters.
        glBindSampler(static_cast<GLuint>(i), 0);
    }
    // Always leave texture unit 0 active during native calls so code that binds
    // textures directly never mutates unprotected host slots (>= GL_TEXTURE4).
    glActiveTexture(GL_TEXTURE0);

    glGetIntegerv(GL_VIEWPORT, viewport_);
    scissor_test_ = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_SCISSOR_BOX, scissor_box_);

    blend_ = glIsEnabled(GL_BLEND);
    glGetIntegerv(GL_BLEND_SRC_RGB, &blend_src_rgb_);
    glGetIntegerv(GL_BLEND_DST_RGB, &blend_dst_rgb_);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &blend_src_alpha_);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &blend_dst_alpha_);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &blend_eq_rgb_);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &blend_eq_alpha_);

    depth_test_ = glIsEnabled(GL_DEPTH_TEST);
    stencil_test_ = glIsEnabled(GL_STENCIL_TEST);
    cull_face_ = glIsEnabled(GL_CULL_FACE);
    glGetIntegerv(GL_CULL_FACE_MODE, &cull_face_mode_);
    glGetIntegerv(GL_FRONT_FACE, &front_face_);
    framebuffer_srgb_ = glIsEnabled(GL_FRAMEBUFFER_SRGB);

    glGetBooleanv(GL_COLOR_WRITEMASK, color_mask_);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear_color_);

    glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpack_alignment_);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &unpack_row_length_);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS, &unpack_skip_rows_);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &unpack_skip_pixels_);
    glGetIntegerv(kGlPixelUnpackBufferBinding, &pixel_unpack_buffer_);
    if (pixel_unpack_buffer_ != 0) {
        glBindBuffer(kGlPixelUnpackBuffer, 0);
    }
}

GlStateGuard::~GlStateGuard() {
    for (int i = 0; i < kSavedTextureUnits; ++i) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i));
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(tex2d_bindings_[i]));
        glBindSampler(static_cast<GLuint>(i), static_cast<GLuint>(sampler_bindings_[i]));
    }
    glActiveTexture(static_cast<GLenum>(active_texture_));

    glBindVertexArray(static_cast<GLuint>(vao_));
    GLint current_ebo = 0;
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &current_ebo);
    if (current_ebo != element_array_buffer_) {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLuint>(element_array_buffer_));
    }
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(array_buffer_));
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(draw_fbo_));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read_fbo_));
    glUseProgram(static_cast<GLuint>(program_));

    glViewport(viewport_[0], viewport_[1], viewport_[2], viewport_[3]);
    set_cap(GL_SCISSOR_TEST, scissor_test_);
    glScissor(scissor_box_[0], scissor_box_[1], scissor_box_[2], scissor_box_[3]);

    set_cap(GL_BLEND, blend_);
    glBlendFuncSeparate(
        static_cast<GLenum>(blend_src_rgb_),
        static_cast<GLenum>(blend_dst_rgb_),
        static_cast<GLenum>(blend_src_alpha_),
        static_cast<GLenum>(blend_dst_alpha_));
    glBlendEquationSeparate(
        static_cast<GLenum>(blend_eq_rgb_),
        static_cast<GLenum>(blend_eq_alpha_));

    set_cap(GL_DEPTH_TEST, depth_test_);
    set_cap(GL_STENCIL_TEST, stencil_test_);
    set_cap(GL_CULL_FACE, cull_face_);
    glCullFace(static_cast<GLenum>(cull_face_mode_));
    glFrontFace(static_cast<GLenum>(front_face_));
    set_cap(GL_FRAMEBUFFER_SRGB, framebuffer_srgb_);

    glColorMask(color_mask_[0], color_mask_[1], color_mask_[2], color_mask_[3]);
    glClearColor(clear_color_[0], clear_color_[1], clear_color_[2], clear_color_[3]);

    glPixelStorei(GL_UNPACK_ALIGNMENT, unpack_alignment_);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, unpack_row_length_);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, unpack_skip_rows_);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, unpack_skip_pixels_);
    glBindBuffer(kGlPixelUnpackBuffer, static_cast<GLuint>(pixel_unpack_buffer_));
}

} // namespace fl2d
