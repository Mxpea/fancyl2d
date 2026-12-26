#include "core_loader.hpp"

#include "path_guard.hpp"

#include <Live2DCubismCore.hpp>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace fl2d::core {

namespace {

using namespace Live2D::Cubism::Core;

#ifdef _WIN32
HMODULE g_module = nullptr;
#else
void* g_module = nullptr;
#endif

struct CoreFunctions {
    csmVersion (csmCallingConvention *p_csmGetVersion)() = nullptr;
    csmMocVersion (csmCallingConvention *p_csmGetLatestMocVersion)() = nullptr;
    csmMocVersion (csmCallingConvention *p_csmGetMocVersion)(const void*, const unsigned int) = nullptr;
    int (csmCallingConvention *p_csmHasMocConsistency)(void*, const unsigned int) = nullptr;
    csmLogFunction (csmCallingConvention *p_csmGetLogFunction)() = nullptr;
    void (csmCallingConvention *p_csmSetLogFunction)(csmLogFunction) = nullptr;
    csmMoc* (csmCallingConvention *p_csmReviveMocInPlace)(void*, const unsigned int) = nullptr;
    unsigned int (csmCallingConvention *p_csmGetSizeofModel)(const csmMoc*) = nullptr;
    csmModel* (csmCallingConvention *p_csmInitializeModelInPlace)(const csmMoc*, void*, const unsigned int) = nullptr;
    void (csmCallingConvention *p_csmUpdateModel)(csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetRenderOrders)(const csmModel*) = nullptr;
    void (csmCallingConvention *p_csmReadCanvasInfo)(const csmModel*, csmVector2*, csmVector2*, float*) = nullptr;
    int (csmCallingConvention *p_csmGetParameterCount)(const csmModel*) = nullptr;
    const char** (csmCallingConvention *p_csmGetParameterIds)(const csmModel*) = nullptr;
    const csmParameterType* (csmCallingConvention *p_csmGetParameterTypes)(const csmModel*) = nullptr;
    const float* (csmCallingConvention *p_csmGetParameterMinimumValues)(const csmModel*) = nullptr;
    const float* (csmCallingConvention *p_csmGetParameterMaximumValues)(const csmModel*) = nullptr;
    const float* (csmCallingConvention *p_csmGetParameterDefaultValues)(const csmModel*) = nullptr;
    float* (csmCallingConvention *p_csmGetParameterValues)(csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetParameterRepeats)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetParameterKeyCounts)(const csmModel*) = nullptr;
    const float** (csmCallingConvention *p_csmGetParameterKeyValues)(const csmModel*) = nullptr;
    int (csmCallingConvention *p_csmGetPartCount)(const csmModel*) = nullptr;
    const char** (csmCallingConvention *p_csmGetPartIds)(const csmModel*) = nullptr;
    float* (csmCallingConvention *p_csmGetPartOpacities)(csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetPartParentPartIndices)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetPartOffscreenIndices)(const csmModel*) = nullptr;
    int (csmCallingConvention *p_csmGetDrawableCount)(const csmModel*) = nullptr;
    const char** (csmCallingConvention *p_csmGetDrawableIds)(const csmModel*) = nullptr;
    const csmFlags* (csmCallingConvention *p_csmGetDrawableConstantFlags)(const csmModel*) = nullptr;
    const csmFlags* (csmCallingConvention *p_csmGetDrawableDynamicFlags)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetDrawableBlendModes)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetDrawableTextureIndices)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetDrawableDrawOrders)(const csmModel*) = nullptr;
    const float* (csmCallingConvention *p_csmGetDrawableOpacities)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetDrawableMaskCounts)(const csmModel*) = nullptr;
    const int** (csmCallingConvention *p_csmGetDrawableMasks)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetDrawableVertexCounts)(const csmModel*) = nullptr;
    const csmVector2** (csmCallingConvention *p_csmGetDrawableVertexPositions)(const csmModel*) = nullptr;
    const csmVector2** (csmCallingConvention *p_csmGetDrawableVertexUvs)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetDrawableIndexCounts)(const csmModel*) = nullptr;
    const unsigned short** (csmCallingConvention *p_csmGetDrawableIndices)(const csmModel*) = nullptr;
    const csmVector4* (csmCallingConvention *p_csmGetDrawableMultiplyColors)(const csmModel*) = nullptr;
    const csmVector4* (csmCallingConvention *p_csmGetDrawableScreenColors)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetDrawableParentPartIndices)(const csmModel*) = nullptr;
    void (csmCallingConvention *p_csmResetDrawableDynamicFlags)(csmModel*) = nullptr;
    int (csmCallingConvention *p_csmGetOffscreenCount)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetOffscreenBlendModes)(const csmModel*) = nullptr;
    const float* (csmCallingConvention *p_csmGetOffscreenOpacities)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetOffscreenOwnerIndices)(const csmModel*) = nullptr;
    const csmVector4* (csmCallingConvention *p_csmGetOffscreenMultiplyColors)(const csmModel*) = nullptr;
    const csmVector4* (csmCallingConvention *p_csmGetOffscreenScreenColors)(const csmModel*) = nullptr;
    const int* (csmCallingConvention *p_csmGetOffscreenMaskCounts)(const csmModel*) = nullptr;
    const int** (csmCallingConvention *p_csmGetOffscreenMasks)(const csmModel*) = nullptr;
    const csmFlags* (csmCallingConvention *p_csmGetOffscreenConstantFlags)(const csmModel*) = nullptr;
};

