#include "candidate_panel.h"

#include <algorithm>
#include <commctrl.h>
#include <windowsx.h>

namespace {
constexpr UINT_PTR kFollowTimer = 1;

struct Colors {
    COLORREF gutter, surface, border, text, subtle, selected, selectedText, divider, caret;
};

Colors SurfaceColors(bool highContrast, bool dark) {
    if (highContrast)
        return {GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_WINDOWTEXT),
                GetSysColor(COLOR_WINDOWTEXT), GetSysColor(COLOR_WINDOWTEXT), GetSysColor(COLOR_HIGHLIGHT),
                GetSysColor(COLOR_HIGHLIGHTTEXT), GetSysColor(COLOR_WINDOWTEXT), GetSysColor(COLOR_WINDOWTEXT)};
    if (dark)
        return {RGB(25, 29, 33), RGB(32, 39, 45), RGB(69, 83, 91), RGB(237, 241, 244),
                RGB(175, 191, 197), RGB(115, 165, 255), RGB(10, 29, 63), RGB(58, 71, 77), RGB(105, 232, 195)};
    return {RGB(218, 226, 228), RGB(249, 252, 251), RGB(202, 215, 214), RGB(35, 49, 53),
            RGB(78, 103, 105), RGB(31, 81, 195), RGB(255, 255, 255), RGB(220, 230, 227), RGB(0, 123, 97)};
}

bool UsesDarkTheme() {
    DWORD light = 1, size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

UINT MonitorDpi(HMONITOR monitor, HWND owner) {
    using MonitorDpiFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    using WindowDpiFn = UINT(WINAPI*)(HWND);
    // Don't change the DPI-awareness context of an application hosting the TIP.
    static const auto windowDpi = reinterpret_cast<WindowDpiFn>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    UINT x = windowDpi ? windowDpi(owner) : 96, y = x;
    // Keep the system module mapped; the callback runs while this DLL is loaded.
    static const auto get = [] {
        HMODULE library = GetModuleHandleW(L"shcore.dll");
        if (!library) library = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return library ? reinterpret_cast<MonitorDpiFn>(GetProcAddress(library, "GetDpiForMonitor")) : nullptr;
    }();
    if (get) get(monitor, 0, &x, &y);
    return x ? x : 96;
}

int TextWidth(HDC dc, const std::wstring& text) {
    SIZE size = {};
    if (!text.empty()) GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    return size.cx;
}

void FillRounded(HDC dc, RECT bounds, int diameter, COLORREF fill, COLORREF edge) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, edge);
    const auto oldBrush = SelectObject(dc, brush);
    const auto oldPen = SelectObject(dc, pen);
    RoundRect(dc, bounds.left, bounds.top, bounds.right, bounds.bottom, diameter, diameter);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
}

}

RECT PlaceCandidateWindow(RECT caret, SIZE size, RECT work, int gap) {
    size.cx = std::min(size.cx, work.right - work.left);
    size.cy = std::min(size.cy, work.bottom - work.top);
    const LONG rightLimit = std::max(work.left, work.right - size.cx);
    const LONG bottomLimit = std::max(work.top, work.bottom - size.cy);
    const LONG x = std::max(work.left, std::min(caret.left, rightLimit));
    const LONG below = caret.bottom + gap, above = caret.top - gap - size.cy;
    const bool tryAbove = below > bottomLimit &&
        (above >= work.top || caret.top - work.top > work.bottom - caret.bottom);
    const LONG y = std::max(work.top, std::min(tryAbove ? above : below, bottomLimit));
    return {x, y, x + size.cx, y + size.cy};
}

CandidatePanel::~CandidatePanel() {
    if (IsWindow(window_)) DestroyWindow(window_);
    if (pinyinFont_) DeleteObject(pinyinFont_);
    if (chineseFont_) DeleteObject(chineseFont_);
}

void CandidatePanel::SetCaretHandler(std::function<void(size_t, size_t)> handler) {
    caretHandler_ = std::move(handler);
}

void CandidatePanel::SetAnchorProvider(std::function<bool(RECT&)> provider) {
    anchorProvider_ = std::move(provider);
}

