#pragma once

// Vista progress bar states, hidden by the SDK headers at 0x0501. XP ignores the message.
#ifndef PBM_SETSTATE
#define PBM_SETSTATE (WM_USER + 16)
#endif
#ifndef PBST_ERROR
#define PBST_ERROR 0x0002
#endif
