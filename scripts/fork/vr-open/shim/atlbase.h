// Stands in for Microsoft's ATL header, which is an extra part of Visual Studio that is not installed here.
// ALVR uses one thing from it, CComPtr, for one variable (platform/win32/VideoEncoderVPL.h).
#pragma once
#include <unknwn.h>

template <class T> class CComPtr {
public:
    CComPtr() = default;
    CComPtr(T* other) : p(other) { if (p) p->AddRef(); }
    CComPtr(const CComPtr& other) : CComPtr(other.p) { }
    ~CComPtr() { Release(); }
    CComPtr& operator=(T* other) {
        if (other) other->AddRef();
        Release();
        p = other;
        return *this;
    }
    CComPtr& operator=(const CComPtr& other) { return *this = other.p; }
    void Release() { if (T* old = p) { p = nullptr; old->Release(); } }
    operator T*() const { return p; }
    T* operator->() const { return p; }
    T** operator&() { return &p; }
    T* p = nullptr;
};
