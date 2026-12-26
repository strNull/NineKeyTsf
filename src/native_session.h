#pragma once

#include <msctf.h>
#include "candidate_panel.h"

class InputStats;

class NativeSession {
public:
    explicit NativeSession(HMODULE module);
    bool Start(InputStats& stats);
    bool Editable(ITfContext* context, TfClientId client, ITfRange* previous = nullptr,
                  bool* continuous = nullptr) const;
    static LONG EditCaret(HWND window);
    bool AllowsLearning() const { return allowsLearning_; }
    static bool BackspaceStandardEdit(HWND window);
    enum class EditResult { UseTsf, Inserted, Rejected };
    static EditResult TryStandardEdit(HWND window, const std::wstring& text, bool direct);
    static bool SendNavigationKey(WORD vk);
    static bool CaretRect(ITfContext* context, TfClientId client, RECT& rect);

    RimeEngine engine;
    CandidatePanel panel;

private:
    std::wstring directory_;
    mutable bool allowsLearning_ = false;
};
