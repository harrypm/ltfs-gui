#include "app/MacServices.h"

#include "app/AppLog.h"

#include <QCoreApplication>
#include <QTimer>

#import <AppKit/AppKit.h>

namespace {
std::function<void(const QString &)> g_handler;
}

@interface LtfsManagerServices : NSObject
- (void)ejectTape:(NSPasteboard *)pboard userData:(NSString *)userData error:(NSString **)error;
@end

@implementation LtfsManagerServices
- (void)ejectTape:(NSPasteboard *)pboard userData:(NSString *)userData error:(NSString **)error
{
    (void)userData;
    NSArray *urls = [pboard readObjectsForClasses:@[[NSURL class]]
                                          options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
    NSURL *url = urls.count > 0 ? urls.firstObject : nil;
    if (!url) {
        AppLog::log(QStringLiteral("Finder service Eject Tape: nothing selected"));
        if (error)
            *error = @"Select the tape in Finder first.";
        return;
    }
    const QString path = QString::fromNSString(url.path);
    AppLog::log(QStringLiteral("Finder service Eject Tape: %1").arg(path));
    if (g_handler)
        g_handler(path);
}
@end

namespace macservices {

namespace {
LtfsManagerServices *provider()
{
    static LtfsManagerServices *p = [[LtfsManagerServices alloc] init];
    return p;
}

void registerProvider(bool again)
{
    if (again && NSApp.servicesProvider == provider())
        return;
    if (again)
        AppLog::log(QStringLiteral("Finder service Eject Tape: registered again (another provider had been set)"));
    [NSApp setServicesProvider:provider()];
    // under the NSPortName of Info.plist (CFBundleName), whatever the process is called
    NSRegisterServicesProvider(provider(), @"LTFS Manager");
}
} // namespace

void install(std::function<void(const QString &)> handler)
{
    g_handler = std::move(handler);
    registerProvider(false);
    // picks up the Info.plist entry when this copy of the app is new to macOS
    NSUpdateDynamicServices();
    // Qt finishes launching the application in its event loop and could set
    // a provider of its own then: make sure ours is the one afterwards
    [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationDidFinishLaunchingNotification
                                                      object:nil
                                                       queue:nil
                                                  usingBlock:^(NSNotification *) { registerProvider(true); }];
    QTimer::singleShot(2000, qApp, [] { registerProvider(true); });
}

} // namespace macservices
