#pragma once

#include <msctf.h>
#include <cstdio>
#include "candidate_panel.h"

class NativeSession {
public:
    explicit NativeSession(HMODULE module);
    ~NativeSession();
    bool Start();
    bool Editable(ITfContext* context, TfClientId client) const;
    bool AllowsLearning() const { return allowsLearning_; }
    static bool BackspaceStandardEdit(HWND window);
    static bool InsertStandardEdit(HWND window, const std::wstring& text);
    static bool SendNavigationKey(WORD vk);
    static bool CaretRect(ITfContext* context, TfClientId client, RECT& rect);

    RimeEngine engine;
    CandidatePanel panel;
    FILE* log = nullptr;

private:
    std::wstring directory_;
    std::wstring nativeDirectory_;
    std::wstring profileDirectory_;
    mutable bool allowsLearning_ = false;
};
