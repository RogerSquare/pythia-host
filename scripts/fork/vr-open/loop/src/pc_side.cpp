// The picture half of the PC side: takes a picture as a game would hand it over, and runs ALVR's own
// composition, foveation and encoder on it. src/pc.rs does what ALVR's Rust half does around it.

#include "alvr_server/Logger.h"
#include "alvr_server/Settings.h"
#include "alvr_server/Utils.h"
#include "alvr_server/bindings.h"
#include "platform/win32/CEncoder.h"

#include <d3dcompiler.h>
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

// A room to stand in, drawn for where the head is said to be: 6 by 6 metres and 3 high, lines every half
// metre, each wall in a colour of its own. When everything is right it stands still, whatever the head does.
static const char* g_roomShader = R"(
cbuffer Room : register(b0) { float4 eye, turn, fov, mark, hand[2], along[2]; };
float3 rotate(float4 q, float3 v) { return v + 2 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
float4 vs(uint i : SV_VertexID, out float2 uv : UV) : SV_Position {
    uv = float2((i << 1) & 2, i & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
float stick(float3 o, float3 d, float3 a, float3 b, float r) {
    float3 ba = b - a, oa = o - a;
    float baba = dot(ba, ba), bard = dot(ba, d), baoa = dot(ba, oa);
    float A = baba - bard * bard, B = baba * dot(d, oa) - baoa * bard, C = baba * dot(oa, oa) - baoa * baoa - r * r * baba;
    float h = B * B - A * C;
    if (h < 0) return 1e9;
    float t = (-B - sqrt(h)) / A, y = baoa + t * bard;
    if (y > 0 && y < baba && t > 0) return t;
    float3 oc = y <= 0 ? oa : o - b;
    B = dot(d, oc); C = dot(oc, oc) - r * r; h = B * B - C;
    return h > 0 && -B - sqrt(h) > 0 ? -B - sqrt(h) : 1e9;
}
float4 ps(float4 p : SV_Position, float2 uv : UV) : SV_Target {
    float2 slope = float2(lerp(fov.x, fov.y, uv.x), lerp(fov.z, fov.w, uv.y));
    float3 d = normalize(rotate(turn, float3(slope, -1)));
    float3 low = float3(-3, 0, -3), high = float3(3, 3, 3);
    float3 to = (float3(d.x > 0 ? high.x : low.x, d.y > 0 ? high.y : low.y, d.z > 0 ? high.z : low.z) - eye.xyz) / d;
    float t = min(to.x, min(to.y, to.z));
    float3 at = eye.xyz + d * t, color;
    float2 on;
    if (t == to.x) { on = at.zy; color = d.x > 0 ? float3(.10, .30, .12) : float3(.35, .10, .10); }
    else if (t == to.y) { on = at.xz; color = d.y > 0 ? float3(.30, .30, .34) : float3(.12, .12, .14); }
    else { on = at.xy; color = d.z > 0 ? float3(.30, .24, .06) : float3(.08, .16, .38); }
    float2 near = abs(frac(on * 2 + .5) - .5) / 2, whole = abs(frac(on + .5) - .5);
    float wide = t * .0012;
    if (min(near.x, near.y) < wide + .003) color = .45;
    if (min(whole.x, whole.y) < wide + .006) color = .9;
    // Straight ahead at eye height, on the blue wall: a ring and a dot, 1.6 m up.
    if (t == to.z && d.z < 0) {
        float r = length(at.xy - float2(0, 1.6));
        if (r < .03 || abs(r - .25) < .012) color = float3(1, .8, .1);
        if (abs(at.x - .5) < .06 && abs(at.y - 2.25) < .06) color = float3(1, .1, .1);     // to the right and up
    }
    for (int i = 0; i < 2; i++) {
        if (hand[i].w <= 0) continue;
        float s = stick(eye.xyz, d, hand[i].xyz, hand[i].xyz + along[i].xyz * .16, .018);
        if (s < t) { t = s; color = (i == 0 ? float3(.9, .25, .2) : float3(.2, .45, 1)) * (.55 + .45 * along[i].w); }
    }
    // Which eye: a mark high up in the view, to the left for the left one.
    if (length(slope - mark.xy) < .02) color = mark.z > 0 ? float3(.2, .4, 1) : float3(1, .2, .2);
    return float4(color, 1);
}
)";
struct RoomEye { float eye[4], turn[4], fov[4], mark[4], hand[2][4], along[2][4]; };
static ComPtr<ID3D11Texture2D> g_room[2];
static ComPtr<ID3D11RenderTargetView> g_roomTarget[2];
static ComPtr<ID3D11VertexShader> g_roomVS;
static ComPtr<ID3D11PixelShader> g_roomPS;
static ComPtr<ID3D11Buffer> g_roomNumbers;
static ComPtr<ID3D11DeviceContext> g_roomContext;

static bool roomReady(int w, int h) {
    if (g_roomContext)
        return true;
    auto d = g_d3d->GetDevice();
    ComPtr<ID3DBlob> vs, ps, words;
    const size_t n = strlen(g_roomShader);
    if (FAILED(D3DCompile(g_roomShader, n, "room", nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, &words))
        || FAILED(D3DCompile(g_roomShader, n, "room", nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, &words))) {
        LogError(words ? (const char*)words->GetBufferPointer() : "the room's shader");
        return false;
    }
    d->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g_roomVS);
    d->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &g_roomPS);
    CD3D11_BUFFER_DESC numbers(sizeof(RoomEye), D3D11_BIND_CONSTANT_BUFFER);
    d->CreateBuffer(&numbers, nullptr, &g_roomNumbers);
    CD3D11_TEXTURE2D_DESC td(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, w, h, 1, 1, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    for (int i = 0; i < 2; i++) {
        if (FAILED(d->CreateTexture2D(&td, nullptr, &g_room[i])))
            return false;
        d->CreateRenderTargetView(g_room[i].Get(), nullptr, &g_roomTarget[i]);
    }
    return SUCCEEDED(d->CreateDeferredContext(0, &g_roomContext));
}

extern "C" bool pc_room(unsigned long long targetTimestampNs, const RoomEye* eyes) {
    const int w = int(g_settings.m_renderWidth / 2), h = int(g_settings.m_renderHeight);
    if (!roomReady(w, h))
        return false;
    auto c = g_roomContext.Get();
    CD3D11_VIEWPORT all(0.f, 0.f, float(w), float(h));
    for (int i = 0; i < 2; i++) {
        c->UpdateSubresource(g_roomNumbers.Get(), 0, nullptr, &eyes[i], 0, 0);
        c->OMSetRenderTargets(1, g_roomTarget[i].GetAddressOf(), nullptr);
        c->RSSetViewports(1, &all);
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        c->VSSetShader(g_roomVS.Get(), nullptr, 0);
        c->PSSetShader(g_roomPS.Get(), nullptr, 0);
        c->PSSetConstantBuffers(0, 1, g_roomNumbers.GetAddressOf());
        c->Draw(3, 0);
    }
    ComPtr<ID3D11CommandList> list;
    c->FinishCommandList(FALSE, &list);
    g_d3d->GetContext()->ExecuteCommandList(list.Get(), TRUE);
    vr::VRTextureBounds_t whole = { 0.f, 0.f, 1.f, 1.f };
    vr::VRTextureBounds_t bounds[1][2] = { { whole, whole } };
    ID3D11Texture2D* textures[1][2] = { { g_room[0].Get(), g_room[1].Get() } };
    vr::HmdMatrix34_t pose = { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } };
    g_encoder->CopyToStaging(textures, bounds, &pose, 1, false, 0, targetTimestampNs, "", "");
    g_d3d->GetContext()->Flush();
    g_encoder->NewFrameReady();
    g_encoder->WaitForEncode();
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
