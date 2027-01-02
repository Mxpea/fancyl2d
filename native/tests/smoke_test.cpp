#include <windows.h>

#include "fl2d.h"
#include "path_guard.hpp"

#include <glad/glad.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

HMODULE g_opengl32 = nullptr;

void* test_get_proc_address(const char* name) {
    void* p = reinterpret_cast<void*>(wglGetProcAddress(name));
    if (p == nullptr ||
        p == reinterpret_cast<void*>(0x1) ||
        p == reinterpret_cast<void*>(0x2) ||
        p == reinterpret_cast<void*>(0x3) ||
        p == reinterpret_cast<void*>(-1)) {
        if (g_opengl32) {
            p = reinterpret_cast<void*>(GetProcAddress(g_opengl32, name));
        }
    }
    return p;
}

typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC hDC, HGLRC hShareContext, const int* attribList);

constexpr int WGL_CONTEXT_MAJOR_VERSION_ARB = 0x2091;
constexpr int WGL_CONTEXT_MINOR_VERSION_ARB = 0x2092;
constexpr int WGL_CONTEXT_PROFILE_MASK_ARB = 0x9126;
constexpr int WGL_CONTEXT_CORE_PROFILE_BIT_ARB = 0x00000001;

struct HiddenGlContext {
    HWND hwnd = nullptr;
    HDC hdc = nullptr;
    HGLRC hglrc = nullptr;

    bool create() {
        g_opengl32 = LoadLibraryW(L"opengl32.dll");
        if (!g_opengl32) return false;

        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"FancyL2DSmokeTestGL";
        RegisterClassW(&wc);

        hwnd = CreateWindowExW(
            0, wc.lpszClassName, L"FL2D Test", WS_OVERLAPPEDWINDOW,
            0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr);
        if (!hwnd) return false;

        hdc = GetDC(hwnd);
        if (!hdc) return false;

        PIXELFORMATDESCRIPTOR pfd{};
        pfd.nSize = sizeof(pfd);
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cDepthBits = 24;
        pfd.cStencilBits = 8;
        pfd.iLayerType = PFD_MAIN_PLANE;
        int pf = ChoosePixelFormat(hdc, &pfd);
        if (!pf || !SetPixelFormat(hdc, pf, &pfd)) return false;

        HGLRC dummy = wglCreateContext(hdc);
        if (!dummy || !wglMakeCurrent(hdc, dummy)) return false;

        auto wglCreateContextAttribsARB =
            reinterpret_cast<PFNWGLCREATECONTEXTATTRIBSARBPROC>(
                wglGetProcAddress("wglCreateContextAttribsARB"));
        if (!wglCreateContextAttribsARB) {
            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(dummy);
            return false;
        }

        const int attribs[] = {
            WGL_CONTEXT_MAJOR_VERSION_ARB, 3,
            WGL_CONTEXT_MINOR_VERSION_ARB, 3,
            WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
            0
        };
        hglrc = wglCreateContextAttribsARB(hdc, nullptr, attribs);
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(dummy);
        if (!hglrc) return false;

        return wglMakeCurrent(hdc, hglrc) == TRUE;
    }

    ~HiddenGlContext() {
        if (hglrc) {
            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(hglrc);
        }
        if (hwnd && hdc) ReleaseDC(hwnd, hdc);
        if (hwnd) DestroyWindow(hwnd);
        if (g_opengl32) FreeLibrary(g_opengl32);
    }
};

struct CapturedGlState {
    GLint draw_fbo = 0;
    GLint read_fbo = 0;
    GLint vao = 0;
    GLint array_buffer = 0;
    GLint element_array_buffer = 0;
    GLint program = 0;
    GLint active_tex = 0;
    GLint tex2d[4]{};
    GLint sampler[4]{};
    GLint tex2d_unit5 = 0;
    GLint viewport[4]{};
    GLboolean scissor_test = 0;
    GLint scissor_box[4]{};
    GLboolean blend = 0;
    GLint blend_src_rgb = 0, blend_dst_rgb = 0, blend_src_a = 0, blend_dst_a = 0;
    GLint blend_eq_rgb = 0, blend_eq_a = 0;
    GLboolean depth_test = 0;
    GLboolean stencil_test = 0;
    GLboolean cull_face = 0;
    GLint cull_mode = 0;
    GLint front_face = 0;
    GLboolean color_mask[4]{};
    GLint unpack_align = 0;
    GLint unpack_row_len = 0;
    GLint unpack_skip_rows = 0;
    GLint unpack_skip_pixels = 0;

