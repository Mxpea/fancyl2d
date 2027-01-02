#include "fl2d_model.hpp"

#include "path_guard.hpp"

#include <CubismDefaultParameterId.hpp>
#include <CubismModelSettingJson.hpp>
#include <Effect/CubismBreath.hpp>
#include <Effect/CubismLook.hpp>
#include <Id/CubismIdManager.hpp>
#include <Live2DCubismCore.hpp>
#include <Motion/CubismMotion.hpp>
#include <Motion/CubismMotionQueueEntry.hpp>
#include <Utils/CubismJson.hpp>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include <stb_image.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace fl2d {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kBlinkDurationSec = 0.240;
constexpr double kReactionDurationSec = 0.350;
constexpr float kAutoCropBasePadding = 0.10f;
constexpr float kMaxSwaySin = 0.0697565f; // sin(4 deg)
constexpr float kMaxSwayCos = 0.9975641f; // cos(4 deg)
constexpr size_t kPixelUploadBudgetPerFrame = 16u * 1024u * 1024u; // 4096x4096 pixels per frame

constexpr size_t kMaxJsonBytes = 32u * 1024u * 1024u;
constexpr size_t kMaxMocBytes = 128u * 1024u * 1024u;
constexpr size_t kMaxImageBytes = 64u * 1024u * 1024u;

constexpr Csm::csmInt32 kPriorityIdle = 1;
constexpr Csm::csmInt32 kPriorityNormal = 2;

const std::vector<std::string_view> kModelJsonExts = {".model3.json"};
const std::vector<std::string_view> kMocExts = {".moc3"};
const std::vector<std::string_view> kJsonExts = {".json"};
const std::vector<std::string_view> kImageExts = {".png", ".jpg", ".jpeg", ".bmp", ".tga"};

float smoothstep01(double v) {
    const double x = std::clamp(v, 0.0, 1.0);
    return static_cast<float>(x * x * (3.0 - 2.0 * x));
}

float ease_out_cubic(double t) {
    const double inv = 1.0 - t;
    return static_cast<float>(1.0 - inv * inv * inv);
}

float lag_curve(double t, double delay) {
    const double delayed = std::max(0.0, (t - delay) / (1.0 - delay));
    return std::max(0.0f, ease_out_cubic(t) - ease_out_cubic(delayed));
}

bool is_non_empty(const char* s) {
    return s != nullptr && s[0] != '\0';
}

InertiaChannel make_channel(Csm::CubismModel* model, Csm::CubismIdHandle handle, float amount) {
    InertiaChannel ch;
    ch.amount = amount;
    if (!model || !handle) return ch;
    const int32_t idx = model->GetParameterIndex(handle);
    if (idx < 0 || idx >= model->GetParameterCount()) {
        return ch;
    }
    ch.param_index = idx;
    ch.min_val = model->GetParameterMinimumValue(static_cast<Csm::csmUint32>(idx));
    ch.max_val = model->GetParameterMaximumValue(static_cast<Csm::csmUint32>(idx));
    ch.default_val = model->GetParameterDefaultValue(static_cast<Csm::csmUint32>(idx));
    return ch;
}

InertiaChannel make_channel(Csm::CubismModel* model, const char* id, float amount) {
    if (!model || !id) return {};
    return make_channel(model, Csm::CubismFramework::GetIdManager()->GetId(id), amount);
}

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool is_driver_like_param(std::string_view in_id, std::string_view out_id) {
    const std::string lower_in = to_lower_ascii(in_id);
    const std::string lower_out = to_lower_ascii(out_id);
    if (lower_out.find("eye") != std::string::npos) {
        return lower_in.find("eye") != std::string::npos;
    }
    return lower_in.find("angle") != std::string::npos ||
           lower_in.find("position") != std::string::npos ||
           lower_in.find("body") != std::string::npos ||
           lower_in.find("head") != std::string::npos;
}

// Parse physics3.json to detect output parameters overwritten by physics (e.g. ParamAngleX/Y/Z,
// ParamBodyAngleX/Y/Z in 9-axis / VTube Studio rigs) and map them back to their driving input.
std::unordered_map<std::string, std::string> build_physics_redirects(const std::vector<uint8_t>& physics_bytes) {
    std::unordered_map<std::string, std::string> redirect;
    std::unordered_map<std::string, float> redirect_scores;
    if (physics_bytes.empty()) {
        return redirect;
    }

    auto* json = Csm::Utils::CubismJson::Create(
        reinterpret_cast<const Csm::csmByte*>(physics_bytes.data()),
        static_cast<Csm::csmSizeInt>(physics_bytes.size()));
    if (!json) {
        return redirect;
    }

    auto& settings = json->GetRoot()["PhysicsSettings"];
    if (settings.IsArray()) {
        for (Csm::csmInt32 i = 0; i < settings.GetSize(); ++i) {
            auto& entry = settings[i];
            if (!entry.IsMap()) continue;

            auto& inputs = entry["Input"];
            auto& outputs = entry["Output"];
            if (!inputs.IsArray() || !outputs.IsArray()) continue;

            std::vector<std::pair<std::string, float>> param_inputs;
            for (Csm::csmInt32 k = 0; k < inputs.GetSize(); ++k) {
                auto& in_obj = inputs[k];
                auto& src = in_obj["Source"];
                if (!src.IsMap()) continue;
                if (!src["Target"].IsString() || !src["Id"].IsString()) {
                    continue;
                }
                const char* target = src["Target"].GetRawString();
                const char* id = src["Id"].GetRawString();
                if (!target || std::strcmp(target, "Parameter") != 0 || !is_non_empty(id)) {
                    continue;
                }
                const float weight = in_obj["Weight"].ToFloat(0.0f);
                param_inputs.emplace_back(id, weight);
            }
            if (param_inputs.empty()) continue;

            for (Csm::csmInt32 k = 0; k < outputs.GetSize(); ++k) {
                auto& out_obj = outputs[k];
                auto& dst = out_obj["Destination"];
                if (!dst.IsMap()) continue;
                if (!dst["Target"].IsString() || !dst["Id"].IsString()) {
                    continue;
                }
                const char* target = dst["Target"].GetRawString();
                const char* out_id = dst["Id"].GetRawString();
                const float out_weight = out_obj["Weight"].ToFloat(0.0f);
                if (!target || std::strcmp(target, "Parameter") != 0 || !is_non_empty(out_id) ||
                    out_weight < 50.0f) {
                    continue;
                }

                std::string best_id;
                float best_score = -1.0f;
                for (const auto& [in_id, in_weight] : param_inputs) {
                    if (in_id == out_id) continue;
                    const float score = (is_driver_like_param(in_id, out_id) ? 1000.0f : 0.0f) + in_weight;
                    if (score > best_score) {
                        best_score = score;
                        best_id = in_id;
                    }
                }
                if (!best_id.empty()) {
                    auto it = redirect_scores.find(out_id);
                    if (it == redirect_scores.end() || best_score > it->second) {
                        redirect[out_id] = best_id;
                        redirect_scores[out_id] = best_score;
                    }
                }
            }
        }
    }

    Csm::Utils::CubismJson::Delete(json);
    return redirect;
}

Csm::CubismIdHandle resolve_tracking_param(
    Csm::CubismModel* model,
    Csm::CubismIdManager* id_mgr,
    const char* canonical_id,
    const std::unordered_map<std::string, std::string>& redirect) {
    if (!model || !id_mgr || !is_non_empty(canonical_id)) {
        return nullptr;
    }

    std::string cur = canonical_id;
    std::unordered_set<std::string> visited;
    visited.insert(cur);
    for (int hop = 0; hop < 4; ++hop) {
        auto it = redirect.find(cur);
        if (it == redirect.end() || it->second.empty() || !visited.insert(it->second).second) {
            break;
        }
        cur = it->second;
    }

    const Csm::csmInt32 param_count = model->GetParameterCount();
    const auto redirected_handle = id_mgr->GetId(cur.c_str());
    const int32_t red_idx = model->GetParameterIndex(redirected_handle);
    if (red_idx >= 0 && red_idx < param_count) {
        return redirected_handle;
    }
    const auto fallback_handle = id_mgr->GetId(canonical_id);
    const int32_t fb_idx = model->GetParameterIndex(fallback_handle);
    return (fb_idx >= 0 && fb_idx < param_count) ? fallback_handle : nullptr;
}

