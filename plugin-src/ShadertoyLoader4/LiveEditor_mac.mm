#if defined( __APPLE__ )

#import <Cocoa/Cocoa.h>
#include "LiveEditor.h"
#include <string>

bool ShaderImporter_OpenLiveEditor( std::string& code )
{
	@autoreleasepool
	{
		NSApplicationLoad();

		NSAlert* alert = [ [ NSAlert alloc ] init ];
		[ alert setMessageText:@"ShaderImporter — Live GLSL" ];
		[ alert setInformativeText:@"Paste Shadertoy Image-pass GLSL. Apply uses the same path as loading a .txt file." ];
		[ alert addButtonWithTitle:@"Apply" ];
		[ alert addButtonWithTitle:@"Cancel" ];

		NSScrollView* scroll = [ [ NSScrollView alloc ] initWithFrame:NSMakeRect( 0, 0, 560, 180 ) ];
		[ scroll setHasVerticalScroller:YES ];
		[ scroll setHasHorizontalScroller:YES ];
		[ scroll setBorderType:NSBezelBorder ];
		[ scroll setAutohidesScrollers:NO ];

		NSTextView* tv = [ [ NSTextView alloc ] initWithFrame:NSMakeRect( 0, 0, 540, 180 ) ];
		[ tv setMinSize:NSMakeSize( 0.0, 180.0 ) ];
		[ tv setMaxSize:NSMakeSize( FLT_MAX, FLT_MAX ) ];
		[ tv setVerticallyResizable:YES ];
		[ tv setHorizontallyResizable:YES ];
		[ [ tv textContainer ] setContainerSize:NSMakeSize( FLT_MAX, FLT_MAX ) ];
		[ [ tv textContainer ] setWidthTracksTextView:NO ];
		[ tv setFont:[ NSFont userFixedPitchFontOfSize:12.0 ] ];
		[ tv setString:code.empty() ? @"" : [ NSString stringWithUTF8String:code.c_str() ] ];
		[ scroll setDocumentView:tv ];
		[ alert setAccessoryView:scroll ];

		const NSModalResponse resp = [ alert runModal ];
		if( resp != NSAlertFirstButtonReturn )
			return false;

		NSString* out = [ tv string ];
		const char* utf8 = out ? [ out UTF8String ] : "";
		code = utf8 ? utf8 : "";
		return true;
	}
}

#endif
