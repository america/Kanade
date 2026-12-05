#import "KanadeBridge.h"

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "ConversionEngine.h"
#include "Dictionary.h"
#include "KanadeSession.h"
#include "KeyDispatch.h"
#include "LearningStore.h"
#include "MozcData.h"
#include "RomajiConverter.h"
#include "SegmentedConverter.h"
#include "SentenceConverter.h"
#include "Suggester.h"

namespace {

struct Engine {
    Engine(const std::string &dictionaryPath, const std::string &mozcDataDir)
        : dictionary(dictionaryPath),
          learning(),
          mozcError(),
          mozcData(mozcDataDir.empty()
                       ? nullptr
                       : MozcData::Load(mozcDataDir, &mozcError)),
          sentenceConverter(mozcData
                                ? std::make_unique<MozcSentenceConverter>(*mozcData, &dictionary)
                                : nullptr),
          conversionEngine(dictionary, &learning, sentenceConverter.get()),
          romajiConverter(),
          segmentedConverter(conversionEngine, &learning,
                             sentenceConverter.get(),
                             mozcData ? mozcData->boundaryRules() : nullptr,
                             romajiConverter),
          suggester(&learning, &dictionary, mozcData.get(),
                    mozcData ? sentenceConverter.get() : nullptr,
                    romajiConverter) {}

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

std::unique_ptr<Engine> g_engine;

NSString *ToNSString(const std::string &s) {
    NSString *ns = [[NSString alloc] initWithBytes:s.data()
                                            length:s.size()
                                          encoding:NSUTF8StringEncoding];
    return ns ?: @"";
}

KanadeOutput *ToKanadeOutput(const kanade::SessionOutput &out) {
    KanadeOutput *res = [[KanadeOutput alloc] init];
    res.consumed = out.consumed;
    res.committed = ToNSString(out.committed);
    res.preedit = ToNSString(out.preedit);
    res.cursorByte = static_cast<NSInteger>(out.cursorByte);

    NSMutableArray<NSString *> *segs = [NSMutableArray arrayWithCapacity:out.segments.size()];
    NSInteger focused = -1;
    for (size_t i = 0; i < out.segments.size(); ++i) {
        [segs addObject:ToNSString(out.segments[i].text)];
        if (out.segments[i].focused) {
            focused = static_cast<NSInteger>(i);
        }
    }
    res.segments = segs;
    res.focusedSegment = focused;

    NSMutableArray<NSString *> *cands = [NSMutableArray arrayWithCapacity:out.candidates.size()];
    for (const auto &c : out.candidates) {
        [cands addObject:ToNSString(c)];
    }
    res.candidates = cands;
    res.selectedIndex = out.selectedIndex;
    res.totalCandidates = out.totalCandidates;
    res.positionText = ToNSString(out.positionText);

    NSMutableArray<NSString *> *sugs = [NSMutableArray arrayWithCapacity:out.suggestions.size()];
    for (const auto &s : out.suggestions) {
        [sugs addObject:ToNSString(s)];
    }
    res.suggestions = sugs;
    return res;
}

KanadeOutput *EmptyOutput() {
    KanadeOutput *res = [[KanadeOutput alloc] init];
    res.consumed = NO;
    res.committed = @"";
    res.preedit = @"";
    res.cursorByte = 0;
    res.segments = @[];
    res.focusedSegment = -1;
    res.candidates = @[];
    res.selectedIndex = -1;
    res.totalCandidates = 0;
    res.positionText = @"";
    res.suggestions = @[];
    return res;
}

}  // namespace

@implementation KanadeOutput
@end

@implementation KanadeBridge

+ (BOOL)initializeWithDictionaryPath:(NSString *)dictionaryPath
                         userDataDir:(NSString *)userDataDir
                         mozcDataDir:(nullable NSString *)mozcDataDir {
    try {
        std::string dict = dictionaryPath ? dictionaryPath.UTF8String : "";
        std::string userDir = userDataDir ? userDataDir.UTF8String : "";
        std::string mozc = mozcDataDir ? mozcDataDir.UTF8String : "";

        auto engine = std::make_unique<Engine>(dict, mozc);
        std::string learningPath;
        if (!userDir.empty()) {
            learningPath = userDir + "/learning.tsv";
            engine->learning.Load(learningPath);
        }
        engine->session = std::make_unique<kanade::KanadeSession>(
            engine->romajiConverter,
            engine->segmentedConverter,
            engine->dictionary,
            &engine->learning,
            learningPath,
            &engine->suggester);
        g_engine = std::move(engine);
        return YES;
    } catch (const std::exception &e) {
        NSLog(@"KanadeBridge init failed: %s", e.what());
        return NO;
    } catch (...) {
        NSLog(@"KanadeBridge init failed: unknown error");
        return NO;
    }
}

+ (void)reset {
    if (g_engine && g_engine->session) {
        g_engine->session->Reset();
    }
}

+ (void)setSensitive:(BOOL)sensitive {
    if (g_engine && g_engine->session) {
        g_engine->session->SetSensitive(sensitive ? true : false);
    }
}

+ (KanadeOutput *)processKeyWithKind:(KanadeKeyKind)kind
                                text:(nullable NSString *)text
                               digit:(NSInteger)digit
                              keypad:(BOOL)keypad {
    if (!g_engine || !g_engine->session) {
        return EmptyOutput();
    }
    kanade::KeyInput input;
    input.kind = static_cast<KeyKind>(kind);
    if (text != nil) {
        input.text = text.UTF8String;
    }
    input.digit = static_cast<int>(digit);
    input.keypad = keypad ? true : false;
    return ToKanadeOutput(g_engine->session->ProcessKey(input));
}

+ (KanadeOutput *)selectSuggestionAtIndex:(NSInteger)index {
    if (!g_engine || !g_engine->session || index < 0) {
        return EmptyOutput();
    }
    return ToKanadeOutput(g_engine->session->CommitSuggestion(static_cast<size_t>(index)));
}

@end
