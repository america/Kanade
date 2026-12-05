#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

// include/KeyDispatch.h の enum class KeyKind と同じ順序・値。
typedef NS_ENUM(NSInteger, KanadeKeyKind) {
    KanadeKeyKindLetter = 0,
    KanadeKeyKindPunctuation = 1,
    KanadeKeyKindSpace = 2,
    KanadeKeyKindDown = 3,
    KanadeKeyKindUp = 4,
    KanadeKeyKindPageDown = 5,
    KanadeKeyKindPageUp = 6,
    KanadeKeyKindDigit = 7,
    KanadeKeyKindEnter = 8,
    KanadeKeyKindEscape = 9,
    KanadeKeyKindBackspace = 10,
    KanadeKeyKindLeft = 11,
    KanadeKeyKindRight = 12,
    KanadeKeyKindDelete = 13,
    KanadeKeyKindHome = 14,
    KanadeKeyKindEnd = 15,
    KanadeKeyKindTab = 16,
    KanadeKeyKindShiftTab = 17,
    KanadeKeyKindShiftEnter = 18,
    KanadeKeyKindShiftSpace = 19,
    KanadeKeyKindOther = 20,
};

@interface KanadeOutput : NSObject
@property (nonatomic, assign) BOOL consumed;
@property (nonatomic, copy) NSString *committed;
@property (nonatomic, copy) NSString *preedit;
@property (nonatomic, assign) NSInteger cursorByte;
@property (nonatomic, copy) NSArray<NSString *> *segments;
@property (nonatomic, assign) NSInteger focusedSegment;
@property (nonatomic, copy) NSArray<NSString *> *candidates;
@property (nonatomic, assign) NSInteger selectedIndex;
@property (nonatomic, assign) NSInteger totalCandidates;
@property (nonatomic, copy) NSString *positionText;
@property (nonatomic, copy) NSArray<NSString *> *suggestions;
@end

@interface KanadeBridge : NSObject
+ (BOOL)initializeWithDictionaryPath:(NSString *)dictionaryPath
                         userDataDir:(NSString *)userDataDir
                         mozcDataDir:(nullable NSString *)mozcDataDir;
+ (void)reset;
+ (void)setSensitive:(BOOL)sensitive;
+ (KanadeOutput *)processKeyWithKind:(KanadeKeyKind)kind
                                text:(nullable NSString *)text
                               digit:(NSInteger)digit
                              keypad:(BOOL)keypad;
+ (KanadeOutput *)selectSuggestionAtIndex:(NSInteger)index;
@end

NS_ASSUME_NONNULL_END