    static CapturedGlState capture() {
        CapturedGlState s;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &s.draw_fbo);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &s.read_fbo);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &s.vao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &s.array_buffer);
        glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &s.element_array_buffer);
        glGetIntegerv(GL_CURRENT_PROGRAM, &s.program);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &s.active_tex);
        for (int i = 0; i < 4; ++i) {
            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i));
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &s.tex2d[i]);
            glGetIntegerv(GL_SAMPLER_BINDING, &s.sampler[i]);
        }
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + 5));
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &s.tex2d_unit5);
        glActiveTexture(static_cast<GLenum>(s.active_tex));
        glGetIntegerv(GL_VIEWPORT, s.viewport);
        s.scissor_test = glIsEnabled(GL_SCISSOR_TEST);
        glGetIntegerv(GL_SCISSOR_BOX, s.scissor_box);
        s.blend = glIsEnabled(GL_BLEND);
        glGetIntegerv(GL_BLEND_SRC_RGB, &s.blend_src_rgb);
        glGetIntegerv(GL_BLEND_DST_RGB, &s.blend_dst_rgb);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &s.blend_src_a);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &s.blend_dst_a);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &s.blend_eq_rgb);
        glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &s.blend_eq_a);
        s.depth_test = glIsEnabled(GL_DEPTH_TEST);
        s.stencil_test = glIsEnabled(GL_STENCIL_TEST);
        s.cull_face = glIsEnabled(GL_CULL_FACE);
        glGetIntegerv(GL_CULL_FACE_MODE, &s.cull_mode);
        glGetIntegerv(GL_FRONT_FACE, &s.front_face);
        glGetBooleanv(GL_COLOR_WRITEMASK, s.color_mask);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &s.unpack_align);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &s.unpack_row_len);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &s.unpack_skip_rows);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &s.unpack_skip_pixels);
        return s;
    }

    bool equals(const CapturedGlState& o, const char* label) const {
        bool ok = true;
        auto chk = [&](bool cond, const char* name) {
            if (!cond) {
                std::cerr << "[FAIL] " << label << ": GL state mismatch for " << name << "\n";
                ok = false;
            }
        };
        chk(draw_fbo == o.draw_fbo, "draw_fbo");
        chk(read_fbo == o.read_fbo, "read_fbo");
        chk(vao == o.vao, "vao");
        chk(array_buffer == o.array_buffer, "array_buffer");
        chk(element_array_buffer == o.element_array_buffer, "element_array_buffer");
        chk(program == o.program, "program");
        chk(active_tex == o.active_tex, "active_tex");
        for (int i = 0; i < 4; ++i) {
            chk(tex2d[i] == o.tex2d[i], "tex2d");
            chk(sampler[i] == o.sampler[i], "sampler");
        }
        chk(tex2d_unit5 == o.tex2d_unit5, "tex2d_unit5");
        for (int i = 0; i < 4; ++i) {
            chk(viewport[i] == o.viewport[i], "viewport");
            chk(scissor_box[i] == o.scissor_box[i], "scissor_box");
            chk(color_mask[i] == o.color_mask[i], "color_mask");
        }
        chk(scissor_test == o.scissor_test, "scissor_test");
        chk(blend == o.blend, "blend");
        chk(blend_src_rgb == o.blend_src_rgb, "blend_src_rgb");
        chk(blend_dst_rgb == o.blend_dst_rgb, "blend_dst_rgb");
        chk(blend_src_a == o.blend_src_a, "blend_src_a");
        chk(blend_dst_a == o.blend_dst_a, "blend_dst_a");
        chk(blend_eq_rgb == o.blend_eq_rgb, "blend_eq_rgb");
        chk(blend_eq_a == o.blend_eq_a, "blend_eq_a");
        chk(depth_test == o.depth_test, "depth_test");
        chk(stencil_test == o.stencil_test, "stencil_test");
        chk(cull_face == o.cull_face, "cull_face");
        chk(cull_mode == o.cull_mode, "cull_mode");
        chk(front_face == o.front_face, "front_face");
        chk(unpack_align == o.unpack_align, "unpack_align");
        chk(unpack_row_len == o.unpack_row_len, "unpack_row_len");
        chk(unpack_skip_rows == o.unpack_skip_rows, "unpack_skip_rows");
        chk(unpack_skip_pixels == o.unpack_skip_pixels, "unpack_skip_pixels");
        return ok;
    }
};

#define CHECK(cond, msg) do { if (!(cond)) { std::cerr << "[FAIL] " << msg << "\n"; return 1; } } while (0)

