#include "KanadeEngineHost.h"

#include <windows.h>
#include <filesystem>
#include <string>

#include "ConversionEngine.h"
#include "Dictionary.h"
#include "KanadeGuids.h"
#include "LearningStore.h"
#include "MozcData.h"
#include "RomajiConverter.h"
#include "SegmentedConverter.h"
#include "SentenceConverter.h"
#include "Suggester.h"

namespace kanade_win {

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
}

struct KanadeEngineHost::Impl {
    Impl(const std::string& skkPath, const std::string& mozcDir, const std::string& learningPath)
        : dictionary(skkPath),
          learning(),
          mozcError(),
          mozcData(mozcDir.empty() ? nullptr : MozcData::Load(mozcDir, &mozcError)),
          sentenceConverter(mozcData ? std::make_unique<MozcSentenceConverter>(*mozcData, &dictionary) : nullptr),
          conversionEngine(dictionary, &learning, sentenceConverter.get()),
          romajiConverter(),
          segmentedConverter(conversionEngine, &learning, sentenceConverter.get(),
                             mozcData ? mozcData->boundaryRules() : nullptr, romajiConverter),
          suggester(&learning, &dictionary, mozcData.get(),
                    mozcData ? sentenceConverter.get() : nullptr, romajiConverter) {
        if (!learningPath.empty()) {
            learning.Load(learningPath);
        }
        session = std::make_unique<kanade::KanadeSession>(
            romajiConverter, segmentedConverter, dictionary, &learning, learningPath, &suggester);
    }

    Dictionary dictionary;
    LearningStore learning;
    std::string mozcError;
    std::unique_ptr<MozcData> mozcData;
    std::unique_ptr<MozcSentenceConverter> sentenceConverter;
    ConversionEngine conversionEngine;
    RomajiConverter romajiConverter;
    SegmentedConverter segmentedConverter;
    Suggester suggester;
    std::unique_ptr<kanade::KanadeSession> session;
};

KanadeEngineHost& KanadeEngineHost::Instance() {
    static KanadeEngineHost host;
    return host;
}

bool KanadeEngineHost::EnsureInitialized() {
    std::lock_guard<std::mutex> lock(mu_);
    if (impl_) return true;
    if (attempted_) return false;
    attempted_ = true;

    try {
        wchar_t modulePath[MAX_PATH] = {};
        DWORD n = GetModuleFileNameW(g_hInst, modulePath, MAX_PATH);
        if (n == 0 || n >= MAX_PATH) return false;

        std::filesystem::path dllDir = std::filesystem::path(modulePath).parent_path();
        std::filesystem::path dictDir = dllDir / L"dict";
        std::filesystem::path skkPath = dictDir / L"SKK-JISYO.L";
        if (!std::filesystem::exists(skkPath)) {
            return false;
        }

        std::string learningPath;
        wchar_t localAppData[MAX_PATH] = {};
        DWORD envLen = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
        if (envLen > 0 && envLen < MAX_PATH) {
            std::filesystem::path userDir = std::filesystem::path(localAppData) / L"Kanade";
            std::error_code ec;
            std::filesystem::create_directories(userDir, ec);
            if (!ec) {
                learningPath = WideToUtf8((userDir / L"learning.txt").wstring());
            }
        }

        impl_ = std::make_unique<Impl>(
            WideToUtf8(skkPath.wstring()),
            WideToUtf8(dictDir.wstring()),
            learningPath);
        return impl_ && impl_->session;
    } catch (...) {
        impl_.reset();
        return false;
    }
}

kanade::SessionOutput KanadeEngineHost::ProcessKey(const kanade::KeyInput& input) {
    if (!EnsureInitialized()) {
        return {};
    }
    std::lock_guard<std::mutex> lock(mu_);
    return impl_->session->ProcessKey(input);
}

void KanadeEngineHost::Reset() {
    std::lock_guard<std::mutex> lock(mu_);
    if (impl_ && impl_->session) {
        impl_->session->Reset();
    }
}

void KanadeEngineHost::SetSensitive(bool sensitive) {
    std::lock_guard<std::mutex> lock(mu_);
    if (impl_ && impl_->session) {
        impl_->session->SetSensitive(sensitive);
    }
}

bool KanadeEngineHost::IsComposingOrCandidates() {
    std::lock_guard<std::mutex> lock(mu_);
    if (!impl_ || !impl_->session) return false;
    return impl_->session->mode() != InputMode::Idle;
}

}  // namespace kanade_win
