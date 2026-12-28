#include "fl2d.h"

#include "core_loader.hpp"
#include "error_state.hpp"
#include "fl2d_model.hpp"
#include "gl_state_guard.hpp"
#include "renderer_gl33.hpp"

#include <glad/glad.h>
#include <CubismFramework.hpp>
#include <ICubismAllocator.hpp>

#include <cstdlib>
#include <cstring>
#include <exception>
#include <mutex>
#include <new>
#include <string>

#ifdef _WIN32
#include <malloc.h>
#endif

namespace {

namespace Csm = Live2D::Cubism::Framework;

class CubismAllocator final : public Csm::ICubismAllocator {
public:
    void* Allocate(const Csm::csmSizeType size) override {
        return std::malloc(size == 0 ? 1 : size);
    }

    void Deallocate(void* memory) override {
        std::free(memory);
    }

    void* AllocateAligned(const Csm::csmSizeType size, const Csm::csmUint32 alignment) override {
        const size_t align = alignment < sizeof(void*) ? sizeof(void*) : static_cast<size_t>(alignment);
        const size_t bytes = size == 0 ? align : static_cast<size_t>(size);
#ifdef _WIN32
        return _aligned_malloc(bytes, align);
#else
        void* ptr = nullptr;
        if (posix_memalign(&ptr, align, bytes) != 0) {
            return nullptr;
        }
        return ptr;
#endif
    }

    void DeallocateAligned(void* aligned_memory) override {
#ifdef _WIN32
        _aligned_free(aligned_memory);
#else
        std::free(aligned_memory);
#endif
    }
};

void cubism_log_sink(const char*) {
    // Intentionally silent in release native library; errors are returned via fl2d_last_error().
}

// Static storage so Option and Allocator outlive CubismFramework::StartUp().
CubismAllocator g_allocator;
Csm::CubismFramework::Option g_option{};
std::mutex g_framework_mutex;
bool g_initialized = false;

} // namespace

extern "C" {

FL2D_API int32_t fl2d_init(void* gl_get_proc_address, const char* core_lib_path) {
    try {
        fl2d::clear_last_error();
        std::lock_guard<std::mutex> lock(g_framework_mutex);
        if (g_initialized) {
            return 0;
        }
        if (!gl_get_proc_address) {
            fl2d::set_last_error("gl_get_proc_address is null");
            return -1;
        }

        if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(gl_get_proc_address))) {
            fl2d::set_last_error("Failed to initialize GLAD for OpenGL 3.3+ Core");
            return -2;
        }

        std::string err;
        if (!fl2d::core::load(core_lib_path, err)) {
            fl2d::set_last_error(err);
            return -3;
        }

        g_option.LogFunction = cubism_log_sink;
        g_option.LoggingLevel = Csm::CubismFramework::Option::LogLevel_Error;
        if (!Csm::CubismFramework::StartUp(&g_allocator, &g_option)) {
            fl2d::core::unload();
            fl2d::set_last_error("CubismFramework::StartUp failed");
            return -4;
        }
        Csm::CubismFramework::Initialize();

        {
            fl2d::GlStateGuard guard;
            if (!fl2d::RendererGL33::InitializeStatic(err)) {
                Csm::CubismFramework::Dispose();
                Csm::CubismFramework::CleanUp();
                fl2d::core::unload();
                fl2d::set_last_error(err);
                return -5;
            }
        }

        g_initialized = true;
        return 0;
    } catch (const std::exception& ex) {
        fl2d::set_last_error(ex.what());
        return -99;
    } catch (...) {
        fl2d::set_last_error("Unknown exception in fl2d_init");
        return -99;
    }
}

FL2D_API void* fl2d_create_model(const char* model_dir, const char* model_json_name) {
    try {
        fl2d::clear_last_error();
        if (!g_initialized) {
            fl2d::set_last_error("fl2d_init must succeed before fl2d_create_model");
            return nullptr;
        }

        auto* model = new fl2d::FancyL2DModel();
        std::string err;
        if (!model->LoadFromDisk(model_dir, model_json_name, g_framework_mutex, err)) {
            std::lock_guard<std::mutex> lock(g_framework_mutex);
            delete model;
            fl2d::set_last_error(err);
            return nullptr;
        }
        return model;
    } catch (const std::exception& ex) {
        fl2d::set_last_error(ex.what());
        return nullptr;
    } catch (...) {
        fl2d::set_last_error("Unknown exception in fl2d_create_model");
        return nullptr;
    }
}