float param_half_range(Csm::CubismModel* model, Csm::CubismIdHandle handle, float fallback) {
    if (!model || !handle) return fallback;
    const int32_t idx = model->GetParameterIndex(handle);
    if (idx < 0 || idx >= model->GetParameterCount()) return fallback;
    const float half = 0.5f * (model->GetParameterMaximumValue(static_cast<Csm::csmUint32>(idx)) -
                               model->GetParameterMinimumValue(static_cast<Csm::csmUint32>(idx)));
    return half > 1e-4f ? half : fallback;
}

void multiply_4x4(const float a[16], const float b[16], float out[16]) {
    float tmp[16]{};
    // Column-major matrix multiplication: out = a * b.
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            tmp[col * 4 + row] =
                a[0 * 4 + row] * b[col * 4 + 0] +
                a[1 * 4 + row] * b[col * 4 + 1] +
                a[2 * 4 + row] * b[col * 4 + 2] +
                a[3 * 4 + row] * b[col * 4 + 3];
        }
    }
    std::memcpy(out, tmp, sizeof(tmp));
}

void set_translate(float m[16], float tx, float ty) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    m[12] = tx;
    m[13] = ty;
}

void set_scale(float m[16], float sx, float sy) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = sx;
    m[5] = sy;
    m[10] = 1.0f;
    m[15] = 1.0f;
}

void set_rotate_z(float m[16], float radians) {
    std::memset(m, 0, 16 * sizeof(float));
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    m[0] = c;
    m[1] = s;
    m[4] = -s;
    m[5] = c;
    m[10] = 1.0f;
    m[15] = 1.0f;
}

} // namespace

void free_stbi_pixels(uint8_t* ptr) noexcept {
    stbi_image_free(ptr);
}

FancyL2DModel::FancyL2DModel()
    : rng_(std::random_device{}()) {}

FancyL2DModel::~FancyL2DModel() {
    DestroyGlResources();

    for (auto& kv : motions_) {
        for (auto* motion : kv.second) {
            if (motion) {
                Csm::ACubismMotion::Delete(motion);
            }
        }
    }
    motions_.clear();

    for (auto& kv : expressions_) {
        Csm::ACubismMotion::Delete(kv.second);
    }
    expressions_.clear();
}

float FancyL2DModel::NextBlinkInterval() {
    if (config_.blinks_per_minute <= 0.0f) {
        return 1e9f;
    }
    std::uniform_real_distribution<double> dist(0.75, 1.25);
    return static_cast<float>((60.0 / config_.blinks_per_minute) * dist(rng_));
}

