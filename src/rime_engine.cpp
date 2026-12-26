#include <windows.h>
#include <algorithm>
#include <cstring>
#include <mutex>
#include <set>
#include "rime_engine.h"

namespace {
std::mutex rimeLock;
unsigned rimeUsers = 0;
HMODULE rimeModule = nullptr;
const char kPhoneCode[] = "22233344455566677778889999";
const char kInitialGroupCodes[] = "!@#$%^&*";  // In digit order, as in the schema.

bool PhoneDigit(int ch) { return ch >= '2' && ch <= '9'; }
bool InitialLetter(char ch) { return ch >= 'a' && ch <= 'z'; }

bool UpperSpelling(char ch) { return ch >= 'A' && ch <= 'Z'; }

bool EnsureNineKeySchema(RimeApi* api, RimeSessionId session) {
    // create_session already loads the default schema. Re-selecting it
    // tears down the translator and reopens the dictionary on each word.
    const char schema[] = "nine_key_probe";
    char current[128] = {};
    if (api->get_current_schema(session, current, sizeof(current)) &&
        std::strcmp(current, schema) == 0) return true;
    return api->select_schema(session, schema) != False;
}

char InitialPhoneDigit(char token) {
    if (InitialLetter(token)) return kPhoneCode[token - 'a'];
    const auto group = token ? std::strchr(kInitialGroupCodes, token) : nullptr;
    return group ? static_cast<char>('2' + (group - kInitialGroupCodes)) : '\0';
}

bool ConstrainedInput(const std::string& input, const std::string& spelling,
                      std::string& result, bool& complete) {
    size_t pos = 0;
    result.clear();
    bool syllableStart = true;
    for (const char letter : spelling) {
        if (letter == ' ' && !syllableStart) {
            syllableStart = true;
            result += '\'';
            if (pos < input.size() && input[pos] == '\'') ++pos;
            continue;
        }
        if (letter < 'a' || letter > 'z' || pos >= input.size()) return false;
        const char upper = static_cast<char>(letter - 'a' + 'A');
        if (input[pos] != upper && input[pos] != kPhoneCode[letter - 'a']) return false;
        // A syllable cut must not split an already confirmed letter sequence.
        if (syllableStart && pos && UpperSpelling(input[pos]) && UpperSpelling(input[pos - 1]))
            return false;
        result += upper;
        ++pos;
        syllableStart = false;
    }
    if (syllableStart) return false;
    if (pos < input.size() && UpperSpelling(input[pos]) && UpperSpelling(input[pos - 1]))
        return false;
    if (pos < input.size() && input[pos] == '\'') ++pos;
    complete = pos == input.size();
    if (!complete) {
        result += '\'';
        result.append(input, pos, std::string::npos);
    }
    return true;
}

std::wstring FromUtf8(const char* text) {
    if (!text || !*text) return {};
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
    if (!count) return {};
    std::wstring result(count, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, &result[0], count);
    result.pop_back();
    return result;
}

std::string ToUtf8(const std::wstring& path) {
    const auto count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path.c_str(), -1,
                                           nullptr, 0, nullptr, nullptr);
    if (!count) return {};
    std::string text(count, '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path.c_str(), -1,
                        &text[0], count, nullptr, nullptr);
    text.pop_back();
    return text;
}
}

RimeEngine::~RimeEngine() {
    std::lock_guard<std::mutex> lock(rimeLock);
    CloseSession();
    if (api_ && --rimeUsers == 0) {
        api_->finalize();
        FreeLibrary(rimeModule);
        rimeModule = nullptr;
    }
}

bool RimeEngine::Start() {
    wchar_t directory[MAX_PATH];
    const DWORD length = GetCurrentDirectoryW(ARRAYSIZE(directory), directory);
    return length && length < ARRAYSIZE(directory) &&
           Start(std::wstring(directory) + L"\\rime.dll", "shared", "user", nullptr, true);
}

