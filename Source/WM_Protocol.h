#pragma once

#include <stdint.h>
#include <stdbool.h>

#define WM_CREATE_WINDOW        1
#define WM_DESTROY_WINDOW       2
#define WM_SET_WINDOW_RECT      3
#define WM_SHOW_WINDOW          4
#define WM_RAISE_WINDOW         6
#define WM_SET_FOCUS            8

#define WM_SET_WINDOW_SYSTEM   15
#define WM_SUBSCRIBE_INPUT     30
#define WM_GET_WINDOW_RECT     40
#define WM_SHOW_NOTIFICATION   80
#define WM_GET_BACKING_STORE  100
#define WM_DAMAGE             102
#define WM_SET_WINDOW_SURFACE_OPAQUE 112

#define WM_SET_WINDOW_TITLE   113

#define WM_SET_WINDOW_CLOSE_POLICY 114

#define WM_GET_CONTENT_RECT   116

#define WM_SET_WINDOW_PARENT  117
#define WM_PARENT_MODAL       0x1u
#define WM_PARENT_FIXED_SIZE  0x2u

#define WM_KEYBOARD_EVENT      20
#define WM_MOUSE_EVENT         21
#define WM_WINDOW_CREATED      41
#define WM_WINDOW_DESTROYED    42
#define WM_WINDOW_RESIZED      44
#define WM_BACKING_STORE_READY 101

#define WM_CLOSE_REQUESTED    115

#define WM_STATUS_OK             0
#define WM_STATUS_INVALID_ARG  (-22)
#define WM_STATUS_NOT_FOUND    (-2)
#define WM_STATUS_DENIED       (-13)
#define WM_STATUS_UNSUPPORTED  (-95)

typedef struct {
    uint32_t type;
    uint32_t request_id;
    uint32_t window_id;
} wm_msg_header_t;

typedef struct {
    wm_msg_header_t header;
    uint32_t width;
    uint32_t height;
} wm_window_resized_t;

typedef struct {
    wm_msg_header_t header;
    uint32_t parent_id;
    uint32_t flags;
} wm_set_parent_t;

#define WM_SET_TITLE_MAX 128u
typedef struct {
    wm_msg_header_t header;
    char title[WM_SET_TITLE_MAX];
} wm_set_title_t;

typedef struct {
    wm_msg_header_t header;
    int32_t status;
    int32_t shared_memory_handle;
    uint32_t width;
    uint32_t height;
    uint32_t size_bytes;
} wm_backing_store_response_t;