bool FancyL2DModel::LoadFromDisk(
    const char* model_dir_utf8,
    const char* model_json_name_utf8,
    std::mutex& framework_mutex,
    std::string& err) {
    if (!is_non_empty(model_dir_utf8) || !is_non_empty(model_json_name_utf8)) {
        err = "Empty model directory or model3.json name";
        return false;
    }

    const std::filesystem::path dir_raw = path_from_utf8(model_dir_utf8);
    if (dir_raw.empty()) {
        err = "Invalid UTF-8 in model directory path";
        return false;
    }

    std::error_code ec;
    const std::filesystem::path root = std::filesystem::canonical(dir_raw, ec);
    if (ec || !std::filesystem::is_directory(root, ec)) {
        err = "Model directory does not exist or is not a directory";
        return false;
    }

    std::filesystem::path model_json_path;
    if (!resolve_contained_file(root, model_json_name_utf8, kModelJsonExts, model_json_path, err)) {
        return false;
    }

    std::vector<uint8_t> setting_bytes;
    if (!read_cubism_json_bytes(model_json_path, kMaxJsonBytes, setting_bytes, err)) {
        return false;
    }

    // Extract referenced paths and build Cubism model under framework mutex.
    struct TextureReq {
        uint32_t index = 0;
        std::filesystem::path path;
    };
    std::vector<TextureReq> tex_reqs;

    {
        std::lock_guard<std::mutex> lock(framework_mutex);
        Csm::CubismModelSettingJson setting(
            reinterpret_cast<const Csm::csmByte*>(setting_bytes.data()),
            static_cast<Csm::csmSizeInt>(setting_bytes.size()));

        const char* moc_name = setting.GetModelFileName();
        if (!is_non_empty(moc_name)) {
            err = "model3.json is missing FileReferences.Moc";
            return false;
        }

        std::filesystem::path moc_path;
        if (!resolve_contained_file(root, moc_name, kMocExts, moc_path, err)) {
            return false;
        }
        std::vector<uint8_t> moc_bytes;
        if (!read_file_bytes(moc_path, kMaxMocBytes, moc_bytes, err)) {
            return false;
        }

        LoadModel(
            reinterpret_cast<const Csm::csmByte*>(moc_bytes.data()),
            static_cast<Csm::csmSizeInt>(moc_bytes.size()),
            true);
        if (!_model) {
            err = "Failed to revive/initialize MOC3 model (check Live2D consistency)";
            return false;
        }

        // Read canvas info.
        Live2D::Cubism::Core::csmVector2 size_px{};
        Live2D::Cubism::Core::csmVector2 origin_px{};
        float ppu = 1.0f;
        Live2D::Cubism::Core::csmReadCanvasInfo(_model->GetModel(), &size_px, &origin_px, &ppu);
        canvas_width_px_ = size_px.X;
        canvas_height_px_ = size_px.Y;
        origin_x_px_ = origin_px.X;
        origin_y_px_ = origin_px.Y;
        pixels_per_unit_ = ppu > 0.0f ? ppu : 1.0f;
        if (!(canvas_width_px_ > 0.0f && canvas_height_px_ > 0.0f)) {
            err = "Invalid model canvas dimensions";
            return false;
        }

        // Physics (optional; keep bytes briefly to detect redirected tracking inputs).
        std::vector<uint8_t> physics_bytes;
        if (const char* physics_name = setting.GetPhysicsFileName(); is_non_empty(physics_name)) {
            std::filesystem::path p;
            std::string sub_err;
            if (resolve_contained_file(root, physics_name, kJsonExts, p, sub_err) &&
                read_cubism_json_bytes(p, kMaxJsonBytes, physics_bytes, sub_err)) {
                LoadPhysics(reinterpret_cast<const Csm::csmByte*>(physics_bytes.data()),
                            static_cast<Csm::csmSizeInt>(physics_bytes.size()));
            }
        }
        const auto physics_redirects = build_physics_redirects(physics_bytes);
        std::vector<uint8_t>().swap(physics_bytes);

        // Pose (optional).
        if (const char* pose_name = setting.GetPoseFileName(); is_non_empty(pose_name)) {
            std::filesystem::path p;
            std::vector<uint8_t> bytes;
            std::string sub_err;
            if (resolve_contained_file(root, pose_name, kJsonExts, p, sub_err) &&
                read_cubism_json_bytes(p, kMaxJsonBytes, bytes, sub_err)) {
                LoadPose(reinterpret_cast<const Csm::csmByte*>(bytes.data()),
                         static_cast<Csm::csmSizeInt>(bytes.size()));
            }
        }

        // UserData (optional).
        if (const char* user_data_name = setting.GetUserDataFile(); is_non_empty(user_data_name)) {
            std::filesystem::path p;
            std::vector<uint8_t> bytes;
            std::string sub_err;
            if (resolve_contained_file(root, user_data_name, kJsonExts, p, sub_err) &&
                read_cubism_json_bytes(p, kMaxJsonBytes, bytes, sub_err)) {
                LoadUserData(reinterpret_cast<const Csm::csmByte*>(bytes.data()),
                             static_cast<Csm::csmSizeInt>(bytes.size()));
            }
        }

        // Expressions (optional).
        const Csm::csmInt32 expr_count = setting.GetExpressionCount();
        for (Csm::csmInt32 i = 0; i < expr_count; ++i) {
            const char* name = setting.GetExpressionName(i);
            const char* file = setting.GetExpressionFileName(i);
            if (!is_non_empty(name) || !is_non_empty(file)) continue;
            std::filesystem::path p;
            std::vector<uint8_t> bytes;
            std::string sub_err;
            if (resolve_contained_file(root, file, kJsonExts, p, sub_err) &&
                read_cubism_json_bytes(p, kMaxJsonBytes, bytes, sub_err)) {
                Csm::ACubismMotion* expr = LoadExpression(
                    reinterpret_cast<const Csm::csmByte*>(bytes.data()),
                    static_cast<Csm::csmSizeInt>(bytes.size()),
                    name);
                if (expr) {
                    auto [it, inserted] = expressions_.emplace(name, expr);
                    if (!inserted) {
                        Csm::ACubismMotion::Delete(it->second);
                        it->second = expr;
                    }
                }
            }
        }

        // Motions (optional). Preserve exact .model3.json slot indices and allow unnamed "" group.
        const Csm::csmInt32 group_count = setting.GetMotionGroupCount();
        for (Csm::csmInt32 g = 0; g < group_count; ++g) {
            const char* group_name = setting.GetMotionGroupName(g);
            if (group_name == nullptr) continue;
            const Csm::csmInt32 count = setting.GetMotionCount(group_name);
            auto& list = motions_[group_name];
            for (auto* old : list) {
                if (old) {
                    Csm::ACubismMotion::Delete(old);
                }
            }
            list.assign(static_cast<size_t>(std::max<Csm::csmInt32>(0, count)), nullptr);
            for (Csm::csmInt32 i = 0; i < count; ++i) {
                const char* file = setting.GetMotionFileName(group_name, i);
                if (!is_non_empty(file)) continue;
                std::filesystem::path p;
                std::vector<uint8_t> bytes;
                std::string sub_err;
                if (!resolve_contained_file(root, file, kJsonExts, p, sub_err) ||
                    !read_cubism_json_bytes(p, kMaxJsonBytes, bytes, sub_err)) {
                    continue;
                }
                std::string motion_name = std::string(group_name) + "_" + std::to_string(i);
                Csm::ACubismMotion* motion = LoadMotion(
                    reinterpret_cast<const Csm::csmByte*>(bytes.data()),
                    static_cast<Csm::csmSizeInt>(bytes.size()),
                    motion_name.c_str(),
                    nullptr, nullptr,
                    &setting, group_name, i);
                if (motion) {
                    list[static_cast<size_t>(i)] = motion;
                }
            }
        }

        // Hit areas (optional).
        const Csm::csmInt32 hit_count = setting.GetHitAreasCount();
        for (Csm::csmInt32 i = 0; i < hit_count; ++i) {
            const char* name = setting.GetHitAreaName(i);
            const auto id = setting.GetHitAreaId(i);
            if (is_non_empty(name) && id != nullptr) {
                hit_areas_.push_back({name, id});
            }
        }

        // Collect texture paths (decode outside framework_mutex).
        const Csm::csmInt32 tex_count = setting.GetTextureCount();
        if (tex_count <= 0) {
            err = "model3.json declares no textures";
            return false;
        }
        tex_reqs.reserve(static_cast<size_t>(tex_count));
        for (Csm::csmInt32 i = 0; i < tex_count; ++i) {
            const char* tex_name = setting.GetTextureFileName(i);
            if (!is_non_empty(tex_name)) {
                err = "model3.json contains an empty texture path";
                return false;
            }
            std::filesystem::path tex_path;
            if (!resolve_contained_file(root, tex_name, kImageExts, tex_path, err)) {
                return false;
            }
            tex_reqs.push_back({static_cast<uint32_t>(i), tex_path});
        }

        // Setup breath (redirected to physics driving inputs when overwritten by physics3.json).
        auto* id_mgr = Csm::CubismFramework::GetIdManager();
        const auto angle_x_id = resolve_tracking_param(_model, id_mgr, Csm::DefaultParameterId::ParamAngleX, physics_redirects);
        const auto angle_y_id = resolve_tracking_param(_model, id_mgr, Csm::DefaultParameterId::ParamAngleY, physics_redirects);
        const auto angle_z_id = resolve_tracking_param(_model, id_mgr, Csm::DefaultParameterId::ParamAngleZ, physics_redirects);
        const auto body_x_id = resolve_tracking_param(_model, id_mgr, Csm::DefaultParameterId::ParamBodyAngleX, physics_redirects);
        const auto body_y_id = resolve_tracking_param(_model, id_mgr, Csm::DefaultParameterId::ParamBodyAngleY, physics_redirects);
        const auto body_z_id = resolve_tracking_param(_model, id_mgr, Csm::DefaultParameterId::ParamBodyAngleZ, physics_redirects);
        const auto eye_x_id = resolve_tracking_param(_model, id_mgr, Csm::DefaultParameterId::ParamEyeBallX, physics_redirects);
        const auto eye_y_id = resolve_tracking_param(_model, id_mgr, Csm::DefaultParameterId::ParamEyeBallY, physics_redirects);

        const Csm::csmInt32 param_count = _model->GetParameterCount();
        _breath = Csm::CubismBreath::Create();
        Csm::csmVector<Csm::CubismBreath::BreathParameterData> breath_params;
        std::unordered_set<int32_t> breath_used;
        auto add_breath = [&](Csm::CubismIdHandle handle, float offset, float peak, float period, float weight) {
            if (!handle) return;
            const int32_t idx = _model->GetParameterIndex(handle);
            if (idx < 0 || idx >= param_count || !breath_used.insert(idx).second) return;
            breath_params.PushBack(Csm::CubismBreath::BreathParameterData(handle, offset, peak, period, weight));
        };
        add_breath(angle_x_id, 0.0f, 0.50f * param_half_range(_model, angle_x_id, 30.0f), 6.5345f, 0.5f);
        add_breath(angle_y_id, 0.0f, 0.267f * param_half_range(_model, angle_y_id, 30.0f), 3.5345f, 0.5f);
        add_breath(angle_z_id, 0.0f, 0.333f * param_half_range(_model, angle_z_id, 30.0f), 5.5345f, 0.5f);
        add_breath(body_x_id, 0.0f, 0.40f * param_half_range(_model, body_x_id, 10.0f), 15.5345f, 0.5f);
        add_breath(id_mgr->GetId(Csm::DefaultParameterId::ParamBreath), 0.5f, 0.5f, 3.2345f, 0.5f);
        _breath->SetParameters(breath_params);

        // Setup look tracking parameters (redirected + scaled to parameter range).
        _look = Csm::CubismLook::Create();
        Csm::csmVector<Csm::CubismLook::LookParameterData> look_params;
        std::unordered_set<int32_t> look_used;
        auto add_look = [&](Csm::CubismIdHandle handle, float fx, float fy, float fxy) {
            if (!handle) return;
            const int32_t idx = _model->GetParameterIndex(handle);
            if (idx < 0 || idx >= param_count || !look_used.insert(idx).second) return;
            look_params.PushBack(Csm::CubismLook::LookParameterData(handle, fx, fy, fxy));
        };
        add_look(angle_x_id, 1.0f * param_half_range(_model, angle_x_id, 30.0f), 0.0f, 0.0f);
        add_look(angle_y_id, 0.0f, 1.0f * param_half_range(_model, angle_y_id, 30.0f), 0.0f);
        add_look(angle_z_id, 0.0f, 0.0f, -1.0f * param_half_range(_model, angle_z_id, 30.0f));
        add_look(body_x_id, 0.90f * param_half_range(_model, body_x_id, 10.0f), 0.0f, 0.0f);
        add_look(body_y_id, 0.0f, 0.55f * param_half_range(_model, body_y_id, 10.0f), 0.0f);
        const float body_z_half = param_half_range(_model, body_z_id, 10.0f);
        add_look(body_z_id, 0.35f * body_z_half, 0.0f, -0.45f * body_z_half);
        add_look(eye_x_id, 1.0f * param_half_range(_model, eye_x_id, 1.0f), 0.0f, 0.0f);
        add_look(eye_y_id, 0.0f, 1.0f * param_half_range(_model, eye_y_id, 1.0f), 0.0f);
        _look->SetParameters(look_params);

        // Cache custom eye blink parameter indices (prefer model3.json EyeBlink group).
        // Redirect through physics3.json only when the driving input is itself an eye open/blink param.
        auto resolve_eye_blink_param = [&](Csm::CubismIdHandle raw_id) -> Csm::CubismIdHandle {
            if (!raw_id) return nullptr;
            const char* raw_str = raw_id->GetString().GetRawString();
            const auto redirected = resolve_tracking_param(_model, id_mgr, raw_str, physics_redirects);
            if (!redirected || redirected == raw_id) {
                return raw_id;
            }
            const char* red_str = redirected->GetString().GetRawString();
            const std::string lower = is_non_empty(red_str) ? to_lower_ascii(red_str) : std::string();
            if (lower.find("eye") != std::string::npos &&
                (lower.find("open") != std::string::npos || lower.find("blink") != std::string::npos)) {
                return redirected;
            }
            return raw_id;
        };
        auto add_eye_param = [&](Csm::CubismIdHandle raw_id) {
            const auto resolved = resolve_eye_blink_param(raw_id);
            if (!resolved) return;
            const int32_t idx = _model->GetParameterIndex(resolved);
            if (idx >= 0 && idx < _model->GetParameterCount() &&
                std::find(eye_param_indices_.begin(), eye_param_indices_.end(), idx) == eye_param_indices_.end()) {
                eye_param_indices_.push_back(idx);
            }
        };
        const Csm::csmInt32 eye_group_count = setting.GetEyeBlinkParameterCount();
        for (Csm::csmInt32 i = 0; i < eye_group_count; ++i) {
            add_eye_param(setting.GetEyeBlinkParameterId(i));
        }
        if (eye_param_indices_.empty()) {
            for (const char* fallback_id : {Csm::DefaultParameterId::ParamEyeLOpen, Csm::DefaultParameterId::ParamEyeROpen}) {
                add_eye_param(id_mgr->GetId(fallback_id));
            }
        }

        // Cache entrance inertia parameter indices and bundled ArtMeshLegwear mesh.
        head_roll_ = make_channel(_model, "ParamAngleZ", 0.75f);
        head_pitch_ = make_channel(_model, "ParamAngleY", 0.72f);
        arm_l_ = make_channel(_model, "ParamArmSwingL", 0.86f);
        arm_r_ = make_channel(_model, "ParamArmSwingR", 0.86f);

        leg_drawable_index_ = _model->GetDrawableIndex(id_mgr->GetId("ArtMeshLegwear"));
        if (leg_drawable_index_ >= 0) {
            const int32_t vcount = _model->GetDrawableVertexCount(leg_drawable_index_);
            if (vcount > 0) {
                leg_moved_vertices_.resize(static_cast<size_t>(vcount) * 2, 0.0f);
            } else {
                leg_drawable_index_ = -1;
            }
        }

        // Apply initial pose defaults before saving baseline parameters so inactive
        // pose-group alternate parts have opacity 0 for static auto-crop bounds.
        if (_pose) {
            _pose->UpdateParameters(_model, 0.0f);
        }
        // Apply layout defaults (initial update so vertices exist even before first fl2d_update).
        _model->SaveParameters();
        _model->Update();
        ComputeStaticCropBounds();
    }

    // Decode and premultiply textures in-place OUTSIDE framework_mutex.
    stbi_set_flip_vertically_on_load(0);
    pending_textures_.reserve(tex_reqs.size());
    for (const auto& req : tex_reqs) {
        int w = 0, h = 0, comp = 0;
        std::unique_ptr<uint8_t[], StbiPixelDeleter> pixels;
        {
            std::vector<uint8_t> encoded;
            if (!read_file_bytes(req.path, kMaxImageBytes, encoded, err)) {
                return false;
            }
            pixels.reset(stbi_load_from_memory(
                encoded.data(), static_cast<int>(encoded.size()), &w, &h, &comp, STBI_rgb_alpha));
        } // encoded buffer freed immediately after decode.
        if (!pixels || w <= 0 || h <= 0) {
            err = "Failed to decode texture image";
            return false;
        }

        // Premultiply RGB by A in-place on CPU for clean alpha compositing without dark/white halos.
        const size_t byte_count = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
        uint8_t* p = pixels.get();
        for (size_t i = 0; i < byte_count; i += 4) {
            const uint32_t a = p[i + 3];
            p[i + 0] = static_cast<uint8_t>((static_cast<uint32_t>(p[i + 0]) * a + 127u) / 255u);
            p[i + 1] = static_cast<uint8_t>((static_cast<uint32_t>(p[i + 1]) * a + 127u) / 255u);
            p[i + 2] = static_cast<uint8_t>((static_cast<uint32_t>(p[i + 2]) * a + 127u) / 255u);
        }

        PendingTexture pt;
        pt.index = req.index;
        pt.width = w;
        pt.height = h;
        pt.stbi_pixels = std::move(pixels);
        pending_textures_.push_back(std::move(pt));
    }

    next_blink_ = NextBlinkInterval();
    has_model_ = true;
    return true;
}

