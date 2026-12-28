// The picture half of the PC side: takes a picture as a game would hand it over, and runs ALVR's own
// composition, foveation and encoder on it. src/pc.rs does what ALVR's Rust half does around it.

#include "alvr_server/Logger.h"
#include "alvr_server/Settings.h"
#include "alvr_server/Utils.h"
#include "alvr_server/bindings.h"
#include "platform/win32/CEncoder.h"

#include <fstream>
#include <string>
#include <vector>

static Settings g_settings = {};
const Settings* Settings_Instance() { return &g_settings; }
uint64_t g_DriverTestMode = 0;

static std::unique_ptr<CEncoder> g_encoder;
static std::shared_ptr<CD3DRender> g_d3d;
static ComPtr<ID3D11Texture2D> g_picture;
static int g_inW, g_inH;

extern "C" {
const unsigned char *FRAME_RENDER_VS_CSO_PTR, *FRAME_RENDER_PS_CSO_PTR, *QUAD_SHADER_CSO_PTR,
    *COMPRESS_AXIS_ALIGNED_CSO_PTR, *COLOR_CORRECTION_CSO_PTR, *RGBTOYUV420_CSO_PTR;
unsigned int FRAME_RENDER_VS_CSO_LEN, FRAME_RENDER_PS_CSO_LEN, QUAD_SHADER_CSO_LEN, COMPRESS_AXIS_ALIGNED_CSO_LEN,
    COLOR_CORRECTION_CSO_LEN, RGBTOYUV420_CSO_LEN;
const char* g_sessionPath = "";
const char* g_driverRootDir = "";

void RequestIDR() {
    if (g_encoder)
        g_encoder->InsertIDR();
}

struct PcStart {
    int adapter;
    int codec;
    unsigned eyeWidth, eyeHeight;
    float fps;
    bool foveated;
    FfiFoveatedEncodingParams foveation;
    const char* shaders;
    const char* picture;
    int pictureWidth, pictureHeight;
};
}

static std::vector<unsigned char> load(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(f), {} };
}

extern "C" bool pc_start(const PcStart* p, char* device, int deviceLen) {
    static std::vector<unsigned char> s[6];
    const char* names[6] = { "FrameRenderVS", "FrameRenderPS", "QuadVertexShader", "CompressAxisAlignedPixelShader",
                             "ColorCorrectionPixelShader", "rgbtoyuv420" };
    const unsigned char** ptrs[6] = { &FRAME_RENDER_VS_CSO_PTR, &FRAME_RENDER_PS_CSO_PTR, &QUAD_SHADER_CSO_PTR,
                                      &COMPRESS_AXIS_ALIGNED_CSO_PTR, &COLOR_CORRECTION_CSO_PTR, &RGBTOYUV420_CSO_PTR };
    unsigned int* lens[6] = { &FRAME_RENDER_VS_CSO_LEN, &FRAME_RENDER_PS_CSO_LEN, &QUAD_SHADER_CSO_LEN,
                              &COMPRESS_AXIS_ALIGNED_CSO_LEN, &COLOR_CORRECTION_CSO_LEN, &RGBTOYUV420_CSO_LEN };
    for (int i = 0; i < 6; i++) {
        s[i] = load(std::string(p->shaders) + "/" + names[i] + ".cso");
        *ptrs[i] = s[i].data();
        *lens[i] = (unsigned)s[i].size();
    }

    // ALVR's defaults (session/src/settings.rs), and what was agreed with the headset.
    Settings& c = g_settings;
    c.m_refreshRate = int(p->fps + 0.5f);
    c.m_renderWidth = c.m_recommendedTargetWidth = p->eyeWidth * 2;
    c.m_renderHeight = c.m_recommendedTargetHeight = p->eyeHeight;
    c.m_nAdapterIndex = p->adapter;
    c.m_enableFoveatedEncoding = p->foveated;
    c.m_foveatedEncoding = p->foveation;
    c.m_codec = p->codec;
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

    g_d3d = std::make_shared<CD3DRender>();
    if (!g_d3d->Initialize(uint32_t(p->adapter)))
        return false;
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC desc = {};
    g_d3d->GetDevice()->QueryInterface(IID_PPV_ARGS(&dxgi));
    dxgi->GetAdapter(&adapter);
    adapter->GetDesc(&desc);
    snprintf(device, deviceLen, "%ls", desc.Description);

    auto pixels = load(p->picture);
    g_inW = p->pictureWidth, g_inH = p->pictureHeight;
    if (pixels.size() != size_t(g_inW) * g_inH * 4)
        return false;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = g_inW, td.Height = g_inH, td.MipLevels = td.ArraySize = 1, td.SampleDesc.Count = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd = { pixels.data(), UINT(g_inW * 4), 0 };
    if (FAILED(g_d3d->GetDevice()->CreateTexture2D(&td, &sd, g_picture.ReleaseAndGetAddressOf())))
        return false;

    g_encoder = std::make_unique<CEncoder>();
    try {
        g_encoder->Initialize(g_d3d);
    } catch (Exception& e) {
        LogError(e.what());
        g_encoder.reset();
        return false;
    }
    g_encoder->OnStreamStart();
    g_encoder->Start();
    return true;
}

// One frame, of the picture slid by a number of pixels, for the moment the headset asked for.
extern "C" void pc_frame(unsigned long long targetTimestampNs, int slide) {
    const int w = int(g_settings.m_renderWidth / 2), h = int(g_settings.m_renderHeight);
    vr::VRTextureBounds_t b = { float(slide) / g_inW, 0.f, float(slide + w) / g_inW, float(h) / g_inH };
    vr::VRTextureBounds_t bounds[1][2] = { { b, b } };
    ID3D11Texture2D* textures[1][2] = { { g_picture.Get(), g_picture.Get() } };
    vr::HmdMatrix34_t pose = { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } };
    g_encoder->CopyToStaging(textures, bounds, &pose, 1, false, 0, targetTimestampNs, "", "");
    g_d3d->GetContext()->Flush();
    g_encoder->NewFrameReady();
    g_encoder->WaitForEncode();
}

extern "C" void pc_stop() {
    if (g_encoder)
        g_encoder->Stop();
    g_encoder.reset();
}
