#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <roapi.h>
#include <winstring.h>
#include <asyncinfo.h>
#include <math.h>
#include "media_seek.h"
#include "media_session_abi.h"

static const IID manager_factory_id = {0x2050c4ee, 0x11a0, 0x57de, {0xae,0xd7,0xc9,0x7c,0x70,0x33,0x82,0x45}};
static const wchar_t manager_class[] = L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager";
enum { PLAYING = 4, TICKS_PER_SECOND = 10000000 };
static PTP_WORK work;
static SRWLOCK seek_lock = SRWLOCK_INIT;

static void release(void *object) {
    if (object) IUnknown_Release((IUnknown *)object);
}

/* Only the on-demand MTA worker waits for the player's asynchronous replies. */
static BOOL completed(void *operation) {
    IAsyncInfo *info = NULL;
    if (FAILED(IUnknown_QueryInterface((IUnknown *)operation, &IID_IAsyncInfo, (void **)&info))) return FALSE;
    AsyncStatus status = Started;
    ULONGLONG deadline = GetTickCount64() + 2000;
    while (SUCCEEDED(IAsyncInfo_get_Status(info, &status)) && status == Started) {
        if (GetTickCount64() >= deadline) { IAsyncInfo_Cancel(info); break; }
        Sleep(10);
    }
    release(info);
    return status == Completed;
}

static MediaSession *current_session(void) {
    HSTRING name = NULL;
    ManagerFactory *factory = NULL;
    ManagerOperation *request = NULL;
    SessionManager *manager = NULL;
    MediaSession *session = NULL;
    if (SUCCEEDED(WindowsCreateString(manager_class, ARRAYSIZE(manager_class) - 1, &name)) &&
        SUCCEEDED(RoGetActivationFactory(name, &manager_factory_id, (void **)&factory)) &&
        SUCCEEDED(factory->lpVtbl->RequestAsync(factory, &request)) && completed(request) &&
        SUCCEEDED(request->lpVtbl->GetResults(request, &manager)) && manager)
        manager->lpVtbl->GetCurrentSession(manager, &session);
    release(manager);
    release(request);
    release(factory);
    WindowsDeleteString(name);
    return session;
}

static BOOL seek_enabled(PlaybackInfo *info) {
    MediaControls *controls = NULL;
    boolean enabled = FALSE;
    if (SUCCEEDED(info->lpVtbl->get_Controls(info, &controls)) && controls) {
        controls->lpVtbl->get_IsPlaybackPositionEnabled(controls, &enabled);
        release(controls);
    }
    return enabled;
}

static double playback_rate(PlaybackInfo *info) {
    OptionalRate *rate = NULL;
    double value = 1.0;
    if (SUCCEEDED(info->lpVtbl->get_PlaybackRate(info, &rate)) && rate) {
        if (FAILED(rate->lpVtbl->get_Value(rate, &value)) || !isfinite(value)) value = 1.0;
        release(rate);
    }
    return value;
}

static BOOL rewind_target(Timeline *timeline, PlaybackInfo *info, INT64 *target) {
    MediaTimeSpan low, high, position;
    PlaybackStatus status;
    if (FAILED(timeline->lpVtbl->get_MinSeekTime(timeline, &low)) ||
        FAILED(timeline->lpVtbl->get_MaxSeekTime(timeline, &high)) || high.Duration <= low.Duration ||
        FAILED(timeline->lpVtbl->get_Position(timeline, &position)) ||
        FAILED(info->lpVtbl->get_PlaybackStatus(info, &status))) return FALSE;

    double current = (double)position.Duration;
    if (status == (PlaybackStatus)PLAYING) {
        /* Position is accurate at LastUpdatedTime, which may be minutes old. */
        MediaDateTime updated;
        if (FAILED(timeline->lpVtbl->get_LastUpdatedTime(timeline, &updated))) return FALSE;
        FILETIME clock;
        GetSystemTimeAsFileTime(&clock);
        ULARGE_INTEGER now = {.LowPart = clock.dwLowDateTime, .HighPart = clock.dwHighDateTime};
        if (updated.UniversalTime > 0 && (INT64)now.QuadPart > updated.UniversalTime)
            current += (double)((INT64)now.QuadPart - updated.UniversalTime) * playback_rate(info);
    }
    if (current > (double)high.Duration) current = (double)high.Duration;
    current -= 10.0 * TICKS_PER_SECOND;
    *target = current <= (double)low.Duration ? low.Duration : (INT64)current;
    return TRUE;
}

static void rewind_session(MediaSession *session) {
    PlaybackInfo *info = NULL;
    Timeline *timeline = NULL;
    BoolOperation *seek = NULL;
    INT64 target;
    if (SUCCEEDED(session->lpVtbl->GetPlaybackInfo(session, &info)) && info && seek_enabled(info) &&
        SUCCEEDED(session->lpVtbl->GetTimelineProperties(session, &timeline)) && timeline &&
        rewind_target(timeline, info, &target) &&
        SUCCEEDED(session->lpVtbl->TryChangePlaybackPositionAsync(session, target, &seek)) && completed(seek)) {
        boolean accepted;
        seek->lpVtbl->GetResults(seek, &accepted);
    }
    release(seek);
    release(timeline);
    release(info);
}

static void CALLBACK rewind_work(PTP_CALLBACK_INSTANCE instance, void *context, PTP_WORK item) {
    (void)instance; (void)context; (void)item;
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return;
    AcquireSRWLockExclusive(&seek_lock);
    MediaSession *session = current_session();
    if (session) rewind_session(session);
    release(session);
    ReleaseSRWLockExclusive(&seek_lock);
    RoUninitialize();
}

void media_seek_back(void) {
    if (!work) work = CreateThreadpoolWork(rewind_work, NULL, NULL);
    if (work) SubmitThreadpoolWork(work);
}
void media_seek_stop(void) {
    if (!work) return;
    WaitForThreadpoolWorkCallbacks(work, TRUE);
    CloseThreadpoolWork(work);
    work = NULL;
}