bool FancyL2DModel::LoadForMetricsProbe(
    const char* model_dir_utf8,
    const char* model_json_name_utf8,
    std::mutex& framework_mutex,
    std::string& err) {
    if (!is_non_empty(model_dir_utf8) || !is_non_empty(model_json_name_utf8)) {
        err = "Empty model directory or model3.json name";
        return false;
    }

    const std::filesystem::path dir_raw = path_from_utf8(model_dir_utf8);
    if (dir_raw.empty()) {
        err = "Invalid UTF-8 in model directory path";
        return false;
    }

    std::error_code ec;
    const std::filesystem::path root = std::filesystem::canonical(dir_raw, ec);
    if (ec || !std::filesystem::is_directory(root, ec)) {
        err = "Model directory does not exist or is not a directory";
        return false;
    }

    std::filesystem::path model_json_path;
    if (!resolve_contained_file(root, model_json_name_utf8, kModelJsonExts, model_json_path, err)) {
        return false;
    }

    std::vector<uint8_t> setting_bytes;
    if (!read_cubism_json_bytes(model_json_path, kMaxJsonBytes, setting_bytes, err)) {
        return false;
    }

    std::lock_guard<std::mutex> lock(framework_mutex);
    Csm::CubismModelSettingJson setting(
        reinterpret_cast<const Csm::csmByte*>(setting_bytes.data()),
        static_cast<Csm::csmSizeInt>(setting_bytes.size()));

    const char* moc_name = setting.GetModelFileName();
    if (!is_non_empty(moc_name)) {
        err = "model3.json is missing FileReferences.Moc";
        return false;
    }

    std::filesystem::path moc_path;
    if (!resolve_contained_file(root, moc_name, kMocExts, moc_path, err)) {
        return false;
    }
    std::vector<uint8_t> moc_bytes;
    if (!read_file_bytes(moc_path, kMaxMocBytes, moc_bytes, err)) {
        return false;
    }

    LoadModel(
        reinterpret_cast<const Csm::csmByte*>(moc_bytes.data()),
        static_cast<Csm::csmSizeInt>(moc_bytes.size()),
        true);
    if (!_model) {
        err = "Failed to revive/initialize MOC3 model (check Live2D consistency)";
        return false;
    }

    Live2D::Cubism::Core::csmVector2 size_px{};
    Live2D::Cubism::Core::csmVector2 origin_px{};
    float ppu = 1.0f;
    Live2D::Cubism::Core::csmReadCanvasInfo(_model->GetModel(), &size_px, &origin_px, &ppu);
    canvas_width_px_ = size_px.X;
    canvas_height_px_ = size_px.Y;
    origin_x_px_ = origin_px.X;
    origin_y_px_ = origin_px.Y;
    pixels_per_unit_ = ppu > 0.0f ? ppu : 1.0f;
    if (!(canvas_width_px_ > 0.0f && canvas_height_px_ > 0.0f)) {
        err = "Invalid model canvas dimensions";
        return false;
    }

    if (const char* pose_name = setting.GetPoseFileName(); is_non_empty(pose_name)) {
        std::filesystem::path p;
        std::vector<uint8_t> bytes;
        std::string sub_err;
        if (resolve_contained_file(root, pose_name, kJsonExts, p, sub_err) &&
            read_cubism_json_bytes(p, kMaxJsonBytes, bytes, sub_err)) {
            LoadPose(reinterpret_cast<const Csm::csmByte*>(bytes.data()),
                     static_cast<Csm::csmSizeInt>(bytes.size()));
        }
    }

    if (_pose) {
        _pose->UpdateParameters(_model, 0.0f);
    }
    _model->SaveParameters();
    _model->Update();
    ComputeStaticCropBounds();
    has_model_ = true;
    return true;
}

