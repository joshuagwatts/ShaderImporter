#if defined( _WIN32 ) || defined( _WIN64 )

#include "LiveEditor.h"
#include <windows.h>
#include <string>
#include <vector>

namespace
{
enum
{
	IDC_LIVE_EDIT = 1001,
	IDC_LIVE_APPLY = 1002,
	IDC_LIVE_CANCEL = 1003
};

struct EditorState
{
	std::string* code = nullptr;
	bool applied = false;
	HWND edit = nullptr;
};

LRESULT CALLBACK LiveEditorWndProc( HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam )
{
	EditorState* st = reinterpret_cast< EditorState* >( GetWindowLongPtrA( hwnd, GWLP_USERDATA ) );
	switch( msg )
	{
	case WM_CREATE:
	{
		auto* cs = reinterpret_cast< CREATESTRUCTA* >( lParam );
		st = reinterpret_cast< EditorState* >( cs->lpCreateParams );
		SetWindowLongPtrA( hwnd, GWLP_USERDATA, reinterpret_cast< LONG_PTR >( st ) );

		CreateWindowExA( WS_EX_CLIENTEDGE, "EDIT", "",
			WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN,
			12, 40, 760, 220, hwnd, reinterpret_cast< HMENU >( static_cast< INT_PTR >( IDC_LIVE_EDIT ) ), cs->hInstance, nullptr );

		CreateWindowA( "BUTTON", "Apply",
			WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
			520, 276, 120, 32, hwnd, reinterpret_cast< HMENU >( static_cast< INT_PTR >( IDC_LIVE_APPLY ) ), cs->hInstance, nullptr );

		CreateWindowA( "BUTTON", "Cancel",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
			652, 276, 120, 32, hwnd, reinterpret_cast< HMENU >( static_cast< INT_PTR >( IDC_LIVE_CANCEL ) ), cs->hInstance, nullptr );

		CreateWindowA( "STATIC",
			"Paste Shadertoy Image-pass GLSL here. Apply compiles like loading a .txt file.",
			WS_CHILD | WS_VISIBLE,
			12, 10, 760, 24, hwnd, nullptr, cs->hInstance, nullptr );

		st->edit = GetDlgItem( hwnd, IDC_LIVE_EDIT );
		HFONT font = CreateFontA( 16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
			DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
			FIXED_PITCH | FF_MODERN, "Consolas" );
		if( font )
			SendMessageA( st->edit, WM_SETFONT, reinterpret_cast< WPARAM >( font ), TRUE );

		SetWindowTextA( st->edit, st->code ? st->code->c_str() : "" );
		SendMessageA( st->edit, EM_SETSEL, 0, 0 );
		SetFocus( st->edit );
		return 0;
	}
	case WM_COMMAND:
	{
		const int id = LOWORD( wParam );
		if( id == IDC_LIVE_APPLY && st && st->code )
		{
			const int n = GetWindowTextLengthA( st->edit );
			std::vector< char > buf( static_cast< size_t >( n ) + 1u, 0 );
			GetWindowTextA( st->edit, buf.data(), n + 1 );
			*st->code = buf.data();
			st->applied = true;
			DestroyWindow( hwnd );
			return 0;
		}
		if( id == IDC_LIVE_CANCEL )
		{
			DestroyWindow( hwnd );
			return 0;
		}
		break;
	}
	case WM_CLOSE:
		DestroyWindow( hwnd );
		return 0;
	case WM_DESTROY:
		PostQuitMessage( 0 );
		return 0;
	}
	return DefWindowProcA( hwnd, msg, wParam, lParam );
}
}

bool ShaderImporter_OpenLiveEditor( std::string& code )
{
	HMODULE inst = nullptr;
	GetModuleHandleExA(
		GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast< LPCSTR >( &ShaderImporter_OpenLiveEditor ),
		&inst );
	if( !inst )
		inst = GetModuleHandleA( nullptr );

	const char* cls = "ShaderImporterLiveEditorWnd";

	WNDCLASSEXA wc = {};
	wc.cbSize = sizeof( wc );
	wc.lpfnWndProc = LiveEditorWndProc;
	wc.hInstance = inst;
	wc.hCursor = LoadCursor( nullptr, IDC_ARROW );
	wc.hbrBackground = reinterpret_cast< HBRUSH >( COLOR_WINDOW + 1 );
	wc.lpszClassName = cls;
	RegisterClassExA( &wc ); // ok if already registered

	EditorState state;
	state.code = &code;
	state.applied = false;

	HWND hwnd = CreateWindowExA(
		WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
		cls,
		"ShaderImporter — Live GLSL",
		WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
		CW_USEDEFAULT, CW_USEDEFAULT, 800, 360,
		nullptr, nullptr, inst, &state );

	if( !hwnd )
		return false;

	SetForegroundWindow( hwnd );

	MSG msg;
	while( IsWindow( hwnd ) && GetMessageA( &msg, nullptr, 0, 0 ) > 0 )
	{
		TranslateMessage( &msg );
		DispatchMessageA( &msg );
	}

	return state.applied;
}

#endif