int run_path_guard_tests(const std::filesystem::path& model_dir, const std::string& model_json) {
    const auto root = std::filesystem::canonical(model_dir);
    std::filesystem::path out;
    std::string err;

    CHECK(fl2d::resolve_contained_file(root, model_json, {".model3.json"}, out, err),
          "path_guard should accept valid model3.json: " + err);
    CHECK(fl2d::resolve_contained_file(root, "Aurelith_82L.4096\\texture_00.png", {".png"}, out, err),
          "path_guard should accept relative backslash path: " + err);
    CHECK(!fl2d::resolve_contained_file(root, "../outside.model3.json", {".model3.json"}, out, err),
          "path_guard must reject ../ traversal");
    CHECK(!fl2d::resolve_contained_file(root, "..\\outside.model3.json", {".model3.json"}, out, err),
          "path_guard must reject ..\\ traversal");
    CHECK(!fl2d::resolve_contained_file(root, "C:foo.model3.json", {".model3.json"}, out, err),
          "path_guard must reject ':'");
    CHECK(!fl2d::resolve_contained_file(root, "\\abs\\path.model3.json", {".model3.json"}, out, err),
          "path_guard must reject leading backslash");
    CHECK(!fl2d::resolve_contained_file(root, "\\\\server\\share\\path.model3.json", {".model3.json"}, out, err),
          "path_guard must reject UNC path");
    CHECK(!fl2d::resolve_contained_file(root, "/abs/path.model3.json", {".model3.json"}, out, err),
          "path_guard must reject absolute path");
    CHECK(!fl2d::resolve_contained_file(root, "Aurelith_82L.moc3", {".model3.json"}, out, err),
          "path_guard must reject disallowed extension");

    std::cout << "[PASS] path_guard tests\n";
    return 0;
}

std::string normalize_str(std::string_view input) {
    std::vector<uint8_t> in(input.begin(), input.end());
    auto out = fl2d::normalize_json_for_cubism(in);
    return std::string(out.begin(), out.end());
}