CoreFunctions g_fn;

void* lookup_symbol(const char* name) {
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(g_module, name));
#else
    return dlsym(g_module, name);
#endif
}

template <typename FnPtr>
bool resolve(FnPtr& out, const char* name, std::string& err) {
    void* sym = lookup_symbol(name);
    if (!sym) {
        err = std::string("Missing Live2DCubismCore symbol: ") + name;
        return false;
    }
    out = reinterpret_cast<FnPtr>(sym);
    return true;
}

} // namespace

bool load(const char* utf8_path, std::string& err) {
    if (is_loaded()) {
        return true;
    }
    if (!utf8_path || utf8_path[0] == '\0') {
        err = "Empty Live2DCubismCore library path";
        return false;
    }

#ifdef _WIN32
    const auto wide_path = path_from_utf8(utf8_path);
    if (wide_path.empty()) {
        err = "Invalid UTF-8 in Live2DCubismCore library path";
        return false;
    }
    g_module = LoadLibraryW(wide_path.c_str());
    if (!g_module) {
        err = "LoadLibraryW failed for Live2DCubismCore (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
#else
    g_module = dlopen(utf8_path, RTLD_NOW | RTLD_LOCAL);
    if (!g_module) {
        const char* dlerr = dlerror();
        err = std::string("dlopen failed for Live2DCubismCore: ") + (dlerr ? dlerr : "unknown error");
        return false;
    }
#endif

    const bool ok =
        resolve(g_fn.p_csmGetVersion, "csmGetVersion", err) &&
        resolve(g_fn.p_csmGetLatestMocVersion, "csmGetLatestMocVersion", err) &&
        resolve(g_fn.p_csmGetMocVersion, "csmGetMocVersion", err) &&
        resolve(g_fn.p_csmHasMocConsistency, "csmHasMocConsistency", err) &&
        resolve(g_fn.p_csmGetLogFunction, "csmGetLogFunction", err) &&
        resolve(g_fn.p_csmSetLogFunction, "csmSetLogFunction", err) &&
        resolve(g_fn.p_csmReviveMocInPlace, "csmReviveMocInPlace", err) &&
        resolve(g_fn.p_csmGetSizeofModel, "csmGetSizeofModel", err) &&
        resolve(g_fn.p_csmInitializeModelInPlace, "csmInitializeModelInPlace", err) &&
        resolve(g_fn.p_csmUpdateModel, "csmUpdateModel", err) &&
        resolve(g_fn.p_csmGetRenderOrders, "csmGetRenderOrders", err) &&
        resolve(g_fn.p_csmReadCanvasInfo, "csmReadCanvasInfo", err) &&
        resolve(g_fn.p_csmGetParameterCount, "csmGetParameterCount", err) &&
        resolve(g_fn.p_csmGetParameterIds, "csmGetParameterIds", err) &&
        resolve(g_fn.p_csmGetParameterTypes, "csmGetParameterTypes", err) &&
        resolve(g_fn.p_csmGetParameterMinimumValues, "csmGetParameterMinimumValues", err) &&
        resolve(g_fn.p_csmGetParameterMaximumValues, "csmGetParameterMaximumValues", err) &&
        resolve(g_fn.p_csmGetParameterDefaultValues, "csmGetParameterDefaultValues", err) &&
        resolve(g_fn.p_csmGetParameterValues, "csmGetParameterValues", err) &&
        resolve(g_fn.p_csmGetParameterRepeats, "csmGetParameterRepeats", err) &&
        resolve(g_fn.p_csmGetParameterKeyCounts, "csmGetParameterKeyCounts", err) &&
        resolve(g_fn.p_csmGetParameterKeyValues, "csmGetParameterKeyValues", err) &&
        resolve(g_fn.p_csmGetPartCount, "csmGetPartCount", err) &&
        resolve(g_fn.p_csmGetPartIds, "csmGetPartIds", err) &&
        resolve(g_fn.p_csmGetPartOpacities, "csmGetPartOpacities", err) &&
        resolve(g_fn.p_csmGetPartParentPartIndices, "csmGetPartParentPartIndices", err) &&
        resolve(g_fn.p_csmGetPartOffscreenIndices, "csmGetPartOffscreenIndices", err) &&
        resolve(g_fn.p_csmGetDrawableCount, "csmGetDrawableCount", err) &&
        resolve(g_fn.p_csmGetDrawableIds, "csmGetDrawableIds", err) &&
        resolve(g_fn.p_csmGetDrawableConstantFlags, "csmGetDrawableConstantFlags", err) &&
        resolve(g_fn.p_csmGetDrawableDynamicFlags, "csmGetDrawableDynamicFlags", err) &&
        resolve(g_fn.p_csmGetDrawableBlendModes, "csmGetDrawableBlendModes", err) &&
        resolve(g_fn.p_csmGetDrawableTextureIndices, "csmGetDrawableTextureIndices", err) &&
        resolve(g_fn.p_csmGetDrawableDrawOrders, "csmGetDrawableDrawOrders", err) &&
        resolve(g_fn.p_csmGetDrawableOpacities, "csmGetDrawableOpacities", err) &&
        resolve(g_fn.p_csmGetDrawableMaskCounts, "csmGetDrawableMaskCounts", err) &&
        resolve(g_fn.p_csmGetDrawableMasks, "csmGetDrawableMasks", err) &&
        resolve(g_fn.p_csmGetDrawableVertexCounts, "csmGetDrawableVertexCounts", err) &&
        resolve(g_fn.p_csmGetDrawableVertexPositions, "csmGetDrawableVertexPositions", err) &&
        resolve(g_fn.p_csmGetDrawableVertexUvs, "csmGetDrawableVertexUvs", err) &&
        resolve(g_fn.p_csmGetDrawableIndexCounts, "csmGetDrawableIndexCounts", err) &&
        resolve(g_fn.p_csmGetDrawableIndices, "csmGetDrawableIndices", err) &&
        resolve(g_fn.p_csmGetDrawableMultiplyColors, "csmGetDrawableMultiplyColors", err) &&
        resolve(g_fn.p_csmGetDrawableScreenColors, "csmGetDrawableScreenColors", err) &&
        resolve(g_fn.p_csmGetDrawableParentPartIndices, "csmGetDrawableParentPartIndices", err) &&
        resolve(g_fn.p_csmResetDrawableDynamicFlags, "csmResetDrawableDynamicFlags", err) &&
        resolve(g_fn.p_csmGetOffscreenCount, "csmGetOffscreenCount", err) &&
        resolve(g_fn.p_csmGetOffscreenBlendModes, "csmGetOffscreenBlendModes", err) &&
        resolve(g_fn.p_csmGetOffscreenOpacities, "csmGetOffscreenOpacities", err) &&
        resolve(g_fn.p_csmGetOffscreenOwnerIndices, "csmGetOffscreenOwnerIndices", err) &&
        resolve(g_fn.p_csmGetOffscreenMultiplyColors, "csmGetOffscreenMultiplyColors", err) &&
        resolve(g_fn.p_csmGetOffscreenScreenColors, "csmGetOffscreenScreenColors", err) &&
        resolve(g_fn.p_csmGetOffscreenMaskCounts, "csmGetOffscreenMaskCounts", err) &&
        resolve(g_fn.p_csmGetOffscreenMasks, "csmGetOffscreenMasks", err) &&
        resolve(g_fn.p_csmGetOffscreenConstantFlags, "csmGetOffscreenConstantFlags", err);

    if (!ok) {
        unload();
        return false;
    }

    return true;
}

void unload() {
    g_fn = CoreFunctions{};
    if (g_module) {
#ifdef _WIN32
        FreeLibrary(g_module);
#else
        dlclose(g_module);
#endif
        g_module = nullptr;
    }
}

bool is_loaded() {
    return g_module != nullptr && g_fn.p_csmGetVersion != nullptr;
}

} // namespace fl2d::core

