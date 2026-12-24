#pragma once

#include <windows.h>
#include <functional>
#include "rime_engine.h"

RECT PlaceCandidateWindow(RECT caret, SIZE size, RECT work, int gap);

class CandidatePanel {
public:
    explicit CandidatePanel(bool requireForeground = true) : requireForeground_(requireForeground) {}
    ~CandidatePanel();
    void SetCaretHandler(std::function<void(size_t, size_t)> handler);
    void SetAnchorProvider(std::function<bool(RECT&)> provider);
    void Update(HWND owner, const Candidates& candidates);
    void Hide();

private:
    struct Line {
        std::wstring text;
        size_t offset;
    };
    struct Cell {
        RECT bounds = {};
        std::vector<Line> lines;
        std::vector<size_t> offsets;
        bool selected = false;
        wchar_t number = 0;
        size_t reading = SIZE_MAX;
    };

    void Attach(HWND owner);
    bool Anchor(RECT& caret) const;
    void Relocate(bool repaint);
    void Layout(RECT work, UINT dpi);
    void Paint(HDC destination) const;
    void Click(POINT point) const;
    void SetFonts(UINT dpi);
    int Px(int logical) const;
    static std::vector<Line> Wrap(HDC, const std::wstring&, int width, int rows);
    static LRESULT CALLBACK PanelProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    HFONT pinyinFont_ = nullptr;
    HFONT chineseFont_ = nullptr;
    UINT dpi_ = 0;
    int pinyinLine_ = 0;
    int chineseLine_ = 0;
    int heldWidth_ = 0;
    int layoutWorkWidth_ = 0;
    int layoutWorkHeight_ = 0;
    bool timer_ = false;
    bool highContrast_ = false;
    bool dark_ = false;
    bool themeKnown_ = false;
    bool requireForeground_ = true;
    SIZE size_ = {};
    Candidates candidates_;
    std::vector<Cell> pinyin_;
    std::vector<Cell> chinese_;
    std::wstring page_;
    RECT footer_ = {};
    std::function<void(size_t, size_t)> caretHandler_;
    std::function<bool(RECT&)> anchorProvider_;
};
