// Runs ALVR's own picture code (composition, foveation, encoder) on one graphics device, without SteamVR and
// without a headset. It stands in for the Rust half: it gives the settings and a sharp area that moves with
// every frame, and it keeps what the encoder hands over.
//
//   encode_bench <adapter> <codec h264|hevc|av1> <foveated 0|1> <moving 0|1> <frames> <mbit> <eyeW> <eyeH> <in.rgba> <inW> <inH> <out>
//
// Writes <out>.bin (the video) and <out>.json (for each frame: the sharp area's place, bytes, time taken).

#include "alvr_server/Logger.h"
#include "alvr_server/Settings.h"
#include "alvr_server/Utils.h"
#include "alvr_server/bindings.h"
#include "platform/win32/CEncoder.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

using Clock = std::chrono::steady_clock;

static Settings g_settings = {};
const Settings* Settings_Instance() { return &g_settings; }
uint64_t g_DriverTestMode = 0;

// ---- what the Rust half gives ALVR's C++ ----

static std::vector<unsigned char> load(const char* path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        fprintf(stderr, "cannot read %s\n", path);
        exit(2);
    }
    return { std::istreambuf_iterator<char>(f), {} };
}

struct FrameNote {
    float centres[2][2] = {};
    int bytes = 0;
    bool idr = false;
    double ms = 0;
};
static std::mutex g_lock;
static std::map<unsigned long long, FrameNote> g_notes;
static std::map<unsigned long long, Clock::time_point> g_started;
static std::ofstream g_video;
static bool g_moving = false;
static int g_updates = 0;
static unsigned long long g_bitrate = 0;
static float g_fps = 90;
static std::string g_encoderLog;

extern "C" {
const unsigned char *FRAME_RENDER_VS_CSO_PTR, *FRAME_RENDER_PS_CSO_PTR, *QUAD_SHADER_CSO_PTR,
    *COMPRESS_AXIS_ALIGNED_CSO_PTR, *COLOR_CORRECTION_CSO_PTR, *RGBTOYUV420_CSO_PTR;
unsigned int FRAME_RENDER_VS_CSO_LEN, FRAME_RENDER_PS_CSO_LEN, QUAD_SHADER_CSO_LEN, COMPRESS_AXIS_ALIGNED_CSO_LEN,
    COLOR_CORRECTION_CSO_LEN, RGBTOYUV420_CSO_LEN;
const char* g_sessionPath = "";
const char* g_driverRootDir = "";

void LogError(const char* s) { fprintf(stderr, "ERROR %s\n", s); }
void LogWarn(const char* s) { fprintf(stderr, "warn  %s\n", s); }
void LogInfo(const char* s) { fprintf(stderr, "info  %s\n", s); }
void LogDebug(const char* s) {
    // The last "Try to use VideoEncoder..." line names the encoder that was taken.
    std::string line(s);
    auto at = line.find("Try to use ");
    if (at != std::string::npos)
        g_encoderLog = line.substr(at + 11);
}
void LogEncoder(const char* s) { fprintf(stderr, "enc   %s\n", s); }
void LogPeriodically(const char*, const char*) { }

void SetVideoConfigNals(const unsigned char* buf, int len, int) {
    std::lock_guard<std::mutex> l(g_lock);
    if (buf && len > 0)
        g_video.write((const char*)buf, len);
}
void VideoSend(unsigned long long ts, unsigned char* buf, int len, bool idr) {
    auto now = Clock::now();
    std::lock_guard<std::mutex> l(g_lock);
    g_video.write((const char*)buf, len);
    auto& n = g_notes[ts];
    n.bytes += len;
    n.idr |= idr;
    n.ms = std::chrono::duration<double, std::milli>(now - g_started[ts]).count();
}
FfiDynamicEncoderParams GetDynamicEncoderParams() {
    FfiDynamicEncoderParams p = {};
    p.updated = g_updates++ == 0;
    p.bitrate_bps = g_bitrate;
    p.framerate = g_fps;
    return p;
}
void ReportPresent(unsigned long long, unsigned long long) { }
void ReportComposed(unsigned long long, unsigned long long) { }
void RequestIDR() { }

// The same rounding as ALVR's align_foveation_center_shift (server_core/src/connection.rs).
static float alignShift(float shift, float edgeSize, float edgeRatio) {
    float step = edgeRatio * 2.0f / edgeSize;
    float aligned = std::ceil(shift * edgeSize / (edgeRatio * 2.0f)) * (edgeRatio * 2.0f) / edgeSize;
    return std::clamp(aligned, -1.0f + step, 1.0f - step);
}
FfiFoveationCenters GetEyeTrackedFoveationCenters(unsigned long long ts) {
    FfiFoveationCenters c = {};
    if (!g_moving)
        return c;
    // A look that goes round, about once a second, near the edges of what the sharp area may reach.
    // For the right eye x runs the other way, as in ALVR's shader.
    float t = float(double(ts) / 1e9 * 6.2831853);
    float x = 0.85f * std::cos(t), y = 0.8f * std::sin(t);
    float ex = g_settings.m_renderWidth / 2.0f, ey = float(g_settings.m_renderHeight);
    auto& f = g_settings.m_foveatedEncoding;
    float edgeX = ex - f.centerSize[0] * ex, edgeY = ey - f.centerSize[1] * ey;
    c.valid = true;
    c.centerShifts[0][0] = alignShift(x, edgeX, f.edgeRatio[0]);
    c.centerShifts[1][0] = alignShift(-x, edgeX, f.edgeRatio[0]);
    c.centerShifts[0][1] = c.centerShifts[1][1] = alignShift(y, edgeY, f.edgeRatio[1]);
    return c;
}
void ReportEncoderFoveationCenters(unsigned long long ts, float lx, float ly, float rx, float ry) {
    std::lock_guard<std::mutex> l(g_lock);
    auto& n = g_notes[ts];
    n.centres[0][0] = lx;
    n.centres[0][1] = ly;
    n.centres[1][0] = rx;
    n.centres[1][1] = ry;
}
}

