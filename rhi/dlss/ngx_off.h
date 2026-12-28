// What the module still names of the NGX SDK when it is built without it (F4DLSS_OFF; rhi\build.ps1 with no DLSS SDK).
// Our own stand-ins, nothing taken from the SDK: two opaque types that are only ever null, and a result that is never a success.
#pragma once

struct NVSDK_NGX_Parameter;
struct NVSDK_NGX_Handle;
enum NVSDK_NGX_Result { NVSDK_NGX_Result_Fail };
