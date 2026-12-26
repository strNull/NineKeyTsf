#pragma once

#include <msctf.h>
#include "candidate_panel.h"

class NativeSession {
public:
    explicit NativeSession(HMODULE module);
    bool Start();
    bool Editable(ITfContext* context, TfClientId client) const;
    bool AllowsLearning() const { return allowsLearning_; }
    static bool BackspaceStandardEdit(HWND window);
    static bool InsertStandardEdit(HWND window, const std::wstring& text);
    static bool SendNavigationKey(WORD vk);
    static bool CaretRect(ITfContext* context, TfClientId client, RECT& rect);

    RimeEngine engine;
    CandidatePanel panel;

private:
    std::wstring directory_;
    mutable bool allowsLearning_ = false;
};
