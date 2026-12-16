#include "live_common.hpp"

#include <mfreadwrite.h>
#include <mferror.h>
#include <propvarutil.h>
#include <wincodec.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace {

bool SaveBgraPng(const std::wstring& outputPath, const BYTE* data, UINT width, UINT height, LONG stride) {
    live::ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(wic.ReleaseAndGetAddressOf())))) {
        return false;
    }

    // Ensure parent directory exists
    size_t slash = outputPath.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        std::wstring dir = outputPath.substr(0, slash);
        CreateDirectoryW(dir.c_str(), nullptr);
    }

    std::wstring tempPath = outputPath + L".tmp";

    live::ComPtr<IWICStream> stream;
    if (FAILED(wic->CreateStream(stream.ReleaseAndGetAddressOf())) ||
        FAILED(stream->InitializeFromFilename(tempPath.c_str(), GENERIC_WRITE))) {
        return false;
    }

    live::ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.ReleaseAndGetAddressOf())) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) {
        DeleteFileW(tempPath.c_str());
        return false;
    }

    live::ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(frame.ReleaseAndGetAddressOf(), nullptr)) ||
        FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(width, height))) {
        DeleteFileW(tempPath.c_str());
        return false;
    }

    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGR;
    if (FAILED(frame->SetPixelFormat(&fmt))) {
        DeleteFileW(tempPath.c_str());
        return false;
    }

    // Handle negative stride (bottom-up DIB) cleanly by flipping rows into a contiguous top-down buffer
    const UINT rowBytes = width * 4;
    std::vector<BYTE> topDown(static_cast<size_t>(rowBytes) * height);
    if (stride >= 0) {
        for (UINT y = 0; y < height; ++y) {
            std::copy_n(data + static_cast<size_t>(y) * static_cast<size_t>(stride), rowBytes, topDown.data() + static_cast<size_t>(y) * rowBytes);
        }
    } else {
        const size_t absStride = static_cast<size_t>(-stride);
        const BYTE* bottomStart = data + static_cast<size_t>(height - 1) * absStride;
        for (UINT y = 0; y < height; ++y) {
            std::copy_n(bottomStart - static_cast<size_t>(y) * absStride, rowBytes, topDown.data() + static_cast<size_t>(y) * rowBytes);
        }
    }

    if (FAILED(frame->WritePixels(height, rowBytes, static_cast<UINT>(topDown.size()), topDown.data())) ||
        FAILED(frame->Commit()) ||
        FAILED(encoder->Commit())) {
        stream.Reset();
        DeleteFileW(tempPath.c_str());
        return false;
    }

    frame.Reset();
    encoder.Reset();
    stream.Reset();

    if (!MoveFileExW(tempPath.c_str(), outputPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tempPath.c_str());
        return false;
    }
    return true;
}