bool RimeEngine::StartPrepared(const std::wstring& root, const std::wstring& userData, bool sharedLearning) {
    if (api_) return true;
    const auto shared = ToUtf8(root + L"\\shared");
    const auto user = ToUtf8(userData);
    const auto prebuilt = ToUtf8(root + L"\\user\\build");
    if (sharedLearning) {
        learningLockPath_ = userData + L"\\composition.lock";
        aliasDictionaryPath_ = userData + L"\\nine_key_alias.userdb";
    }
    return !shared.empty() && !user.empty() && !prebuilt.empty() &&
           Start(root + L"\\rime.dll", shared.c_str(), user.c_str(), prebuilt.c_str(), false);
}

bool RimeEngine::Start(const std::wstring& library, const char* shared, const char* user,
                       const char* prebuilt, bool deploy) {
    std::lock_guard<std::mutex> lock(rimeLock);
    if (api_) return session_ || !learningLockPath_.empty();
    RIME_STRUCT(RimeTraits, traits);
    traits.shared_data_dir = shared;
    traits.user_data_dir = user;
    traits.prebuilt_data_dir = prebuilt;
    traits.log_dir = "";
    traits.min_log_level = RIME_LOG_ERROR;
    if (!rimeModule) rimeModule = LoadLibraryExW(library.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!rimeModule) return false;
    const auto getApi = reinterpret_cast<decltype(&rime_get_api)>(
        GetProcAddress(rimeModule, "rime_get_api"));
    if (!getApi || !(api_ = getApi())) {
        if (!rimeUsers) {
            FreeLibrary(rimeModule);
            rimeModule = nullptr;
        }
        return false;
    }
    if (rimeUsers++ == 0) {
        api_->setup(&traits);
        api_->initialize(&traits);
        if (deploy) {
            if (api_->start_maintenance(True)) api_->join_maintenance_thread();
            if (!api_->deploy_schema("shared/nine_key_probe.schema.yaml")) return false;
        }
    }
    return !learningLockPath_.empty() || OpenSession();
}

