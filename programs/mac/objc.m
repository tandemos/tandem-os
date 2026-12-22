#import <Foundation/Foundation.h>
@interface Animal : NSObject { @protected NSString *_name; }
- (instancetype)initWithName:(NSString *)n;
- (NSString *)sound;
@end
@implementation Animal
- (instancetype)initWithName:(NSString *)n { if ((self = [super init])) _name = [n copy]; return self; }
- (NSString *)sound { return @"..."; }
- (NSString *)description { return [NSString stringWithFormat:@"%@ says %@", _name, [self sound]]; }
- (void)dealloc { printf("bye %s\n", _name.UTF8String); }
@end
@interface Cat : Animal
@end
@implementation Cat
- (NSString *)sound { return @"meow"; }
@end
@interface NSString (Shout)
- (NSString *)shout;
@end
@implementation NSString (Shout)
- (NSString *)shout { return [self.uppercaseString stringByAppendingString:@"!"]; }
@end
int main(void) {
    @autoreleasepool {
        NSArray *a = @[ [[Cat alloc] initWithName:@"Tom"], [[Animal alloc] initWithName:@"Rock"] ];
        for (Animal *x in a) printf("%s\n", x.description.UTF8String);
        NSMutableDictionary *d = [@{@"one" : @1, @"two" : @2.5} mutableCopy];
        d[@"three"] = @YES;
        for (NSString *k in [d.allKeys sortedArrayUsingSelector:@selector(compare:)]) printf("%s=%s\n", k.UTF8String, [d[k] stringValue].UTF8String);
        printf("%s\n", [@"hello" shout].UTF8String);
        NSArray *s = [@[ @5, @3, @9, @1 ] sortedArrayUsingComparator:^NSComparisonResult(id p, id q) { return [q compare:p]; }];
        printf("%s\n", [s componentsJoinedByString:@","].UTF8String);
        __block int sum = 0;
        [s enumerateObjectsUsingBlock:^(NSNumber *n, NSUInteger i, BOOL *stop) { sum += n.intValue; if (i == 2) *stop = YES; }];
        NSRange r = [@"tandem os" rangeOfString:@"dem"];
        printf("%d %lu %lu %s\n", sum, r.location, r.length, [[@"a-b-c" componentsSeparatedByString:@"-"] lastObject] == nil ? "nil" : "ok");
        printf("%d %d %s\n", [a[0] isKindOfClass:[Animal class]], [a[1] isKindOfClass:[Cat class]], NSStringFromClass([a[0] class]).UTF8String);
        __weak id w;
        @autoreleasepool { Cat *c = [[Cat alloc] initWithName:@"Tmp"]; w = c; }
        printf("weak %s\n", w ? "alive" : "nil");
        printf("%s\n", [NSString stringWithFormat:@"%@ %5.2f %lx %@", @"mix", 3.14159, 255ul, @(7)].UTF8String);
    }
    return 0;
}