void FancyL2DModel::SetConfig(const Fl2dConfig& config) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    const float prev_blink = config_.blinks_per_minute;
    config_.scale = std::clamp(config.scale, 0.1f, 5.0f);
    config_.follow = std::clamp(config.follow, 0.0f, 1.0f);
    config_.sway = std::clamp(config.sway, 0.0f, 1.0f);
    config_.blinks_per_minute = std::clamp(config.blinks_per_minute, 0.0f, 60.0f);
    config_.idle = config.idle ? 1 : 0;
    config_.interactive = config.interactive ? 1 : 0;
    config_.auto_crop = config.auto_crop ? 1 : 0;

    if (config_.blinks_per_minute <= 0.0f) {
        next_blink_ = 1e9;
    } else if (prev_blink <= 0.0f || std::abs(prev_blink - config_.blinks_per_minute) > 0.01f) {
        next_blink_ = elapsed_time_ + NextBlinkInterval();
    }
}

float FancyL2DModel::GetAspectRatio(bool auto_crop) const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (!has_model_) {
        return 0.0f;
    }
    if (auto_crop && has_crop_bounds_ && crop_height_u_ > 1e-4f) {
        return crop_width_u_ / crop_height_u_;
    }
    if (canvas_height_px_ > 1e-4f) {
        return canvas_width_px_ / canvas_height_px_;
    }
    return 0.0f;
}

void FancyL2DModel::StartEntrance(int32_t from_x, int32_t from_y, int32_t duration_ms) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    entrance_dir_x_ = std::clamp(from_x, -1, 1);
    entrance_dir_y_ = std::clamp(from_y, -1, 1);
    entrance_duration_ = std::clamp(duration_ms, 150, 5000) / 1000.0;
    if (entrance_dir_x_ != 0 || entrance_dir_y_ != 0) {
        entrance_started_ = elapsed_time_;
    } else {
        entrance_started_ = -100.0;
    }
    leg_x_ = 0.0f;
    leg_y_ = 0.0f;
}

void FancyL2DModel::SetDragging(float x, float y) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    drag_x_ = std::clamp(x, -1.0f, 1.0f);
    drag_y_ = std::clamp(y, -1.0f, 1.0f);
    if (_dragManager) {
        _dragManager->Set(drag_x_ * config_.follow, drag_y_ * config_.follow);
    }
}

void FancyL2DModel::ApplyInertiaChannel(const InertiaChannel& ch, float value) {
    if (ch.param_index < 0 || value == 0.0f || !_model) return;
    const float baseline = _model->GetParameterValue(ch.param_index);
    const float range = value < 0.0f ? (ch.default_val - ch.min_val) : (ch.max_val - ch.default_val);
    const float next = std::clamp(baseline + value * ch.amount * range, ch.min_val, ch.max_val);
    _model->SetParameterValue(ch.param_index, next);
}

void FancyL2DModel::UpdateEntranceState() {
    if (entrance_dir_x_ == 0 && entrance_dir_y_ == 0) {
        leg_x_ = leg_y_ = 0.0f;
        return;
    }
    const double t = std::clamp((elapsed_time_ - entrance_started_) / entrance_duration_, 0.0, 1.0);
    if (t >= 1.0) {
        leg_x_ = leg_y_ = 0.0f;
        return;
    }
    const float head = lag_curve(t, 0.14);
    ApplyInertiaChannel(head_roll_, -static_cast<float>(entrance_dir_x_) * head);
    ApplyInertiaChannel(head_pitch_, -static_cast<float>(entrance_dir_y_) * head);
    ApplyInertiaChannel(arm_l_, static_cast<float>(entrance_dir_x_ + entrance_dir_y_) * lag_curve(t, 0.18));
    ApplyInertiaChannel(arm_r_, static_cast<float>(entrance_dir_x_ - entrance_dir_y_) * lag_curve(t, 0.21));
    const float feet = lag_curve(t, 0.23);
    leg_x_ = static_cast<float>(entrance_dir_x_) * feet * 0.19f;
    leg_y_ = static_cast<float>(entrance_dir_y_) * feet * 0.12f;
}

bool FancyL2DModel::StartMotionEntry(
    const std::string& group,
    size_t index,
    Csm::ACubismMotion* motion,
    Csm::csmInt32 priority) {
    if (!motion || !_motionManager) {
        return false;
    }
    motion->SetLoop(priority == kPriorityIdle && group == "Idle");
    const auto entry_handle = _motionManager->StartMotionPriority(motion, false, priority);
    if (entry_handle == Csm::InvalidMotionQueueEntryHandleValue) {
        return false;
    }
    if (priority != kPriorityIdle) {
        last_random_motion_group_ = group;
        last_random_motion_index_ = static_cast<int32_t>(index);
    }
    return true;
}

bool FancyL2DModel::StartRandomMotion(const std::string& group, Csm::csmInt32 priority) {
    auto it = motions_.find(group);
    if (it == motions_.end() || it->second.empty() || !_motionManager) {
        return false;
    }
    std::vector<size_t> valid;
    valid.reserve(it->second.size());
    for (size_t i = 0; i < it->second.size(); ++i) {
        if (it->second[i] != nullptr) {
            valid.push_back(i);
        }
    }
    if (valid.empty()) {
        return false;
    }
    size_t chosen = valid[0];
    if (valid.size() > 1) {
        std::vector<size_t> pool;
        if (group == last_random_motion_group_ && last_random_motion_index_ >= 0) {
            pool.reserve(valid.size() - 1);
            for (size_t idx : valid) {
                if (static_cast<int32_t>(idx) != last_random_motion_index_) {
                    pool.push_back(idx);
                }
            }
        }
        const auto& pick_from = pool.empty() ? valid : pool;
        std::uniform_int_distribution<size_t> dist(0, pick_from.size() - 1);
        chosen = pick_from[dist(rng_)];
    }
    return StartMotionEntry(group, chosen, it->second[chosen], priority);
}

bool FancyL2DModel::StartExpression(const std::string& name) {
    auto it = expressions_.find(name);
    if (it == expressions_.end() || !it->second || !_expressionManager) {
        return false;
    }
    if (_expressionManager->StartMotion(it->second, false) == Csm::InvalidMotionQueueEntryHandleValue) {
        return false;
    }
    last_random_expression_ = name;
    return true;
}

bool FancyL2DModel::StartRandomExpression() {
    if (expressions_.empty() || !_expressionManager) {
        return false;
    }
    std::vector<std::pair<std::string, Csm::ACubismMotion*>> candidates;
    candidates.reserve(expressions_.size());
    for (const auto& [name, expr] : expressions_) {
        if (expr != nullptr) {
            candidates.emplace_back(name, expr);
        }
    }
    if (candidates.empty()) {
        return false;
    }
    size_t chosen_idx = 0;
    if (candidates.size() > 1) {
        std::vector<size_t> pool;
        pool.reserve(candidates.size());
        for (size_t i = 0; i < candidates.size(); ++i) {
            if (candidates[i].first != last_random_expression_) {
                pool.push_back(i);
            }
        }
        if (!pool.empty()) {
            std::uniform_int_distribution<size_t> dist(0, pool.size() - 1);
            chosen_idx = pool[dist(rng_)];
        } else {
            std::uniform_int_distribution<size_t> dist(0, candidates.size() - 1);
            chosen_idx = dist(rng_);
        }
    }
    if (_expressionManager->StartMotion(candidates[chosen_idx].second, false) == Csm::InvalidMotionQueueEntryHandleValue) {
        return false;
    }
    last_random_expression_ = candidates[chosen_idx].first;
    return true;
}