// The same sums as ALVR's connection.rs, so the squeezed size is the one a real stream would use.
static void setFoveation(float eyeW, float eyeH) {
    const float size[2] = { 0.45f, 0.4f }, shift[2] = { 0.4f, 0.1f }, ratio[2] = { 4.f, 5.f };
    const float res[2] = { eyeW, eyeH };
    auto& f = g_settings.m_foveatedEncoding;
    for (int a = 0; a < 2; a++) {
        float edge = res[a] - size[a] * res[a];
        float centre = float(1.0 - std::ceil(double(edge) / (ratio[a] * 2.0)) * (ratio[a] * 2.0) / res[a]);
        edge = res[a] - centre * res[a];
        float s = alignShift(shift[a], edge, ratio[a]);
        float optimised = float(centre + (1.0 - centre) / ratio[a]) * res[a];
        unsigned encoded = unsigned(std::ceil(optimised / 32.0f)) * 32;
        f.encodedViewResolution[a] = encoded;
        f.viewRatio[a] = optimised / encoded;
        f.centerSize[a] = centre;
        f.centerShifts[0][a] = f.centerShifts[1][a] = s;
        f.edgeRatio[a] = ratio[a];
    }
}

int main(int argc, char** argv) {
    if (argc != 13) {
        fprintf(stderr, "see the top of encode_bench.cpp\n");
        return 2;
    }
    const int adapter = atoi(argv[1]);
    const std::string codec = argv[2], out = argv[12];
    const bool foveated = atoi(argv[3]) != 0;
    g_moving = atoi(argv[4]) != 0;
    const int frames = atoi(argv[5]);
    g_bitrate = 1'000'000ull * atoi(argv[6]);
    const int eyeW = atoi(argv[7]), eyeH = atoi(argv[8]), inW = atoi(argv[10]), inH = atoi(argv[11]);

    const std::string cso = std::string(ALVR_CPP) + "/platform/win32/";
    static std::vector<unsigned char> s[6]
        = { load((cso + "FrameRenderVS.cso").c_str()),      load((cso + "FrameRenderPS.cso").c_str()),
            load((cso + "QuadVertexShader.cso").c_str()),   load((cso + "CompressAxisAlignedPixelShader.cso").c_str()),
            load((cso + "ColorCorrectionPixelShader.cso").c_str()), load((cso + "rgbtoyuv420.cso").c_str()) };
    FRAME_RENDER_VS_CSO_PTR = s[0].data(), FRAME_RENDER_VS_CSO_LEN = (unsigned)s[0].size();
    FRAME_RENDER_PS_CSO_PTR = s[1].data(), FRAME_RENDER_PS_CSO_LEN = (unsigned)s[1].size();
    QUAD_SHADER_CSO_PTR = s[2].data(), QUAD_SHADER_CSO_LEN = (unsigned)s[2].size();
    COMPRESS_AXIS_ALIGNED_CSO_PTR = s[3].data(), COMPRESS_AXIS_ALIGNED_CSO_LEN = (unsigned)s[3].size();
    COLOR_CORRECTION_CSO_PTR = s[4].data(), COLOR_CORRECTION_CSO_LEN = (unsigned)s[4].size();
    RGBTOYUV420_CSO_PTR = s[5].data(), RGBTOYUV420_CSO_LEN = (unsigned)s[5].size();

    // ALVR's defaults (session/src/settings.rs).
    Settings& c = g_settings;
    c.m_refreshRate = 90;
    c.m_renderWidth = c.m_recommendedTargetWidth = eyeW * 2;
    c.m_renderHeight = c.m_recommendedTargetHeight = eyeH;
    c.m_nAdapterIndex = adapter;
    c.m_enableFoveatedEncoding = foveated;
    setFoveation(float(eyeW), float(eyeH));
    c.m_codec = codec == "av1" ? ALVR_CODEC_AV1 : codec == "hevc" ? ALVR_CODEC_HEVC : ALVR_CODEC_H264;
    c.m_h264Profile = ALVR_H264_PROFILE_HIGH;
    c.m_encodingGamma = 1.0;
    c.m_encoderQualityPreset = ALVR_SPEED;
    c.m_nvencQualityPreset = 1;
    c.m_rateControlMode = ALVR_CBR;
    c.m_entropyCoding = ALVR_CAVLC;
    c.m_nvencTuningPreset = 2;
    c.m_nvencMultiPass = 1;
    c.m_nvencAdaptiveQuantizationMode = 1;
    c.m_nvencLowDelayKeyFrameScale = c.m_nvencRefreshRate = c.m_nvencIntraRefreshPeriod = c.m_nvencIntraRefreshCount
        = c.m_nvencMaxNumRefFrames = c.m_nvencGopLength = c.m_nvencPFrameStrategy = c.m_nvencRateControlMode
        = c.m_nvencRcBufferSize = c.m_nvencRcInitialDelay = c.m_nvencRcMaxBitrate = c.m_nvencRcAverageBitrate = -1;
    c.m_minimumIdrIntervalMs = 100;

    auto d3d = std::make_shared<CD3DRender>();
    if (!d3d->Initialize(uint32_t(adapter))) {
        fprintf(stderr, "no graphics device %d\n", adapter);
        return 3;
    }
    int32_t index = adapter;
    std::wstring name;
    {
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> a;
        DXGI_ADAPTER_DESC desc = {};
        d3d->GetDevice()->QueryInterface(IID_PPV_ARGS(&dxgi));
        dxgi->GetAdapter(&a);
        a->GetDesc(&desc);
        name = desc.Description;
    }

    // The game's picture for each eye. It is wider than the eye, so that it can slide past.
    auto pixels = load(argv[9]);
    if (pixels.size() != size_t(inW) * inH * 4) {
        fprintf(stderr, "the picture is not %dx%d\n", inW, inH);
        return 2;
    }
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = inW, td.Height = inH, td.MipLevels = td.ArraySize = 1, td.SampleDesc.Count = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd = { pixels.data(), UINT(inW * 4), 0 };
    ComPtr<ID3D11Texture2D> picture;
    if (FAILED(d3d->GetDevice()->CreateTexture2D(&td, &sd, &picture)))
        return 3;

    g_video.open(out + ".bin", std::ios::binary);
    std::string failure;
    double loop = 0;
    {
        CEncoder encoder;
        try {
            encoder.Initialize(d3d);
        } catch (Exception& e) {
            failure = e.what();
        }
        if (failure.empty()) {
            encoder.OnStreamStart();
            encoder.Start();
            auto begin = Clock::now();
            for (int i = 0; i < frames; i++) {
                const unsigned long long ts = 1'000'000'000ull * (i + 1) / 90;
                // Whole pixels only, so that the right answer for a frame is a plain cut of the picture.
                const int room = inW - eyeW, slide = room ? (i * 4) % room : 0;
                vr::VRTextureBounds_t b = { float(slide) / inW, 0.f, float(slide + eyeW) / inW, float(eyeH) / inH };
                vr::VRTextureBounds_t bounds[1][2] = { { b, b } };
                ID3D11Texture2D* textures[1][2] = { { picture.Get(), picture.Get() } };
                vr::HmdMatrix34_t pose = { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } };
                {
                    std::lock_guard<std::mutex> l(g_lock);
                    g_started[ts] = Clock::now();
                }
                encoder.CopyToStaging(textures, bounds, &pose, 1, false, 0, ts, "", "");
                d3d->GetContext()->Flush();
                encoder.NewFrameReady();
                encoder.WaitForEncode();
                // At the headset's pace, so the time for a frame is what a real stream would see.
                std::this_thread::sleep_until(begin + std::chrono::microseconds(1'000'000ll * (i + 1) / 90));
            }
            loop = std::chrono::duration<double>(Clock::now() - begin).count();
            encoder.Stop();
        }
    }
    g_video.close();

    auto& f = c.m_foveatedEncoding;
    FILE* j = fopen((out + ".json").c_str(), "w");
    fprintf(j, "{\"device\":\"%ls\",\"encoder\":\"%.*s\",\"codec\":\"%s\",\"foveated\":%s,\"failure\":\"%s\",\n", name.c_str(),
            int(g_encoderLog.find_last_not_of("\r\n. ") + 1), g_encoderLog.c_str(), codec.c_str(), foveated ? "true" : "false",
            failure.empty() ? "" : "see the log");
    fprintf(j, "\"eye\":[%d,%d],\"in\":[%d,%d],\"mbit\":%llu,\"seconds\":%.3f,\n", eyeW, eyeH, inW, inH, g_bitrate / 1'000'000, loop);
    fprintf(j, "\"encoded_eye\":[%u,%u],\"view_ratio\":[%.9g,%.9g],\"center_size\":[%.9g,%.9g],\"edge_ratio\":[%g,%g],\n\"frames\":[",
            foveated ? f.encodedViewResolution[0] : eyeW, foveated ? f.encodedViewResolution[1] : eyeH, f.viewRatio[0],
            f.viewRatio[1], f.centerSize[0], f.centerSize[1], f.edgeRatio[0], f.edgeRatio[1]);
    int i = 0;
    for (auto& [ts, n] : g_notes)
        fprintf(j, "%s\n{\"centres\":[[%.9g,%.9g],[%.9g,%.9g]],\"bytes\":%d,\"idr\":%s,\"ms\":%.3f}", i++ ? "," : "", n.centres[0][0],
                n.centres[0][1], n.centres[1][0], n.centres[1][1], n.bytes, n.idr ? "true" : "false", n.ms);
    fprintf(j, "]}\n");
    fclose(j);
    if (!failure.empty()) {
        fprintf(stderr, "no encoder: %s\n", failure.c_str());
        return 4;
    }
    return 0;
}