bool ExtractFrameToPng(const std::wstring& videoPath, const std::wstring& outputPath, std::string& errorOut) {
    if (FAILED(MFStartup(MF_VERSION))) {
        errorOut = "MFStartup failed.";
        return false;
    }

    bool ok = false;
    {
        live::ComPtr<IMFAttributes> attrs;
        MFCreateAttributes(attrs.ReleaseAndGetAddressOf(), 1);
        if (attrs) {
            attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        }

        live::ComPtr<IMFSourceReader> reader;
        HRESULT hr = MFCreateSourceReaderFromURL(videoPath.c_str(), attrs.Get(), reader.ReleaseAndGetAddressOf());
        if (FAILED(hr) || !reader) {
            errorOut = "Failed to open video with Media Foundation SourceReader.";
            MFShutdown();
            return false;
        }

        reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE);

        live::ComPtr<IMFMediaType> outType;
        MFCreateMediaType(outType.ReleaseAndGetAddressOf());
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        hr = reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, outType.Get());
        if (FAILED(hr)) {
            errorOut = "Failed to configure RGB32 video decoding.";
            MFShutdown();
            return false;
        }

        // Seek to 1.0s (best effort; falls back to start if clip is shorter)
        PROPVARIANT seekPos;
        PropVariantInit(&seekPos);
        seekPos.vt = VT_I8;
        seekPos.hVal.QuadPart = 10000000LL; // 1.0 second in 100ns units
        reader->SetCurrentPosition(GUID_NULL, seekPos);
        PropVariantClear(&seekPos);

        live::ComPtr<IMFSample> sample;
        DWORD flags = 0;
        LONGLONG ts = 0;
        for (int attempt = 0; attempt < 30; ++attempt) {
            live::ComPtr<IMFSample> cur;
            hr = reader->ReadSample(
                static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM),
                0,
                nullptr,
                &flags,
                &ts,
                cur.ReleaseAndGetAddressOf());
            if (FAILED(hr)) break;
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
                // Retry from 0.0s if seeking past duration hit EOF
                PROPVARIANT zeroPos;
                PropVariantInit(&zeroPos);
                zeroPos.vt = VT_I8;
                zeroPos.hVal.QuadPart = 0;
                reader->SetCurrentPosition(GUID_NULL, zeroPos);
                PropVariantClear(&zeroPos);
                continue;
            }
            if (cur) {
                sample = cur;
                break;
            }
        }

        if (!sample) {
            errorOut = "Could not decode a video frame from source.";
            MFShutdown();
            return false;
        }

        live::ComPtr<IMFMediaType> currentType;
        reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), currentType.ReleaseAndGetAddressOf());

        UINT32 width = 0;
        UINT32 height = 0;
        if (!currentType || FAILED(MFGetAttributeSize(currentType.Get(), MF_MT_FRAME_SIZE, &width, &height)) || width == 0 || height == 0) {
            errorOut = "Failed to read decoded frame dimensions.";
            MFShutdown();
            return false;
        }

        LONG stride = static_cast<LONG>(width * 4);
        UINT32 rawStride = 0;
        if (SUCCEEDED(currentType->GetUINT32(MF_MT_DEFAULT_STRIDE, &rawStride))) {
            stride = static_cast<LONG>(rawStride);
        }

        live::ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->ConvertToContiguousBuffer(buffer.ReleaseAndGetAddressOf())) || !buffer) {
            errorOut = "Failed to access video sample buffer.";
            MFShutdown();
            return false;
        }

        BYTE* rawData = nullptr;
        DWORD maxLen = 0;
        DWORD curLen = 0;
        if (FAILED(buffer->Lock(&rawData, &maxLen, &curLen)) || !rawData) {
            errorOut = "Failed to lock decoded frame buffer.";
            MFShutdown();
            return false;
        }

        ok = SaveBgraPng(outputPath, rawData, width, height, stride);
        buffer->Unlock();

        if (!ok) {
            errorOut = "Failed to write PNG image via WIC.";
        }
    }

    MFShutdown();
    return ok;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    live::EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    std::wstring videoPath;
    std::wstring outputPath;
    bool applyWallpaper = false;
    bool applyLockScreen = false;

    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (live::EqualsIgnoreCase(arg, L"--apply")) {
            applyWallpaper = true;
        } else if (live::EqualsIgnoreCase(arg, L"--lockscreen")) {
            applyLockScreen = true;
        } else if (live::EqualsIgnoreCase(arg, L"--all")) {
            applyWallpaper = true;
            applyLockScreen = true;
        } else if (live::EqualsIgnoreCase(arg, L"--help") || live::EqualsIgnoreCase(arg, L"-h")) {
            std::printf("Usage: LiveStill.exe <video-path> <output-png-path> [--apply] [--lockscreen] [--all]\n");
            CoUninitialize();
            return 0;
        } else if (videoPath.empty()) {
            videoPath = arg;
        } else if (outputPath.empty()) {
            outputPath = arg;
        }
    }

    if (videoPath.empty() || outputPath.empty()) {
        std::fprintf(stderr, "Usage: LiveStill.exe <video-path> <output-png-path> [--apply] [--lockscreen] [--all]\n");
        CoUninitialize();
        return 1;
    }

    wchar_t fullVideoBuf[MAX_PATH * 4] = {};
    wchar_t fullOutBuf[MAX_PATH * 4] = {};
    GetFullPathNameW(videoPath.c_str(), static_cast<DWORD>(std::size(fullVideoBuf)), fullVideoBuf, nullptr);
    GetFullPathNameW(outputPath.c_str(), static_cast<DWORD>(std::size(fullOutBuf)), fullOutBuf, nullptr);
    std::wstring fullVideo = fullVideoBuf;
    std::wstring fullOut = fullOutBuf;

    if (GetFileAttributesW(fullVideo.c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::fprintf(stderr, "Error: Video not found at %s\n", live::WideToUtf8(fullVideo).c_str());
        CoUninitialize();
        return 1;
    }

    std::string err;
    if (!ExtractFrameToPng(fullVideo, fullOut, err)) {
        std::fprintf(stderr, "Error: %s\n", err.c_str());
        CoUninitialize();
        return 1;
    }

    std::printf("Extracted fallback frame: %s\n", live::WideToUtf8(fullOut).c_str());

    int exitCode = 0;
    if (applyWallpaper) {
        if (!live::ApplyDesktopWallpaper(fullOut)) {
            std::fprintf(stderr, "Error: SystemParametersInfo(SPI_SETDESKWALLPAPER) failed.\n");
            exitCode = 1;
        } else {
            std::printf("Set desktop wallpaper: %s\n", live::WideToUtf8(fullOut).c_str());
        }
    }

    if (applyLockScreen) {
        std::string lockErr;
        if (!live::ApplyLockScreenImage(fullOut, &lockErr)) {
            std::fprintf(stderr, "Warning: Lock screen update failed: %s\n", lockErr.c_str());
            if (!applyWallpaper) exitCode = 1;
        } else {
            std::printf("Set lock screen image: %s\n", live::WideToUtf8(fullOut).c_str());
        }
    }

    CoUninitialize();
    return exitCode;
}
