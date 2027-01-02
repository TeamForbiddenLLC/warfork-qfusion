#include "../qcommon/qcommon.h"
#include <windows.h>

extern HWND cl_hwnd;

/*
* Sys_GetClipboardData
*/
char *Sys_GetClipboardData( bool primary )
{
	char *utf8text = NULL;
	int utf8size;
	WCHAR *cliptext;

	if( OpenClipboard( NULL ) != 0 )
	{
		HANDLE hClipboardData;

		if( ( hClipboardData = GetClipboardData( CF_UNICODETEXT ) ) != 0 )
		{
			if( ( cliptext = GlobalLock( hClipboardData ) ) != 0 )
			{
				utf8size = WideCharToMultiByte( CP_UTF8, 0, cliptext, -1, NULL, 0, NULL, NULL );
				if( utf8size > 0 )
				{
					utf8text = malloc( (size_t)utf8size );
					if( utf8text && WideCharToMultiByte( CP_UTF8, 0, cliptext, -1, utf8text, utf8size, NULL, NULL ) <= 0 )
					{
						free( utf8text );
						utf8text = NULL;
					}
				}
				GlobalUnlock( hClipboardData );
			}
		}
		CloseClipboard();
	}
	return utf8text;
}

/*
* Sys_SetClipboardData
*/
bool Sys_SetClipboardData( const char *data )
{
	int size;
	HGLOBAL hglbCopy;
	LPWSTR lptstrCopy;
	bool ok = false;

	if( !data )
		return false;

	// prepare the global memory object before opening/emptying the clipboard
	// so allocation or conversion failures never wipe existing clipboard contents
	size = MultiByteToWideChar( CP_UTF8, 0, data, -1, NULL, 0 );
	if( size <= 0 )
		return false;

	// size includes the trailing NUL terminator
	hglbCopy = GlobalAlloc( GMEM_MOVEABLE, (size_t)size * sizeof( *lptstrCopy ) );
	if( hglbCopy == NULL )
		return false;

	lptstrCopy = GlobalLock( hglbCopy );
	if( lptstrCopy == NULL )
	{
		GlobalFree( hglbCopy );
		return false;
	}

	if( MultiByteToWideChar( CP_UTF8, 0, data, -1, lptstrCopy, size ) <= 0 )
	{
		GlobalUnlock( hglbCopy );
		GlobalFree( hglbCopy );
		return false;
	}

	lptstrCopy[size - 1] = 0;
	GlobalUnlock( hglbCopy );

	// open the clipboard with the client window as owner, and empty it
	if( !OpenClipboard( cl_hwnd ) )
	{
		GlobalFree( hglbCopy );
		return false;
	}

	if( EmptyClipboard() && SetClipboardData( CF_UNICODETEXT, hglbCopy ) != NULL )
		ok = true;
	else
		GlobalFree( hglbCopy );

	// close the clipboard
	CloseClipboard();

	return ok;
}

/*
* Sys_FreeClipboardData
*/
void Sys_FreeClipboardData( char *data )
{
	free( data );
}
