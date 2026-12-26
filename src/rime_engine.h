#pragma once

#include <windows.h>
#include <functional>
#include <string>
#include <vector>
#include <rime_api.h>

constexpr size_t kCandidateColumns = 4;
constexpr size_t kCandidatePageSize = 8;

struct PinyinReading {
    std::wstring label;
    std::string spelling;
    size_t codeOffset;

    size_t CodeEnd() const {
        size_t end = codeOffset;
        for (const char letter : spelling) if (letter != ' ') ++end;
        return end;
    }
};

struct Candidates {
    std::wstring preedit;
    std::vector<std::wstring> items;
    size_t highlighted = 0;
    size_t page = 0;
    bool lastPage = true;
    std::wstring initialLetters;
    std::vector<PinyinReading> readings;
    size_t readingIndex = 0;
    bool readingActive = false;
    size_t codeCaret = 0;
    size_t codeCount = 0;
    bool readingsExpanded = false;
    std::wstring notice;
};

class RimeEngine {
public:
    ~RimeEngine();
    bool Start();
    bool StartPrepared(const std::wstring& root, const std::wstring& userData, bool sharedLearning = false);
    bool Key(int key, const std::wstring& preceding = {});
    bool EditCode(size_t offset, char insertion);
    void EraseLastCode();
    void Clear();
    void LoadCandidates(Candidates& candidates);
    std::vector<PinyinReading> LoadReadings(bool browse);
    bool PreviewReading(const PinyinReading& reading);
    void CommitReadingPreview();
    void CancelReadingPreview();
    bool HasReadingPreview() const { return !readingBaseInput_.empty(); }
    bool ConstrainReading(const PinyinReading& reading);
    bool Select(size_t index);
    bool Confirm(size_t index, bool learn, const std::function<bool(const std::wstring&)>& write,
                 std::wstring* nextContext = nullptr);
    void Highlight(size_t index);
    bool GoToPage(size_t page);
    std::wstring TakeCommit();

private:
    bool ApplyReading(const PinyinReading& reading, bool preview);
    size_t ActiveInputStart(const std::string& input) const;
    bool Start(const std::wstring& library, const char* shared, const char* user,
                const char* prebuilt, bool deploy);
    bool OpenSession();
    void CloseSession();
    struct Choice {
        std::string input;
        size_t index = 0;
    };
    Choice CurrentChoice(size_t index, size_t* highlighted = nullptr);
    bool SelectChoice(const Choice& choice);
    std::wstring ReadCommit();
    bool ReplayChoices(const std::vector<Choice>& choices, bool learn);
    RimeApi* api_ = nullptr;
    RimeSessionId session_ = 0;
    RimeSessionId readingSession_ = 0;
    std::wstring learningLockPath_;
    std::wstring aliasDictionaryPath_;
    HANDLE learningLock_ = INVALID_HANDLE_VALUE;
    bool selectedPrefix_ = false;
    unsigned long long inputGeneration_ = 0;
    std::string readingBaseInput_;
    std::vector<Choice> chosenSegments_;
};