FL2D_API void fl2d_set_config(void* handle, const Fl2dConfig* config) {
    if (!handle || !config) return;
    try {
        static_cast<fl2d::FancyL2DModel*>(handle)->SetConfig(*config);
    } catch (...) {
    }
}

FL2D_API float fl2d_get_aspect_ratio(void* handle, int32_t auto_crop) {
    if (!handle) return 0.0f;
    try {
        return static_cast<fl2d::FancyL2DModel*>(handle)->GetAspectRatio(auto_crop != 0);
    } catch (...) {
        return 0.0f;
    }
}

FL2D_API void fl2d_start_entrance(void* handle, int32_t from_x, int32_t from_y, int32_t duration_ms) {
    if (!handle) return;
    try {
        static_cast<fl2d::FancyL2DModel*>(handle)->StartEntrance(from_x, from_y, duration_ms);
    } catch (...) {
    }
}

FL2D_API uint32_t fl2d_resize_fbo(void* handle, int32_t width, int32_t height) {
    if (!handle) return 0;
    try {
        fl2d::clear_last_error();
        fl2d::GlStateGuard guard;
        std::string err;
        const uint32_t tex = static_cast<fl2d::FancyL2DModel*>(handle)->ResizeFbo(width, height, err);
        if (tex == 0 && !err.empty()) {
            fl2d::set_last_error(err);
        }
        return tex;
    } catch (const std::exception& ex) {
        fl2d::set_last_error(ex.what());
        return 0;
    } catch (...) {
        fl2d::set_last_error("Unknown exception in fl2d_resize_fbo");
        return 0;
    }
}

FL2D_API void fl2d_update(void* handle, float delta_seconds) {
    if (!handle) return;
    try {
        static_cast<fl2d::FancyL2DModel*>(handle)->Update(delta_seconds);
    } catch (const std::exception& ex) {
        fl2d::set_last_error(ex.what());
    } catch (...) {
    }
}

FL2D_API void fl2d_set_dragging(void* handle, float x, float y) {
    if (!handle) return;
    try {
        static_cast<fl2d::FancyL2DModel*>(handle)->SetDragging(x, y);
    } catch (...) {
    }
}

FL2D_API int32_t fl2d_on_tap(void* handle, float x, float y) {
    if (!handle) return 0;
    try {
        return static_cast<fl2d::FancyL2DModel*>(handle)->OnTap(x, y);
    } catch (...) {
        return 0;
    }
}

FL2D_API void fl2d_render(void* handle) {
    if (!handle) return;
    try {
        fl2d::clear_last_error();
        fl2d::GlStateGuard guard;
        std::string err;
        static_cast<fl2d::FancyL2DModel*>(handle)->Render(err);
        if (!err.empty()) {
            fl2d::set_last_error(err);
        }
    } catch (const std::exception& ex) {
        fl2d::set_last_error(ex.what());
    } catch (...) {
        fl2d::set_last_error("Unknown exception in fl2d_render");
    }
}

FL2D_API void fl2d_destroy_model(void* handle) {
    if (!handle) return;
    try {
        fl2d::GlStateGuard guard;
        std::lock_guard<std::mutex> lock(g_framework_mutex);
        delete static_cast<fl2d::FancyL2DModel*>(handle);
    } catch (...) {
    }
}

FL2D_API void fl2d_shutdown(void) {
    try {
        std::lock_guard<std::mutex> lock(g_framework_mutex);
        if (!g_initialized) {
            return;
        }
        {
            fl2d::GlStateGuard guard;
            fl2d::RendererGL33::DoStaticRelease();
        }
        Csm::CubismFramework::Dispose();
        Csm::CubismFramework::CleanUp();
        fl2d::core::unload();
        g_initialized = false;
    } catch (...) {
    }
}

FL2D_API const char* fl2d_last_error(void) {
    return fl2d::get_last_error();
}

} // extern "C"
