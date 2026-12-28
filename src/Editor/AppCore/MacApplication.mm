// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "MacApplication.h"

#import <Cocoa/Cocoa.h>

#include "include/cef_application_mac.h"

//-- application -----
@interface MikanApplication : NSApplication <CefAppProtocol>
{
@private
	BOOL m_bHandlingSendEvent;
}
@end

@implementation MikanApplication
- (BOOL)isHandlingSendEvent
{
	return m_bHandlingSendEvent;
}

- (void)setHandlingSendEvent:(BOOL)bHandlingSendEvent
{
	m_bHandlingSendEvent= bHandlingSendEvent;
}

- (void)sendEvent:(NSEvent*)event
{
	CefScopedSendingEvent sendingEventScope;

	// AppKit sends no key up to the key window while Command is held, and SDL needs it
	// to release the key
	if ([event type] == NSEventTypeKeyUp && ([event modifierFlags] & NSEventModifierFlagCommand))
	{
		[[self keyWindow] sendEvent:event];
	}
	else
	{
		[super sendEvent:event];
	}
}
@end

//-- private methods -----
static void createApplicationMenu()
{
	NSString* appName= [[NSProcessInfo processInfo] processName];

	NSMenu* menuBar= [[NSMenu alloc] init];
	NSMenuItem* appMenuItem= [[NSMenuItem alloc] init];
	[menuBar addItem:appMenuItem];

	NSMenu* appMenu= [[NSMenu alloc] init];
	[appMenu addItemWithTitle:[@"Hide " stringByAppendingString:appName] action:@selector(hide:) keyEquivalent:@"h"];
	NSMenuItem* hideOthersItem= [appMenu addItemWithTitle:@"Hide Others"
												   action:@selector(hideOtherApplications:)
											keyEquivalent:@"h"];
	[hideOthersItem setKeyEquivalentModifierMask:(NSEventModifierFlagOption | NSEventModifierFlagCommand)];
	[appMenu addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
	[appMenu addItem:[NSMenuItem separatorItem]];
	[appMenu addItemWithTitle:[@"Quit " stringByAppendingString:appName]
					   action:@selector(terminate:)
				keyEquivalent:@"q"];
	[appMenuItem setSubmenu:appMenu];

	[NSApp setMainMenu:menuBar];
}

//-- public methods -----
namespace MacApplication
{
void create()
{
	@autoreleasepool
	{
		[MikanApplication sharedApplication];

		// A process started outside a bundle gets no Dock icon or menu bar without this
		[NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
		createApplicationMenu();
		[NSApp finishLaunching];
	}
}
}; // namespace MacApplication