void FancyL2DModel::Update(float delta_seconds) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (!has_model_ || !_model) return;

    const float dt = std::clamp(std::isfinite(delta_seconds) ? delta_seconds : 0.0f, 0.0f, 0.1f);
    elapsed_time_ += dt;
    sway_time_ += dt;

    _model->LoadParameters();

    // Idle motion group.
    if (config_.idle) {
        if (_motionManager->IsFinished()) {
            StartRandomMotion("Idle", kPriorityIdle);
        }
    } else if (_motionManager->GetCurrentPriority() == kPriorityIdle) {
        _motionManager->StopAllMotions();
    }

    _motionManager->UpdateMotion(_model, dt);
    _model->SaveParameters();

    // Expressions.
    if (_expressionManager) {
        _expressionManager->UpdateMotion(_model, dt);
    }

    // Look / mouse follow.
    if (_dragManager && _look) {
        _dragManager->Set(drag_x_ * config_.follow, drag_y_ * config_.follow);
        _dragManager->Update(dt);
        _look->UpdateParameters(_model, _dragManager->GetX(), _dragManager->GetY());
    }

    // Breath when idle is enabled.
    if (config_.idle && _breath) {
        _breath->UpdateParameters(_model, dt);
    }

    // Pre-physics custom eye blink combined with click reaction closure so blink-driven
    // physics (e.g. eye jelly / eyelash bounce) receives eyelid motion.
    if (config_.blinks_per_minute > 0.0f && elapsed_time_ >= next_blink_) {
        blink_started_ = elapsed_time_;
        next_blink_ = elapsed_time_ + NextBlinkInterval();
    }
    const double blink_elapsed = elapsed_time_ - blink_started_;
    const float blink_open_after = 1.0f - smoothstep01((blink_elapsed - 0.100) / (kBlinkDurationSec - 0.100));
    const float blink_closure = smoothstep01(blink_elapsed / 0.055) * blink_open_after;
    const float click_closure = (elapsed_time_ - click_started_ < kReactionDurationSec) ? 1.0f : 0.0f;
    const float closure = std::max(blink_closure, click_closure);
    if (closure > 0.0f) {
        for (int32_t eye_idx : eye_param_indices_) {
            _model->SetParameterValue(eye_idx, 0.0f, closure);
        }
    }

    // Physics & Pose.
    if (_physics) {
        _physics->Evaluate(_model, dt);
    }
    if (_pose) {
        _pose->UpdateParameters(_model, dt);
    }

    // Post-physics entrance inertia.
    UpdateEntranceState();

    _model->Update();
}

void FancyL2DModel::ComputeStaticCropBounds() {
    has_crop_bounds_ = false;
    if (!_model) {
        return;
    }

    float min_x = std::numeric_limits<float>::infinity();
    float max_x = -std::numeric_limits<float>::infinity();
    float min_y = std::numeric_limits<float>::infinity();
    float max_y = -std::numeric_limits<float>::infinity();
    bool found_any = false;

    const Csm::csmInt32 drawable_count = _model->GetDrawableCount();
    for (Csm::csmInt32 i = 0; i < drawable_count; ++i) {
        if (_model->GetDrawableOpacity(i) <= 0.0f) {
            continue;
        }
        if (!_model->GetDrawableDynamicFlagIsVisible(i)) {
            continue;
        }
        const Csm::csmInt32 vcount = _model->GetDrawableVertexCount(i);
        const Csm::csmInt32 icount = _model->GetDrawableVertexIndexCount(i);
        const Csm::csmFloat32* verts = _model->GetDrawableVertices(i);
        const Csm::csmUint16* indices = _model->GetDrawableVertexIndices(i);
        if (vcount <= 0 || icount <= 0 || !verts) {
            continue;
        }

        if (indices != nullptr) {
            for (Csm::csmInt32 k = 0; k < icount; ++k) {
                const Csm::csmUint16 idx = indices[k];
                if (idx >= static_cast<Csm::csmUint16>(vcount)) {
                    continue;
                }
                const float x = verts[idx * 2 + 0];
                const float y = verts[idx * 2 + 1];
                if (std::isfinite(x) && std::isfinite(y)) {
                    min_x = std::min(min_x, x);
                    max_x = std::max(max_x, x);
                    min_y = std::min(min_y, y);
                    max_y = std::max(max_y, y);
                    found_any = true;
                }
            }
        } else {
            for (Csm::csmInt32 v = 0; v < vcount; ++v) {
                const float x = verts[v * 2 + 0];
                const float y = verts[v * 2 + 1];
                if (std::isfinite(x) && std::isfinite(y)) {
                    min_x = std::min(min_x, x);
                    max_x = std::max(max_x, x);
                    min_y = std::min(min_y, y);
                    max_y = std::max(max_y, y);
                    found_any = true;
                }
            }
        }
    }

    if (found_any && std::isfinite(min_x) && std::isfinite(max_x) &&
        std::isfinite(min_y) && std::isfinite(max_y)) {
        const float box_w = max_x - min_x;
        const float box_h = max_y - min_y;
        if (box_w > 1e-4f && box_h > 1e-4f) {
            const float rot_w = box_w * kMaxSwayCos + box_h * kMaxSwaySin;
            const float rot_h = box_h * kMaxSwayCos + box_w * kMaxSwaySin;
            const float extra_x = std::clamp(0.5f * (rot_w - box_w) / box_w, 0.0f, 0.06f);
            const float extra_y = std::clamp(0.5f * (rot_h - box_h) / box_h, 0.0f, 0.06f);
            const float padded_w = box_w * (1.0f + 2.0f * (kAutoCropBasePadding + extra_x));
            const float padded_h = box_h * (1.0f + 2.0f * (kAutoCropBasePadding + extra_y));
            const float canvas_w_u = canvas_width_px_ / pixels_per_unit_;
            const float canvas_h_u = canvas_height_px_ / pixels_per_unit_;
            crop_center_x_ = (min_x + max_x) * 0.5f;
            crop_center_y_ = (min_y + max_y) * 0.5f;
            crop_width_u_ = std::min(padded_w, std::max(canvas_w_u, box_w * 1.12f));
            crop_height_u_ = std::min(padded_h, std::max(canvas_h_u, box_h * 1.12f));
            has_crop_bounds_ = true;
        }
    }
}

Csm::CubismMatrix44 FancyL2DModel::ComputeMvp(float* out_bottom_offset_px) const {
    const float fw = static_cast<float>(std::max(1, fbo_width_));
    const float fh = static_cast<float>(std::max(1, fbo_height_));
    const bool use_crop = (config_.auto_crop != 0) && has_crop_bounds_;
    const float active_w_u = use_crop ? crop_width_u_ : (canvas_width_px_ / pixels_per_unit_);
    const float active_h_u = use_crop ? crop_height_u_ : (canvas_height_px_ / pixels_per_unit_);
    const float cx = use_crop ? crop_center_x_ : ((canvas_width_px_ * 0.5f - origin_x_px_) / pixels_per_unit_);
    const float cy = use_crop ? crop_center_y_ : ((origin_y_px_ - canvas_height_px_ * 0.5f) / pixels_per_unit_);

    const float px_per_unit = std::min(fw / active_w_u, fh / active_h_u) * config_.scale;

    // Click compression envelope (350 ms, bottom-anchored).
    const double click_elapsed = elapsed_time_ - click_started_;
    float shrink = 0.0f;
    if (click_elapsed >= 0.0 && click_elapsed < kReactionDurationSec) {
        const float comp = smoothstep01(click_elapsed / 0.070) *
                           (1.0f - smoothstep01((click_elapsed - 0.105) / (kReactionDurationSec - 0.105)));
        shrink = 0.22f * comp;
    }

    const float sway_rad = static_cast<float>(std::sin(sway_time_ * kPi / 2.5) * config_.sway * kPi / 45.0);
    // Negative angle so positive sway matches Pixi's clockwise Y-down visual rotation.
    const float rot_z = -sway_rad;
    const float half_h_px = (active_h_u * 0.5f) * px_per_unit;
    const float offset_px = half_h_px * shrink;
    if (out_bottom_offset_px) {
        *out_bottom_offset_px = offset_px;
    }

    float m_center[16], m_scale[16], m_rot[16], m_pin[16], m_ndc[16];
    set_translate(m_center, -cx, -cy);
    set_scale(m_scale, px_per_unit, px_per_unit * (1.0f - shrink));
    set_rotate_z(m_rot, rot_z);
    set_translate(m_pin, std::sin(rot_z) * offset_px, -std::cos(rot_z) * offset_px);
    set_scale(m_ndc, 2.0f / fw, 2.0f / fh);

    float m[16], tmp[16];
    multiply_4x4(m_scale, m_center, m);
    multiply_4x4(m_rot, m, tmp);
    multiply_4x4(m_pin, tmp, m);
    multiply_4x4(m_ndc, m, tmp);

    Csm::CubismMatrix44 mvp;
    mvp.SetMatrix(tmp);
    return mvp;
}

