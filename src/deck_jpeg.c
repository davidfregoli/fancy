#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <initguid.h>
#include <wincodec.h>
#include "deck_jpeg.h"
#include "deck_strip.h"

static IWICImagingFactory *factory;

static void release(void *object) {
    if (object) IUnknown_Release((IUnknown *)object);
}

BOOL deck_jpeg_open(void) {
    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) return FALSE;
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                   &IID_IWICImagingFactory, (void **)&factory))) return TRUE;
    CoUninitialize();
    return FALSE;
}

static BOOL set_quality(IPropertyBag2 *options) {
    PROPBAG2 name = {0};
    name.pstrName = L"ImageQuality";
    VARIANT value = {0};
    value.vt = VT_R4;
    value.fltVal = 0.9f;
    return SUCCEEDED(IPropertyBag2_Write(options, 1, &name, &value));
}

DWORD deck_jpeg_encode(BYTE *bgr, BYTE *out, DWORD capacity) {
    IWICStream *stream = NULL;
    IWICBitmapEncoder *encoder = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    IPropertyBag2 *options = NULL;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    LARGE_INTEGER start = {0};
    ULARGE_INTEGER end = {0};
    BOOL ok = SUCCEEDED(IWICImagingFactory_CreateStream(factory, &stream)) &&
              SUCCEEDED(IWICStream_InitializeFromMemory(stream, out, capacity)) &&
              SUCCEEDED(IWICImagingFactory_CreateEncoder(factory, &GUID_ContainerFormatJpeg, NULL, &encoder)) &&
              SUCCEEDED(IWICBitmapEncoder_Initialize(encoder, (IStream *)stream, WICBitmapEncoderNoCache)) &&
              SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(encoder, &frame, &options)) &&
              set_quality(options) &&
              SUCCEEDED(IWICBitmapFrameEncode_Initialize(frame, options)) &&
              SUCCEEDED(IWICBitmapFrameEncode_SetSize(frame, STRIP_WIDTH, STRIP_HEIGHT)) &&
              SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(frame, &format)) &&
              IsEqualGUID(&format, &GUID_WICPixelFormat24bppBGR) &&
              SUCCEEDED(IWICBitmapFrameEncode_WritePixels(frame, STRIP_HEIGHT, STRIP_STRIDE, STRIP_PIXEL_BYTES, bgr)) &&
              SUCCEEDED(IWICBitmapFrameEncode_Commit(frame)) &&
              SUCCEEDED(IWICBitmapEncoder_Commit(encoder)) &&
              SUCCEEDED(IWICStream_Seek(stream, start, STREAM_SEEK_CUR, &end));
    release(options);
    release(frame);
    release(encoder);
    release(stream);
    return ok ? (DWORD)end.QuadPart : 0;
}

void deck_jpeg_close(void) {
    release(factory);
    factory = NULL;
    CoUninitialize();
}
