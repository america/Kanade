#pragma once

#include <memory>
#include <mutex>
#include <string>

#include "KanadeSession.h"

namespace kanade_win {

std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& w);

class KanadeEngineHost {
public:
    static KanadeEngineHost& Instance();

    bool EnsureInitialized();
    kanade::SessionOutput ProcessKey(const kanade::KeyInput& input);
    void Reset();
    void SetSensitive(bool sensitive);
    bool IsComposingOrCandidates();

private:
    KanadeEngineHost() = default;
    ~KanadeEngineHost() = default;

    struct Impl;
    std::mutex mu_;
    std::unique_ptr<Impl> impl_;
    bool attempted_ = false;
};

}  // namespace kanade_win
