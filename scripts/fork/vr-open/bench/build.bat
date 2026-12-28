@echo off
rem Builds encode_bench.exe from ALVR's own C++ and encode_bench.cpp.
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
set A=D:\Pythia-VR-open\src\alvr\alvr\server_openvr\cpp
set V=D:\Pythia-VR-open\src\alvr\deps\windows\libvpl\alvr_build
cd /d D:\Pythia-VR-open\bench
if not exist obj mkdir obj
cl /nologo /std:c++17 /O2 /MT /EHsc /MP12 /permissive- /W0 /DNOMINMAX /D_WINSOCKAPI_ /D_MBCS /DONEVPL_EXPERIMENTAL ^
 /DALVR_DEBUG_LOG /DALVR_CPP="\"D:/Pythia-VR-open/src/alvr/alvr/server_openvr/cpp\"" ^
 /I%A% /I%A%\alvr_server /I%A%\platform\win32 /I%V%\include /ID:\Pythia-VR-open\shim /ID:\Pythia-VR-open\src\alvr\openvr\headers /Foobj\ ^
 encode_bench.cpp %A%\ALVR-common\exception.cpp %A%\alvr_server\Logger.cpp %A%\alvr_server\driverlog.cpp %A%\alvr_server\IDRScheduler.cpp %A%\alvr_server\NalParsing.cpp ^
 %A%\shared\threadtools.cpp %A%\shared\amf\public\common\*.cpp %A%\shared\amf\public\common\Windows\*.cpp ^
 %A%\platform\win32\CEncoder.cpp %A%\platform\win32\FFR.cpp %A%\platform\win32\FrameRender.cpp %A%\platform\win32\NvEncoder.cpp ^
 %A%\platform\win32\NvEncoderD3D11.cpp %A%\platform\win32\VideoEncoder.cpp %A%\platform\win32\VideoEncoderAMF.cpp ^
 %A%\platform\win32\VideoEncoderNVENC.cpp %A%\platform\win32\VideoEncoderVPL.cpp %A%\platform\win32\shared\d3drender.cpp ^
 %A%\platform\win32\d3d-render-utils\*.cpp ^
 /Fe:encode_bench.exe /link /LIBPATH:%V%\lib vpl.lib d3d11.lib dxgi.lib d3dcompiler.lib winmm.lib advapi32.lib ole32.lib user32.lib gdi32.lib shell32.lib ws2_32.lib
if errorlevel 1 exit /b 1
rem It needs Intel's library beside it.
copy /y %V%\bin\libvpl.dll . >nul
if not exist out mkdir out