// Hidden-visibility forwarding definitions satisfying CubismNativeFramework links
// without statically linking or exporting Live2DCubismCore symbols.
namespace Live2D { namespace Cubism { namespace Core {
extern "C" {

csmVersion csmCallingConvention csmGetVersion() {
    return fl2d::core::g_fn.p_csmGetVersion();
}
csmMocVersion csmCallingConvention csmGetLatestMocVersion() {
    return fl2d::core::g_fn.p_csmGetLatestMocVersion();
}
csmMocVersion csmCallingConvention csmGetMocVersion(const void* address, const unsigned int size) {
    return fl2d::core::g_fn.p_csmGetMocVersion(address, size);
}
int csmCallingConvention csmHasMocConsistency(void* address, const unsigned int size) {
    return fl2d::core::g_fn.p_csmHasMocConsistency(address, size);
}
csmLogFunction csmCallingConvention csmGetLogFunction() {
    return fl2d::core::g_fn.p_csmGetLogFunction();
}
void csmCallingConvention csmSetLogFunction(csmLogFunction handler) {
    fl2d::core::g_fn.p_csmSetLogFunction(handler);
}
csmMoc* csmCallingConvention csmReviveMocInPlace(void* address, const unsigned int size) {
    return fl2d::core::g_fn.p_csmReviveMocInPlace(address, size);
}
unsigned int csmCallingConvention csmGetSizeofModel(const csmMoc* moc) {
    return fl2d::core::g_fn.p_csmGetSizeofModel(moc);
}
csmModel* csmCallingConvention csmInitializeModelInPlace(const csmMoc* moc, void* address, const unsigned int size) {
    return fl2d::core::g_fn.p_csmInitializeModelInPlace(moc, address, size);
}
void csmCallingConvention csmUpdateModel(csmModel* model) {
    fl2d::core::g_fn.p_csmUpdateModel(model);
}
const int* csmCallingConvention csmGetRenderOrders(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetRenderOrders(model);
}
void csmCallingConvention csmReadCanvasInfo(const csmModel* model, csmVector2* outSizeInPixels, csmVector2* outOriginInPixels, float* outPixelsPerUnit) {
    fl2d::core::g_fn.p_csmReadCanvasInfo(model, outSizeInPixels, outOriginInPixels, outPixelsPerUnit);
}
int csmCallingConvention csmGetParameterCount(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetParameterCount(model);
}
const char** csmCallingConvention csmGetParameterIds(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetParameterIds(model);
}
const csmParameterType* csmCallingConvention csmGetParameterTypes(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetParameterTypes(model);
}
const float* csmCallingConvention csmGetParameterMinimumValues(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetParameterMinimumValues(model);
}
const float* csmCallingConvention csmGetParameterMaximumValues(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetParameterMaximumValues(model);
}
const float* csmCallingConvention csmGetParameterDefaultValues(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetParameterDefaultValues(model);
}
float* csmCallingConvention csmGetParameterValues(csmModel* model) {
    return fl2d::core::g_fn.p_csmGetParameterValues(model);
}
const int* csmCallingConvention csmGetParameterRepeats(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetParameterRepeats(model);
}
const int* csmCallingConvention csmGetParameterKeyCounts(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetParameterKeyCounts(model);
}
const float** csmCallingConvention csmGetParameterKeyValues(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetParameterKeyValues(model);
}
int csmCallingConvention csmGetPartCount(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetPartCount(model);
}
const char** csmCallingConvention csmGetPartIds(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetPartIds(model);
}
float* csmCallingConvention csmGetPartOpacities(csmModel* model) {
    return fl2d::core::g_fn.p_csmGetPartOpacities(model);
}
const int* csmCallingConvention csmGetPartParentPartIndices(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetPartParentPartIndices(model);
}
const int* csmCallingConvention csmGetPartOffscreenIndices(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetPartOffscreenIndices(model);
}
int csmCallingConvention csmGetDrawableCount(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableCount(model);
}
const char** csmCallingConvention csmGetDrawableIds(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableIds(model);
}
const csmFlags* csmCallingConvention csmGetDrawableConstantFlags(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableConstantFlags(model);
}
const csmFlags* csmCallingConvention csmGetDrawableDynamicFlags(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableDynamicFlags(model);
}
const int* csmCallingConvention csmGetDrawableBlendModes(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableBlendModes(model);
}
const int* csmCallingConvention csmGetDrawableTextureIndices(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableTextureIndices(model);
}
const int* csmCallingConvention csmGetDrawableDrawOrders(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableDrawOrders(model);
}
const float* csmCallingConvention csmGetDrawableOpacities(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableOpacities(model);
}
const int* csmCallingConvention csmGetDrawableMaskCounts(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableMaskCounts(model);
}
const int** csmCallingConvention csmGetDrawableMasks(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableMasks(model);
}
const int* csmCallingConvention csmGetDrawableVertexCounts(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableVertexCounts(model);
}
const csmVector2** csmCallingConvention csmGetDrawableVertexPositions(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableVertexPositions(model);
}
const csmVector2** csmCallingConvention csmGetDrawableVertexUvs(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableVertexUvs(model);
}
const int* csmCallingConvention csmGetDrawableIndexCounts(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableIndexCounts(model);
}
const unsigned short** csmCallingConvention csmGetDrawableIndices(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableIndices(model);
}
const csmVector4* csmCallingConvention csmGetDrawableMultiplyColors(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableMultiplyColors(model);
}
const csmVector4* csmCallingConvention csmGetDrawableScreenColors(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableScreenColors(model);
}
const int* csmCallingConvention csmGetDrawableParentPartIndices(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetDrawableParentPartIndices(model);
}
void csmCallingConvention csmResetDrawableDynamicFlags(csmModel* model) {
    fl2d::core::g_fn.p_csmResetDrawableDynamicFlags(model);
}
int csmCallingConvention csmGetOffscreenCount(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetOffscreenCount(model);
}
const int* csmCallingConvention csmGetOffscreenBlendModes(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetOffscreenBlendModes(model);
}
const float* csmCallingConvention csmGetOffscreenOpacities(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetOffscreenOpacities(model);
}
const int* csmCallingConvention csmGetOffscreenOwnerIndices(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetOffscreenOwnerIndices(model);
}
const csmVector4* csmCallingConvention csmGetOffscreenMultiplyColors(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetOffscreenMultiplyColors(model);
}
const csmVector4* csmCallingConvention csmGetOffscreenScreenColors(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetOffscreenScreenColors(model);
}
const int* csmCallingConvention csmGetOffscreenMaskCounts(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetOffscreenMaskCounts(model);
}
const int** csmCallingConvention csmGetOffscreenMasks(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetOffscreenMasks(model);
}
const csmFlags* csmCallingConvention csmGetOffscreenConstantFlags(const csmModel* model) {
    return fl2d::core::g_fn.p_csmGetOffscreenConstantFlags(model);
}

} // extern "C"
}}} // namespace Live2D::Cubism::Core