void CandidatePanel::Hide() {
    if (IsWindow(window_)) {
        KillTimer(window_, kFollowTimer);
        ShowWindow(window_, SW_HIDE);
    }
    timer_ = false;
    heldWidth_ = 0;
    candidates_ = {};
}

void CandidatePanel::Attach(HWND owner) {
    if (owner == owner_ && IsWindow(window_)) return;
    if (IsWindow(window_)) DestroyWindow(window_);
    timer_ = false;
    heldWidth_ = 0;
    owner_ = owner;
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"",
                              WS_POPUP | SS_NOTIFY, 0, 0, 1, 1, owner, nullptr, nullptr, nullptr);
    if (window_ && !SetWindowSubclass(window_, PanelProc, 1, reinterpret_cast<DWORD_PTR>(this))) {
        DestroyWindow(window_);
        window_ = nullptr;
    }
}

int CandidatePanel::Px(int logical) const { return MulDiv(logical, dpi_ ? dpi_ : 96, 96); }

void CandidatePanel::SetFonts(UINT dpi) {
    if (dpi == dpi_) return;
    dpi_ = dpi;
    heldWidth_ = 0;
    if (pinyinFont_) DeleteObject(pinyinFont_);
    if (chineseFont_) DeleteObject(chineseFont_);
    pinyinFont_ = CreateFontW(-Px(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, FF_DONTCARE, L"Segoe UI");
    chineseFont_ = CreateFontW(-Px(17), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, FF_DONTCARE, L"Microsoft YaHei UI");
}

bool CandidatePanel::Anchor(RECT& caret) const {
    if (!IsWindow(owner_) || IsIconic(owner_) ||
        (requireForeground_ && GetForegroundWindow() != owner_)) return false;
    if (anchorProvider_ && anchorProvider_(caret)) return true;
    GUITHREADINFO gui = {sizeof(gui)};
    if (GetGUIThreadInfo(GetCurrentThreadId(), &gui) && gui.hwndCaret &&
        gui.rcCaret.bottom > gui.rcCaret.top &&
        (gui.hwndCaret == owner_ || IsChild(owner_, gui.hwndCaret))) {
        caret = gui.rcCaret;
        MapWindowPoints(gui.hwndCaret, nullptr, reinterpret_cast<POINT*>(&caret), 2);
        return true;
    }
    const HWND focus = GetFocus();
    RECT bounds = {};
    if (focus && (focus == owner_ || IsChild(owner_, focus)) && GetClientRect(focus, &bounds)) {
        POINT point = {bounds.left, bounds.bottom};
        if (!ClientToScreen(focus, &point)) return false;
        caret = {point.x, point.y, point.x, point.y};
        return true;
    }
    return false;
}

void CandidatePanel::Update(HWND owner, const Candidates& candidates) {
    if (!owner || (candidates.preedit.empty() && !candidates.codeCount)) {
        Hide();
        return;
    }
    Attach(owner);
    if (!window_) return;
    candidates_ = candidates;
    Relocate(true);
}

std::vector<CandidatePanel::Line> CandidatePanel::Wrap(
    HDC dc, const std::wstring& text, int width, int rows) {
    std::vector<Line> lines;
    size_t start = 0;
    while (start < text.size() && static_cast<int>(lines.size()) < rows) {
        const int remaining = static_cast<int>(text.size() - start);
        SIZE size = {};
        int fit = 0;
        GetTextExtentExPointW(dc, text.data() + start, remaining, width, &fit, nullptr, &size);
        const bool final = static_cast<int>(lines.size()) + 1 == rows && fit < remaining;
        if (final) {
            GetTextExtentExPointW(dc, text.data() + start, remaining, std::max(1, width - TextWidth(dc, L"…")),
                                  &fit, nullptr, &size);
        }
        if (fit < remaining && !final) {
            const auto space = text.rfind(L' ', start + fit);
            if (space != std::wstring::npos && space > start) fit = static_cast<int>(space - start);
        }
        if (fit > 0 && fit < remaining && IS_HIGH_SURROGATE(text[start + fit - 1])) --fit;
        if (!fit) fit = IS_HIGH_SURROGATE(text[start]) && remaining > 1 ? 2 : 1;
        auto line = text.substr(start, fit);
        if (final) line += L"…";
        lines.push_back({std::move(line), start});
        start += fit;
        while (start < text.size() && text[start] == L' ') ++start;
    }
    return lines;
}

void CandidatePanel::Layout(RECT work, UINT dpi) {
    SetFonts(dpi);
    HDC dc = GetDC(window_);
    if (!dc) return;
    if (!themeKnown_) {
        HIGHCONTRASTW contrast = {sizeof(contrast)};
        highContrast_ = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
                        (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
        dark_ = UsesDarkTheme();
        themeKnown_ = true;
    }
    const auto original = SelectObject(dc, chineseFont_ ? chineseFont_ : GetStockObject(DEFAULT_GUI_FONT));
    TEXTMETRICW metrics = {};
    GetTextMetricsW(dc, &metrics);
    chineseLine_ = metrics.tmHeight + Px(1);
    const int maxWidth = std::max(Px(60), std::min(Px(504), static_cast<int>(work.right - work.left - Px(8))));
    const int minWidth = std::min(maxWidth, Px(222));
    const int pad = Px(9), gap = Px(4), inset = Px(7), vertical = Px(4);
    const int indexWidth = candidates_.codeCount ? Px(14) : 0;
    int widest = 0;
    for (const auto& item : candidates_.items)
        widest = std::max(widest, TextWidth(dc, item));
    const int desired = std::min(maxWidth, std::max(minWidth, 2 * pad + 3 * gap +
                                                      4 * (std::min(widest, Px(103)) + 2 * inset + indexWidth)));
    heldWidth_ = std::min(maxWidth, std::max(heldWidth_, desired));
    const int width = heldWidth_;
    const int inner = width - 2 * pad;
    pinyin_.clear();
    chinese_.clear();

    SelectObject(dc, pinyinFont_ ? pinyinFont_ : GetStockObject(DEFAULT_GUI_FONT));
    GetTextMetricsW(dc, &metrics);
    pinyinLine_ = metrics.tmHeight + Px(2);
    int top = pad;
    const int headerRows = std::max(1, std::min(12, static_cast<int>(work.bottom - work.top) / (3 * pinyinLine_)));
    auto addChip = [&](const std::wstring& value, int x, int cellWidth, bool selected,
                       size_t codeOffset, size_t reading = SIZE_MAX) {
        Cell chip;
        chip.lines = Wrap(dc, value, std::max(1, cellWidth - 2 * inset), headerRows);
        chip.bounds = {x, top, x + cellWidth, top + static_cast<int>(chip.lines.size()) * pinyinLine_ + 2 * vertical};
        chip.selected = selected;
        chip.reading = reading;
        if (candidates_.codeCount) {
            size_t offset = codeOffset;
            for (const auto c : value) {
                chip.offsets.push_back(std::min(offset, candidates_.codeCount));
                if ((c >= L'a' && c <= L'z') || c == L'ü' || c == L'·') ++offset;
            }
            chip.offsets.push_back(std::min(offset, candidates_.codeCount));
        }
        pinyin_.push_back(std::move(chip));
    };
    if (candidates_.readingActive && candidates_.readingIndex >= candidates_.readings.size()) {
        // An incomplete edit can leave no pinyin spanning the caret. Keep the
        // raw-code positions editable in the same area without showing digits.
        addChip(std::wstring(candidates_.codeCount, L'·'), pad, inner, true, 0);
    } else if (!candidates_.readings.empty()) {
        const size_t active = candidates_.readingActive ? candidates_.readingIndex : 0;
        if (active < candidates_.readings.size()) {
            const auto chipWidth = [&](size_t i) { return TextWidth(dc, candidates_.readings[i].label) + 2 * inset; };
            const size_t first = active && chipWidth(active - 1) + gap + chipWidth(active) <= inner ? active - 1 : active;
            int x = pad;
            for (size_t i = first; i < candidates_.readings.size(); ++i) {
                const int available = width - pad - x;
                const int needed = chipWidth(i);
                if (i != active && needed > available) break;
                const auto& reading = candidates_.readings[i];
                addChip(reading.label, x, std::min(needed, available),
                        candidates_.readingActive && i == active, reading.codeOffset, i);
                x += needed + gap;
            }
        }
    } else if (candidates_.items.empty() && candidates_.codeCount) {
        addChip(L"暂无候选 · 退格修改 / Esc 重输", pad, inner, false, candidates_.codeCount);
    }
    for (const auto& chip : pinyin_) top = std::max(top, static_cast<int>(chip.bounds.bottom));
    if (!pinyin_.empty() && !candidates_.items.empty()) top += Px(7);

    SelectObject(dc, chineseFont_ ? chineseFont_ : GetStockObject(DEFAULT_GUI_FONT));
    const bool showPage = !candidates_.notice.empty() || candidates_.page != 0 || !candidates_.lastPage;
    const int footerHeight = showPage ? pinyinLine_ + Px(6) : 0;
    const int rowCount = static_cast<int>((candidates_.items.size() + kCandidateColumns - 1) / kCandidateColumns);
    const int budget = std::max(1, static_cast<int>(work.bottom - work.top) - top - pad -
                               footerHeight - gap - 4 * vertical);
    const int rowLines = std::max(1, budget / (std::max(1, rowCount) * chineseLine_));
    const int columnArea = inner - 3 * gap;
    for (size_t row = 0; row * kCandidateColumns < candidates_.items.size(); ++row) {
        const size_t first = row * kCandidateColumns;
        const auto begin = chinese_.size();
        int bottom = top;
        for (size_t column = 0; column < kCandidateColumns && first + column < candidates_.items.size(); ++column) {
            const size_t index = first + column;
            const int x = pad + static_cast<int>(column) * gap + MulDiv(columnArea, static_cast<int>(column), 4);
            const int right = pad + static_cast<int>(column) * gap + MulDiv(columnArea, static_cast<int>(column + 1), 4);
            Cell cell;
            cell.lines = Wrap(dc, candidates_.items[index],
                              std::max(1, right - x - 2 * inset - indexWidth), rowLines);
            if (indexWidth) cell.number = static_cast<wchar_t>(L'1' + index);
            cell.bounds = {x, top, right, top};
            cell.selected = !candidates_.readingActive && candidates_.highlighted == index;
            bottom = std::max(bottom, top + static_cast<int>(cell.lines.size()) * chineseLine_ + 2 * vertical);
            chinese_.push_back(std::move(cell));
        }
        for (size_t i = begin; i < chinese_.size(); ++i) chinese_[i].bounds.bottom = bottom;
        top = bottom + gap;
    }
    page_.clear();
    if (showPage) {
        page_ = L"第 " + std::to_wstring(candidates_.page + 1) + L" 页";
        if (!candidates_.lastPage) page_ += L"  ›";
        if (!candidates_.notice.empty()) page_ = candidates_.notice;
        footer_ = {pad, top, width - pad, top + pinyinLine_};
        top += footerHeight;
    }
    const SIZE newSize = {width, top + pad};
    if (newSize.cx != size_.cx || newSize.cy != size_.cy) {
        HRGN region = CreateRoundRectRgn(0, 0, newSize.cx + 1, newSize.cy + 1, Px(16), Px(16));
        if (region && !SetWindowRgn(window_, region, FALSE)) DeleteObject(region);
    }
    size_ = newSize;
    SelectObject(dc, original);
    ReleaseDC(window_, dc);
}

void CandidatePanel::Relocate(bool repaint) {
    RECT caret = {};
    if (!Anchor(caret)) {
        Hide();
        return;
    }
    const auto monitor = MonitorFromRect(&caret, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info = {sizeof(info)};
    if (!GetMonitorInfoW(monitor, &info)) {
        Hide();
        return;
    }
    const RECT work = info.rcWork;
    const UINT dpi = MonitorDpi(monitor, owner_);
    const int workWidth = work.right - work.left, workHeight = work.bottom - work.top;
    if (repaint || dpi != dpi_ || workWidth != layoutWorkWidth_ || workHeight != layoutWorkHeight_) {
        Layout(work, dpi);
        layoutWorkWidth_ = workWidth;
        layoutWorkHeight_ = workHeight;
        repaint = true;
    }
    const auto bounds = PlaceCandidateWindow(caret, size_, work, Px(5));
    RECT current = {};
    GetWindowRect(window_, &current);
    if (!IsWindowVisible(window_) || !EqualRect(&current, &bounds))
        SetWindowPos(window_, HWND_TOP, bounds.left, bounds.top,
                     bounds.right - bounds.left, bounds.bottom - bounds.top,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (repaint) InvalidateRect(window_, nullptr, FALSE);
    if (!timer_) timer_ = SetTimer(window_, kFollowTimer, 85, nullptr) != 0;
}

void CandidatePanel::Paint(HDC destination) const {
    if (!destination || !size_.cx || !size_.cy) return;
    HDC memory = CreateCompatibleDC(destination);
    HBITMAP bitmap = memory ? CreateCompatibleBitmap(destination, size_.cx, size_.cy) : nullptr;
    HDC dc = bitmap ? memory : destination;
    const auto oldBitmap = bitmap ? SelectObject(memory, bitmap) : nullptr;
    const auto colors = SurfaceColors(highContrast_, dark_);
    RECT canvas = {0, 0, size_.cx, size_.cy};
    // An inset soft edge avoids a dependency on layered-window compositing.
    const auto gutter = CreateSolidBrush(colors.gutter);
    FillRect(dc, &canvas, gutter);
    DeleteObject(gutter);
    InflateRect(&canvas, -Px(1), -Px(1));
    FillRounded(dc, canvas, Px(15), colors.surface, colors.border);
    SetBkMode(dc, TRANSPARENT);

    const auto paintCells = [&](const std::vector<Cell>& cells, HGDIOBJ font, int lineHeight, COLORREF plain) {
        const auto previous = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
        for (const auto& cell : cells) {
            if (cell.selected)
                FillRounded(dc, cell.bounds, Px(9), colors.selected, colors.selected);
            int y = cell.bounds.top + (cell.bounds.bottom - cell.bounds.top -
                                      static_cast<int>(cell.lines.size()) * lineHeight) / 2;
            int x = cell.bounds.left + Px(7);
            if (cell.number) {
                const auto candidateFont = SelectObject(dc, pinyinFont_ ? pinyinFont_ : GetStockObject(DEFAULT_GUI_FONT));
                SetTextColor(dc, cell.selected ? colors.selectedText : colors.subtle);
                ExtTextOutW(dc, x, y + Px(2), ETO_CLIPPED, &cell.bounds, &cell.number, 1, nullptr);
                SelectObject(dc, candidateFont);
                x += Px(14);
            }
            SetTextColor(dc, cell.selected ? colors.selectedText : plain);
            for (const auto& line : cell.lines) {
                ExtTextOutW(dc, x, y, ETO_CLIPPED, &cell.bounds, line.text.c_str(),
                            static_cast<UINT>(line.text.size()), nullptr);
                y += lineHeight;
            }
        }
        SelectObject(dc, previous);
    };
    paintCells(pinyin_, pinyinFont_, pinyinLine_, colors.subtle);
    if (!pinyin_.empty() && !chinese_.empty()) {
        const LONG y = chinese_.front().bounds.top - Px(4);
        const RECT divider = {Px(10), y, size_.cx - Px(10), y + Px(1)};
        const auto brush = CreateSolidBrush(colors.divider);
        FillRect(dc, &divider, brush);
        DeleteObject(brush);
    }
    paintCells(chinese_, chineseFont_, chineseLine_, colors.text);
    const auto font = SelectObject(dc, pinyinFont_ ? pinyinFont_ : GetStockObject(DEFAULT_GUI_FONT));
    const auto active = std::find_if(pinyin_.begin(), pinyin_.end(), [](const Cell& chip) {
        return chip.selected && !chip.offsets.empty();
    });
    if (active != pinyin_.end()) {
        const auto& chip = *active;
        const auto after = std::upper_bound(chip.offsets.begin(), chip.offsets.end(), candidates_.codeCaret);
        const size_t caret = after == chip.offsets.begin() ? 0 : after - chip.offsets.begin() - 1;
        int y = chip.bounds.top + Px(4);
        for (size_t i = 0; i < chip.lines.size(); ++i) {
            const auto& line = chip.lines[i];
            const size_t limit = i + 1 < chip.lines.size() ? chip.lines[i + 1].offset : SIZE_MAX;
            if (caret < limit) {
                const size_t count = caret > line.offset ? caret - line.offset : 0;
                const LONG x = std::min(chip.bounds.right - Px(2), chip.bounds.left + Px(count ? 7 : 5) +
                    TextWidth(dc, line.text.substr(0, count)));
                const RECT cursor = {x, y, x + Px(2), y + pinyinLine_ - Px(1)};
                const auto brush = CreateSolidBrush(chip.selected ? colors.selectedText : colors.caret);
                FillRect(dc, &cursor, brush);
                DeleteObject(brush);
                break;
            }
            y += pinyinLine_;
        }
    }
    if (!page_.empty()) {
        SetTextColor(dc, colors.subtle);
        RECT text = footer_;
        DrawTextW(dc, page_.c_str(), static_cast<int>(page_.size()), &text,
                  DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, font);
    if (bitmap) {
        BitBlt(destination, 0, 0, size_.cx, size_.cy, dc, 0, 0, SRCCOPY);
        SelectObject(memory, oldBitmap);
        DeleteObject(bitmap);
    }
    if (memory) DeleteDC(memory);
}

void CandidatePanel::Click(POINT point) const {
    if (!caretHandler_) return;
    for (const auto& chip : pinyin_) {
        if (chip.offsets.empty() || !PtInRect(&chip.bounds, point) || chip.lines.empty()) continue;
        const size_t row = std::min(chip.lines.size() - 1,
            static_cast<size_t>(std::max(0L, point.y - chip.bounds.top - Px(4)) / pinyinLine_));
        const auto& line = chip.lines[row];
        HDC dc = GetDC(window_);
        if (!dc) return;
        const auto font = SelectObject(dc, pinyinFont_ ? pinyinFont_ : GetStockObject(DEFAULT_GUI_FONT));
        int fit = 0;
        SIZE size = {};
        const int x = std::max(0L, point.x - chip.bounds.left - Px(7));
        if (!line.text.empty())
            GetTextExtentExPointW(dc, line.text.c_str(), static_cast<int>(line.text.size()), x,
                                  &fit, nullptr, &size);
        SelectObject(dc, font);
        ReleaseDC(window_, dc);
        caretHandler_(chip.offsets[std::min(chip.offsets.size() - 1, line.offset + fit)], chip.reading);
        return;
    }
}

LRESULT CALLBACK CandidatePanel::PanelProc(HWND window, UINT message, WPARAM wParam,
                                          LPARAM lParam, UINT_PTR id, DWORD_PTR data) {
    auto* panel = reinterpret_cast<CandidatePanel*>(data);
    switch (message) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT paint = {};
        HDC dc = BeginPaint(window, &paint);
        panel->Paint(dc);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_PRINT:
    case WM_PRINTCLIENT:
        panel->Paint(reinterpret_cast<HDC>(wParam));
        return 0;
    case WM_TIMER:
        if (wParam != kFollowTimer) break;
        panel->Relocate(false);
        return 0;
    case WM_SETTINGCHANGE:
        panel->themeKnown_ = false;
        if (IsWindowVisible(window)) panel->Relocate(true);
        break;
    case WM_LBUTTONDOWN:
        panel->Click({GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
        return 0;
    case WM_NCDESTROY:
        KillTimer(window, kFollowTimer);
        RemoveWindowSubclass(window, PanelProc, id);
        break;
    }
    return DefSubclassProc(window, message, wParam, lParam);
}
