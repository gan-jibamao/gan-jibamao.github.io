// 最小 UIKit 声明（无 SDK，纯手写）
#ifndef MINI_UIKIT_H
#define MINI_UIKIT_H
#include <stdarg.h>
#define nil ((id)0)

typedef signed char BOOL;
#define YES ((BOOL)1)
#define NO  ((BOOL)0)
typedef unsigned long NSUInteger;
typedef long NSInteger;

typedef struct { double x, y; } CGPoint;
typedef struct { double width, height; } CGSize;
typedef struct { CGPoint origin; CGSize size; } CGRect;

static const CGPoint CGPointZero = {0, 0};

static inline CGRect CGRectMake(double x, double y, double w, double h) {
    CGRect r; r.origin.x = x; r.origin.y = y; r.size.width = w; r.size.height = h; return r;
}

@class NSString, UIColor, UIFont, UIView, UIWindow, CALayer, NSArray;

__attribute__((objc_root_class))
@interface NSObject
+ (instancetype)alloc;
- (instancetype)init;
+ (Class)class;
- (BOOL)isKindOfClass:(Class)c;
- (void)performSelectorOnMainThread:(SEL)sel withObject:(id)arg waitUntilDone:(BOOL)wait;
@end

@interface NSThread : NSObject
+ (void)sleepForTimeInterval:(double)t;
+ (void)detachNewThreadSelector:(SEL)sel toTarget:(id)target withObject:(id)arg;
+ (BOOL)isMainThread;
@end

@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char *)s;
@end

@interface UIColor : NSObject
+ (UIColor *)colorWithRed:(double)r green:(double)g blue:(double)b alpha:(double)a;
+ (UIColor *)whiteColor;
@end

@interface UIFont : NSObject
+ (UIFont *)systemFontOfSize:(double)size;
+ (UIFont *)boldSystemFontOfSize:(double)size;
@end

@interface UIView : NSObject
- (instancetype)initWithFrame:(CGRect)frame;
- (void)addSubview:(UIView *)v;
- (void)setBackgroundColor:(UIColor *)c;
- (void)setHidden:(BOOL)h;
- (BOOL)isHidden;
- (void)setFrame:(CGRect)f;
- (CGRect)frame;
- (void)setTag:(NSInteger)t;
- (NSInteger)tag;
- (void)setAlpha:(double)a;
- (void)setUserInteractionEnabled:(BOOL)b;
- (id)layer;
- (void)addGestureRecognizer:(id)g;
@end

@interface UIScreen : NSObject
+ (UIScreen *)mainScreen;
- (CGRect)bounds;
@end

@interface UIWindow : UIView
- (void)makeKeyAndVisible;
- (void)setWindowLevel:(double)l;
@end

@interface UIViewController : NSObject
- (UIView *)view;
@end

@interface UIApplication : NSObject
+ (UIApplication *)sharedApplication;
- (UIWindow *)keyWindow;
- (id)windows;
- (id)delegate;
@end

@interface UIButton : UIView
+ (instancetype)buttonWithType:(NSInteger)type;
- (void)setTitle:(NSString *)title forState:(NSUInteger)state;
- (void)setTitleColor:(UIColor *)color forState:(NSUInteger)state;
- (void)addTarget:(id)target action:(SEL)action forControlEvents:(NSUInteger)events;
- (void)setTitleLabel:(id)l;
@end

@interface UILabel : UIView
- (void)setText:(NSString *)t;
- (void)setTextColor:(UIColor *)c;
- (void)setFont:(UIFont *)f;
- (void)setTextAlignment:(NSInteger)a;
- (void)setNumberOfLines:(NSInteger)n;
@end

@interface UIControl : UIView
- (void)addTarget:(id)target action:(SEL)action forControlEvents:(NSUInteger)events;
- (void)setOn:(BOOL)on;
- (BOOL)isOn;
- (void)setMinimumValue:(float)v;
- (void)setMaximumValue:(float)v;
- (void)setValue:(float)v;
- (float)value;
@end

@interface UISwitch : UIControl
@end

@interface UISlider : UIControl
@end

@interface UIPanGestureRecognizer : NSObject
- (instancetype)initWithTarget:(id)target action:(SEL)action;
- (CGPoint)translationInView:(UIView *)v;
- (void)setTranslation:(CGPoint)t inView:(UIView *)v;
@end

@interface CALayer : NSObject
- (void)setCornerRadius:(double)r;
- (void)setMasksToBounds:(BOOL)b;
@end

@interface NSArray : NSObject
- (NSUInteger)count;
- (id)lastObject;
- (id)objectAtIndex:(NSUInteger)i;
@end

@interface UITapGestureRecognizer : NSObject
- (instancetype)initWithTarget:(id)target action:(SEL)action;
@end

typedef void (^dispatch_block_t)(void);
extern void *dispatch_get_main_queue(void);
extern void dispatch_async(void *q, dispatch_block_t b);
#endif
