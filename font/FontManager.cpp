/*
FontManager.cpp - font manager
Copyright (C) 2017 a1batross

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/
#include <locale.h>
#ifdef __APPLE__
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#endif
#include "FontManager.h"
#include "BaseMenu.h"
#include "Utils.h"

#include "BaseFontBackend.h"

#if defined(MAINUI_USE_FREETYPE)
#include "FreeTypeFont.h"
#elif defined(MAINUI_USE_STB)
#include "StbFont.h"
#elif defined(_WIN32)
#include "WinAPIFont.h"
#endif

#include "BitmapFont.h"
#include "utflib.h"

#define DEFAULT_MENUFONT "Trebuchet MS"
#define DEFAULT_CONFONT  "Tahoma"
#define DEFAULT_WEIGHT   500

CFontManager *g_FontMgr;

CFontManager::CFontManager()
{
#ifdef MAINUI_USE_FREETYPE
	FT_Init_FreeType( &CFreeTypeFont::m_Library );
#endif
	m_Fonts.EnsureCapacity( 4 );
	m_FontFiles.EnsureCapacity( 2 );
}

CFontManager::~CFontManager()
{
	DeleteAllFonts();
#ifdef MAINUI_USE_FREETYPE
	FT_Done_FreeType( CFreeTypeFont::m_Library );
	CFreeTypeFont::m_Library = NULL;
#endif

	FOR_EACH_HASHMAP( m_FontFiles, i )
	{
		const font_file &file = m_FontFiles.Element( i );
		if( file.system )
			free( file.data );
		else
			EngFuncs::COM_FreeFile( file.data );
	}

	m_FontFiles.Purge();
}

void CFontManager::VidInit( void )
{
	static float prevScale = 0;

	float scale = uiStatic.scaleY;

	if( !prevScale
#ifndef SCALE_FONTS // complete disables font re-rendering
		|| fabs( scale - prevScale ) > 0.1f
#endif
		)
	{
		DeleteAllFonts();
		uiStatic.hDefaultFont = CFontBuilder( DEFAULT_MENUFONT, UI_MED_CHAR_HEIGHT * scale, DEFAULT_WEIGHT )
			.SetHandleNum( QM_DEFAULTFONT )
			.Create();
		uiStatic.hSmallFont = CFontBuilder( DEFAULT_MENUFONT, UI_SMALL_CHAR_HEIGHT * scale, DEFAULT_WEIGHT )
			.SetHandleNum( QM_SMALLFONT )
			.Create();
		uiStatic.hBigFont = CFontBuilder( DEFAULT_MENUFONT, UI_BIG_CHAR_HEIGHT * scale, DEFAULT_WEIGHT )
			.SetHandleNum( QM_BIGFONT )
			.Create();
		uiStatic.hBoldFont = CFontBuilder( DEFAULT_MENUFONT, UI_MED_CHAR_HEIGHT * scale, 1000 )
			.SetHandleNum( QM_BOLDFONT )
			.Create();

		if( !uiStatic.lowmemory )
		{
			uiStatic.hLightBlur = CFontBuilder( DEFAULT_MENUFONT, UI_MED_CHAR_HEIGHT * scale, DEFAULT_WEIGHT )
				.SetBlurParams( 2 * scale, 1.25f )
				.Create();

			uiStatic.hHeavyBlur = CFontBuilder( DEFAULT_MENUFONT, UI_MED_CHAR_HEIGHT * scale, DEFAULT_WEIGHT )
				.SetBlurParams( 8 * scale, 2.0f )
				.Create();
		}

		uiStatic.hConsoleFont = CFontBuilder( DEFAULT_CONFONT, UI_CONSOLE_CHAR_HEIGHT * scale, 500 )
			.SetOutlineSize()
			.Create();
		prevScale = scale;
	}
}

void CFontManager::DeleteAllFonts()
{
	for( int i = 0; i < m_Fonts.Count(); i++ )
	{
		delete m_Fonts[i];
	}
	m_Fonts.RemoveAll();
}

void CFontManager::DeleteFont( HFont hFont )
{
	CBaseFont *font = GetIFontFromHandle( hFont );
	if( font )
	{
		m_Fonts[hFont - 1] = NULL;

		delete font;
	}
}

CBaseFont *CFontManager::GetIFontFromHandle( HFont font )
{
	if( m_Fonts.IsValidIndex( font - 1 ) )
		return m_Fonts[font - 1];

	return NULL;
}

int CFontManager::GetEllipsisWide( HFont font )
{
	if( m_Fonts.IsValidIndex( font - 1 ) )
		return m_Fonts[font - 1]->GetEllipsisWide();
	return 0;
}

void CFontManager::GetCharABCWide( HFont font, int ch, int &a, int &b, int &c )
{
	CBaseFont *pFont = GetIFontFromHandle( font );
	if( pFont )
		pFont->GetCharABCWidths( ch, a, b, c );
	else
		a = b = c = 0;
}

int CFontManager::GetCharacterWidth( HFont font, int ch )
{
	int a, b, c;
	GetCharABCWide( font, ch, a, b, c );
	return a + b + c;
}

int CFontManager::GetCharacterWidthScaled( HFont font, int ch, int height )
{
	return GetCharacterWidth( font, ch )
#ifdef SCALE_FONTS
		* ((float)height / (float)GetFontTall( font ))
#endif
		;
}

HFont CFontManager::GetFontByName( const char *name )
{
	for( int i = 0; i < m_Fonts.Count(); i++ )
	{
		if( !stricmp( name, m_Fonts[i]->GetName() ) )
			return i;
	}
	return -1;
}

int CFontManager::GetFontTall( HFont font )
{
	CBaseFont *pFont = GetIFontFromHandle( font );
	if( pFont )
		return pFont->GetTall();
	return 0;
}

int CFontManager::GetFontAscent( HFont font )
{
	CBaseFont *pFont = GetIFontFromHandle( font );
	if( pFont )
		return pFont->GetAscent();
	return 0;
}

bool CFontManager::GetFontUnderlined( HFont font )
{
	CBaseFont *pFont = GetIFontFromHandle( font );
	if( pFont )
		return pFont->GetFlags() & FONT_UNDERLINE;
	return false;
}

void CFontManager::GetTextSize( HFont fontHandle, const char *text, int *wide, int *tall, int size )
{
	CBaseFont *font = GetIFontFromHandle( fontHandle );

	if( !font || !text || !text[0] )
	{
		if( wide ) *wide = 0;
		if( tall ) *tall = 0;
		return;
	}

	int fontTall = font->GetHeight(), x = 0;
	int _wide = 0, _tall;
	const char *ch = text;
	_tall = fontTall;
	int i = 0;

	utfstate_t state;

	while( *ch && (size < 0 || i < size) )
	{
		// Skip colorcodes
		if( IsColorString( ch ) )
		{
			ch += 2;
			continue;
		}

		int uch = state.Decode( (uint8_t)*ch );
		if( uch )
		{
			if( uch == '\n' && *(ch + 1) != '\0' )
			{
				_tall += fontTall;
				x = 0;
			}
			else
			{
				int a, b, c;
				font->GetCharABCWidths( uch, a, b, c );
				x += a + b + c;
				if( x > _wide )
					_wide = x;
			}
		}
		i++;
		ch++;
	}

	if( tall ) *tall = _tall;
	if( wide ) *wide = _wide;
}

int CFontManager::CutText( HFont fontHandle, const char *text, int height, int visibleSize, bool reverse, bool stopAtWhitespace, int *wide, bool *remaining )
{
	CBaseFont *font = GetIFontFromHandle( fontHandle );

	if( remaining )
		*remaining = false;

	if( !font || !text || !text[0] || visibleSize <= 0 )
		return 0;

	int _wide = 0;
	const char *ch = text;
	utfstate_t state;

#ifdef SCALE_FONTS
	visibleSize = (float)visibleSize / (float)height * (float)font->GetTall();
#endif

	int whiteSpacePos = 0;

	// calculate full text wide
	while( *ch )
	{
		// skip colorcodes
		if( IsColorString( ch ) )
		{
			ch += 2;
			continue;
		}

		int uch = state.Decode( (uint8_t)*ch );
		int x = 0;
		if( uch )
		{
			if( uch == '\n' )
			{
				ch++;
				break; //
			}

			int a, b, c;
			font->GetCharABCWidths( uch, a, b, c );
			x = a + b + c;

			if( uch == ' ' )
			{
				whiteSpacePos = ch - text;
			}
		}

		if( !reverse && _wide + x >= visibleSize )
			break;

		ch++;
		_wide += x;
	}

	if( !reverse )
	{
		if( *ch && remaining ) *remaining = true;
		if( wide ) *wide = _wide;
		if( stopAtWhitespace && whiteSpacePos )
			return whiteSpacePos;
		return ch - text;
	}

	if( _wide < visibleSize )
	{
		if( remaining ) *remaining = false;
		if( wide ) *wide = _wide;
		return 0;
	}

	ch = text;

	whiteSpacePos = 0;

	// now remove character one by one to fit
	state.Reset();
	while( *ch && _wide > visibleSize )
	{
		// skip colorcodes
		if( IsColorString( ch ) )
		{
			ch += 2;
			continue;
		}

		int uch = state.Decode( (uint8_t)*ch );
		if( uch )
		{
			// we don't need check for newlines here, it's only done for oneline Field widget
			int a, b, c;
			font->GetCharABCWidths( uch, a, b, c );
			_wide -= a + b + c;

			if( uch == ' ' )
			{
				whiteSpacePos = ch - text;
			}
		}
		ch++;
	}

	if( remaining ) *remaining = true;
	if( wide ) *wide = _wide;
	if( stopAtWhitespace && whiteSpacePos ) return whiteSpacePos;
	return ch - text;

}

int CFontManager::GetTextWide( HFont font, const char *text, int size )
{
	int wide;

	GetTextSize( font, text, &wide, NULL, size );

	return wide;
}

int CFontManager::GetTextHeight( HFont fontHandle, const char *text, int size )
{
	CBaseFont *font = GetIFontFromHandle( fontHandle );
	if( !font || !text || !text[0] )
	{
		return 0;
	}

	int height = font->GetHeight();

	// lightweight variant only for getting text height
	int i = 0;
	while( *text && (size < 0 || i < size) )
	{
		if( *text == '\n' )
			height += height;

		text++;
		i++;
	}
	return height;
}

int CFontManager::GetTextHeightExt( HFont fontHandle, const char *text, int height, int w, int size )
{
	CBaseFont *font = GetIFontFromHandle( fontHandle );
	if( !font || !text || !text[0] || !w )
	{
		return 0;
	}

	const char *text2 = text;
	int y = 0;

	while( *text2 && (size < 0 || text2 - text < size) )
	{
		int pos = CutText( fontHandle, text2, height, w, false, true );
		if( pos == 0 )
			break;

		y += height;
		text2 += pos;
	}

	return y;

}

int CFontManager::GetTextWideScaled( HFont font, const char *text, const int height, int size )
{
	CBaseFont *pFont = GetIFontFromHandle( font );
	if( pFont )
	{
		return GetTextWide( font, text, size )
#ifdef SCALE_FONTS
			* ((float)height / (float)pFont->GetTall())
#endif
			;
	}

	return 0;
}

// !!! curated list from the UI localization file gameui_japanese.txt
// this is really bad...
static const uint32_t japanese_ui[] =
{
	0x3001,0x3002,0x300C,0x300D,0x3042,0x3044,0x3046,0x3048,0x304A,0x304B,0x304C,0x304D,
	0x304E,0x304F,0x3051,0x3052,0x3053,0x3055,0x3057,0x3058,0x3059,0x305B,0x305D,0x305F,
	0x3060,0x3061,0x3063,0x3064,0x3066,0x3067,0x3068,0x306A,0x306B,0x306D,0x306E,0x306F,
	0x3073,0x3076,0x3078,0x3079,0x307E,0x307F,0x3080,0x3081,0x3082,0x3087,0x3088,0x3089,
	0x308A,0x308B,0x308C,0x308D,0x308F,0x3092,0x3093,0x30A1,0x30A2,0x30A3,0x30A4,0x30A6,
	0x30A7,0x30A8,0x30A9,0x30AA,0x30AB,0x30AC,0x30AD,0x30AF,0x30B0,0x30B1,0x30B2,0x30B3,
	0x30B5,0x30B6,0x30B7,0x30B8,0x30B9,0x30BA,0x30BB,0x30BD,0x30BF,0x30C0,0x30C1,0x30C3,
	0x30C4,0x30C6,0x30C7,0x30C8,0x30C9,0x30CA,0x30CB,0x30CD,0x30CE,0x30CF,0x30D0,0x30D1,
	0x30D2,0x30D3,0x30D4,0x30D5,0x30D6,0x30D7,0x30D8,0x30D9,0x30DA,0x30DB,0x30DC,0x30DD,
	0x30DE,0x30DF,0x30E0,0x30E1,0x30E2,0x30E3,0x30E4,0x30E5,0x30E6,0x30E7,0x30E9,0x30EA,
	0x30EB,0x30EC,0x30ED,0x30EF,0x30F3,0x30FB,0x30FC,0x4E00,0x4E07,0x4E0A,0x4E0B,0x4E0D,
	0x4E0E,0x4E16,0x4E2D,0x4E38,0x4E3B,0x4E57,0x4E5D,0x4E86,0x4EBA,0x4ECA,0x4ED6,0x4EE3,
	0x4EE5,0x4F11,0x4F1D,0x4F4E,0x4F4F,0x4F53,0x4F5C,0x4F7F,0x4F9B,0x4FC2,0x4FDD,0x4FE1,
	0x500B,0x5012,0x5024,0x505C,0x5099,0x50CF,0x5143,0x5149,0x514D,0x5165,0x5168,0x516C,
	0x5175,0x5185,0x518D,0x51FA,0x5206,0x5207,0x521D,0x5229,0x5236,0x5237,0x523B,0x524A,
	0x524D,0x529B,0x52A0,0x52B9,0x52D5,0x5316,0x534A,0x5370,0x53C2,0x53CD,0x53D6,0x53D7,
	0x53EF,0x53F0,0x5408,0x540C,0x540D,0x5426,0x544A,0x547D,0x54C1,0x5668,0x56DE,0x5728,
	0x5730,0x5782,0x578B,0x5831,0x5834,0x58CA,0x5909,0x5916,0x591A,0x5927,0x592A,0x5931,
	0x59CB,0x5ACC,0x5B57,0x5B58,0x5B66,0x5B89,0x5B8C,0x5B98,0x5B9A,0x5B9F,0x5C04,0x5C0F,
	0x5C48,0x5DE5,0x5E30,0x5E55,0x5E74,0x5EA6,0x5F0F,0x5F37,0x5F3E,0x5F53,0x5F71,0x5F85,
	0x5F8C,0x5F97,0x5FA1,0x5FA9,0x5FC5,0x5FE0,0x6027,0x60C5,0x610F,0x611F,0x61B6,0x6210,
	0x6226,0x623B,0x6240,0x624B,0x6298,0x629E,0x62BC,0x62D2,0x6301,0x63A2,0x63A5,0x63D0,
	0x6483,0x6545,0x6551,0x6557,0x6563,0x6570,0x6574,0x6575,0x65AD,0x65B0,0x65B9,0x65C5,
	0x660E,0x6613,0x6620,0x6642,0x6687,0x6697,0x66F4,0x66F8,0x66FF,0x6700,0x6709,0x671F,
	0x672A,0x672C,0x6765,0x6790,0x679C,0x68B0,0x691C,0x6A19,0x6A5F,0x6B21,0x6B62,0x6B63,
	0x6B66,0x6BBA,0x6C17,0x6C34,0x6CC1,0x6CE8,0x6E08,0x6E96,0x6ED1,0x6F01,0x70B9,0x7121,
	0x7206,0x7269,0x72B6,0x72D9,0x73FE,0x7406,0x751F,0x7528,0x7531,0x753B,0x7570,0x767A,
	0x767E,0x7684,0x76EE,0x76F4,0x76F8,0x771F,0x77E5,0x7814,0x7834,0x78BA,0x793A,0x793E,
	0x79C1,0x79D1,0x79D2,0x79F0,0x79FB,0x7A76,0x7ACB,0x7AE0,0x7B2C,0x7B97,0x7BB1,0x7CBE,
	0x7D1A,0x7D30,0x7D42,0x7D4C,0x7D9A,0x7DDA,0x7DE8,0x7E3E,0x7FBD,0x8005,0x805E,0x80FD,
	0x81EA,0x81F4,0x822A,0x8239,0x8272,0x85AC,0x868A,0x884C,0x8857,0x8868,0x8981,0x898F,
	0x8996,0x89A7,0x89B3,0x89D2,0x89E3,0x8A00,0x8A08,0x8A18,0x8A2D,0x8A31,0x8A3C,0x8A66,
	0x8A73,0x8A8D,0x8AAC,0x8AAD,0x8ABF,0x8B66,0x8B77,0x8CEA,0x8D64,0x8D70,0x8D77,0x8D8A,
	0x8ECA,0x8EE2,0x8EF8,0x8F62,0x8FBC,0x8FFD,0x9001,0x9006,0x900F,0x901A,0x901F,0x9032,
	0x904E,0x9053,0x9054,0x9055,0x9063,0x9069,0x9078,0x90E8,0x90F7,0x9154,0x91CE,0x91CF,
	0x9332,0x9577,0x9589,0x958B,0x9593,0x9650,0x9664,0x9678,0x967D,0x96A0,0x96C6,0x96E2,
	0x96E3,0x96F7,0x9732,0x9752,0x9762,0x97F3,0x97FF,0x9858,0x99C4,0x9A0E,0x9AD8,0x9F62,
	0xFF01,0xFF08,0xFF09,0xFF1A,0xFF1F
};

void CFontManager::UploadTextureForFont( CBaseFont *font )
{
	const char *language = EngFuncs::GetCvarString( "ui_language" );
	bool isJapanese = language[0] && !strcmp( language, "japanese" );

	charRange_t range[16];
	int count = 0;

	// original ranges
	range[count++] = { 0x0021, 0x007E, NULL, 0 }; // ascii
	range[count++] = { 0x00C0, 0x00FF, NULL, 0 }; // latin-1
	range[count++] = { 0x0100, 0x017F, NULL, 0 }; // latin extended a
	range[count++] = { 0x0400, 0x045F, NULL, 0 }; // cyrillic
	range[count++] = { 0, 0, table_cp1251, V_ARRAYSIZE( table_cp1251 ) };

	if( isJapanese )
	{
		// fixed ranges
		range[count++] = { 0x3000, 0x303F, NULL, 0 }; // CJK symbols
		range[count++] = { 0x3040, 0x309F, NULL, 0 }; // Hiragana
		range[count++] = { 0x30A0, 0x30FF, NULL, 0 }; // Katakana
		range[count++] = { 0xFF00, 0xFFEF, NULL, 0 }; // half-width

		range[count++] = { 0, 0, japanese_ui, V_ARRAYSIZE( japanese_ui ) };
	}

	font->UploadGlyphsForRanges( range, count );
}

int CFontManager::DrawCharacter( HFont fontHandle, int ch, Point pt, int charH, const unsigned int color, bool forceAdditive )
{
	CBaseFont *font = GetIFontFromHandle( fontHandle );

	if( !font )
		return 0;

	return font->DrawCharacter( ch, pt, charH, color, forceAdditive );
}

void CFontManager::DebugDraw( HFont fontHandle )
{
	CBaseFont *font = GetIFontFromHandle( fontHandle );

	font->DebugDraw();
}


HFont CFontBuilder::Create()
{
	CBaseFont *font;

	// check existing font at first
	if( !m_hForceHandle )
	{
		for( int i = 0; i < g_FontMgr->m_Fonts.Count(); i++ )
		{
			font = g_FontMgr->m_Fonts[i];

			if( font->IsEqualTo( m_szName, m_iTall, m_iWeight, m_iBlur, m_iFlags ) )
				return i + 1;
		}
	}

#if defined(MAINUI_USE_FREETYPE)
	font = new CFreeTypeFont();
#elif defined(MAINUI_USE_STB)
	font = new CStbFont();
#elif defined(_WIN32) && defined(MAINUI_USE_CUSTOM_FONT_RENDER)
	font = new CWinAPIFont();
#else
	font = new CBitmapFont();
#endif

	double starttime = EngFuncs::DoubleTime();

	if( !font->Create( m_szName, m_iTall, m_iWeight, m_iBlur, m_fBrighten, m_iOutlineSize, m_iScanlineOffset, m_fScanlineScale, m_iFlags ) )
	{
		delete font;

		// fallback to bitmap font
		font = new CBitmapFont();

		// should never fail
		if( !font->Create( "Bitmap Font", m_iTall, m_iWeight, m_iBlur, m_fBrighten, m_iOutlineSize, m_iScanlineOffset, m_fScanlineScale, m_iFlags ) )
		{
			delete font;
			return -1;
		}
	}

	g_FontMgr->UploadTextureForFont( font );

	double endtime = EngFuncs::DoubleTime();

	Con_DPrintf( "Rendering %s(%i, %i) took %f seconds\n", font->GetName(), m_iTall, m_iWeight, endtime - starttime );

	if( m_hForceHandle != -1 && g_FontMgr->m_Fonts.Count() != m_hForceHandle )
	{
		if( g_FontMgr->m_Fonts.IsValidIndex( m_hForceHandle ) )
		{
			g_FontMgr->m_Fonts.FastRemove( m_hForceHandle );
			return g_FontMgr->m_Fonts.InsertBefore( m_hForceHandle, font );
		}
	}

	return g_FontMgr->m_Fonts.AddToTail( font ) + 1;
}

bool CFontManager::FindFontDataFile( const char *name, int tall, int weight, int flags, char *dataFile, size_t dataFileChars )
{
#ifdef __APPLE__
	// macOS ships the same faces the Windows build gets from the system
	const char *systemFile = NULL;

	if( !strcmp( name, "Trebuchet MS" ) )
		systemFile = "/System/Library/Fonts/Supplemental/Trebuchet MS.ttf";
	else if( !strcmp( name, "Tahoma" ) )
		systemFile = "/System/Library/Fonts/Supplemental/Tahoma.ttf";

	if( systemFile && access( systemFile, R_OK ) == 0 )
	{
		Q_strncpy( dataFile, systemFile, dataFileChars );
		return true;
	}
#endif

	if( !strcmp( name, "Trebuchet MS" ) )
	{
		Q_strncpy( dataFile, "gfx/fonts/FiraSans-Regular.ttf", dataFileChars );
		return true;
	}
	else if( !strcmp( name, "Tahoma" ) )
	{
		Q_strncpy( dataFile, "gfx/fonts/tahoma.ttf", dataFileChars );
		return true;
	}

	return false;
}

byte *CFontManager::LoadFontDataFile( const char *vfspath, int *plen )
{
	int i = m_FontFiles.Find( vfspath );
	if( i != m_FontFiles.InvalidIndex() )
	{
		if( plen )
			*plen = m_FontFiles[i].length;

		return m_FontFiles[i].data;
	}

#ifdef __APPLE__
	// engine filesystem doesn't take absolute paths
	if( vfspath[0] == '/' )
	{
		FILE *f = fopen( vfspath, "rb" );
		if( !f )
			return nullptr;

		fseek( f, 0, SEEK_END );
		long size = ftell( f );
		fseek( f, 0, SEEK_SET );

		byte *data = size > 0 ? (byte *)malloc( size ) : nullptr;
		if( data && fread( data, 1, size, f ) != (size_t)size )
		{
			free( data );
			data = nullptr;
		}
		fclose( f );

		if( !data )
			return nullptr;

		if( plen )
			*plen = (int)size;

		font_file file = { (int)size, data, true };
		m_FontFiles.Insert( vfspath, file );
		return data;
	}
#endif

	int len = 0;
	byte *p = EngFuncs::COM_LoadFile( vfspath, &len );
	if( p != nullptr )
	{
		if( plen )
			*plen = len;

		font_file file = { len, p };
		m_FontFiles.Insert( vfspath, file );
	}

	return p;
}