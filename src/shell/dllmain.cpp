#include "ime_common.h"
#include "candidate_window.h"
#include "suggestion_window.h"
#include "mode_badge_window.h"
#include "text_service.h"

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = hInst;
        DisableThreadLibraryCalls(hInst);
        if (!CandidateWindow::RegisterWindowClass(hInst)) {
            return FALSE;
        }
        if (!SuggestionWindow::RegisterWindowClass(hInst)) {
            return FALSE;
        }
        if (!ModeBadgeWindow::RegisterWindowClass(hInst)) {
            return FALSE;
        }
        if (!TextService::RegisterMessageWindowClass(hInst)) {
            return FALSE;
        }
    }
    return TRUE;
}