#ifndef FANCY_MEDIA_SESSION_ABI_H
#define FANCY_MEDIA_SESSION_ABI_H

#include <windows.foundation.h>
#ifndef __MINGW32__
#include <windows.media.control.h>
#endif
typedef __FIAsyncOperation_1_boolean BoolOperation;

/* C names for Windows.Media.Control (UniversalApiContract v7). MinGW ships
 * Windows.Foundation but lacks windows.media.control.h. Its declarations below
 * match the prefixes of the immutable WinRT interfaces in the Windows SDK's
 * windows.media.control.idl. Unused methods occupy their original ABI slots. */
typedef __x_ABI_CWindows_CFoundation_CTimeSpan MediaTimeSpan;
typedef __x_ABI_CWindows_CFoundation_CDateTime MediaDateTime;

#ifndef __MINGW32__
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionManagerStatics ManagerFactory;
typedef __FIAsyncOperation_1_Windows__CMedia__CControl__CGlobalSystemMediaTransportControlsSessionManager ManagerOperation;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionManager SessionManager;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSession MediaSession;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionPlaybackControls MediaControls;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionPlaybackInfo PlaybackInfo;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionTimelineProperties Timeline;
typedef __x_ABI_CWindows_CMedia_CControl_CGlobalSystemMediaTransportControlsSessionPlaybackStatus PlaybackStatus;
typedef __FIReference_1_double OptionalRate;
#else
typedef struct ManagerFactory ManagerFactory;
typedef struct ManagerOperation ManagerOperation;
typedef struct SessionManager SessionManager;
typedef struct MediaSession MediaSession;
typedef struct MediaControls MediaControls;
typedef struct PlaybackInfo PlaybackInfo;
typedef struct Timeline Timeline;
typedef struct OptionalRate OptionalRate;
typedef int PlaybackStatus;
typedef void (STDMETHODCALLTYPE *UnusedMediaMethod)(void);

struct ManagerFactory { const struct {
    IInspectableVtbl base;
    HRESULT (STDMETHODCALLTYPE *RequestAsync)(ManagerFactory *, ManagerOperation **);
} *lpVtbl; };
struct ManagerOperation { const struct {
    IInspectableVtbl base;
    UnusedMediaMethod put_Completed, get_Completed;
    HRESULT (STDMETHODCALLTYPE *GetResults)(ManagerOperation *, SessionManager **);
} *lpVtbl; };
struct SessionManager { const struct {
    IInspectableVtbl base;
    HRESULT (STDMETHODCALLTYPE *GetCurrentSession)(SessionManager *, MediaSession **);
} *lpVtbl; };
struct MediaSession { const struct {
    IInspectableVtbl base;
    UnusedMediaMethod get_SourceAppUserModelId, TryGetMediaPropertiesAsync;
    HRESULT (STDMETHODCALLTYPE *GetTimelineProperties)(MediaSession *, Timeline **);
    HRESULT (STDMETHODCALLTYPE *GetPlaybackInfo)(MediaSession *, PlaybackInfo **);
    UnusedMediaMethod play_through_shuffle[14];
    HRESULT (STDMETHODCALLTYPE *TryChangePlaybackPositionAsync)(MediaSession *, INT64, BoolOperation **);
} *lpVtbl; };
struct MediaControls { const struct {
    IInspectableVtbl base;
    UnusedMediaMethod play_through_playback_rate[14];
    HRESULT (STDMETHODCALLTYPE *get_IsPlaybackPositionEnabled)(MediaControls *, boolean *);
} *lpVtbl; };
struct PlaybackInfo { const struct {
    IInspectableVtbl base;
    HRESULT (STDMETHODCALLTYPE *get_Controls)(PlaybackInfo *, MediaControls **);
    HRESULT (STDMETHODCALLTYPE *get_PlaybackStatus)(PlaybackInfo *, PlaybackStatus *);
    UnusedMediaMethod get_PlaybackType, get_AutoRepeatMode;
    HRESULT (STDMETHODCALLTYPE *get_PlaybackRate)(PlaybackInfo *, OptionalRate **);
} *lpVtbl; };
struct OptionalRate { const struct {
    IInspectableVtbl base;
    HRESULT (STDMETHODCALLTYPE *get_Value)(OptionalRate *, double *);
} *lpVtbl; };
struct Timeline { const struct {
    IInspectableVtbl base;
    UnusedMediaMethod get_StartTime, get_EndTime;
    HRESULT (STDMETHODCALLTYPE *get_MinSeekTime)(Timeline *, MediaTimeSpan *);
    HRESULT (STDMETHODCALLTYPE *get_MaxSeekTime)(Timeline *, MediaTimeSpan *);
    HRESULT (STDMETHODCALLTYPE *get_Position)(Timeline *, MediaTimeSpan *);
    HRESULT (STDMETHODCALLTYPE *get_LastUpdatedTime)(Timeline *, MediaDateTime *);
} *lpVtbl; };
#endif
#endif