int32_t FancyL2DModel::OnTap(float x, float y) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (!has_model_ || !_model) return 0;

    // Transform normalized FBO coord [-1, 1] into model space via full 2D inverse affine MVP
    // (preserving Z-rotation cross terms when sway > 0).
    const Csm::CubismMatrix44 mvp = ComputeMvp();
    Csm::CubismMatrix44 inv = mvp.GetInvert();
    const float* t = inv.GetArray();
    const float mx = t[0] * x + t[4] * y + t[12];
    const float my = t[1] * x + t[5] * y + t[13];

    // Hit-test directly in model space (avoids CubismUserModel::IsHit's extra _modelMatrix inverse
    // and guards empty/null hit-area drawable vertex arrays).
    auto is_model_space_hit = [&](Csm::CubismIdHandle drawable_id, float px, float py) -> bool {
        if (!drawable_id) return false;
        const Csm::csmInt32 draw_index = _model->GetDrawableIndex(drawable_id);
        if (draw_index < 0) return false;
        const Csm::csmInt32 count = _model->GetDrawableVertexCount(draw_index);
        const Csm::csmFloat32* vertices = _model->GetDrawableVertices(draw_index);
        if (count <= 0 || !vertices) return false;
        float left = vertices[0];
        float right = vertices[0];
        float bottom = vertices[1];
        float top = vertices[1];
        for (Csm::csmInt32 j = 1; j < count; ++j) {
            const float vx = vertices[j * 2];
            const float vy = vertices[j * 2 + 1];
            if (vx < left) left = vx;
            if (vx > right) right = vx;
            if (vy < bottom) bottom = vy;
            if (vy > top) top = vy;
        }
        return px >= left && px <= right && py >= bottom && py <= top;
    };

    for (const auto& area : hit_areas_) {
        if (is_model_space_hit(area.drawable_id, mx, my)) {
            const std::string tap_group = "Tap" + area.name;
            if (StartRandomMotion(tap_group, kPriorityNormal)) {
                return 1;
            }
            if (StartRandomMotion("Tap", kPriorityNormal)) {
                return 1;
            }
            if (area.name == "Head" && StartRandomExpression()) {
                return 1;
            }
            if (config_.interactive) {
                click_started_ = elapsed_time_;
                return 1;
            }
            return 0;
        }
    }

    // Fallback matching web/main.js for models without declared HitAreas (e.g. Aurelith).
    if (config_.interactive) {
        click_started_ = elapsed_time_;
        return 1;
    }
    return 0;
}

int32_t FancyL2DModel::TriggerReaction() {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (!has_model_ || !_model) {
        return 0;
    }
    click_started_ = elapsed_time_;
    return 1;
}

int32_t FancyL2DModel::PlayMotion(const char* group, int32_t index) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (!has_model_ || !_model || !_motionManager) {
        return 0;
    }
    if (group == nullptr) {
        auto collect = [&](bool include_idle_only) {
            std::vector<std::pair<std::string, size_t>> out;
            for (const auto& [g, list] : motions_) {
                const bool is_idle = (g == "Idle");
                if (include_idle_only != is_idle) continue;
                for (size_t i = 0; i < list.size(); ++i) {
                    if (list[i] != nullptr) {
                        out.emplace_back(g, i);
                    }
                }
            }
            return out;
        };
        auto candidates = collect(false);
        if (candidates.empty()) {
            candidates = collect(true);
        }
        if (candidates.empty()) {
            return 0;
        }
        size_t chosen = 0;
        if (candidates.size() > 1) {
            std::vector<size_t> pool;
            pool.reserve(candidates.size());
            for (size_t i = 0; i < candidates.size(); ++i) {
                if (candidates[i].first != last_random_motion_group_ ||
                    static_cast<int32_t>(candidates[i].second) != last_random_motion_index_) {
                    pool.push_back(i);
                }
            }
            const size_t n = pool.empty() ? candidates.size() : pool.size();
            std::uniform_int_distribution<size_t> dist(0, n - 1);
            chosen = pool.empty() ? dist(rng_) : pool[dist(rng_)];
        }
        const auto& [chosen_group, chosen_index] = candidates[chosen];
        auto* motion = motions_[chosen_group][chosen_index];
        return StartMotionEntry(chosen_group, chosen_index, motion, kPriorityNormal) ? 1 : 0;
    }

    if (index < 0) {
        return StartRandomMotion(group, kPriorityNormal) ? 1 : 0;
    }

    auto it = motions_.find(group);
    if (it == motions_.end()) {
        return 0;
    }
    const size_t slot = static_cast<size_t>(index);
    if (slot >= it->second.size() || it->second[slot] == nullptr) {
        return 0;
    }
    return StartMotionEntry(group, slot, it->second[slot], kPriorityNormal) ? 1 : 0;
}

int32_t FancyL2DModel::SetExpression(const char* name) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (!has_model_ || !_model || !_expressionManager) {
        return 0;
    }
    if (!is_non_empty(name)) {
        return StartRandomExpression() ? 1 : 0;
    }
    return StartExpression(name) ? 1 : 0;
}

namespace {

void downsample_2x2_premultiplied(
    const uint8_t* src,
    int src_w,
    int src_h,
    int& out_w,
    int& out_h,
    std::vector<uint8_t>& dst) {
    out_w = std::max(1, (src_w + 1) / 2);
    out_h = std::max(1, (src_h + 1) / 2);
    dst.resize(static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4u);
    for (int y = 0; y < out_h; ++y) {
        const int sy0 = y * 2;
        const int sy1 = std::min(sy0 + 1, src_h - 1);
        for (int x = 0; x < out_w; ++x) {
            const int sx0 = x * 2;
            const int sx1 = std::min(sx0 + 1, src_w - 1);
            const uint8_t* p00 = src + (static_cast<size_t>(sy0) * static_cast<size_t>(src_w) + static_cast<size_t>(sx0)) * 4u;
            const uint8_t* p10 = src + (static_cast<size_t>(sy0) * static_cast<size_t>(src_w) + static_cast<size_t>(sx1)) * 4u;
            const uint8_t* p01 = src + (static_cast<size_t>(sy1) * static_cast<size_t>(src_w) + static_cast<size_t>(sx0)) * 4u;
            const uint8_t* p11 = src + (static_cast<size_t>(sy1) * static_cast<size_t>(src_w) + static_cast<size_t>(sx1)) * 4u;
            uint8_t* out = dst.data() + (static_cast<size_t>(y) * static_cast<size_t>(out_w) + static_cast<size_t>(x)) * 4u;
            for (int c = 0; c < 4; ++c) {
                const uint32_t sum = p00[c] + p10[c] + p01[c] + p11[c];
                out[c] = static_cast<uint8_t>((sum + 2u) / 4u);
            }
        }
    }
}

void ensure_fits_max_texture_size(PendingTexture& pt, int max_tex) {
    if (!pt.data()) {
        return;
    }
    while (pt.width > max_tex || pt.height > max_tex) {
        int next_w = 0;
        int next_h = 0;
        std::vector<uint8_t> halved;
        downsample_2x2_premultiplied(pt.data(), pt.width, pt.height, next_w, next_h, halved);
        pt.stbi_pixels.reset();
        pt.resized_pixels = std::move(halved);
        pt.width = next_w;
        pt.height = next_h;
    }
}

} // namespace