bool RimeEngine::OpenSession() {
    if (session_) return true;
    if (!api_) return false;
    if (!learningLockPath_.empty()) {
        learningLock_ = CreateFileW(learningLockPath_.c_str(), GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
        if (learningLock_ == INVALID_HANDLE_VALUE) return false;
        OVERLAPPED lock = {};
        if (!LockFileEx(learningLock_, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &lock)) {
            CloseHandle(learningLock_);
            learningLock_ = INVALID_HANDLE_VALUE;
            return false;
        }
    }
    session_ = api_->create_session();
    if (session_ && EnsureNineKeySchema(api_, session_)) {
        // Read learned candidates normally, but never learn a selection
        // before the application accepts it. Changing an option with an
        // active menu forces Rime to translate that segment again.
        api_->set_option(session_, "private_mode", True);
        if (!learningLockPath_.empty()) api_->set_option(session_, "nine_key_profile", True);
        // Check under composition.lock. Don't create a second LevelDB just
        // because someone typed three digits or cancelled a composition.
        if (!aliasDictionaryPath_.empty() &&
            GetFileAttributesW(aliasDictionaryPath_.c_str()) != INVALID_FILE_ATTRIBUTES)
            api_->set_option(session_, "nine_key_has_aliases", True);
        return true;
    }
    CloseSession();
    return false;
}

void RimeEngine::CloseSession() {
    if (readingSession_) api_->destroy_session(readingSession_);
    if (session_) api_->destroy_session(session_);
    readingSession_ = session_ = 0;
    selectedPrefix_ = false;
    readingBaseInput_.clear();
    chosenSegments_.clear();
    // Destroy the sessions before closing the lease: librime commits its
    // pending user dictionary transaction during dictionary destruction.
    if (learningLock_ != INVALID_HANDLE_VALUE) {
        OVERLAPPED lock = {};
        UnlockFileEx(learningLock_, 0, 1, 0, &lock);
        CloseHandle(learningLock_);
        learningLock_ = INVALID_HANDLE_VALUE;
    }
}

bool RimeEngine::Key(int key, const std::wstring& preceding) {
    std::lock_guard<std::mutex> lock(rimeLock);
    if (!OpenSession()) return false;
    ++inputGeneration_;
    readingBaseInput_.clear();
    const char* raw = api_->get_input(session_);
    if (raw && PhoneDigit(key)) {
        if (!*raw) {
            // Erasing the last digit can leave a live session. Always
            // overwrite its one-composition hint, even when starting empty.
            api_->set_property(session_, "nine_key_left", ToUtf8(preceding).c_str());
            const char first[] = {kInitialGroupCodes[key - '2'], '\0'};
            return api_->set_input(session_, first) != False;
        }
        if (!raw[1]) {
            const char first = InitialPhoneDigit(*raw);
            if (first) {
                const char lead = InitialLetter(*raw) ? static_cast<char>(*raw - 'a' + 'A') : first;
                const char input[] = {lead, static_cast<char>(key), '\0'};
                return api_->set_input(session_, input) != False;
            }
        }
    }
    if (raw && *raw && PhoneDigit(key) && UpperSpelling(raw[std::strlen(raw) - 1])) {
        std::string input(raw);
        input += '\'';
        input += static_cast<char>(key);
        return api_->set_input(session_, input.c_str()) != False;
    }
    return api_->process_key(session_, key, 0) != False;
}

bool RimeEngine::EditCode(size_t offset, char insertion) {
    std::lock_guard<std::mutex> lock(rimeLock);
    // Validate against the original digits locally. Delete at the end of a
    // preview must leave the visible menu and the next commit in agreement.
    const char* raw = readingBaseInput_.empty() ? api_->get_input(session_) : readingBaseInput_.c_str();
    if (!raw) return false;
    std::string input(raw);
    const bool extendInitial = input.size() == 1 && InitialLetter(input.front()) && offset == 1 && insertion;
    if (extendInitial) {
        input.front() = static_cast<char>(input.front() - 'a' + 'A');
    } else if (input.size() == 1) {
        const char first = InitialPhoneDigit(input.front());
        if (first) input.front() = first;
    }
    size_t at = 0;
    while (at < input.size() && offset) {
        if (input[at] != '\'') --offset;
        ++at;
    }
    if (at < input.size() && input[at] == '\'') ++at;
    if (offset || (!insertion && at >= input.size())) return false;
    ++inputGeneration_;
    // A caller can also restart via an insertion into a now empty code.
    if (input.empty()) api_->set_property(session_, "nine_key_left", "");

    const bool rightLocked = at < input.size() && UpperSpelling(input[at]);
    const bool leftLocked = at && UpperSpelling(input[at - 1]);
    if (rightLocked && (!insertion || leftLocked)) {
        // Only the syllable being edited becomes ambiguous again.
        size_t begin = at;
        while (begin && UpperSpelling(input[begin - 1])) --begin;
        for (size_t i = begin; i < input.size() && UpperSpelling(input[i]); ++i)
            input[i] = kPhoneCode[input[i] - 'A'];
    }
    if (insertion) {
        if (extendInitial) input += insertion;
        else if (rightLocked && !leftLocked) input.insert(at, std::string{insertion, '\''});
        else if (leftLocked && !rightLocked) input.insert(at, std::string{'\'', insertion});
        else input.insert(at, 1, insertion);
    } else {
        input.erase(at, 1);
    }
    input.erase(std::unique(input.begin(), input.end(), [](char a, char b) {
        return a == '\'' && b == '\'';
    }), input.end());
    if (!input.empty() && input.front() == '\'') input.erase(0, 1);
    if (!input.empty() && input.back() == '\'') input.pop_back();
    if (input.size() == 1 && UpperSpelling(input.front()) && PhoneDigit(raw[1]) && !selectedPrefix_)
        input.front() = static_cast<char>(input.front() - 'A' + 'a');
    if (input.size() == 1 && PhoneDigit(input.front()) && !selectedPrefix_)
        input.front() = kInitialGroupCodes[input.front() - '2'];

    if (selectedPrefix_ || input.empty()) api_->clear_composition(session_);
    selectedPrefix_ = false;
    readingBaseInput_.clear();
    chosenSegments_.clear();
    return input.empty() || api_->set_input(session_, input.c_str()) != False;
}

void RimeEngine::EraseLastCode() {
    std::lock_guard<std::mutex> lock(rimeLock);
    if (!readingBaseInput_.empty()) {
        api_->set_input(session_, readingBaseInput_.c_str());
        readingBaseInput_.clear();
    }
    const char* raw = api_->get_input(session_);
    if (!raw || !*raw) return;
    std::string input(raw);
    if (input.back() == '\'') input.pop_back();
    if (input.empty()) {
        api_->clear_composition(session_);
        selectedPrefix_ = false;
        chosenSegments_.clear();
        return;
    }
    const bool shortenedLock = UpperSpelling(input.back());
    input.pop_back();
    if (shortenedLock) {
        for (size_t i = input.size(); i && UpperSpelling(input[i - 1]); --i)
            input[i - 1] = kPhoneCode[input[i - 1] - 'A'];
    }
    if (!input.empty() && input.back() == '\'') input.pop_back();
    if (input.size() == 1 && !selectedPrefix_) {
        if (PhoneDigit(input.front())) input.front() = kInitialGroupCodes[input.front() - '2'];
        else if (UpperSpelling(input.front()) && PhoneDigit(raw[1]))
            input.front() = static_cast<char>(input.front() - 'A' + 'a');
    }
    if (input.empty()) {
        api_->clear_composition(session_);
        selectedPrefix_ = false;
        chosenSegments_.clear();
    }
    else api_->set_input(session_, input.c_str());
}

void RimeEngine::Clear() {
    std::lock_guard<std::mutex> lock(rimeLock);
    ++inputGeneration_;
    if (!learningLockPath_.empty()) CloseSession();
    else if (session_) api_->clear_composition(session_);
    selectedPrefix_ = false;
    readingBaseInput_.clear();
    chosenSegments_.clear();
}

void RimeEngine::LoadCandidates(Candidates& candidates) {
    std::lock_guard<std::mutex> lock(rimeLock);
    candidates = {};
    if (!session_) return;
    const char* raw = api_->get_input(session_);
    if (raw && *raw) {
        candidates.codeCount = std::count_if(raw, raw + std::strlen(raw), [](char ch) { return ch != '\''; });
        const char digit = !raw[1] ? InitialPhoneDigit(*raw) : '\0';
        if (digit && !InitialLetter(*raw)) {
            for (size_t i = 0; kPhoneCode[i]; ++i) {
                if (kPhoneCode[i] == digit) candidates.initialLetters += static_cast<wchar_t>(L'a' + i);
            }
        }
    }
    RIME_STRUCT(RimeContext, context);
    if (!api_->get_context(session_, &context)) return;
    candidates.preedit = FromUtf8(context.composition.preedit);
    if (raw && *raw && !raw[1] && InitialPhoneDigit(*raw)) {
        candidates.preedit = InitialLetter(*raw) ? std::wstring(1, *raw) : candidates.initialLetters;
    }
    for (int i = 0; i < context.menu.num_candidates; ++i) {
        candidates.items.push_back(FromUtf8(context.menu.candidates[i].text));
    }
    candidates.highlighted = context.menu.highlighted_candidate_index;
    if (!candidates.items.empty()) {
        candidates.page = context.menu.page_no;
        candidates.lastPage = context.menu.is_last_page != False;
    }
    api_->free_context(&context);
}

size_t RimeEngine::ActiveInputStart(const std::string& input) const {
    if (!selectedPrefix_) return 0;
    RIME_STRUCT(RimeContext, context);
    if (!api_->get_context(session_, &context)) return std::string::npos;
    const auto& composition = context.composition;
    size_t start = std::string::npos;
    if (composition.preedit && composition.sel_start > 0 &&
        composition.sel_start < composition.length && context.menu.num_candidates > 0) {
        // Rime renders the converted prefix as Chinese, but the active suffix
        // still uses the raw input, with optional spaces between syllables.
        size_t raw = input.size();
        size_t display = composition.length;
        bool matches = true;
        while (display > static_cast<size_t>(composition.sel_start)) {
            const char ch = composition.preedit[--display];
            if (ch == ' ' || ch == '\'') continue;
            while (raw && input[raw - 1] == '\'') --raw;
            if (!raw || input[raw - 1] != ch) {
                matches = false;
                break;
            }
            --raw;
        }
        if (matches && raw > 0 && raw < input.size()) start = raw;
    }
    api_->free_context(&context);
    return start;
}

std::vector<PinyinReading> RimeEngine::LoadReadings(bool browse) {
    std::lock_guard<std::mutex> lock(rimeLock);
    const char* raw = api_->get_input(session_);
    if (!raw || !*raw) return {};
    const char initialDigit = !raw[1] ? InitialPhoneDigit(*raw) : '\0';
    if (initialDigit) {
        std::vector<PinyinReading> initials;
        if (InitialLetter(*raw)) {
            initials.push_back({std::wstring(1, *raw), std::string(1, *raw), 0});
        } else {
            for (char letter = 'a'; letter <= 'z'; ++letter) {
                if (kPhoneCode[letter - 'a'] != initialDigit) continue;
                initials.push_back({std::wstring(1, letter), std::string(1, letter), 0});
            }
        }
        return initials;
    }
    const std::string fullInput(raw);
    const size_t start = ActiveInputStart(fullInput);
    if (start == std::string::npos) return {};
    const auto input = fullInput.substr(start);
    const size_t codeOffset = std::count_if(fullInput.begin(), fullInput.begin() + start,
                                            [](char ch) { return ch != '\''; });
    std::string locked;
    for (const char ch : input) {
        if (UpperSpelling(ch)) locked += static_cast<char>(ch - 'A' + 'a');
        else if (ch == '\'') locked += ' ';
        else break;
    }
    if (!locked.empty() && locked.back() == ' ') locked.pop_back();

    std::vector<PinyinReading> groups[3];
    std::set<std::string> seen;
    const auto add = [&](const std::string& spelling, bool single) {
        std::string constrained;
        bool complete = false;
        if (!ConstrainedInput(input, spelling, constrained, complete) ||
            !seen.insert(spelling).second) return;
        auto label = FromUtf8(spelling.c_str());
        std::replace(label.begin(), label.end(), L'v', L'ü');
        groups[complete ? 0 : (single ? 2 : 1)].push_back({std::move(label), spelling, codeOffset});
    };
    const auto collect = [&](RimeSessionId session, size_t limit, bool suffixOnly) {
        RimeCandidateListIterator it = {};
        if (!api_->candidate_list_begin(session, &it)) return;
        for (size_t i = 0; i < limit && api_->candidate_list_next(&it); ++i) {
            const char* comment = it.candidate.comment;
            if (!comment || !*comment) continue;
            const std::string spelling(comment);
            const bool single = spelling.find(' ') == std::string::npos;
            if (suffixOnly && !single) continue;
            if (suffixOnly && !locked.empty()) add(locked + ' ' + spelling, false);
            else add(spelling, single);
        }
        api_->candidate_list_end(&it);
    };

    collect(session_, browse ? 96 : kCandidatePageSize, false);
    // A long run of homophones can hide single-syllable prefixes. Ask Rime
    // itself about short prefixes only when the user chooses to browse.
    const size_t firstDigit = input.find_first_of("23456789");
    if (browse && firstDigit != std::string::npos && firstDigit + 1 < input.size() &&
        input.find_first_not_of("23456789", firstDigit) == std::string::npos) {
        if (!readingSession_) {
            readingSession_ = api_->create_session();
            if (readingSession_ && !EnsureNineKeySchema(api_, readingSession_)) {
                api_->destroy_session(readingSession_);
                readingSession_ = 0;
            }
        }
        if (readingSession_) {
            api_->set_option(readingSession_, "private_mode", True);
            constexpr size_t kLongestLunaSyllable = 6;
            for (size_t n = std::min(kLongestLunaSyllable, input.size() - firstDigit - 1); n > 0; --n) {
                if (api_->set_input(readingSession_, input.substr(firstDigit, n).c_str()))
                    collect(readingSession_, 16, true);
            }
            api_->clear_composition(readingSession_);
        }
    }
    if (seen.empty() && !locked.empty()) add(locked, locked.find(' ') == std::string::npos);
    auto result = std::move(groups[0]);
    for (size_t group = 1; group < 3; ++group)
        result.insert(result.end(), groups[group].begin(), groups[group].end());
    return result;
}

bool RimeEngine::PreviewReading(const PinyinReading& reading) {
    return ApplyReading(reading, true);
}

bool RimeEngine::ApplyReading(const PinyinReading& reading, bool preview) {
    std::lock_guard<std::mutex> lock(rimeLock);
    const char* raw = api_->get_input(session_);
    if (!raw || !*raw) return false;
    const std::string current(raw);
    const std::string base = readingBaseInput_.empty() ? current : readingBaseInput_;
    std::string input;
    const char initialDigit = base.size() == 1 ? InitialPhoneDigit(base.front()) : '\0';
    if (initialDigit) {
        if (reading.spelling.size() != 1 || !InitialLetter(reading.spelling.front()) ||
            kPhoneCode[reading.spelling.front() - 'a'] != initialDigit)
            return false;
        input = reading.spelling;
    } else {
        // Rime displays the current preview (e.g. GUO), while the next
        // reading must still be checked against the original digits (486).
        const size_t start = ActiveInputStart(current);
        if (start >= base.size() || base.compare(0, start, current, 0, start) != 0) return false;
        bool complete = false;
        if (!ConstrainedInput(base.substr(start), reading.spelling, input, complete)) return false;
        input.insert(0, base, 0, start);
    }
    size_t previousHighlight = 0;
    CurrentChoice(0, &previousHighlight);
    if (!api_->set_input(session_, input.c_str())) return false;
    api_->highlight_candidate(session_, 0);
    RIME_STRUCT(RimeContext, context);
    if (api_->get_context(session_, &context)) {
        const bool available = context.menu.num_candidates > 0;
        api_->free_context(&context);
        if (available) {
            if (preview) readingBaseInput_ = base;
            else readingBaseInput_.clear();
            return true;
        }
    }
    api_->set_input(session_, current.c_str());
    api_->highlight_candidate(session_, previousHighlight);
    return false;
}

void RimeEngine::CommitReadingPreview() {
    std::lock_guard<std::mutex> lock(rimeLock);
    readingBaseInput_.clear();
}

void RimeEngine::CancelReadingPreview() {
    std::lock_guard<std::mutex> lock(rimeLock);
    if (readingBaseInput_.empty()) return;
    api_->set_input(session_, readingBaseInput_.c_str());
    api_->highlight_candidate(session_, 0);
    readingBaseInput_.clear();
}

bool RimeEngine::ConstrainReading(const PinyinReading& reading) {
    return ApplyReading(reading, false);
}

bool RimeEngine::Select(size_t index) {
    std::lock_guard<std::mutex> lock(rimeLock);
    readingBaseInput_.clear();
    return SelectChoice(CurrentChoice(index));
}

RimeEngine::Choice RimeEngine::CurrentChoice(size_t index, size_t* highlighted) {
    Choice choice;
    if (!session_) return choice;
    RIME_STRUCT(RimeContext, context);
    if (!api_->get_context(session_, &context)) return choice;
    if (index < static_cast<size_t>(context.menu.num_candidates)) {
        const char* raw = api_->get_input(session_);
        if (raw) choice.input = raw;
        const auto pageStart = context.menu.page_no * kCandidatePageSize;
        choice.index = pageStart + index;
        if (highlighted) *highlighted = pageStart + context.menu.highlighted_candidate_index;
    }
    api_->free_context(&context);
    return choice;
}

bool RimeEngine::SelectChoice(const Choice& choice) {
    if (choice.input.empty() || !api_->select_candidate(session_, choice.index)) return false;
    const char* remaining = api_->get_input(session_);
    selectedPrefix_ = remaining && *remaining;
    if (selectedPrefix_) chosenSegments_.push_back(choice);
    return true;
}

bool RimeEngine::ReplayChoices(const std::vector<Choice>& choices, bool learn) {
    api_->clear_composition(session_);
    // Only a verified learning replay may leave private mode. Confirm
    // destroys that session before returning, even on a replay failure.
    if (learn) api_->set_option(session_, "private_mode", False);
    for (const auto& choice : choices) {
        if (!api_->set_input(session_, choice.input.c_str()) ||
            !api_->select_candidate(session_, choice.index)) return false;
    }
    return true;
}

bool RimeEngine::Confirm(size_t index, bool learn, const std::function<bool(const std::wstring&)>& write,
                         std::wstring* nextContext) {
    std::unique_lock<std::mutex> lock(rimeLock);
    if (nextContext) nextContext->clear();
    size_t highlighted = 0;
    const auto choice = CurrentChoice(index, &highlighted);
    if (choice.input.empty()) return false;
    const auto original = session_;
    const auto generation = inputGeneration_;
    const auto preview = readingBaseInput_;
    auto prefix = chosenSegments_;
    const auto restore = [&]() {
        // Selecting a complete candidate consumes the input. Restore the
        // pre-existing segments privately, never the newly attempted choice.
        const bool replayed = ReplayChoices(prefix, false);
        if (!ReadCommit().empty() || !replayed || !api_->set_input(session_, choice.input.c_str())) {
            // If the old segments no longer resolve, keep at least the codes.
            api_->clear_composition(session_);
            prefix.clear();
            api_->set_input(session_, choice.input.c_str());
        }
        chosenSegments_ = std::move(prefix);
        selectedPrefix_ = !chosenSegments_.empty();
        readingBaseInput_ = preview;
        api_->highlight_candidate(session_, highlighted);
        return false;
    };

    if (!SelectChoice(choice)) return false;
    readingBaseInput_.clear();
    const auto text = ReadCommit();
    if (text.empty() && selectedPrefix_) return false;
    if (text.empty() || selectedPrefix_) return restore();
    chosenSegments_.clear();

    // Calling the application can re-enter the TIP, including a focus change
    // that cancels the composition without changing the Rime session ID.
    lock.unlock();
    const bool accepted = write(text);
    lock.lock();
    if (session_ != original || inputGeneration_ != generation) return accepted;
    if (!accepted) return restore();
    bool verified = learningLockPath_.empty();
    if (!learningLockPath_.empty()) {
        // Verify the full reconstructed conversion privately, then allow Rime
        // to learn it only after the application has accepted identical text.
        if (learn) {
            prefix.push_back(choice);
            if (ReplayChoices(prefix, false) && ReadCommit() == text) {
                // Only this verified replay may add personal abbreviations.
                // CloseSession immediately below discards the permission.
                api_->set_option(session_, "nine_key_learn", True);
                verified = ReplayChoices(prefix, true);
            }
        }
        CloseSession();
    }
    if (verified && learn && nextContext && std::all_of(text.begin(), text.end(), [](wchar_t ch) {
            return (ch >= 0x3400 && ch <= 0x4dbf) || (ch >= 0x4e00 && ch <= 0x9fff);
        })) {
        *nextContext = text.substr(text.size() > 4 ? text.size() - 4 : 0);
    }
    return true;
}

void RimeEngine::Highlight(size_t index) {
    std::lock_guard<std::mutex> lock(rimeLock);
    api_->highlight_candidate_on_current_page(session_, index);
}

bool RimeEngine::GoToPage(size_t page) {
    std::lock_guard<std::mutex> lock(rimeLock);
    return api_->highlight_candidate(session_, page * kCandidatePageSize) != False;
}

std::wstring RimeEngine::TakeCommit() {
    std::lock_guard<std::mutex> lock(rimeLock);
    auto text = ReadCommit();
    if (!text.empty() && !learningLockPath_.empty()) CloseSession();
    return text;
}

std::wstring RimeEngine::ReadCommit() {
    RIME_STRUCT(RimeCommit, commit);
    if (!api_->get_commit(session_, &commit)) return {};
    auto text = FromUtf8(commit.text);
    api_->free_commit(&commit);
    return text;
}