int run_json_normalize_tests() {
    // UTF-8 BOM + inline object
    CHECK(normalize_str("\xEF\xBB\xBF{ \"X\": 0, \"Y\": 0 }") == "{\n\"X\":0,\n\"Y\":0\n}",
          "BOM and inline object normalization mismatch");
    // Minified nested object/array
    CHECK(normalize_str("{\"a\":1,\"b\":[2,-3.5]}") == "{\n\"a\":1,\n\"b\":[\n2,\n-3.5\n]\n}",
          "minified object/array normalization mismatch");
    // Scientific notation (negative exp, positive exp, zero, tiny exp clamped to 0)
    CHECK(normalize_str("[1.5e-4,-2.5E+2,0e0,1e-20]") == "[\n0.00015,\n-250,\n0,\n0\n]",
          "scientific notation normalization mismatch");
    // Unicode escapes including control/quote/backslash and UTF-16 surrogate pair
    CHECK(normalize_str("{\"s\":\"\\u0026\\u0022\\u005c\\uD83D\\uDE00\"}") ==
          "{\n\"s\":\"&\\\"\\\\\xF0\x9F\x98\x80\"\n}",
          "unicode escape normalization mismatch");
    // Empty object and array
    CHECK(normalize_str("{}") == "{\n}", "empty object normalization mismatch");
    CHECK(normalize_str("[]") == "[\n]", "empty array normalization mismatch");

    std::cout << "[PASS] json_normalize tests\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "Usage: fl2d_smoke_test <core_dll_path> <model_dir> <model_json_name>\n";
        return 2;
    }
    const char* core_path = argv[1];
    const char* model_dir = argv[2];
    const char* model_json = argv[3];

    if (run_path_guard_tests(fl2d::path_from_utf8(model_dir), model_json) != 0) {
        return 1;
    }
    if (run_json_normalize_tests() != 0) {
        return 1;
    }

    HiddenGlContext ctx;
    CHECK(ctx.create(), "Failed to create hidden WGL OpenGL 3.3 Core context");
    CHECK(gladLoadGLLoader(test_get_proc_address) != 0, "Failed to load GLAD in smoke test");
    std::cout << "[INFO] OpenGL " << GLVersion.major << "." << GLVersion.minor
              << " (" << reinterpret_cast<const char*>(glGetString(GL_VERSION)) << ")\n";

    // Test 3: fl2d_init
    const int32_t init_rc = fl2d_init(reinterpret_cast<void*>(test_get_proc_address), core_path);
    CHECK(init_rc == 0, std::string("fl2d_init failed: ") + fl2d_last_error());
    std::cout << "[PASS] fl2d_init\n";

    // Test 3b: fl2d_probe_aspect_ratio on a background thread (ZERO GL calls, zero texture decode!)
    float probe_canvas = 0.0f, probe_crop = 0.0f;
    int32_t probe_rc = -1;
    std::string probe_err;
    std::thread prober([&]() {
        probe_rc = fl2d_probe_aspect_ratio(model_dir, model_json, &probe_canvas, &probe_crop);
        if (probe_rc != 0) {
            probe_err = fl2d_last_error();
        }
    });
    prober.join();
    CHECK(probe_rc == 0, "fl2d_probe_aspect_ratio failed: " + probe_err);
    std::cout << "[PASS] fl2d_probe_aspect_ratio (canvas=" << probe_canvas << " cropped=" << probe_crop << ")\n";

    // Test 4: fl2d_create_model on a background thread (ZERO GL calls!)
    void* handle = nullptr;
    std::string bg_err;
    std::thread loader([&]() {
        handle = fl2d_create_model(model_dir, model_json);
        if (!handle) {
            bg_err = fl2d_last_error();
        }
    });
    loader.join();
    CHECK(handle != nullptr, "fl2d_create_model on background thread failed: " + bg_err);
    std::cout << "[PASS] fl2d_create_model (background thread, zero GL calls)\n";

    CHECK(fl2d_get_aspect_ratio(nullptr, 1) == 0.0f, "fl2d_get_aspect_ratio(nullptr) must return 0.0f");
    const float canvas_aspect = fl2d_get_aspect_ratio(handle, 0);
    const float crop_aspect = fl2d_get_aspect_ratio(handle, 1);
    std::cout << "[INFO] aspect ratios: canvas=" << canvas_aspect << " cropped=" << crop_aspect << "\n";
    CHECK(canvas_aspect > 0.99f && canvas_aspect < 1.01f, "Expected ~1.0 canvas aspect ratio");
    CHECK(crop_aspect > 0.55f && crop_aspect < 0.78f && crop_aspect < canvas_aspect,
          "Expected cropped aspect ratio in (0.55, 0.78) and < canvas aspect");
    CHECK(std::abs(probe_canvas - canvas_aspect) < 1e-4f && std::abs(probe_crop - crop_aspect) < 1e-4f,
          "fl2d_probe_aspect_ratio must match fl2d_get_aspect_ratio");

    // Test 5: Set deliberate non-default OpenGL state.
    GLuint dummy_fbo = 0, dummy_fbo_tex = 0, dummy_vao = 0, dummy_vbo = 0, dummy_ebo = 0, dummy_tex[4]{}, dummy_tex_u5 = 0;
    GLuint dummy_samplers[4]{};
    glGenTextures(4, dummy_tex);
    glGenTextures(1, &dummy_tex_u5);
    glGenTextures(1, &dummy_fbo_tex);
    glBindTexture(GL_TEXTURE_2D, dummy_fbo_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 32, 32, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &dummy_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, dummy_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dummy_fbo_tex, 0);

    glGenVertexArrays(1, &dummy_vao);
    glBindVertexArray(dummy_vao);
    glGenBuffers(1, &dummy_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, dummy_vbo);
    glGenBuffers(1, &dummy_ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, dummy_ebo);

    // Dummy minimal program.
    const char* vs_src = "#version 330 core\nvoid main(){gl_Position=vec4(0.0);}\n";
    const char* fs_src = "#version 330 core\nout vec4 c;void main(){c=vec4(1.0);}\n";
    GLuint vs = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vs, 1, &vs_src, nullptr);
    glCompileShader(vs);
    GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fs, 1, &fs_src, nullptr);
    glCompileShader(fs);
    GLuint dummy_prog = glCreateProgram();
    glAttachShader(dummy_prog, vs);
    glAttachShader(dummy_prog, fs);
    glLinkProgram(dummy_prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    glUseProgram(dummy_prog);

    typedef void (APIENTRYP PFNGLGENSAMPLERSPROC)(GLsizei, GLuint*);
    typedef void (APIENTRYP PFNGLDELETESAMPLERSPROC)(GLsizei, const GLuint*);
    auto glGenSamplersFn = reinterpret_cast<PFNGLGENSAMPLERSPROC>(test_get_proc_address("glGenSamplers"));
    auto glDeleteSamplersFn = reinterpret_cast<PFNGLDELETESAMPLERSPROC>(test_get_proc_address("glDeleteSamplers"));
    CHECK(glGenSamplersFn && glDeleteSamplersFn, "glGenSamplers/glDeleteSamplers missing");
    glGenSamplersFn(4, dummy_samplers);
    for (int i = 0; i < 4; ++i) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i));
        glBindTexture(GL_TEXTURE_2D, dummy_tex[i]);
        glBindSampler(static_cast<GLuint>(i), dummy_samplers[i]);
    }
    glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + 5));
    glBindTexture(GL_TEXTURE_2D, dummy_tex_u5);

    glViewport(7, 9, 123, 77);
    glEnable(GL_SCISSOR_TEST);
    glScissor(3, 5, 41, 29);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_STENCIL_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);
    glFrontFace(GL_CW);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 13);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 2);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 3);

    // Clear any leftover errors before testing.
    while (glGetError() != GL_NO_ERROR) {}
    const CapturedGlState before = CapturedGlState::capture();

    // Test 6: Configure, resize, animate, tap, render, verify pixels & GL state.
    Fl2dConfig cfg{1.0f, 0.65f, 0.5f, 15.0f, 1, 1, 0};
    fl2d_set_config(handle, &cfg);

    const uint32_t tex1 = fl2d_resize_fbo(handle, 512, 512);
    CHECK(tex1 != 0, std::string("fl2d_resize_fbo(512,512) failed: ") + fl2d_last_error());
    CHECK(glGetError() == GL_NO_ERROR, "GL error after resize(512,512)");
    CHECK(before.equals(CapturedGlState::capture(), "after resize(512,512)"), "GL state corrupted by resize");

    const uint32_t tex1_repeat = fl2d_resize_fbo(handle, 512, 512);
    CHECK(tex1_repeat == tex1, "Repeat fl2d_resize_fbo(512,512) should return same texture ID");

    fl2d_start_entrance(handle, -1, 0, 500);
    fl2d_set_dragging(handle, 0.5f, -0.3f);
    CHECK(fl2d_on_tap(handle, 0.0f, 0.0f) == 1, "fl2d_on_tap with interactive=1 should return 1");

    for (int f = 0; f < 5; ++f) {
        fl2d_update(handle, 0.016f);
        CHECK(fl2d_render(handle) == 0, std::string("fl2d_render failed: ") + fl2d_last_error());
        CHECK(glGetError() == GL_NO_ERROR, "GL error during fl2d_render");
        CHECK(before.equals(CapturedGlState::capture(), "after fl2d_render"), "GL state corrupted by render");
    }

    // Read back pixels from tex1 via a temporary FBO.
    GLuint read_fbo = 0;
    glGenFramebuffers(1, &read_fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex1, 0);
    std::vector<uint8_t> pixels(512 * 512 * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, 512, 512, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(before.read_fbo));
    glDeleteFramebuffers(1, &read_fbo);

    size_t non_transparent = 0;
    size_t transparent = 0;
    size_t pma_violations = 0;
    for (size_t i = 0; i < pixels.size(); i += 4) {
        const uint8_t r = pixels[i + 0];
        const uint8_t g = pixels[i + 1];
        const uint8_t b = pixels[i + 2];
        const uint8_t a = pixels[i + 3];
        if (a > 0) ++non_transparent;
        else ++transparent;
        if (r > a + 1 || g > a + 1 || b > a + 1) {
            ++pma_violations;
        }
    }
    std::cout << "[INFO] 512x512 render (auto_crop=0) pixels: opaque/visible=" << non_transparent
              << " transparent=" << transparent << " pma_violations=" << pma_violations << "\n";
    CHECK(non_transparent > 1000, "Expected >1000 non-transparent model pixels");
    CHECK(transparent > 1000, "Expected >1000 transparent background pixels");
    CHECK(pma_violations == 0, "Expected premultiplied alpha invariant (RGB <= A + 1)");

    // Test 6b: Auto-crop enabled on same model pose (sway=0 so padding check is exact).
    cfg.sway = 0.0f;
    cfg.auto_crop = 0;
    fl2d_set_config(handle, &cfg);
    CHECK(fl2d_render(handle) == 0, std::string("auto_crop=0 render failed: ") + fl2d_last_error());
    CHECK(glGetError() == GL_NO_ERROR, "GL error during auto_crop=0 neutral render");
    CHECK(before.equals(CapturedGlState::capture(), "after auto_crop=0 neutral render"), "GL state corrupted");

    GLuint read_fbo_crop = 0;
    glGenFramebuffers(1, &read_fbo_crop);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_crop);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex1, 0);
    std::vector<uint8_t> pixels_no_crop(512 * 512 * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, 512, 512, GL_RGBA, GL_UNSIGNED_BYTE, pixels_no_crop.data());

    size_t neutral_no_crop_visible = 0;
    for (size_t i = 0; i < pixels_no_crop.size(); i += 4) {
        if (pixels_no_crop[i + 3] > 0) ++neutral_no_crop_visible;
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(before.read_fbo));

    cfg.auto_crop = 1;
    fl2d_set_config(handle, &cfg);
    CHECK(fl2d_render(handle) == 0, std::string("auto_crop=1 render failed: ") + fl2d_last_error());
    CHECK(glGetError() == GL_NO_ERROR, "GL error during auto_crop=1 render");
    CHECK(before.equals(CapturedGlState::capture(), "after auto_crop=1 render"), "GL state corrupted");

    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_crop);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex1, 0);
    std::vector<uint8_t> pixels_crop(512 * 512 * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, 512, 512, GL_RGBA, GL_UNSIGNED_BYTE, pixels_crop.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(before.read_fbo));
    glDeleteFramebuffers(1, &read_fbo_crop);

    size_t crop_visible = 0;
    size_t crop_pma_violations = 0;
    int crop_min_x = 512, crop_max_x = -1, crop_min_y = 512, crop_max_y = -1;
    for (int py = 0; py < 512; ++py) {
        for (int px = 0; px < 512; ++px) {
            const size_t i = (static_cast<size_t>(py) * 512u + static_cast<size_t>(px)) * 4u;
            const uint8_t r = pixels_crop[i + 0];
            const uint8_t g = pixels_crop[i + 1];
            const uint8_t b = pixels_crop[i + 2];
            const uint8_t a = pixels_crop[i + 3];
            if (a > 0) {
                ++crop_visible;
                crop_min_x = std::min(crop_min_x, px);
                crop_max_x = std::max(crop_max_x, px);
                crop_min_y = std::min(crop_min_y, py);
                crop_max_y = std::max(crop_max_y, py);
            }
            if (r > a + 1 || g > a + 1 || b > a + 1) {
                ++crop_pma_violations;
            }
        }
    }
    std::cout << "[INFO] 512x512 neutral compare: auto_crop=0 visible=" << neutral_no_crop_visible
              << ", auto_crop=1 visible=" << crop_visible
              << " bbox=[" << crop_min_x << "," << crop_max_x << "," << crop_min_y << "," << crop_max_y << "]"
              << " pma_violations=" << crop_pma_violations << "\n";
    CHECK(crop_pma_violations == 0, "Expected premultiplied alpha invariant with auto_crop=1");
    CHECK(crop_visible >= (neutral_no_crop_visible * 98) / 100,
          "Expected auto_crop=1 not to shrink below full-canvas scale on 512x512");
    CHECK(crop_min_x > 0 && crop_max_x < 511 && crop_min_y > 0 && crop_max_y < 511,
          "Expected auto_crop=1 safety padding to avoid FBO edge clipping");

    // Resize to rectangular portrait dimensions and compare auto_crop=0 vs auto_crop=1.
    // Note: OpenGL drivers are allowed to reuse the texture ID after deleting the old texture.
    const uint32_t tex2 = fl2d_resize_fbo(handle, 320, 400);
    CHECK(tex2 != 0, "Expected non-zero texture ID after resize(320,400)");
    cfg.auto_crop = 0;
    cfg.sway = 0.0f;
    fl2d_set_config(handle, &cfg);
    CHECK(fl2d_render(handle) == 0, std::string("320x400 auto_crop=0 render failed: ") + fl2d_last_error());
    CHECK(glGetError() == GL_NO_ERROR, "GL error after resize+render(320,400) auto_crop=0");
    CHECK(before.equals(CapturedGlState::capture(), "after resize+render(320,400) auto_crop=0"), "GL state corrupted");

    GLuint read_fbo2 = 0;
    glGenFramebuffers(1, &read_fbo2);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo2);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex2, 0);
    std::vector<uint8_t> pixels2_no_crop(320 * 400 * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, 320, 400, GL_RGBA, GL_UNSIGNED_BYTE, pixels2_no_crop.data());
    size_t neutral_rect_visible = 0;
    for (size_t i = 0; i < pixels2_no_crop.size(); i += 4) {
        if (pixels2_no_crop[i + 3] > 0) ++neutral_rect_visible;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(before.read_fbo));

    cfg.auto_crop = 1;
    fl2d_set_config(handle, &cfg);
    CHECK(fl2d_render(handle) == 0, std::string("320x400 render failed: ") + fl2d_last_error());
    CHECK(glGetError() == GL_NO_ERROR, "GL error after resize+render(320,400)");
    CHECK(before.equals(CapturedGlState::capture(), "after resize+render(320,400)"), "GL state corrupted");

    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo2);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex2, 0);
    std::vector<uint8_t> pixels2(320 * 400 * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, 320, 400, GL_RGBA, GL_UNSIGNED_BYTE, pixels2.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(before.read_fbo));
    glDeleteFramebuffers(1, &read_fbo2);
    size_t non_transparent2 = 0, pma_violations2 = 0;
    for (size_t i = 0; i < pixels2.size(); i += 4) {
        if (pixels2[i + 3] > 0) ++non_transparent2;
        if (pixels2[i + 0] > pixels2[i + 3] + 1 ||
            pixels2[i + 1] > pixels2[i + 3] + 1 ||
            pixels2[i + 2] > pixels2[i + 3] + 1) {
            ++pma_violations2;
        }
    }
    std::cout << "[INFO] 320x400 render compare: auto_crop=0 visible=" << neutral_rect_visible
              << ", auto_crop=1 visible=" << non_transparent2
              << " pma_violations=" << pma_violations2 << " (texId=" << tex2 << ")\n";
    CHECK(non_transparent2 > 1000, "Expected >1000 non-transparent model pixels at 320x400");
    CHECK(non_transparent2 > neutral_rect_visible,
          "Expected auto_crop=1 to fill strictly more visible pixels than auto_crop=0 on 320x400 portrait FBO");
    CHECK(pma_violations2 == 0, "Expected premultiplied alpha invariant at 320x400");

    CHECK(fl2d_trigger_reaction(nullptr) == 0, "fl2d_trigger_reaction(nullptr) must return 0");
    CHECK(fl2d_trigger_reaction(handle) == 1, "fl2d_trigger_reaction(handle) must return 1");
    CHECK(fl2d_play_motion(nullptr, nullptr, -1) == 0, "fl2d_play_motion(nullptr) must return 0");
    CHECK(fl2d_play_motion(handle, nullptr, -1) == 0, "Aurelith_82L has no motions");
    CHECK(fl2d_play_motion(handle, "TapBody", 0) == 0, "Aurelith_82L has no TapBody motion");
    CHECK(fl2d_set_expression(nullptr, nullptr) == 0, "fl2d_set_expression(nullptr) must return 0");
    CHECK(fl2d_set_expression(handle, nullptr) == 0, "Aurelith_82L has no expressions");
    CHECK(fl2d_set_expression(handle, "Happy") == 0, "Aurelith_82L has no Happy expression");

    // Test 7: destroy main handle
    fl2d_destroy_model(handle);
    CHECK(before.equals(CapturedGlState::capture(), "after fl2d_destroy_model"), "GL state corrupted by destroy");

    // Test 7b: synthetic model with motions (including unnamed "" group) and expressions
    {
        struct TempDirGuard {
            std::filesystem::path dir;
            ~TempDirGuard() {
                std::error_code ec;
                std::filesystem::remove_all(dir, ec);
            }
        } guard{std::filesystem::temp_directory_path() / "fl2d_smoke_actions_tmp"};

        std::error_code ec;
        std::filesystem::remove_all(guard.dir, ec);
        std::filesystem::create_directories(guard.dir);

        const auto src_dir = fl2d::path_from_utf8(model_dir);
        std::filesystem::copy_file(src_dir / "Aurelith_82L.moc3", guard.dir / "test.moc3",
                                   std::filesystem::copy_options::overwrite_existing);

        // Minimal 1x1 white PNG
        static const uint8_t kTinyPng[] = {
            0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A,
            0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52,
            0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
            0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4, 0x89,
            0x00, 0x00, 0x00, 0x0A, 0x49, 0x44, 0x41, 0x54,
            0x78, 0x9C, 0x63, 0x00, 0x01, 0x00, 0x00, 0x05, 0x00, 0x01,
            0x0D, 0x0A, 0x2D, 0xB4,
            0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44,
            0xAE, 0x42, 0x60, 0x82
        };
        {
            std::ofstream out(guard.dir / "tiny.png", std::ios::binary);
            out.write(reinterpret_cast<const char*>(kTinyPng), sizeof(kTinyPng));
        }

        auto write_text = [&](const char* name, const char* content) {
            std::ofstream out(guard.dir / name, std::ios::binary);
            out << content;
        };

        const char* kMotionJson = R"JSON({
  "Version": 3,
  "Meta": {
    "Duration": 1.0,
    "Fps": 30.0,
    "Loop": false,
    "AreBeziersRestricted": true,
    "CurveCount": 1,
    "TotalSegmentCount": 1,
    "TotalPointCount": 2,
    "UserDataCount": 0,
    "TotalUserDataSize": 0
  },
  "Curves": [
    { "Target": "Parameter", "Id": "ParamAngleX", "Segments": [0.0, 0.0, 0, 1.0, 0.0] }
  ]
})JSON";
        write_text("m0.motion3.json", kMotionJson);
        write_text("m1.motion3.json", kMotionJson);
        write_text("idle.motion3.json", kMotionJson);
        write_text("def.motion3.json", kMotionJson);
        write_text("happy.exp3.json", R"JSON({
  "Type": "Live2D Expression",
  "Parameters": [ { "Id": "ParamAngleX", "Value": 0.0, "Blend": "Add" } ]
})JSON");
        write_text("shy.exp3.json", R"JSON({
  "Type": "Live2D Expression",
  "Parameters": [ { "Id": "ParamAngleY", "Value": 0.0, "Blend": "Add" } ]
})JSON");
        write_text("synth.model3.json", R"JSON({
  "Version": 3,
  "FileReferences": {
    "Moc": "test.moc3",
    "Textures": ["tiny.png"],
    "Motions": {
      "TapBody": [
        { "File": "m0.motion3.json" },
        { "File": "m1.motion3.json" }
      ],
      "Idle": [
        { "File": "idle.motion3.json" }
      ],
      "": [
        { "File": "def.motion3.json" }
      ]
    },
    "Expressions": [
      { "Name": "Happy", "File": "happy.exp3.json" },
      { "Name": "Shy", "File": "shy.exp3.json" }
    ]
  }
})JSON");

        const auto synth_dir_u8 = guard.dir.u8string();
        const std::string synth_dir_str(reinterpret_cast<const char*>(synth_dir_u8.data()), synth_dir_u8.size());
        void* sh = fl2d_create_model(synth_dir_str.c_str(), "synth.model3.json");
        CHECK(sh != nullptr, std::string("synthetic model load failed: ") + fl2d_last_error());
        CHECK(fl2d_play_motion(sh, "TapBody", 0) == 1, "TapBody[0] should start");
        CHECK(fl2d_play_motion(sh, "TapBody", 1) == 1, "TapBody[1] should start");
        CHECK(fl2d_play_motion(sh, "TapBody", 2) == 0, "TapBody[2] out of range must return 0");
        CHECK(fl2d_play_motion(sh, "TapBody", -1) == 1, "TapBody random should start");
        CHECK(fl2d_play_motion(sh, "", 0) == 1, "unnamed '' group [0] should start");
        CHECK(fl2d_play_motion(sh, nullptr, -1) == 1, "global random motion should start");
        CHECK(fl2d_set_expression(sh, "Happy") == 1, "Happy expression should start");
        CHECK(fl2d_set_expression(sh, "Missing") == 0, "Missing expression must return 0");
        CHECK(fl2d_set_expression(sh, nullptr) == 1, "random expression should start");
        fl2d_update(sh, 0.016f);

        // Playing "Idle" explicitly via fl2d_play_motion must play once (non-looping)
        // and must not permanently lock out subsequent clicks when idle=0.
        Fl2dConfig no_idle_cfg{1.0f, 0.65f, 0.0f, 0.0f, 0, 1, 0};
        fl2d_set_config(sh, &no_idle_cfg);
        CHECK(fl2d_play_motion(sh, "Idle", 0) == 1, "explicit Idle[0] should start");
        for (int step = 0; step < 20; ++step) {
            fl2d_update(sh, 0.1f);
        }
        CHECK(fl2d_play_motion(sh, "TapBody", 0) == 1, "TapBody[0] after explicit Idle must start");
        CHECK(fl2d_play_motion(sh, "TapBody", 1) == 1, "rapid TapBody[1] interrupt must start");
        fl2d_destroy_model(sh);
        CHECK(before.equals(CapturedGlState::capture(), "after synthetic action model destroy"),
              "GL state corrupted by synthetic action model");
        std::cout << "[PASS] synthetic motion/expression action tests\n";
    }

    // Test 8: shutdown
    fl2d_shutdown();
    CHECK(before.equals(CapturedGlState::capture(), "after fl2d_shutdown"), "GL state corrupted by shutdown");
    CHECK(glGetError() == GL_NO_ERROR, "GL error after shutdown");

    // Clean up test objects.
    glDeleteSamplersFn(4, dummy_samplers);
    glDeleteProgram(dummy_prog);
    glDeleteBuffers(1, &dummy_ebo);
    glDeleteBuffers(1, &dummy_vbo);
    glDeleteVertexArrays(1, &dummy_vao);
    glDeleteFramebuffers(1, &dummy_fbo);
    glDeleteTextures(1, &dummy_fbo_tex);
    glDeleteTextures(1, &dummy_tex_u5);
    glDeleteTextures(4, dummy_tex);

    std::cout << "[PASS] ALL SMOKE TESTS PASSED\n";
    return 0;
}