int32_t FancyL2DModel::EnsureGlResourcesProgressive(std::string& err) {
    if (gl_initialized_) {
        return 0;
    }
    if (gl_upload_failed_) {
        err = "Previous GPU texture upload failed";
        return -1;
    }
    if (!has_model_ || !_model) {
        err = "Model is not loaded";
        return -1;
    }

    if (!textures_uploaded_) {
        if (uploaded_textures_.size() != pending_textures_.size()) {
            uploaded_textures_.assign(pending_textures_.size(), 0);
        }

        const int max_tex = std::max(256, RendererGL33::GetMaxTextureSize());
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glActiveTexture(GL_TEXTURE0);

        // Drain stale GL errors before checking texture upload status.
        while (glGetError() != GL_NO_ERROR) {}

        size_t uploaded_pixels = 0;
        while (next_texture_upload_ < pending_textures_.size()) {
            auto& pt = pending_textures_[next_texture_upload_];
            const size_t pt_pixels = static_cast<size_t>(std::max(1, pt.width)) *
                                     static_cast<size_t>(std::max(1, pt.height));
            if (uploaded_pixels > 0 && uploaded_pixels + pt_pixels > kPixelUploadBudgetPerFrame) {
                return 1; // Upload remaining textures on subsequent frames.
            }

            if (!pt.data()) {
                gl_upload_failed_ = true;
                pending_textures_.clear();
                pending_textures_.shrink_to_fit();
                err = "Missing CPU texture pixel buffer";
                return -1;
            }

            ensure_fits_max_texture_size(pt, max_tex);

            GLuint tex = 0;
            glGenTextures(1, &tex);
            glBindTexture(GL_TEXTURE_2D, tex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8,
                         pt.width, pt.height, 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, pt.data());
            const GLenum gl_err = glGetError();
            GLint alloc_w = 0;
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &alloc_w);
            if (gl_err != GL_NO_ERROR || alloc_w <= 0) {
                glBindTexture(GL_TEXTURE_2D, 0);
                glDeleteTextures(1, &tex);
                const int failed_w = pt.width;
                const int failed_h = pt.height;
                gl_upload_failed_ = true;
                pending_textures_.clear();
                pending_textures_.shrink_to_fit();
                err = "Texture upload failed (glError=" + std::to_string(gl_err) +
                      ", size=" + std::to_string(failed_w) + "x" + std::to_string(failed_h) +
                      ", max=" + std::to_string(max_tex) + ")";
                return -1;
            }
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glBindTexture(GL_TEXTURE_2D, 0);

            uploaded_textures_[next_texture_upload_] = tex;
            pt.release(); // Free CPU buffer immediately after GPU upload.
            uploaded_pixels += static_cast<size_t>(pt.width) * static_cast<size_t>(pt.height);
            ++next_texture_upload_;
        }

        pending_textures_.clear();
        pending_textures_.shrink_to_fit();
        textures_uploaded_ = true;
    }

    const uint32_t init_w = static_cast<uint32_t>(std::max(1, fbo_width_));
    const uint32_t init_h = static_cast<uint32_t>(std::max(1, fbo_height_));
    CreateRenderer(init_w, init_h);
    auto* renderer = GetRenderer<RendererGL33>();
    if (!renderer) {
        err = "Failed to create RendererGL33";
        return -1;
    }
    renderer->IsPremultipliedAlpha(true);
    for (uint32_t i = 0; i < static_cast<uint32_t>(uploaded_textures_.size()); ++i) {
        renderer->BindTexture(i, uploaded_textures_[i]);
    }

    gl_initialized_ = true;
    return 0;
}

uint32_t FancyL2DModel::ResizeFbo(int32_t width, int32_t height, std::string& err) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (width <= 0 || height <= 0) {
        err = "Invalid FBO dimensions";
        return 0;
    }
    const int32_t max_tex = std::max<int32_t>(256, RendererGL33::GetMaxTextureSize());
    const int32_t clamped_w = std::min(width, max_tex);
    const int32_t clamped_h = std::min(height, max_tex);

    if (fbo_.IsValid() && fbo_width_ == clamped_w && fbo_height_ == clamped_h) {
        return fbo_.GetColorTexture();
    }

    if (!fbo_.Create(static_cast<uint32_t>(clamped_w), static_cast<uint32_t>(clamped_h), GL_LINEAR, GL_CLAMP_TO_EDGE)) {
        err = "Failed to create model offscreen framebuffer";
        return 0;
    }

    fbo_width_ = clamped_w;
    fbo_height_ = clamped_h;

    // Clear newly allocated FBO to fully transparent.
    fbo_.BeginDraw();
    glViewport(0, 0, fbo_width_, fbo_height_);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_SCISSOR_TEST);
    fbo_.Clear(0.0f, 0.0f, 0.0f, 0.0f);
    fbo_.EndDraw();

    if (gl_initialized_) {
        SetRenderTargetSize(static_cast<Csm::csmUint32>(fbo_width_), static_cast<Csm::csmUint32>(fbo_height_));
    }
    return fbo_.GetColorTexture();
}

const float* FancyL2DModel::LegwearVertexHook(void* user_data, int32_t, const float* original, int32_t vertex_count) {
    auto* self = static_cast<FancyL2DModel*>(user_data);
    if (!self || vertex_count <= 0 || static_cast<size_t>(vertex_count) * 2 > self->leg_moved_vertices_.size()) {
        return original;
    }
    float top = -1e30f;
    float bottom = 1e30f;
    for (int32_t i = 0; i < vertex_count; ++i) {
        const float y = original[i * 2 + 1];
        top = std::max(top, y);
        bottom = std::min(bottom, y);
    }
    const float length = top - bottom;
    if (!(length > 0.0f)) {
        return original;
    }
    for (int32_t i = 0; i < vertex_count; ++i) {
        const float x = original[i * 2 + 0];
        const float y = original[i * 2 + 1];
        const float along = (top - y) / length;
        const float weight = along * along * length;
        self->leg_moved_vertices_[i * 2 + 0] = x + self->leg_x_ * weight;
        self->leg_moved_vertices_[i * 2 + 1] = y - self->leg_y_ * weight;
    }
    return self->leg_moved_vertices_.data();
}

int32_t FancyL2DModel::Render(std::string& err) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (!has_model_ || !_model) {
        err = "Model is not loaded";
        return -1;
    }
    if (!fbo_.IsValid()) {
        err = "Model FBO has not been initialized (call fl2d_resize_fbo first)";
        return -1;
    }
    const int32_t init_rc = EnsureGlResourcesProgressive(err);
    if (init_rc != 0) {
        return init_rc;
    }

    auto* renderer = GetRenderer<RendererGL33>();
    if (!renderer) {
        err = "RendererGL33 missing";
        return -1;
    }

    Csm::CubismMatrix44 mvp = ComputeMvp();
    renderer->SetMvpMatrix(&mvp);

    if (leg_drawable_index_ >= 0 && (leg_x_ != 0.0f || leg_y_ != 0.0f)) {
        renderer->SetVertexOverrideHook({leg_drawable_index_, &FancyL2DModel::LegwearVertexHook, this});
    } else {
        renderer->ClearVertexOverrideHook();
    }

    fbo_.BeginDraw();
    glViewport(0, 0, fbo_width_, fbo_height_);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    fbo_.Clear(0.0f, 0.0f, 0.0f, 0.0f);

    renderer->DrawModel();
    renderer->ClearVertexOverrideHook();

    fbo_.EndDraw();
    return 0;
}

void FancyL2DModel::DestroyGlResources() {
    DeleteRenderer();
    fbo_.Destroy();
    if (!uploaded_textures_.empty() && glad_glDeleteTextures) {
        glDeleteTextures(static_cast<GLsizei>(uploaded_textures_.size()), uploaded_textures_.data());
    }
    uploaded_textures_.clear();
    pending_textures_.clear();
    pending_textures_.shrink_to_fit();
    next_texture_upload_ = 0;
    gl_initialized_ = false;
    textures_uploaded_ = false;
    gl_upload_failed_ = false;
}

} // namespace fl2d
