#include "FFGLShadertoyLoader4.h"
#include "LiveEditor.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <cstring>
#include <cstdio>
#include <cctype>
#include <cmath>
#include <unordered_map>
#include <vector>
#include <sys/stat.h>
#if defined( FFGL_WINDOWS )
#	include <windows.h>
#else
#	include <unistd.h>
#endif

using namespace ffglex;
enum ParamType : FFUInt32
{
	PT_FILE_PATH = 0,   // Resolume file browser (host-owned; flaky on some versions)
	PT_PATH_TEXT,       // Paste full path — always works when browser fails
	PT_RELOAD,
	PT_SPEED,
	PT_SMOOTHING,
	PT_PARAM_MODE,      // Preset (Shadertoy defaults) vs Custom (live knobs)
	PT_PARAM_BASE,
	PT_LIVE_CODE  = PT_PARAM_BASE + FFGLShadertoyLoader4::kNumParams, // host sync / short preview
	PT_OPEN_EDITOR,
	PT_APPLY_CODE,
	PT_ZOOM,
	PT_PAN_X,
	PT_PAN_Y,
	PT_ROTATE,
	PT_BRIGHTNESS,
	PT_ALPHA_MODE,
	PT_COUNT
};

static CFFGLPluginInfo PluginInfo(
	PluginFactory< FFGLShadertoyLoader4 >,
	"STO4",
	"ShaderToy v4",
	2,
	1,
	2,
	1,
	FF_SOURCE,
	"Load Shadertoy GLSL — Browse, Paste path, or live-edit under Knobs",
	"FFGL"
);

// Fullscreen passthrough. mainImage() works off gl_FragCoord, so we don't need uv.
static const char vertexShaderCode[] = R"(#version 410 core
layout( location = 0 ) in vec4 vPosition;
layout( location = 1 ) in vec2 vUV;
void main()
{
	gl_Position = vPosition;
}
)";

// Shadertoy compatibility header prepended to the user's code so most single-pass
// "Image" shaders paste in with zero edits.
static const char shaderHeader[] = R"(#version 410 core
uniform vec3 iResolution;
uniform float iTime;
uniform float iTimeDelta;
uniform float iFrameRate;
uniform int iFrame;
uniform vec4 iMouse;
uniform vec4 iDate;
uniform float iSampleRate;
uniform sampler2D iChannel0;
uniform sampler2D iChannel1;
uniform sampler2D iChannel2;
uniform sampler2D iChannel3;
uniform vec3 iChannelResolution[4];
uniform float iChannelTime[4];
uniform float Knob1;
uniform float Knob2;
uniform float Knob3;
uniform float Knob4;
uniform float uStZoom;
uniform vec2 uStPan;
uniform float uStRot;
uniform int uStAlphaMode;
uniform float uStBrightness;
out vec4 _ffgl_fragColor;
#line 1
)";

static const char shaderFooter[] = R"(
void main()
{
	// Procedural camera: transform the sample coordinate before mainImage so zoom /
	// pan / rotate stay perfectly crisp (the shader re-evaluates at the new coord).
	vec2 res = iResolution.xy;
	vec2 c = res * 0.5;
	vec2 fc = gl_FragCoord.xy - c;
	float s = sin( uStRot );
	float co = cos( uStRot );
	fc = mat2( co, -s, s, co ) * fc;
	fc = fc / max( uStZoom, 0.0001 );
	fc += c + uStPan * res;

	vec4 col = vec4( 0.0, 0.0, 0.0, 1.0 );
	mainImage( col, fc );

	col.rgb *= uStBrightness;

	if( uStAlphaMode == 0 )
		col.a = 1.0;                                              // Opaque (Shadertoy default)
	else if( uStAlphaMode == 2 )
		col.a = clamp( max( col.r, max( col.g, col.b ) ), 0.0, 1.0 );// Luma key for overlays
	// mode 1 keeps the shader's own alpha
	_ffgl_fragColor = col;
}
)";

// Built-in look shown until the user picks a file (and a porting template).
static const char defaultUserCode[] = R"(// Default look. Replace by loading your own Shadertoy .glsl file.
// Standard Shadertoy entry point:
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
	vec2 uv = ( fragCoord - 0.5 * iResolution.xy ) / iResolution.y;
	float t = iTime * 0.4;
	float r = length( uv );
	float a = atan( uv.y, uv.x );
	float v = sin( r * 8.0 - t * 3.0 + sin( a * 3.0 + t ) * 1.5 );
	vec3 col = 0.5 + 0.5 * cos( vec3( 0.0, 2.0, 4.0 ) + a + t + v );
	col *= smoothstep( 1.1, 0.2, r );
	col += 0.15 * v;
	fragColor = vec4( col, 1.0 );
}
)";

namespace
{
long long fileMTime( const std::string& p )
{
	if( p.empty() )
		return 0;
#if defined( FFGL_WINDOWS )
	WIN32_FILE_ATTRIBUTE_DATA fad = {};
	if( !GetFileAttributesExA( p.c_str(), GetFileExInfoStandard, &fad ) )
		return 0;
	ULARGE_INTEGER t;
	t.LowPart = fad.ftLastWriteTime.dwLowDateTime;
	t.HighPart = fad.ftLastWriteTime.dwHighDateTime;
	return static_cast< long long >( t.QuadPart );
#else
	struct stat st = {};
	if( stat( p.c_str(), &st ) != 0 )
		return 0;
	return static_cast< long long >( st.st_mtime );
#endif
}

static bool dirExists( const std::string& path )
{
#if defined( FFGL_WINDOWS )
	DWORD attrs = GetFileAttributesA( path.c_str() );
	return attrs != INVALID_FILE_ATTRIBUTES && ( attrs & FILE_ATTRIBUTE_DIRECTORY );
#else
	struct stat st = {};
	return stat( path.c_str(), &st ) == 0 && S_ISDIR( st.st_mode );
#endif
}

struct SharedKnobBinding
{
	std::string name;
	std::string label;
	GLint loc = -1;
	bool promoted = false;
	float base = 1.0f;
	bool integer = false;
	float minVal = 0.0f;
	float maxVal = 1.0f;
	bool hasRange = false;
	bool logScale = false;
	float smoothScale = 1.0f;
	int bindSlot = -1;
	int sourceOrder = 9999;
};

struct SharedProgramEntry
{
	GLuint program = 0;
	int refs = 0;
	std::vector< SharedKnobBinding > autoKnobs;
};

std::unordered_map< std::string, SharedProgramEntry > g_programCache;

GLuint compileStage( GLenum type, const std::string& src, std::string& log )
{
	GLuint sh = glCreateShader( type );
	const char* s = src.c_str();
	glShaderSource( sh, 1, &s, nullptr );
	glCompileShader( sh );
	GLint ok = 0;
	glGetShaderiv( sh, GL_COMPILE_STATUS, &ok );
	if( !ok )
	{
		char buf[ 8192 ] = {};
		glGetShaderInfoLog( sh, sizeof( buf ) - 1, nullptr, buf );
		log = buf;
		glDeleteShader( sh );
		return 0;
	}
	return sh;
}
}

FFGLShadertoyLoader4::FFGLShadertoyLoader4() :
	clockStart_( std::chrono::steady_clock::now() )
{
	SetMinInputs( 0 );
	SetMaxInputs( 0 );
	SetTimeSupported( true );

	smoothing_ = 0.0f;
	for( int i = 0; i < kNumParams; ++i )
		paramKnob_[ i ] = paramKnobS_[ i ] = 0.5f;

	// Browse (host dialog) + paste path (always works) + built-in samples.
	// Some Resolume builds show a file control that never opens a dialog — paste path is the fallback.
	std::vector< std::string > exts = {
		"glsl", "frag", "fs", "txt", "shader", "pixel", "fsfx",
		".glsl", ".frag", ".fs", ".txt", ".shader"
	};
	SetFileParamInfo( PT_FILE_PATH, "Browse shader", exts, "" );
	SetParamInfo( PT_PATH_TEXT, "Paste path", FF_TYPE_TEXT, "" );
	SetParamInfof( PT_RELOAD, "Reload", FF_TYPE_EVENT );
	SetParamInfo( PT_SPEED, "Speed", FF_TYPE_STANDARD, 1.0f );
	SetParamRange( PT_SPEED, 0.0f, 32.0f );
	SetParamGroup( PT_FILE_PATH, "Shader" );
	SetParamGroup( PT_PATH_TEXT, "Shader" );
	SetParamGroup( PT_RELOAD, "Shader" );
	SetParamGroup( PT_SPEED, "Shader" );

	SetParamInfo( PT_SMOOTHING, "Smoothing", FF_TYPE_STANDARD, 0.0f );
	SetParamRange( PT_SMOOTHING, 0.0f, 1.0f );
	SetParamGroup( PT_SMOOTHING, "Shader" );

	// Preset = Shadertoy author defaults + Speed/Camera. Custom = edit harvested knobs.
	SetOptionParamInfo( PT_PARAM_MODE, "Params", 2, 0.0f );
	SetParamElementInfo( PT_PARAM_MODE, 0, "Preset", 0.0f );
	SetParamElementInfo( PT_PARAM_MODE, 1, "Custom", 1.0f );
	SetParamGroup( PT_PARAM_MODE, "Shader" );

	for( int i = 0; i < kNumParams; ++i )
	{
		unsigned int id = PT_PARAM_BASE + i;
		char nm[ 16 ];
		std::snprintf( nm, sizeof( nm ), "Knob %02d", i + 1 );
		SetParamInfo( id, nm, FF_TYPE_STANDARD, 0.5f );
		SetParamRange( id, 0.0f, 1.0f );
		SetParamGroup( id, "Knobs" );
		SetParamVisibility( id, false, false ); // start in Preset — knobs hidden
	}

	// Resolume's built-in text field is one line and truncates — use Edit code for real pastes.
	SetParamInfo( PT_LIVE_CODE, "Code preview", FF_TYPE_TEXT, "" );
	SetParamInfof( PT_OPEN_EDITOR, "Edit code", FF_TYPE_EVENT );
	SetParamInfof( PT_APPLY_CODE, "Apply code", FF_TYPE_EVENT );
	SetParamGroup( PT_LIVE_CODE, "Knobs" );
	SetParamGroup( PT_OPEN_EDITOR, "Knobs" );
	SetParamGroup( PT_APPLY_CODE, "Knobs" );
	SetParamVisibility( PT_LIVE_CODE, false, false );

	SetParamInfo( PT_ZOOM, "Zoom", FF_TYPE_STANDARD, 1.0f );
	SetParamRange( PT_ZOOM, 0.1f, 10.0f );
	SetParamInfo( PT_PAN_X, "Pan X", FF_TYPE_STANDARD, 0.0f );
	SetParamRange( PT_PAN_X, -1.0f, 1.0f );
	SetParamInfo( PT_PAN_Y, "Pan Y", FF_TYPE_STANDARD, 0.0f );
	SetParamRange( PT_PAN_Y, -1.0f, 1.0f );
	SetParamInfo( PT_ROTATE, "Rotate", FF_TYPE_STANDARD, 0.0f );
	SetParamRange( PT_ROTATE, -180.0f, 180.0f );
	SetParamGroup( PT_ZOOM, "Camera" );
	SetParamGroup( PT_PAN_X, "Camera" );
	SetParamGroup( PT_PAN_Y, "Camera" );
	SetParamGroup( PT_ROTATE, "Camera" );

	SetParamInfo( PT_BRIGHTNESS, "Brightness", FF_TYPE_STANDARD, 1.0f );
	SetParamRange( PT_BRIGHTNESS, 0.0f, 4.0f );
	SetOptionParamInfo( PT_ALPHA_MODE, "Alpha", 3, 0.0f );
	SetParamElementInfo( PT_ALPHA_MODE, 0, "Opaque", 0.0f );
	SetParamElementInfo( PT_ALPHA_MODE, 1, "Shader alpha", 1.0f );
	SetParamElementInfo( PT_ALPHA_MODE, 2, "Luma key", 2.0f );
	SetParamGroup( PT_BRIGHTNESS, "Output" );
	SetParamGroup( PT_ALPHA_MODE, "Output" );

	FFGLLog::LogToHost( "Created ShaderToy v4" );
}

void FFGLShadertoyLoader4::releaseProgramRef()
{
	if( program_ == 0 )
		return;

	if( holdsSharedProgram_ && !programCacheKey_.empty() )
	{
		auto it = g_programCache.find( programCacheKey_ );
		if( it != g_programCache.end() )
		{
			it->second.refs--;
			if( it->second.refs <= 0 )
			{
				if( it->second.program != 0 )
					glDeleteProgram( it->second.program );
				g_programCache.erase( it );
			}
		}
	}
	else
		glDeleteProgram( program_ );

	program_ = 0;
	holdsSharedProgram_ = false;
	programCacheKey_.clear();
	autoKnobs_.clear();
}

void FFGLShadertoyLoader4::releaseProgram()
{
	releaseProgramRef();
}

std::string FFGLShadertoyLoader4::makeProgramCacheKey() const
{
	const std::string ver = ":v414";
	if( filePath_.empty() )
		return std::string( "__builtin__:" ) + std::to_string( lastFileTime_ ) + ver;
	return filePath_ + ":" + std::to_string( lastFileTime_ ) + ver;
}

std::string FFGLShadertoyLoader4::normalizeShaderPath( const std::string& raw )
{
	std::string p = raw;
	while( !p.empty() && ( p.back() == ' ' || p.back() == '\t' || p.back() == '\r' || p.back() == '\n' ) )
		p.pop_back();
	size_t start = 0;
	while( start < p.size() && ( p[ start ] == ' ' || p[ start ] == '\t' ) )
		++start;
	if( start > 0 )
		p = p.substr( start );
	if( p.size() >= 2 && p.front() == '"' && p.back() == '"' )
		p = p.substr( 1, p.size() - 2 );

	// Resolume / browsers sometimes pass file:///C:/...
	auto startsWithCI = []( const std::string& s, const char* prefix ) {
		size_t n = std::strlen( prefix );
		if( s.size() < n )
			return false;
		for( size_t i = 0; i < n; ++i )
		{
			char a = s[ i ], b = prefix[ i ];
			if( a >= 'A' && a <= 'Z' ) a = static_cast< char >( a - 'A' + 'a' );
			if( b >= 'A' && b <= 'Z' ) b = static_cast< char >( b - 'A' + 'a' );
			if( a != b )
				return false;
		}
		return true;
	};
	if( startsWithCI( p, "file:///" ) )
		p = p.substr( 8 );
	else if( startsWithCI( p, "file://" ) )
		p = p.substr( 7 );

#if defined( FFGL_WINDOWS )
	for( char& ch : p )
		if( ch == '/' )
			ch = '\\';
#else
	for( char& ch : p )
		if( ch == '\\' )
			ch = '/';
#endif

	// Decode simple %20 spaces from URI-ish paths
	for( size_t i = 0; i + 2 < p.size(); ++i )
	{
		if( p[ i ] == '%' && p[ i + 1 ] == '2' && ( p[ i + 2 ] == '0' ) )
		{
			p.replace( i, 3, " " );
		}
	}
	return p;
}

bool FFGLShadertoyLoader4::readShaderFile( const std::string& path, std::string& outCode, std::string& err ) const
{
	outCode.clear();
	err.clear();
	if( path.empty() )
	{
		err = "empty path";
		return false;
	}

	std::ifstream f( path, std::ios::binary );
	if( !f )
	{
		err = "could not open file (check path / permissions)";
		return false;
	}
	std::stringstream ss;
	ss << f.rdbuf();
	outCode = ss.str();
	// Strip UTF-8 BOM (common in Notepad / Gumroad .txt exports)
	if( outCode.size() >= 3 &&
		static_cast< unsigned char >( outCode[ 0 ] ) == 0xEF &&
		static_cast< unsigned char >( outCode[ 1 ] ) == 0xBB &&
		static_cast< unsigned char >( outCode[ 2 ] ) == 0xBF )
	{
		outCode.erase( 0, 3 );
	}
	if( outCode.empty() )
	{
		err = "file is empty";
		return false;
	}
	return true;
}

void FFGLShadertoyLoader4::queueLoadPath( const std::string& path )
{
	std::string n = normalizeShaderPath( path );
	if( n.empty() )
		return;
	pendingPath_ = n;
	pendingReload_ = true;
	pathText_ = n;
}

bool FFGLShadertoyLoader4::tryAcquireSharedProgram( const std::string& key )
{
	auto it = g_programCache.find( key );
	if( it == g_programCache.end() || it->second.program == 0 )
		return false;

	releaseProgramRef();
	program_ = it->second.program;
	holdsSharedProgram_ = true;
	programCacheKey_ = key;
	it->second.refs++;

	autoKnobs_.clear();
	autoKnobs_.reserve( it->second.autoKnobs.size() );
	for( const auto& kb : it->second.autoKnobs )
	{
		AutoKnob ak;
		ak.name = kb.name;
		ak.label = kb.label;
		ak.loc = kb.loc;
		ak.promoted = kb.promoted;
		ak.base = kb.base;
		ak.integer = kb.integer;
		ak.minVal = kb.minVal;
		ak.maxVal = kb.maxVal;
		ak.hasRange = kb.hasRange;
		ak.logScale = kb.logScale;
		ak.smoothScale = kb.smoothScale;
		ak.bindSlot = kb.bindSlot;
		ak.sourceOrder = kb.sourceOrder;
		autoKnobs_.push_back( ak );
	}

	cacheUniformLocations();
	applyDynamicParamUI();
	hasError_ = false;
	compileLog_.clear();
	smoothInit_ = false;
	return true;
}

void FFGLShadertoyLoader4::publishSharedProgram( const std::string& key )
{
	auto it = g_programCache.find( key );
	if( it != g_programCache.end() && it->second.program != 0 && it->second.program != program_ )
	{
		if( it->second.refs <= 0 )
			glDeleteProgram( it->second.program );
		else
		{
			// Another instance still holds the old program for this key; publish as a fresh entry.
			const std::string alt = key + "#" + std::to_string( program_ );
			publishSharedProgram( alt );
			return;
		}
	}

	SharedProgramEntry entry;
	entry.program = program_;
	entry.refs = 1;
	entry.autoKnobs.reserve( autoKnobs_.size() );
	for( const auto& ak : autoKnobs_ )
	{
		SharedKnobBinding kb;
		kb.name = ak.name;
		kb.label = ak.label;
		kb.loc = ak.loc;
		kb.promoted = ak.promoted;
		kb.base = ak.base;
		kb.integer = ak.integer;
		kb.minVal = ak.minVal;
		kb.maxVal = ak.maxVal;
		kb.hasRange = ak.hasRange;
		kb.logScale = ak.logScale;
		kb.smoothScale = ak.smoothScale;
		kb.bindSlot = ak.bindSlot;
		kb.sourceOrder = ak.sourceOrder;
		entry.autoKnobs.push_back( kb );
	}

	g_programCache[ key ] = entry;
	holdsSharedProgram_ = true;
	programCacheKey_ = key;
}

void FFGLShadertoyLoader4::cacheUniformLocations()
{
	locResolution_ = glGetUniformLocation( program_, "iResolution" );
	locTime_       = glGetUniformLocation( program_, "iTime" );
	locTimeDelta_  = glGetUniformLocation( program_, "iTimeDelta" );
	locFrame_      = glGetUniformLocation( program_, "iFrame" );
	locFrameRate_  = glGetUniformLocation( program_, "iFrameRate" );
	locMouse_      = glGetUniformLocation( program_, "iMouse" );
	locDate_       = glGetUniformLocation( program_, "iDate" );
	locChannel0_   = glGetUniformLocation( program_, "iChannel0" );
	locChannel1_   = glGetUniformLocation( program_, "iChannel1" );
	locChannel2_   = glGetUniformLocation( program_, "iChannel2" );
	locChannel3_   = glGetUniformLocation( program_, "iChannel3" );
	locKnob1_      = glGetUniformLocation( program_, "Knob1" );
	locKnob2_      = glGetUniformLocation( program_, "Knob2" );
	locKnob3_      = glGetUniformLocation( program_, "Knob3" );
	locKnob4_      = glGetUniformLocation( program_, "Knob4" );
	locZoom_       = glGetUniformLocation( program_, "uStZoom" );
	locPan_        = glGetUniformLocation( program_, "uStPan" );
	locRot_        = glGetUniformLocation( program_, "uStRot" );
	locAlphaMode_  = glGetUniformLocation( program_, "uStAlphaMode" );
	locBrightness_ = glGetUniformLocation( program_, "uStBrightness" );
}

namespace
{
std::string trimCopy( std::string s )
{
	const auto a = s.find_first_not_of( " \t\r\n" );
	if( a == std::string::npos )
		return {};
	const auto b = s.find_last_not_of( " \t\r\n" );
	return s.substr( a, b - a + 1 );
}

std::string lowerCopy( std::string s )
{
	for( char& c : s )
		c = static_cast< char >( std::tolower( static_cast< unsigned char >( c ) ) );
	return s;
}

bool parseHintFloat( const std::string& tok, float& out )
{
	char* end = nullptr;
	out = std::strtof( tok.c_str(), &end );
	return end != tok.c_str();
}

std::string unquote( std::string s )
{
	s = trimCopy( s );
	if( s.size() >= 2 &&
		( ( s.front() == '"' && s.back() == '"' ) || ( s.front() == '\'' && s.back() == '\'' ) ) )
		return s.substr( 1, s.size() - 2 );
	return s;
}

void splitTokens( const std::string& line, std::vector< std::string >& out )
{
	out.clear();
	std::istringstream iss( line );
	std::string tok;
	while( iss >> tok )
		out.push_back( tok );
}
} // anonymous namespace (trim/hint helpers)


FFGLShadertoyLoader4::ParamHint& FFGLShadertoyLoader4::hintFor( const std::string& name )
{
	return shaderHints_[ name ];
}

void FFGLShadertoyLoader4::mergeHintIntoPromoted( PromotedParam& p, const ParamHint& h ) const
{
	if( !h.label.empty() )
		p.label = h.label;
	if( h.hasRange )
	{
		p.minVal = h.minVal;
		p.maxVal = h.maxVal;
		p.hasRange = true;
		p.logScale = h.logScale;
	}
	if( h.priority > p.priority )
		p.priority = h.priority;
	if( h.bindSlot >= 0 )
		p.bindSlot = h.bindSlot;
	if( h.sourceOrder < p.sourceOrder )
		p.sourceOrder = h.sourceOrder;
	if( h.smoothScale > 0.0f )
		p.smoothScale = h.smoothScale;
	if( h.integer )
		p.integer = true;
}

void FFGLShadertoyLoader4::mergeHintIntoAutoKnob( AutoKnob& ak, const ParamHint& h ) const
{
	if( !h.label.empty() )
		ak.label = h.label;
	if( h.hasRange )
	{
		ak.minVal = h.minVal;
		ak.maxVal = h.maxVal;
		ak.hasRange = true;
		ak.logScale = h.logScale;
	}
	if( h.bindSlot >= 0 )
		ak.bindSlot = h.bindSlot;
	if( h.sourceOrder < ak.sourceOrder )
		ak.sourceOrder = h.sourceOrder;
	if( h.smoothScale > 0.0f )
		ak.smoothScale = h.smoothScale;
	if( h.integer )
		ak.integer = true;
}

void FFGLShadertoyLoader4::scanDeclaredUniforms( const std::string& src )
{
	int lineNo = 0;
	std::istringstream in( src );
	std::string line;
	while( std::getline( in, line ) )
	{
		++lineNo;
		std::string trimmed = trimCopy( line );
		if( trimmed.empty() || trimmed[ 0 ] == '#' )
			continue;
		const std::string lower = lowerCopy( trimmed );
		bool isFloat = lower.find( "uniform float " ) == 0;
		bool isInt = !isFloat && lower.find( "uniform int " ) == 0;
		if( !isFloat && !isInt )
			continue;
		size_t start = isFloat ? 14 : 12;
		size_t ns = trimmed.find_first_not_of( " \t", start );
		if( ns == std::string::npos )
			continue;
		size_t ne = ns;
		while( ne < trimmed.size() &&
			( std::isalnum( static_cast< unsigned char >( trimmed[ ne ] ) ) || trimmed[ ne ] == '_' ) )
			++ne;
		std::string name = trimmed.substr( ns, ne - ns );
		if( name.empty() )
			continue;

		ParamHint& h = hintFor( name );
		h.name = name;
		h.integer = isInt;
		h.priority = std::max( h.priority, 120 );
		h.sourceOrder = std::min( h.sourceOrder, lineNo );

		size_t eq = trimmed.find( '=', ne );
		if( eq != std::string::npos )
		{
			std::string val = trimmed.substr( eq + 1 );
			size_t semi = val.find( ';' );
			if( semi != std::string::npos )
				val = val.substr( 0, semi );
			val = trimCopy( val );
			float base = 0.0f;
			if( parseHintFloat( val, base ) )
			{
				h.base = base;
				if( !h.hasRange )
				{
					const float span = std::max( std::abs( base ) * 2.0f, 1.0f );
					h.minVal = base - span;
					h.maxVal = base + span;
					h.hasRange = true;
				}
			}
		}
	}
}

void FFGLShadertoyLoader4::ingestShaderHints( const std::string& src )
{
	shaderHints_.clear();
	scanDeclaredUniforms( src );

	std::istringstream in( src );
	std::string line;
	while( std::getline( in, line ) )
	{
		const size_t cmt = line.find( "//" );
		if( cmt == std::string::npos )
			continue;
		std::string anno = trimCopy( line.substr( cmt + 2 ) );
		if( anno.empty() || anno[ 0 ] != '@' )
			continue;

		std::vector< std::string > tok;
		splitTokens( anno, tok );
		if( tok.size() < 2 )
			continue;
		const std::string cmd = lowerCopy( tok[ 0 ].substr( 1 ) );

		auto applyRange = [ & ]( const std::string& name, float a, float b ) {
			ParamHint& h = hintFor( name );
			h.name = name;
			h.minVal = std::min( a, b );
			h.maxVal = std::max( a, b );
			h.hasRange = true;
			h.priority = std::max( h.priority, 140 );
		};

		if( ( cmd == "param" || cmd == "knob" || cmd == "range" || cmd == "log" ) && tok.size() >= 4 )
		{
			const std::string& name = tok[ 1 ];
			float a = 0.0f, b = 0.0f;
			if( !parseHintFloat( tok[ 2 ], a ) || !parseHintFloat( tok[ 3 ], b ) )
				continue;
			applyRange( name, a, b );
			ParamHint& h = shaderHints_[ name ];
			if( cmd == "log" )
				h.logScale = true;
			if( tok.size() >= 5 )
				h.label = unquote( tok[ 4 ] );
			for( size_t i = 5; i < tok.size(); ++i )
				h.label += ( h.label.empty() ? "" : " " ) + unquote( tok[ i ] );
		}
		else if( cmd == "label" && tok.size() >= 3 )
		{
			ParamHint& h = hintFor( tok[ 1 ] );
			h.name = tok[ 1 ];
			h.label = unquote( tok[ 2 ] );
			for( size_t i = 3; i < tok.size(); ++i )
				h.label += " " + unquote( tok[ i ] );
			h.priority = std::max( h.priority, 130 );
		}
		else if( cmd == "smooth" && tok.size() >= 3 )
		{
			ParamHint& h = hintFor( tok[ 1 ] );
			h.name = tok[ 1 ];
			parseHintFloat( tok[ 2 ], h.smoothScale );
			h.priority = std::max( h.priority, 125 );
		}
		else if( cmd == "bind" && tok.size() >= 3 )
		{
			float slotF = 0.0f;
			if( !parseHintFloat( tok[ 1 ], slotF ) )
				continue;
			const int slot = static_cast< int >( slotF + 0.5f ) - 1;
			ParamHint& h = hintFor( tok[ 2 ] );
			h.name = tok[ 2 ];
			h.bindSlot = slot;
			h.priority = std::max( h.priority, 200 );
		}
		else if( cmd == "integer" && tok.size() >= 2 )
		{
			ParamHint& h = hintFor( tok[ 1 ] );
			h.name = tok[ 1 ];
			h.integer = true;
			h.priority = std::max( h.priority, 122 );
		}
	}
}

namespace
{
// Built-in names we manage ourselves; everything else a shader declares is fair game
// for an auto-knob binding.
bool isReservedUniform( const std::string& name )
{
	static const char* reserved[] = {
		"iResolution", "iTime", "iTimeDelta", "iFrameRate", "iFrame", "iMouse",
		"iDate", "iSampleRate", "iChannel0", "iChannel1", "iChannel2", "iChannel3",
		"iChannelResolution", "iChannelTime", "Knob1", "Knob2", "Knob3", "Knob4",
		"uStZoom", "uStPan", "uStRot", "uStAlphaMode", "uStBrightness"
	};
	for( const char* r : reserved )
		if( name == r )
			return true;
	// Compiler-generated / system names.
	if( name.rfind( "gl_", 0 ) == 0 || name.rfind( "_ffgl", 0 ) == 0 )
		return true;
	return false;
}

// Only skip true math constants — iteration counts, distances, steps etc. are fair
// game because cranking them is exactly how you find clone / glitch territory.
bool isLikelyConstantName( const std::string& name )
{
	std::string u;
	for( char c : name )
		u.push_back( static_cast< char >( std::toupper( static_cast< unsigned char >( c ) ) ) );
	static const char* consts[] = {
		"PI", "TWOPI", "TWO_PI", "TAU", "HALFPI", "HALF_PI", "PHI", "E", "SQRT2",
		"EPS", "EPSILON", "DEG2RAD", "RAD2DEG"
	};
	for( const char* c : consts )
		if( u == c )
			return true;
	return false;
}

// Parse a single numeric literal (int or float). Rejects expressions like 1+2.
bool parseNumericLiteral( const std::string& raw, float& out, bool& isInt )
{
	std::string core = raw;
	size_t last = core.find_last_not_of( " \t\r" );
	if( last == std::string::npos )
		return false;
	core = core.substr( 0, last + 1 );
	if( !core.empty() && ( core.back() == 'f' || core.back() == 'F' ) )
		core.pop_back();
	if( core.empty() )
		return false;
	bool hasDot = core.find( '.' ) != std::string::npos;
	bool hasExp = core.find( 'e' ) != std::string::npos || core.find( 'E' ) != std::string::npos;
	isInt = !hasDot && !hasExp;
	for( char ch : core )
	{
		if( !( std::isdigit( static_cast< unsigned char >( ch ) ) || ch == '.' ||
			ch == '-' || ch == '+' || ch == 'e' || ch == 'E' ) )
			return false;
	}
	try
	{
		out = std::stof( core );
		return true;
	}
	catch( ... )
	{
		return false;
	}
}

// A uniform can't initialise a `const` and can't be an array size, so promoting a
// #define used in either spot would break compilation. Detect those uses (on a
// word boundary) so we can leave such defines alone.
bool macroUnsafeToPromote( const std::string& src, const std::string& name )
{
	if( name.empty() )
		return true;
	size_t pos = 0;
	while( ( pos = src.find( name, pos ) ) != std::string::npos )
	{
		size_t end = pos + name.size();
		bool leftBound  = ( pos == 0 ) ||
			!( std::isalnum( static_cast< unsigned char >( src[ pos - 1 ] ) ) || src[ pos - 1 ] == '_' );
		bool rightBound = ( end >= src.size() ) ||
			!( std::isalnum( static_cast< unsigned char >( src[ end ] ) ) || src[ end ] == '_' );
		if( leftBound && rightBound )
		{
			// Array size: [ NAME ] (allow surrounding spaces).
			size_t l = pos;
			while( l > 0 && ( src[ l - 1 ] == ' ' || src[ l - 1 ] == '\t' ) )
				l--;
			size_t r = end;
			while( r < src.size() && ( src[ r ] == ' ' || src[ r ] == '\t' ) )
				r++;
			if( ( l > 0 && src[ l - 1 ] == '[' ) || ( r < src.size() && src[ r ] == ']' ) )
				return true;
			// const initialiser: the line this use sits on starts with "const".
			size_t ls = src.rfind( '\n', pos );
			ls = ( ls == std::string::npos ) ? 0 : ls + 1;
			size_t fnb = src.find_first_not_of( " \t", ls );
			if( fnb != std::string::npos && src.compare( fnb, 6, "const " ) == 0 )
				return true;
		}
		pos = end;
	}
	return false;
}

// Mutable float/int locals that get written again (scale *= k) must not become uniforms.
bool identifierHasExtraAssignment( const std::string& src, const std::string& name )
{
	if( name.empty() )
		return true;
	int assigns = 0;
	size_t pos = 0;
	while( ( pos = src.find( name, pos ) ) != std::string::npos )
	{
		const size_t end = pos + name.size();
		const bool leftBound = ( pos == 0 ) ||
			!( std::isalnum( static_cast< unsigned char >( src[ pos - 1 ] ) ) || src[ pos - 1 ] == '_' );
		const bool rightBound = ( end >= src.size() ) ||
			!( std::isalnum( static_cast< unsigned char >( src[ end ] ) ) || src[ end ] == '_' );
		if( leftBound && rightBound )
		{
			size_t r = end;
			while( r < src.size() && ( src[ r ] == ' ' || src[ r ] == '\t' ) )
				++r;
			if( r < src.size() )
			{
				if( src[ r ] == '=' && ( r + 1 >= src.size() || src[ r + 1 ] != '=' ) )
					++assigns;
				else if( ( src[ r ] == '+' || src[ r ] == '-' || src[ r ] == '*' || src[ r ] == '/' || src[ r ] == '%' ) &&
					r + 1 < src.size() && src[ r + 1 ] == '=' )
					++assigns;
				else if( ( src[ r ] == '+' || src[ r ] == '-' ) &&
					r + 1 < src.size() && src[ r + 1 ] == src[ r ] )
					++assigns;
			}
		}
		pos = end;
	}
	return assigns > 1;
}

// Rank a candidate uniform by how versatile / useful it is to expose on a knob.
// Higher wins the limited slots: scale / zoom / position / speed / detail style
// names beat obscure ones so the knobs land on something that visibly does work.
int knobUsefulnessScore( const std::string& name )
{
	std::string l;
	for( char c : name )
		l.push_back( static_cast< char >( std::tolower( static_cast< unsigned char >( c ) ) ) );
	struct KW { const char* kw; int w; };
	static const KW kws[] = {
		// most versatile, whole-scene shaping
		{ "scale", 40 }, { "zoom", 40 }, { "fov", 36 }, { "size", 34 }, { "speed", 34 },
		{ "warp", 32 }, { "twist", 32 }, { "fold", 32 }, { "detail", 30 }, { "density", 30 },
		{ "morph", 30 }, { "amount", 28 }, { "scl", 28 },
		{ "clone", 28 }, { "repeat", 28 }, { "mirror", 26 }, { "tile", 26 },
		{ "layer", 24 }, { "copy", 24 }, { "phase", 24 }, { "cycle", 24 },
		// raymarch / geometry / motion
		{ "radius", 26 }, { "march", 26 }, { "ray", 24 }, { "dist", 24 }, { "depth", 24 },
		{ "height", 24 }, { "thick", 24 }, { "pos", 22 }, { "offset", 22 }, { "angle", 22 },
		{ "rot", 22 }, { "octave", 22 }, { "iter", 22 }, { "freq", 22 }, { "amp", 22 },
		{ "power", 22 }, { "fractal", 22 }, { "mandel", 22 }, { "noise", 20 }, { "turb", 20 },
		{ "flow", 20 },
		// look / shading
		{ "intens", 18 }, { "glow", 18 }, { "bright", 18 }, { "gain", 18 }, { "contrast", 16 },
		{ "sat", 14 }, { "hue", 14 }, { "color", 14 }, { "mix", 14 }, { "blend", 14 },
		{ "fade", 12 }, { "threshold", 12 }, { "sharp", 12 }, { "blur", 12 }, { "count", 12 }
	};
	int best = 0;
	for( const KW& k : kws )
		if( l.find( k.kw ) != std::string::npos && k.w > best )
			best = k.w;
	return best;
}
}

void FFGLShadertoyLoader4::collectAutoKnobs( const std::vector< PromotedParam >& promoted )
{
	autoKnobs_.assign( static_cast< size_t >( kNumParams ), AutoKnob{} );
	GLint count = 0;
	glGetProgramiv( program_, GL_ACTIVE_UNIFORMS, &count );

	auto promotedMeta = [ &promoted ]( const std::string& n ) -> const PromotedParam* {
		for( const auto& p : promoted )
			if( p.name == n )
				return &p;
		return nullptr;
	};

	std::vector< std::string > names;
	for( GLint i = 0; i < count; ++i )
	{
		char nm[ 256 ] = {};
		GLsizei len = 0;
		GLint size = 0;
		GLenum type = 0;
		glGetActiveUniform( program_, i, sizeof( nm ) - 1, &len, &size, &type, nm );
		std::string name( nm );
		size_t br = name.find( '[' );
		if( br != std::string::npos )
			name = name.substr( 0, br );
		if( type != GL_FLOAT || size != 1 || isReservedUniform( name ) )
			continue;
		names.push_back( name );
	}

	std::sort( names.begin(), names.end(), [ & ]( const std::string& a, const std::string& b ) {
		const PromotedParam* ma = promotedMeta( a );
		const PromotedParam* mb = promotedMeta( b );
		auto hintPri = [ & ]( const std::string& n, const PromotedParam* m ) {
			int p = m ? m->priority : knobUsefulnessScore( n ) + 25;
			auto hit = shaderHints_.find( n );
			if( hit != shaderHints_.end() )
				p = std::max( p, hit->second.priority );
			return p;
		};
		const int pa = hintPri( a, ma );
		const int pb = hintPri( b, mb );
		if( pa != pb )
			return pa > pb;
		return a < b;
	} );

	std::vector< AutoKnob > ranked;
	ranked.reserve( names.size() );
	for( const std::string& name : names )
	{
		GLint loc = glGetUniformLocation( program_, name.c_str() );
		if( loc < 0 )
			continue;
		AutoKnob ak;
		ak.name = name;
		ak.loc = loc;
		ak.base = 1.0f;
		if( const PromotedParam* meta = promotedMeta( name ) )
		{
			ak.promoted = true;
			ak.base = meta->base;
			ak.integer = meta->integer;
			ak.label = meta->label;
			ak.minVal = meta->minVal;
			ak.maxVal = meta->maxVal;
			ak.hasRange = meta->hasRange;
			ak.logScale = meta->logScale;
			ak.smoothScale = meta->smoothScale;
			ak.bindSlot = meta->bindSlot;
			ak.sourceOrder = meta->sourceOrder;
		}
		auto hintIt = shaderHints_.find( name );
		if( hintIt != shaderHints_.end() )
			mergeHintIntoAutoKnob( ak, hintIt->second );
		ranked.push_back( ak );
	}

	std::vector< char > filled( static_cast< size_t >( kNumParams ), 0 );
	std::vector< char > used( ranked.size(), 0 );

	for( size_t i = 0; i < ranked.size(); ++i )
	{
		const int slot = ranked[ i ].bindSlot;
		if( slot < 0 || slot >= kNumParams || filled[ static_cast< size_t >( slot ) ] )
			continue;
		autoKnobs_[ static_cast< size_t >( slot ) ] = ranked[ i ];
		filled[ static_cast< size_t >( slot ) ] = 1;
		used[ i ] = 1;
	}

	size_t nextFree = 0;
	for( size_t i = 0; i < ranked.size(); ++i )
	{
		if( used[ i ] )
			continue;
		while( nextFree < static_cast< size_t >( kNumParams ) && filled[ nextFree ] )
			++nextFree;
		if( nextFree >= static_cast< size_t >( kNumParams ) )
			break;
		autoKnobs_[ nextFree ] = ranked[ i ];
		filled[ nextFree ] = 1;
		++nextFree;
	}

	int bound = 0;
	for( int i = 0; i < kNumParams; ++i )
	{
		if( autoKnobs_[ static_cast< size_t >( i ) ].loc < 0 )
			continue;
		++bound;
		FFGLLog::LogToHost(
			( "ShaderToy v4: Knob " + std::to_string( i + 1 ) + " -> " +
				autoKnobs_[ static_cast< size_t >( i ) ].name ).c_str() );
	}

	if( bound == 0 )
		FFGLLog::LogToHost( "ShaderToy v4: no bindable params — add #define or uniform float" );
	else
		FFGLLog::LogToHost(
			( "ShaderToy v4: " + std::to_string( bound ) + " shader knobs bound" ).c_str() );
}

void FFGLShadertoyLoader4::applyDynamicParamUI()
{
	for( int i = 0; i < kNumParams; ++i )
	{
		unsigned int id = PT_PARAM_BASE + i;
		if( i < static_cast< int >( autoKnobs_.size() ) && autoKnobs_[ i ].loc >= 0 )
		{
			std::string nm = !autoKnobs_[ i ].label.empty() ? autoKnobs_[ i ].label : autoKnobs_[ i ].name;
			if( nm.size() > 15 )
				nm = nm.substr( 0, 15 );
			SetParamDisplayName( id, nm, true );
		}
		else
		{
			char nm[ 16 ];
			std::snprintf( nm, sizeof( nm ), "Knob %02d", i + 1 );
			SetParamDisplayName( id, nm, true );
		}
	}
	resetKnobsToDefaults();
	applyParamModeUI();
	pushLiveCodeToHost();
}

void FFGLShadertoyLoader4::pushLiveCodeToHost()
{
	// Tell Resolume to re-query GetTextParameter so Live GLSL shows the loaded source.
	RaiseParamEvent( PT_LIVE_CODE, FF_EVENT_FLAG_VALUE );
}

void FFGLShadertoyLoader4::enterPresetMode()
{
	paramMode_ = 0;
	applyParamModeUI();
	RaiseParamEvent( PT_PARAM_MODE, FF_EVENT_FLAG_VALUE );
}

std::string FFGLShadertoyLoader4::normalizeLiveShaderSource( std::string s )
{
	if( s.size() >= 3 &&
		static_cast< unsigned char >( s[ 0 ] ) == 0xEF &&
		static_cast< unsigned char >( s[ 1 ] ) == 0xBB &&
		static_cast< unsigned char >( s[ 2 ] ) == 0xBF )
	{
		s.erase( 0, 3 );
	}
	{
		std::string uni;
		uni.reserve( s.size() );
		for( size_t i = 0; i < s.size(); ++i )
		{
			if( s[ i ] == '\r' )
			{
				if( i + 1 < s.size() && s[ i + 1 ] == '\n' )
					continue;
				uni.push_back( '\n' );
			}
			else
				uni.push_back( s[ i ] );
		}
		s.swap( uni );
	}

	const size_t startFence = s.find( "```" );
	if( startFence != std::string::npos )
	{
		size_t start = startFence + 3;
		while( start < s.size() && s[ start ] != '\n' )
			++start;
		if( start < s.size() && s[ start ] == '\n' )
			++start;
		const size_t endFence = s.find( "```", start );
		if( endFence != std::string::npos )
			s = s.substr( start, endFence - start );
	}

	{
		std::string out;
		out.reserve( s.size() );
		size_t i = 0;
		while( i < s.size() )
		{
			size_t e = s.find( '\n', i );
			if( e == std::string::npos )
				e = s.size();
			std::string line = s.substr( i, e - i );
			std::string lower = line;
			for( char& c : lower )
				c = static_cast< char >( std::tolower( static_cast< unsigned char >( c ) ) );
			const bool drop =
				lower.find( "#version" ) != std::string::npos ||
				lower.find( "precision " ) != std::string::npos;
			if( !drop )
			{
				out.append( line );
				out.push_back( '\n' );
			}
			i = ( e < s.size() ) ? e + 1 : e;
		}
		s.swap( out );
	}

	while( !s.empty() && ( s.back() == ' ' || s.back() == '\t' || s.back() == '\n' ) )
		s.pop_back();
	size_t start = 0;
	while( start < s.size() && ( s[ start ] == ' ' || s[ start ] == '\t' || s[ start ] == '\n' ) )
		++start;
	if( start > 0 )
		s = s.substr( start );
	return s;
}

std::string FFGLShadertoyLoader4::adaptForeignShaderSource( std::string s )
{
	// Already Shadertoy Image-pass?
	if( s.find( "mainImage" ) != std::string::npos )
		return s;

	const bool looksWebGL1 =
		s.find( "gl_FragColor" ) != std::string::npos ||
		s.find( "varying " ) != std::string::npos ||
		s.find( "attribute " ) != std::string::npos ||
		( s.find( "void main" ) != std::string::npos && s.find( "mainImage" ) == std::string::npos );

	if( !looksWebGL1 )
	{
		// Bare snippet → wrap
		if( s.find( "void main" ) == std::string::npos )
		{
			FFGLLog::LogToHost( "ShaderToy v4: wrapped paste in mainImage() (forgiveness)" );
			return
				"void mainImage( out vec4 fragColor, in vec2 fragCoord )\n{\n"
				+ s +
				"\n}\n";
		}
		return s;
	}

	FFGLLog::LogToHost( "ShaderToy v4: adapting WebGL1 / ShaderFrog-style fragment" );

	// Drop varying/attribute declarations (we synthesize varyings in the wrapper).
	{
		std::string out;
		out.reserve( s.size() );
		size_t i = 0;
		while( i < s.size() )
		{
			size_t e = s.find( '\n', i );
			if( e == std::string::npos )
				e = s.size();
			std::string line = s.substr( i, e - i );
			std::string trim = line;
			size_t a = trim.find_first_not_of( " \t" );
			if( a != std::string::npos )
				trim = trim.substr( a );
			const bool drop =
				trim.compare( 0, 8, "varying " ) == 0 ||
				trim.compare( 0, 10, "attribute " ) == 0 ||
				trim.compare( 0, 13, "uniform float time" ) == 0; // mapped to iTime
			if( !drop )
			{
				out.append( line );
				out.push_back( '\n' );
			}
			i = ( e < s.size() ) ? e + 1 : e;
		}
		s.swap( out );
	}

	// gl_FragColor → _stFrogOut
	{
		std::string out;
		out.reserve( s.size() + 16 );
		for( size_t i = 0; i < s.size(); )
		{
			if( s.compare( i, 12, "gl_FragColor" ) == 0 )
			{
				out += "_stFrogOut";
				i += 12;
			}
			else
			{
				out.push_back( s[ i ] );
				++i;
			}
		}
		s.swap( out );
	}

	// void main( → void _stFrogMain(
	{
		std::string out;
		out.reserve( s.size() + 16 );
		for( size_t i = 0; i < s.size(); )
		{
			if( s.compare( i, 9, "void main" ) == 0 )
			{
				size_t j = i + 9;
				while( j < s.size() && ( s[ j ] == ' ' || s[ j ] == '\t' ) )
					++j;
				if( j < s.size() && s[ j ] == '(' )
				{
					out += "void _stFrogMain";
					i += 9;
					continue;
				}
			}
			out.push_back( s[ i ] );
			++i;
		}
		s.swap( out );
	}

	// Alias common host clocks / synthesize mesh varyings for fullscreen use.
	const char* preamble = "#define time iTime\n";
	const char* wrap =
		"void mainImage( out vec4 fragColor, in vec2 fragCoord )\n"
		"{\n"
		"\tvec2 vUv = fragCoord / max( iResolution.xy, vec2( 1.0 ) );\n"
		"\tvec2 _p = ( fragCoord - 0.5 * iResolution.xy ) / max( iResolution.y, 1.0 );\n"
		"\tvec3 vPosition = vec3( _p, 0.0 );\n"
		"\tvec3 vNormal = vec3( 0.0, 0.0, 1.0 );\n"
		"\tvec3 vPattern = vPosition;\n"
		"\tvec4 _stFrogOut = vec4( 0.0, 0.0, 0.0, 1.0 );\n"
		"\t_stFrogMain();\n"
		"\tfragColor = _stFrogOut;\n"
		"}\n";

	return std::string( preamble ) + s + "\n" + wrap;
}

std::string FFGLShadertoyLoader4::prepareUserShaderSource( std::string s )
{
	s = normalizeLiveShaderSource( std::move( s ) );
	if( s.empty() )
		return s;
	return adaptForeignShaderSource( std::move( s ) );
}

bool FFGLShadertoyLoader4::applyLiveCodeNow()
{
	const std::string original = normalizeLiveShaderSource( liveCode_ );
	if( original.empty() )
	{
		FFGLLog::LogToHost( "ShaderToy v4: Live GLSL empty — use Edit code, paste, Apply" );
		return false;
	}

	const std::string prepared = prepareUserShaderSource( original );
	// Light compile: no deep literal nuke (keeps FPS / show-safe on re-Apply).
	if( !buildProgram( prepared, true ) )
	{
		FFGLLog::LogToHost( "ShaderToy v4: live Apply failed — kept previous shader" );
		return false;
	}

	// Source of truth stays the editor text — do NOT bind a watched temp file
	// (that was fighting mid-edit / re-Apply).
	liveCode_ = original;
	filePath_.clear();
	pathText_.clear();
	lastFileTime_ = 0;
	liveSourceActive_ = true;
	enterPresetMode();
	pushLiveCodeToHost();
	FFGLLog::LogToHost(
		"ShaderToy v4: live code applied (Params → Preset). Switch to Custom for knobs." );
	return true;
}

void FFGLShadertoyLoader4::applyParamModeUI()
{
	const bool custom = ( paramMode_ != 0 );
	for( int i = 0; i < kNumParams; ++i )
	{
		unsigned int id = PT_PARAM_BASE + i;
		const bool used = i < static_cast< int >( autoKnobs_.size() ) && autoKnobs_[ i ].loc >= 0;
		SetParamVisibility( id, custom && used, true );
	}
}

float FFGLShadertoyLoader4::defaultShaderValue( const AutoKnob& ak ) const
{
	if( ak.hasRange )
	{
		float v = ak.base;
		if( v < ak.minVal ) v = ak.minVal;
		if( v > ak.maxVal ) v = ak.maxVal;
		return finalizeUniformValue( ak, v );
	}
	if( ak.promoted )
		return finalizeUniformValue( ak, ak.base );
	// Non-promoted multiplier knobs: 0.5 → factor 1
	return finalizeUniformValue( ak, knobToShaderValue( ak, 0.5f ) );
}

float FFGLShadertoyLoader4::shaderValueToKnob( const AutoKnob& ak, float value ) const
{
	if( ak.hasRange )
	{
		float a = ak.minVal;
		float b = ak.maxVal;
		if( !( b > a ) )
			return 0.5f;
		if( ak.logScale && a > 0.0f && b > 0.0f && value > 0.0f )
		{
			const float t = ( std::log( value ) - std::log( a ) ) / ( std::log( b ) - std::log( a ) );
			return std::max( 0.0f, std::min( 1.0f, t ) );
		}
		return std::max( 0.0f, std::min( 1.0f, ( value - a ) / ( b - a ) ) );
	}
	if( ak.promoted && std::fabs( ak.base ) > 1.0e-8f )
	{
		const float spread = isSensitiveKnob( ak ) ? 8.0f : 16.0f;
		const float mul = value / ak.base;
		if( mul <= 0.0f )
			return 0.5f;
		const float t = 0.5f + 0.5f * ( std::log( mul ) / std::log( spread ) );
		return std::max( 0.0f, std::min( 1.0f, t ) );
	}
	return 0.5f;
}

void FFGLShadertoyLoader4::resetKnobsToDefaults()
{
	for( int i = 0; i < kNumParams; ++i )
	{
		float k = 0.5f;
		if( i < static_cast< int >( autoKnobs_.size() ) && autoKnobs_[ i ].loc >= 0 )
			k = shaderValueToKnob( autoKnobs_[ i ], defaultShaderValue( autoKnobs_[ i ] ) );
		paramKnob_[ i ] = paramKnobS_[ i ] = k;
	}
	smoothInit_ = false;
}

int FFGLShadertoyLoader4::maxKnobCountValue() const
{
	return kNumParams;
}

float FFGLShadertoyLoader4::smoothToward( float cur, float target, float dt, float tauScale ) const
{
	if( smoothing_ <= 0.0001f )
		return target;
	float tau = smoothing_ * 0.6f * std::max( 0.25f, tauScale );
	float k = 1.0f - std::exp( -dt / std::max( 0.0001f, tau ) );
	return cur + ( target - cur ) * k;
}

bool FFGLShadertoyLoader4::isSensitiveKnob( const AutoKnob& ak ) const
{
	auto contains = []( const std::string& hay, const char* tok ) {
		std::string lower = hay;
		for( char& c : lower )
			c = static_cast< char >( std::tolower( static_cast< unsigned char >( c ) ) );
		return lower.find( tok ) != std::string::npos;
	};
	const std::string hay = ak.name + " " + ak.label;
	static const char* keys[] = {
		"freq", "time", "speed", "osc", "iter", "loop", "wave", "anim",
		"spin", "rate", "phase", "period", "orbit", "camera", "cam", nullptr
	};
	for( int i = 0; keys[ i ]; ++i )
	{
		if( contains( hay, keys[ i ] ) )
			return true;
	}
	return false;
}

float FFGLShadertoyLoader4::finalizeUniformValue( const AutoKnob& ak, float v ) const
{
	if( !ak.integer )
		return v;
	v = std::max( 1.0f, std::round( v ) );
	// Hard cap loop / iteration uniforms so a knob sweep can't stall the GPU.
	const float cap = std::min( 512.0f, std::max( 32.0f, std::max( ak.base * 6.0f, 64.0f ) ) );
	return std::min( v, cap );
}

float FFGLShadertoyLoader4::knobToShaderValue( const AutoKnob& ak, float knob ) const
{
	knob = std::max( 0.0f, std::min( 1.0f, knob ) );
	if( ak.hasRange )
	{
		float a = ak.minVal;
		float b = ak.maxVal;
		if( ak.logScale && a > 0.0f && b > 0.0f )
		{
			const float la = std::log( a );
			const float lb = std::log( b );
			return std::exp( la + knob * ( lb - la ) );
		}
		return a + knob * ( b - a );
	}
	const float spread = isSensitiveKnob( ak ) ? 8.0f : 16.0f;
	float mul = std::pow( spread, ( knob - 0.5f ) * 2.0f );
	if( ak.promoted )
		return finalizeUniformValue( ak, ak.base * mul );
	return mul;
}

namespace
{
// Evaluate simple two-operand expressions: (1.0/3.0), (2.0*4.0), (1+2).
bool tryEvalSimpleExpr( const std::string& raw, float& out, bool& isInt )
{
	std::string s = raw;
	size_t a = s.find_first_not_of( " \t\r" );
	size_t b = s.find_last_not_of( " \t\r" );
	if( a == std::string::npos )
		return false;
	s = s.substr( a, b - a + 1 );
	if( s.size() >= 2 && s.front() == '(' && s.back() == ')' )
		s = s.substr( 1, s.size() - 2 );
	const char* ops = "*/+-";
	size_t opPos = std::string::npos;
	char op = 0;
	for( size_t i = 1; i + 1 < s.size(); ++i )
	{
		if( std::strchr( ops, s[ i ] ) )
		{
			opPos = i;
			op = s[ i ];
			break;
		}
	}
	if( opPos == std::string::npos )
		return false;
	std::string lhs = s.substr( 0, opPos );
	std::string rhs = s.substr( opPos + 1 );
	float aVal = 0.0f, bVal = 0.0f;
	bool aInt = false, bInt = false;
	if( !parseNumericLiteral( lhs, aVal, aInt ) || !parseNumericLiteral( rhs, bVal, bInt ) )
		return false;
	switch( op )
	{
	case '*': out = aVal * bVal; break;
	case '/': if( bVal == 0.0f ) return false; out = aVal / bVal; break;
	case '+': out = aVal + bVal; break;
	case '-': out = aVal - bVal; break;
	default: return false;
	}
	isInt = aInt && bInt && std::fabs( out - std::round( out ) ) < 0.0001f;
	return true;
}

std::string formatLitLabel( float v, bool isInt, const std::string& ctx )
{
	char buf[ 16 ];
	if( isInt )
		std::snprintf( buf, sizeof( buf ), "%d", static_cast< int >( v ) );
	else
		std::snprintf( buf, sizeof( buf ), "%.4g", v );
	std::string n( buf );
	std::string c = ctx;
	for( char& ch : c )
		ch = static_cast< char >( std::tolower( static_cast< unsigned char >( ch ) ) );
	if( c.find( "sin" ) != std::string::npos || c.find( "cos" ) != std::string::npos ||
		c.find( "tan" ) != std::string::npos )
		return std::string( "osc" ) + n;
	if( c.find( "mix" ) != std::string::npos || c.find( "smooth" ) != std::string::npos )
		return std::string( "mix" ) + n;
	if( c.find( "pow" ) != std::string::npos )
		return std::string( "pow" ) + n;
	if( c.find( "for" ) != std::string::npos && c.find( '<' ) != std::string::npos )
		return std::string( "loop" ) + n;
	if( !ctx.empty() && ctx.back() == '*' )
		return std::string( "x" ) + n;
	if( !ctx.empty() && ctx.back() == '/' )
		return std::string( "div" ) + n;
	return std::string( "k" ) + n;
}

bool hasIdentKeyword( const std::string& lowerLine, const char* kw )
{
	const size_t n = std::strlen( kw );
	size_t pos = 0;
	while( ( pos = lowerLine.find( kw, pos ) ) != std::string::npos )
	{
		const bool leftOk = ( pos == 0 ) ||
			!( std::isalnum( static_cast< unsigned char >( lowerLine[ pos - 1 ] ) ) ||
				lowerLine[ pos - 1 ] == '_' );
		const size_t end = pos + n;
		const bool rightOk = ( end >= lowerLine.size() ) ||
			!( std::isalnum( static_cast< unsigned char >( lowerLine[ end ] ) ) ||
				lowerLine[ end ] == '_' );
		if( leftOk && rightOk )
			return true;
		pos = end;
	}
	return false;
}

int scoreLiteralContext( const std::string& ctx, float v )
{
	std::string c = ctx;
	for( char& ch : c )
		ch = static_cast< char >( std::tolower( static_cast< unsigned char >( ch ) ) );
	int score = 24;
	if( c.find( "sin" ) != std::string::npos || c.find( "cos" ) != std::string::npos ||
		c.find( "tan" ) != std::string::npos )
		score += 35;
	if( c.find( "mix" ) != std::string::npos || c.find( "smooth" ) != std::string::npos )
		score += 32;
	if( c.find( "pow" ) != std::string::npos || c.find( "exp" ) != std::string::npos )
		score += 30;
	if( c.find( "fract" ) != std::string::npos || c.find( "mod" ) != std::string::npos )
		score += 28;
	if( hasIdentKeyword( c, "for" ) && c.find( '<' ) != std::string::npos )
		score -= 80;// never prefer loop-bound literals (also filtered as unsafe)
	if( hasIdentKeyword( c, "while" ) )
		score -= 80;
	if( !ctx.empty() && ( ctx.back() == '*' || ctx.back() == '/' || ctx.back() == '=' ||
		ctx.back() == '+' || ctx.back() == '-' || ctx.back() == ',' || ctx.back() == '(' ) )
		score += 25;
	if( c.find( "rotate" ) != std::string::npos || c.find( "scale" ) != std::string::npos ||
		c.find( "zoom" ) != std::string::npos || c.find( "time" ) != std::string::npos )
		score += 22;
	if( std::fabs( v ) < 0.0001f )
		score -= 100;
	if( std::fabs( v - 1.0f ) < 0.0001f )
		score -= 2;
	// Typical dial magnitudes (0.01..50) are more useful than huge constants.
	if( std::fabs( v ) >= 0.01f && std::fabs( v ) <= 50.0f )
		score += 8;
	return score;
}

bool isIdentChar( char ch )
{
	return std::isalnum( static_cast< unsigned char >( ch ) ) != 0 || ch == '_';
}

// Loop bounds / array sizes must stay literal (or const). Whitespace before `<`/`>`
// is common (`i < 3.`) — older checks missed that and replaced the bound, which
// breaks compile → zero knobs on kaleido/raymarch shaders.
//
// IMPORTANT: match `for` / `while` as keywords only. Substring search falsely hit
// fragCoord / floor / before / transform… and skipped nearly every tunable dial.
bool isUnsafeLiteralReplace( const std::string& src, size_t pos )
{
	auto isSpace = []( char ch ) {
		return ch == ' ' || ch == '\t' || ch == '\r';
	};

	size_t j = pos;
	while( j > 0 && isSpace( src[ j - 1 ] ) )
		--j;
	if( j == 0 )
		return false;
	const char prev = src[ j - 1 ];
	if( prev == '[' )
		return true;

	size_t lineStart = src.rfind( '\n', pos );
	lineStart = ( lineStart == std::string::npos ) ? 0 : lineStart + 1;
	std::string linePrefix = src.substr( lineStart, pos - lineStart );
	size_t lineEnd = src.find( '\n', pos );
	if( lineEnd == std::string::npos )
		lineEnd = src.size();
	std::string fullLine = src.substr( lineStart, lineEnd - lineStart );

	size_t fnb = 0;
	while( fnb < fullLine.size() && ( fullLine[ fnb ] == ' ' || fullLine[ fnb ] == '\t' ) )
		++fnb;
	// const float x = 12.;  harvesting 12 turns it into a non-const init → compile fail → 0 knobs
	if( fnb + 6 <= fullLine.size() && fullLine.compare( fnb, 6, "const " ) == 0 )
		return true;

	std::string lower;
	lower.reserve( linePrefix.size() );
	for( char ch : linePrefix )
		lower.push_back( static_cast< char >( std::tolower( static_cast< unsigned char >( ch ) ) ) );

	if( hasIdentKeyword( lower, "for" ) || hasIdentKeyword( lower, "while" ) )
	{
		// Entire for/while header is off-limits (init, condition, and increment literals).
		return true;
	}

	if( prev == '<' || prev == '>' )
		return true;

	return false;
}

// Names used as `i < NAME` / `i > NAME` in loops must not become uniforms.
bool nameUsedAsLoopBound( const std::string& src, const std::string& name )
{
	if( name.empty() )
		return false;
	size_t pos = 0;
	while( ( pos = src.find( name, pos ) ) != std::string::npos )
	{
		const size_t end = pos + name.size();
		const bool leftBound = ( pos == 0 ) ||
			!( std::isalnum( static_cast< unsigned char >( src[ pos - 1 ] ) ) || src[ pos - 1 ] == '_' );
		const bool rightBound = ( end >= src.size() ) ||
			!( std::isalnum( static_cast< unsigned char >( src[ end ] ) ) || src[ end ] == '_' );
		if( leftBound && rightBound )
		{
			size_t ls = src.rfind( '\n', pos );
			ls = ( ls == std::string::npos ) ? 0 : ls + 1;
			std::string line = src.substr( ls, std::min< size_t >( 160, src.size() - ls ) );
			std::string lower;
			for( char ch : line )
				lower.push_back( static_cast< char >( std::tolower( static_cast< unsigned char >( ch ) ) ) );
			if( hasIdentKeyword( lower, "for" ) || hasIdentKeyword( lower, "while" ) )
			{
				size_t k = pos;
				while( k > ls && ( src[ k - 1 ] == ' ' || src[ k - 1 ] == '\t' ) )
					--k;
				if( k > ls && ( src[ k - 1 ] == '<' || src[ k - 1 ] == '>' ) )
					return true;
			}
		}
		pos = end;
	}
	return false;
}

bool parseLiteralAt( const std::string& s, size_t i, size_t& len, float& val, bool& isInt )
{
	if( i >= s.size() )
		return false;
	if( i > 0 && isIdentChar( s[ i - 1 ] ) )
		return false;
	if( s[ i ] == '0' && i + 1 < s.size() && ( s[ i + 1 ] == 'x' || s[ i + 1 ] == 'X' ) )
		return false;

	size_t start = i;
	if( s[ i ] == '.' )
	{
		++i;
		if( i >= s.size() || !std::isdigit( static_cast< unsigned char >( s[ i ] ) ) )
			return false;
		while( i < s.size() && std::isdigit( static_cast< unsigned char >( s[ i ] ) ) )
			++i;
	}
	else if( std::isdigit( static_cast< unsigned char >( s[ i ] ) ) )
	{
		while( i < s.size() && std::isdigit( static_cast< unsigned char >( s[ i ] ) ) )
			++i;
		if( i < s.size() && s[ i ] == '.' )
		{
			++i;
			while( i < s.size() && std::isdigit( static_cast< unsigned char >( s[ i ] ) ) )
				++i;
		}
	}
	else
		return false;

	if( i < s.size() && ( s[ i ] == 'e' || s[ i ] == 'E' ) )
	{
		size_t e = i++;
		if( i < s.size() && ( s[ i ] == '+' || s[ i ] == '-' ) )
			++i;
		if( i >= s.size() || !std::isdigit( static_cast< unsigned char >( s[ i ] ) ) )
			return false;
		while( i < s.size() && std::isdigit( static_cast< unsigned char >( s[ i ] ) ) )
			++i;
		( void )e;
	}
	if( i < s.size() && ( s[ i ] == 'f' || s[ i ] == 'F' ) )
		++i;
	if( i < s.size() && isIdentChar( s[ i ] ) )
		return false;

	len = i - start;
	std::string tok = s.substr( start, len );
	return parseNumericLiteral( tok, val, isInt );
}
}

std::string FFGLShadertoyLoader4::promoteDefines(
	const std::string& src, std::vector< PromotedParam >& promoted, int maxCount )
{
	auto alreadyPromoted = [ & ]( const std::string& n ) {
		for( const auto& p : promoted )
			if( p.name == n )
				return true;
		return false;
	};
	auto trailingCommentLabel = []( const std::string& line ) -> std::string {
		size_t cmt = line.find( "//" );
		if( cmt == std::string::npos )
			return {};
		std::string lab = trimCopy( line.substr( cmt + 2 ) );
		if( lab.empty() || lab[ 0 ] == '@' )
			return {};
		return lab;
	};
	auto emitPromoted = [ & ]( const std::string& name, float v, bool isInt,
		const std::string& label, int priority, std::ostringstream& o ) -> bool {
		if( static_cast< int >( promoted.size() ) >= maxCount )
			return false;
		o << "uniform float " << name << ";\n";
		PromotedParam pp;
		pp.name = name;
		pp.base = v;
		pp.integer = isInt;
		pp.label = label.empty() ? name : label;
		pp.priority = priority;
		auto hintIt = shaderHints_.find( name );
		if( hintIt != shaderHints_.end() )
			mergeHintIntoPromoted( pp, hintIt->second );
		promoted.push_back( pp );
		return true;
	};

	std::istringstream in( src );
	std::ostringstream out;
	std::string line;
	while( std::getline( in, line ) )
	{
		size_t a = line.find_first_not_of( " \t" );
		bool handled = false;
		if( a != std::string::npos && static_cast< int >( promoted.size() ) < maxCount )
		{
			// #define NAME 1.23  /  #define NAME 8
			if( line.compare( a, 7, "#define" ) == 0 )
			{
				size_t p = a + 7;
				size_t ns = line.find_first_not_of( " \t", p );
				if( ns != std::string::npos )
				{
					size_t ne = ns;
					while( ne < line.size() &&
						( std::isalnum( static_cast< unsigned char >( line[ ne ] ) ) || line[ ne ] == '_' ) )
						ne++;
					std::string name = line.substr( ns, ne - ns );
					bool funcMacro = ( ne < line.size() && line[ ne ] == '(' );
					size_t vs = line.find_first_not_of( " \t", ne );
					if( !name.empty() && !funcMacro && !alreadyPromoted( name ) &&
						!isLikelyConstantName( name ) && !macroUnsafeToPromote( src, name ) &&
						!nameUsedAsLoopBound( src, name ) &&
						vs != std::string::npos )
					{
						std::string commentLab = trailingCommentLabel( line );
						std::string val = line.substr( vs );
						size_t cmt = val.find( "//" );
						if( cmt != std::string::npos )
							val = val.substr( 0, cmt );
						size_t last = val.find_last_not_of( " \t\r" );
						if( last != std::string::npos )
							val = val.substr( 0, last + 1 );
						float v = 0.0f;
						bool isInt = false;
						if( parseNumericLiteral( val, v, isInt ) ||
							tryEvalSimpleExpr( val, v, isInt ) )
						{
							int pri = knobUsefulnessScore( name ) + 60;
							std::string lab = name;
							if( !commentLab.empty() )
							{
								lab = commentLab;
								pri += 40;
							}
							handled = emitPromoted( name, v, isInt, lab, pri, out );
						}
					}
				}
			}
			// const float NAME = 1.23;  /  const int NAME = 8;
			else if( line.compare( a, 6, "const " ) == 0 )
			{
				size_t p = a + 6;
				bool isFloatDecl = line.compare( p, 6, "float " ) == 0;
				bool isIntDecl = !isFloatDecl && line.compare( p, 4, "int " ) == 0;
				if( isFloatDecl || isIntDecl )
				{
					p += isFloatDecl ? 6 : 4;
					size_t ns = line.find_first_not_of( " \t", p );
					if( ns != std::string::npos )
					{
						size_t ne = ns;
						while( ne < line.size() &&
							( std::isalnum( static_cast< unsigned char >( line[ ne ] ) ) || line[ ne ] == '_' ) )
							ne++;
						std::string name = line.substr( ns, ne - ns );
						size_t eq = line.find( '=', ne );
						if( !name.empty() && !alreadyPromoted( name ) &&
							!isLikelyConstantName( name ) && !macroUnsafeToPromote( src, name ) &&
							!nameUsedAsLoopBound( src, name ) &&
							eq != std::string::npos )
						{
							std::string commentLab = trailingCommentLabel( line );
							std::string val = line.substr( eq + 1 );
							size_t cmt = val.find( "//" );
							if( cmt != std::string::npos )
								val = val.substr( 0, cmt );
							size_t sp = val.find_first_of( " \t\r;" );
							if( sp != std::string::npos )
								val = val.substr( 0, sp );
							float v = 0.0f;
							bool isInt = isIntDecl;
							if( parseNumericLiteral( val, v, isInt ) ||
								tryEvalSimpleExpr( val, v, isInt ) )
							{
								int pri = knobUsefulnessScore( name ) + 55;
								std::string lab = name;
								if( !commentLab.empty() )
								{
									lab = commentLab;
									pri += 40;
								}
								handled = emitPromoted( name, v, isInt, lab, pri, out );
							}
						}
					}
				}
			}
			// float name = 1.23; / int name = 8; — only if never written again (safe dials).
			else
			{
				bool isFloatDecl = line.compare( a, 6, "float " ) == 0;
				bool isIntDecl = !isFloatDecl && line.compare( a, 4, "int " ) == 0;
				if( isFloatDecl || isIntDecl )
				{
					size_t p = a + ( isFloatDecl ? 6 : 4 );
					size_t ns = line.find_first_not_of( " \t", p );
					if( ns != std::string::npos )
					{
						size_t ne = ns;
						while( ne < line.size() &&
							( std::isalnum( static_cast< unsigned char >( line[ ne ] ) ) || line[ ne ] == '_' ) )
							ne++;
						std::string name = line.substr( ns, ne - ns );
						size_t after = line.find_first_not_of( " \t", ne );
						// Skip function decls: float foo(
						if( after != std::string::npos && line[ after ] == '(' )
							name.clear();
						size_t eq = line.find( '=', ne );
						if( !name.empty() && eq != std::string::npos && !alreadyPromoted( name ) &&
							!isLikelyConstantName( name ) && !macroUnsafeToPromote( src, name ) &&
							!identifierHasExtraAssignment( src, name ) &&
							!nameUsedAsLoopBound( src, name ) )
						{
							std::string commentLab = trailingCommentLabel( line );
							std::string val = line.substr( eq + 1 );
							size_t cmt = val.find( "//" );
							if( cmt != std::string::npos )
								val = val.substr( 0, cmt );
							size_t sp = val.find_first_of( " \t\r;" );
							if( sp != std::string::npos )
								val = val.substr( 0, sp );
							float v = 0.0f;
							bool isInt = isIntDecl;
							if( parseNumericLiteral( val, v, isInt ) ||
								tryEvalSimpleExpr( val, v, isInt ) )
							{
								int pri = knobUsefulnessScore( name ) + 50;
								std::string lab = name;
								if( !commentLab.empty() )
								{
									lab = commentLab;
									pri += 40;
								}
								handled = emitPromoted( name, v, isInt, lab, pri, out );
							}
						}
					}
				}
			}
		}
		if( !handled )
			out << line << "\n";
	}
	return out.str();
}

std::string FFGLShadertoyLoader4::harvestLiterals(
	const std::string& src, std::vector< PromotedParam >& promoted, int maxCount, int minScore )
{
	struct LitCand
	{
		size_t pos = 0;
		size_t len = 0;
		float val = 0.0f;
		bool isInt = false;
		int score = 0;
		std::string label;
	};

	std::vector< LitCand > cands;
	int state = 0;// 0 code, 1 line comment, 2 block comment, 3 string
	for( size_t i = 0; i < src.size(); ++i )
	{
		if( state == 0 )
		{
			if( i + 1 < src.size() && src[ i ] == '/' && src[ i + 1 ] == '/' )
			{
				state = 1;
				++i;
				continue;
			}
			if( i + 1 < src.size() && src[ i ] == '/' && src[ i + 1 ] == '*' )
			{
				state = 2;
				++i;
				continue;
			}
			if( src[ i ] == '"' )
			{
				state = 3;
				continue;
			}
			// Skip preprocessor lines.
			size_t ls = src.rfind( '\n', i );
			ls = ( ls == std::string::npos ) ? 0 : ls + 1;
			size_t fnb = src.find_first_not_of( " \t", ls );
			if( fnb == i && i < src.size() && src[ i ] == '#' )
			{
				while( i < src.size() && src[ i ] != '\n' )
					++i;
				continue;
			}

			size_t len = 0;
			float val = 0.0f;
			bool isInt = false;
			if( !parseLiteralAt( src, i, len, val, isInt ) )
				continue;
			if( isUnsafeLiteralReplace( src, i ) )
				continue;
			if( minScore > 0 && val == 0.0f )
			{
				i += len - 1;
				continue;
			}

			size_t ctxStart = ( i > 32 ) ? i - 32 : 0;
			std::string ctx = src.substr( ctxStart, i - ctxStart );
			int score = scoreLiteralContext( ctx, val );
			// Comment zones above the literal often mark dialable creative knobs.
			{
				size_t ls = src.rfind( '\n', i );
				ls = ( ls == std::string::npos ) ? 0 : ls;
				int linesUp = 0;
				while( ls > 0 && linesUp < 3 )
				{
					size_t prev = src.rfind( '\n', ls - 1 );
					size_t start = ( prev == std::string::npos ) ? 0 : prev + 1;
					std::string pline = src.substr( start, ls - start );
					size_t cmt = pline.find( "//" );
					if( cmt != std::string::npos )
					{
						std::string anno = pline.substr( cmt + 2 );
						std::string low;
						for( char ch : anno )
							low.push_back( static_cast< char >( std::tolower( static_cast< unsigned char >( ch ) ) ) );
						if( low.find( "kaleido" ) != std::string::npos || low.find( "rotat" ) != std::string::npos ||
							low.find( "raymarch" ) != std::string::npos || low.find( "noise" ) != std::string::npos ||
							low.find( "blur" ) != std::string::npos || low.find( "glitch" ) != std::string::npos ||
							low.find( "audio" ) != std::string::npos || low.find( "fft" ) != std::string::npos ||
							low.find( "detail" ) != std::string::npos || low.find( "camera" ) != std::string::npos ||
							low.find( "translat" ) != std::string::npos || low.find( "shade" ) != std::string::npos ||
							low.find( "coord" ) != std::string::npos )
							score += 45;
						else if( !trimCopy( anno ).empty() )
							score += 18;
						break;
					}
					if( prev == std::string::npos )
						break;
					ls = prev;
					++linesUp;
				}
			}
			if( minScore <= 0 && score < -20 )
				score = -20;
			if( score < minScore )
			{
				i += len - 1;
				continue;
			}

			LitCand c;
			c.pos = i;
			c.len = len;
			c.val = val;
			c.isInt = isInt;
			c.score = score;
			c.label = formatLitLabel( val, isInt, ctx );
			cands.push_back( c );
			i += len - 1;
		}
		else if( state == 1 )
		{
			if( src[ i ] == '\n' )
				state = 0;
		}
		else if( state == 2 )
		{
			if( i + 1 < src.size() && src[ i ] == '*' && src[ i + 1 ] == '/' )
			{
				state = 0;
				++i;
			}
		}
		else if( state == 3 )
		{
			if( src[ i ] == '\\' && i + 1 < src.size() )
				++i;
			else if( src[ i ] == '"' )
				state = 0;
		}
	}

	std::sort( cands.begin(), cands.end(), []( const LitCand& a, const LitCand& b ) {
		if( a.score != b.score )
			return a.score > b.score;
		return a.pos < b.pos;
	} );

	std::vector< LitCand > picked;
	picked.reserve( cands.size() );
	for( const LitCand& c : cands )
	{
		if( static_cast< int >( promoted.size() ) + static_cast< int >( picked.size() ) >= maxCount )
			break;
		if( static_cast< int >( picked.size() ) >= kNumParams )
			break;
		picked.push_back( c );
	}
	if( picked.empty() )
		return src;

	// Replace from the end so earlier candidate positions stay valid.
	std::sort( picked.begin(), picked.end(), []( const LitCand& a, const LitCand& b ) {
		return a.pos > b.pos;
	} );

	std::string result = src;
	std::ostringstream decls;
	int harvestIdx = 0;
	for( const LitCand& c : picked )
	{
		char uname[ 16 ];
		std::snprintf( uname, sizeof( uname ), "_stL%d", harvestIdx );
		result.replace( c.pos, c.len, uname );
		decls << "uniform float " << uname << ";\n";

		PromotedParam pp;
		pp.name = uname;
		pp.base = c.val;
		pp.integer = c.isInt;
		pp.label = c.label;
		pp.priority = c.score;
		promoted.push_back( pp );
		++harvestIdx;
	}

	return decls.str() + result;
}

namespace
{
// Compile + link a full fragment source into a program. Returns 0 on failure and
// fills `log`. The vertex stage is the fixed passthrough.
GLuint linkProgram( const std::string& fragSrc, std::string& log )
{
	std::string vlog, flog;
	GLuint vs = compileStage( GL_VERTEX_SHADER, vertexShaderCode, vlog );
	if( vs == 0 )
	{
		log = "vertex: " + vlog;
		return 0;
	}
	GLuint fs = compileStage( GL_FRAGMENT_SHADER, fragSrc, flog );
	if( fs == 0 )
	{
		glDeleteShader( vs );
		log = flog;
		return 0;
	}
	GLuint prog = glCreateProgram();
	glAttachShader( prog, vs );
	glAttachShader( prog, fs );
	glLinkProgram( prog );
	glDeleteShader( vs );
	glDeleteShader( fs );
	GLint ok = 0;
	glGetProgramiv( prog, GL_LINK_STATUS, &ok );
	if( !ok )
	{
		char buf[ 8192 ] = {};
		glGetProgramInfoLog( prog, sizeof( buf ) - 1, nullptr, buf );
		log = buf;
		glDeleteProgram( prog );
		return 0;
	}
	return prog;
}
}

bool FFGLShadertoyLoader4::buildProgram( const std::string& userCode, bool lightCompile )
{
	ingestShaderHints( userCode );

	std::string log;
	GLuint prog = 0;
	bool usedPromotion = false;
	std::vector< PromotedParam > promoted;

	auto tryLink = [ & ]( const std::string& fragBody ) -> GLuint {
		return linkProgram( std::string( shaderHeader ) + fragBody + std::string( shaderFooter ), log );
	};
	auto tryProcess = [ & ]( int litMinScore ) -> GLuint {
		promoted.clear();
		std::string processed = promoteDefines( userCode, promoted, 96 );
		if( !lightCompile )
			processed = harvestLiterals( processed, promoted, 256, litMinScore );
		return tryLink( processed );
	};

	if( lightCompile )
	{
		promoted.clear();
		std::string definesOnly = promoteDefines( userCode, promoted, 96 );
		prog = tryLink( definesOnly );
		if( prog != 0 )
			usedPromotion = !promoted.empty();
		if( prog == 0 )
		{
			promoted.clear();
			prog = tryLink( userCode );
		}
	}
	else
	{
		prog = tryProcess( 1 );
		if( prog != 0 )
			usedPromotion = !promoted.empty();

		if( prog == 0 )
		{
			promoted.clear();
			std::string definesOnly = promoteDefines( userCode, promoted, 96 );
			prog = tryLink( definesOnly );
			if( prog != 0 )
				usedPromotion = !promoted.empty();
		}
		if( prog == 0 )
		{
			promoted.clear();
			prog = tryLink( userCode );
		}
	}

	if( prog == 0 )
	{
		compileLog_ = log;
		hasError_ = true;
		FFGLLog::LogToHost( ( "ShaderToy v4 compile error: " + log ).c_str() );
		return false;
	}

	releaseProgramRef();
	program_ = prog;
	cacheUniformLocations();
	collectAutoKnobs( usedPromotion ? promoted : std::vector< PromotedParam >() );

	auto boundCount = [ & ]() {
		return static_cast< int >( std::count_if( autoKnobs_.begin(), autoKnobs_.end(),
			[]( const AutoKnob& ak ) { return ak.loc >= 0; } ) );
	};

	if( !lightCompile && boundCount() < 56 )
	{
		GLuint progNuke = tryProcess( 0 );
		if( progNuke != 0 )
		{
			std::vector< PromotedParam > promotedNuke = promoted;
			releaseProgramRef();
			program_ = progNuke;
			autoKnobs_.clear();
			cacheUniformLocations();
			collectAutoKnobs( promotedNuke );
			usedPromotion = true;
			FFGLLog::LogToHost( ( "ShaderToy v4: deep literal scan (" +
				std::to_string( boundCount() ) + " knobs)" ).c_str() );
		}
	}

	glUseProgram( program_ );
	if( usedPromotion )
	{
		for( const auto& p : promoted )
		{
			GLint loc = glGetUniformLocation( program_, p.name.c_str() );
			if( loc >= 0 )
				glUniform1f( loc, p.base );
		}
	}

	applyDynamicParamUI();

	hasError_ = false;
	compileLog_.clear();
	smoothInit_ = false;
	publishSharedProgram( makeProgramCacheKey() );
	return true;
}

bool FFGLShadertoyLoader4::loadShaderFile( const std::string& path )
{
	const std::string normalized = normalizeShaderPath( path );

	if( normalized.empty() )
	{
		filePath_.clear();
		lastFileTime_ = 0;
		if( tryAcquireSharedProgram( makeProgramCacheKey() ) )
			return true;
		liveCode_ = defaultUserCode;
		return buildProgram( prepareUserShaderSource( defaultUserCode ), false );
	}

	if( normalized.find( "ShaderImporter_live.glsl" ) != std::string::npos )
	{
		std::string code, err;
		if( !readShaderFile( normalized, code, err ) )
			return false;
		liveCode_ = normalizeLiveShaderSource( code );
		liveSourceActive_ = true;
		filePath_.clear();
		lastFileTime_ = 0;
		const bool ok = buildProgram( prepareUserShaderSource( liveCode_ ), true );
		if( ok )
			enterPresetMode();
		pushLiveCodeToHost();
		return ok;
	}

	std::string code, err;
	if( !readShaderFile( normalized, code, err ) )
	{
		hasError_ = true;
		compileLog_ = err;
		FFGLLog::LogToHost( ( "ShaderToy v4: " + err + " — " + normalized ).c_str() );
		return false;
	}

	filePath_ = normalized;
	pathText_ = normalized;
	liveCode_ = normalizeLiveShaderSource( code );
	liveSourceActive_ = false;
	lastFileTime_ = fileMTime( normalized );
	pushLiveCodeToHost();
	bool ok = false;
	if( tryAcquireSharedProgram( makeProgramCacheKey() ) )
		ok = true;
	else
		ok = buildProgram( prepareUserShaderSource( liveCode_ ), false );
	if( ok )
		enterPresetMode();
	pushLiveCodeToHost();
	return ok;
}

FFResult FFGLShadertoyLoader4::InitGL( const FFGLViewportStruct* vp )
{
	if( !quad_.Initialise() )
		return FF_FAIL;

	glGenTextures( 1, &dummyTex_ );
	glBindTexture( GL_TEXTURE_2D, dummyTex_ );
	const unsigned char black[ 4 ] = { 0, 0, 0, 255 };
	glTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, black );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT );
	glBindTexture( GL_TEXTURE_2D, 0 );

	// Host may restore Paste path / Browse before GL init — honor that path immediately.
	std::string boot = filePath_;
	if( boot.empty() && !pendingPath_.empty() )
		boot = pendingPath_;
	if( boot.empty() && !pathText_.empty() )
		boot = pathText_;
	loadShaderFile( boot );
	pendingReload_ = false;

	return CFFGLPlugin::InitGL( vp );
}

FFResult FFGLShadertoyLoader4::ProcessOpenGL( ProcessOpenGLStruct* pGL )
{
	if( pendingApplyLive_ )
	{
		pendingApplyLive_ = false;
		applyLiveCodeNow();
	}

	if( pendingReload_ )
	{
		filePath_ = pendingPath_;
		loadShaderFile( filePath_ );
		pendingReload_ = false;
	}

	if( !liveSourceActive_ && !filePath_.empty() && ++reloadCheckCounter_ >= 20 )
	{
		reloadCheckCounter_ = 0;
		long long mt = fileMTime( filePath_ );
		if( mt != 0 && mt != lastFileTime_ )
			loadShaderFile( filePath_ );
	}

	if( program_ == 0 )
	{
		glClearColor( 0.12f, 0.0f, 0.0f, 1.0f );
		glClear( GL_COLOR_BUFFER_BIT );
		return FF_SUCCESS;
	}

	const auto now = std::chrono::steady_clock::now();
	const float timeSec = std::chrono::duration< float >( now - clockStart_ ).count();
	float dt = timeSec - lastTimeSec_;
	if( lastTimeSec_ < 0.0f || dt < 0.0f || dt > 0.25f )
		dt = 1.0f / 60.0f;
	lastTimeSec_ = timeSec;

	float spd = std::max( 0.0f, std::min( 32.0f, speed_ ) );
	timePhase_ += dt * spd;

	if( !smoothInit_ )
	{
		zoomS_ = zoom_; panXS_ = panX_; panYS_ = panY_; rotateS_ = rotate_; brightS_ = brightness_;
		for( int i = 0; i < kNumParams; ++i )
			paramKnobS_[ i ] = paramKnob_[ i ];
		smoothInit_ = true;
	}
	else
	{
		zoomS_   = smoothToward( zoomS_, zoom_, dt );
		panXS_   = smoothToward( panXS_, panX_, dt );
		panYS_   = smoothToward( panYS_, panY_, dt );
		rotateS_ = smoothToward( rotateS_, rotate_, dt );
		brightS_ = smoothToward( brightS_, brightness_, dt );
		for( int i = 0; i < kNumParams; ++i )
		{
			const float tauScale = ( i < static_cast< int >( autoKnobs_.size() ) && autoKnobs_[ i ].loc >= 0 )
				? std::max( 0.25f, autoKnobs_[ i ].smoothScale )
				: 1.0f;
			paramKnobS_[ i ] = smoothToward( paramKnobS_[ i ], paramKnob_[ i ], dt, tauScale );
		}
	}

	const float vpW = static_cast< float >( std::max< unsigned int >( 1u, currentViewport.width ) );
	const float vpH = static_cast< float >( std::max< unsigned int >( 1u, currentViewport.height ) );

	glUseProgram( program_ );

	if( locResolution_ >= 0 ) glUniform3f( locResolution_, vpW, vpH, 1.0f );
	if( locTime_ >= 0 )       glUniform1f( locTime_, timePhase_ );
	if( locTimeDelta_ >= 0 )  glUniform1f( locTimeDelta_, dt * spd );
	if( locFrame_ >= 0 )      glUniform1i( locFrame_, frameCount_ );
	if( locFrameRate_ >= 0 )  glUniform1f( locFrameRate_, dt > 0.0f ? 1.0f / dt : 60.0f );
	if( locMouse_ >= 0 )      glUniform4f( locMouse_, 0.0f, 0.0f, 0.0f, 0.0f );
	if( locDate_ >= 0 )       glUniform4f( locDate_, 2026.0f, 0.0f, 0.0f, timePhase_ );

	GLint locChRes = glGetUniformLocation( program_, "iChannelResolution[0]" );
	if( locChRes >= 0 )
	{
		float res[ 12 ] = { vpW, vpH, 1.0f, vpW, vpH, 1.0f, vpW, vpH, 1.0f, vpW, vpH, 1.0f };
		glUniform3fv( locChRes, 4, res );
	}
	GLint locChTime = glGetUniformLocation( program_, "iChannelTime[0]" );
	if( locChTime >= 0 )
	{
		float ct[ 4 ] = { timePhase_, timePhase_, timePhase_, timePhase_ };
		glUniform1fv( locChTime, 4, ct );
	}
	GLint locSampleRate = glGetUniformLocation( program_, "iSampleRate" );
	if( locSampleRate >= 0 )
		glUniform1f( locSampleRate, 44100.0f );

	if( locZoom_ >= 0 ) glUniform1f( locZoom_, std::max( 0.1f, std::min( 10.0f, zoomS_ ) ) );
	if( locPan_ >= 0 )  glUniform2f( locPan_, panXS_, panYS_ );
	if( locRot_ >= 0 )  glUniform1f( locRot_, rotateS_ * 3.14159265f / 180.0f );
	if( locAlphaMode_ >= 0 ) glUniform1i( locAlphaMode_, alphaMode_ );
	if( locBrightness_ >= 0 ) glUniform1f( locBrightness_, std::max( 0.0f, brightS_ ) );

	const int knobCount = static_cast< int >( autoKnobs_.size() );

	auto uploadKnobUniform = [ & ]( int index, GLint loc ) {
		if( loc < 0 || index >= knobCount )
			return;
		const AutoKnob& ak = autoKnobs_[ index ];
		if( ak.name.empty() && ak.loc < 0 )
			return;
		float v;
		if( paramMode_ == 0 )
			v = defaultShaderValue( ak );
		else
			v = finalizeUniformValue( ak, knobToShaderValue( ak, paramKnobS_[ index ] ) );
		glUniform1f( loc, v );
	};

	const GLint kLocs[ 4 ] = { locKnob1_, locKnob2_, locKnob3_, locKnob4_ };
	for( int i = 0; i < 4; ++i )
	{
		if( i < knobCount && autoKnobs_[ i ].loc >= 0 )
			uploadKnobUniform( i, kLocs[ i ] );
		else if( kLocs[ i ] >= 0 )
		{
			if( paramMode_ == 0 )
				glUniform1f( kLocs[ i ], 1.0f );
			else
			{
				AutoKnob passthrough;
				glUniform1f( kLocs[ i ], knobToShaderValue( passthrough, paramKnobS_[ i ] ) );
			}
		}
	}

	for( int i = 0; i < knobCount; ++i )
	{
		if( autoKnobs_[ i ].loc < 0 )
			continue;
		uploadKnobUniform( i, autoKnobs_[ i ].loc );
	}

	const GLint chLocs[ 4 ] = { locChannel0_, locChannel1_, locChannel2_, locChannel3_ };
	for( int i = 0; i < 4; ++i )
	{
		if( chLocs[ i ] < 0 )
			continue;
		glActiveTexture( GL_TEXTURE0 + i );
		glBindTexture( GL_TEXTURE_2D, dummyTex_ );
		glUniform1i( chLocs[ i ], i );
	}
	glActiveTexture( GL_TEXTURE0 );

	quad_.Draw();

	glUseProgram( 0 );
	frameCount_++;
	return FF_SUCCESS;
}

FFResult FFGLShadertoyLoader4::DeInitGL()
{
	releaseProgramRef();
	quad_.Release();
	if( dummyTex_ != 0 )
	{
		glDeleteTextures( 1, &dummyTex_ );
		dummyTex_ = 0;
	}
	lastTimeSec_ = -1.0f;
	return FF_SUCCESS;
}

FFResult FFGLShadertoyLoader4::SetFloatParameter( unsigned int dwIndex, float value )
{
	switch( dwIndex )
	{
	case PT_RELOAD:
		if( value > 0.5f )
		{
			pendingPath_ = filePath_;
			pendingReload_ = true;
			liveSourceActive_ = false;
		}
		break;
	case PT_APPLY_CODE:
		if( value > 0.5f )
			pendingApplyLive_ = true; // compile on GL thread in ProcessOpenGL only
		break;
	case PT_OPEN_EDITOR:
		if( value > 0.5f )
		{
			// Modal editor is UI-thread safe; GL compile still waits for ProcessOpenGL.
			std::string draft = liveCode_;
			if( ShaderImporter_OpenLiveEditor( draft ) )
			{
				liveCode_ = std::move( draft );
				pushLiveCodeToHost();
				pendingApplyLive_ = true;
				FFGLLog::LogToHost( "ShaderToy v4: editor Apply queued" );
			}
		}
		break;
	case PT_SPEED: speed_ = value; break;
	case PT_SMOOTHING: smoothing_ = value; break;
	case PT_PARAM_MODE:
	{
		const int mode = static_cast< int >( value + 0.5f ) != 0 ? 1 : 0;
		if( mode != paramMode_ )
		{
			paramMode_ = mode;
			if( paramMode_ == 1 )
				resetKnobsToDefaults(); // enter Custom at Shadertoy defaults
			applyParamModeUI();
		}
		break;
	}
	case PT_ZOOM: zoom_ = value; break;
	case PT_PAN_X: panX_ = value; break;
	case PT_PAN_Y: panY_ = value; break;
	case PT_ROTATE: rotate_ = value; break;
	case PT_BRIGHTNESS: brightness_ = value; break;
	case PT_ALPHA_MODE: alphaMode_ = static_cast< int >( value + 0.5f ); break;
	default:
		if( dwIndex >= PT_PARAM_BASE && dwIndex < PT_PARAM_BASE + (unsigned)kNumParams )
			paramKnob_[ dwIndex - PT_PARAM_BASE ] = value;
		else
			return FF_FAIL;
		break;
	}
	return FF_SUCCESS;
}

float FFGLShadertoyLoader4::GetFloatParameter( unsigned int index )
{
	switch( index )
	{
	case PT_RELOAD: return 0.0f;
	case PT_APPLY_CODE: return 0.0f;
	case PT_OPEN_EDITOR: return 0.0f;
	case PT_SPEED: return speed_;
	case PT_SMOOTHING: return smoothing_;
	case PT_PARAM_MODE: return static_cast< float >( paramMode_ );
	case PT_ZOOM: return zoom_;
	case PT_PAN_X: return panX_;
	case PT_PAN_Y: return panY_;
	case PT_ROTATE: return rotate_;
	case PT_BRIGHTNESS: return brightness_;
	case PT_ALPHA_MODE: return static_cast< float >( alphaMode_ );
	}
	if( index >= PT_PARAM_BASE && index < PT_PARAM_BASE + (unsigned)kNumParams )
		return paramKnob_[ index - PT_PARAM_BASE ];
	return 0.0f;
}

FFResult FFGLShadertoyLoader4::SetTextParameter( unsigned int dwIndex, const char* value )
{
	if( dwIndex == PT_LIVE_CODE )
	{
		std::string incoming = value ? value : "";
		// Resolume sometimes pushes an empty string when the text field hasn't been committed yet.
		// Don't wipe a loaded / previously pasted shader with a spurious empty set.
		if( incoming.empty() && liveCode_.size() > 32 )
		{
			pushLiveCodeToHost();
			return FF_SUCCESS;
		}
		liveCode_ = std::move( incoming );
		// Strip UTF-8 BOM if pasted from Notepad
		if( liveCode_.size() >= 3 &&
			static_cast< unsigned char >( liveCode_[ 0 ] ) == 0xEF &&
			static_cast< unsigned char >( liveCode_[ 1 ] ) == 0xBB &&
			static_cast< unsigned char >( liveCode_[ 2 ] ) == 0xBF )
		{
			liveCode_.erase( 0, 3 );
		}
		return FF_SUCCESS;
	}
	if( dwIndex == PT_FILE_PATH || dwIndex == PT_PATH_TEXT )
	{
		std::string newPath = value ? value : "";
		newPath = normalizeShaderPath( newPath );
		pathText_ = newPath;
		if( !newPath.empty() )
		{
			liveSourceActive_ = false;
			queueLoadPath( newPath );
			FFGLLog::LogToHost( ( "ShaderToy v4: path set → " + newPath ).c_str() );
		}
		return FF_SUCCESS;
	}
	return FF_FAIL;
}

char* FFGLShadertoyLoader4::GetTextParameter( unsigned int dwIndex )
{
	textReturnBuf_[ 0 ] = 0;
	if( dwIndex == PT_LIVE_CODE )
	{
		liveCodeGetBuf_ = liveCode_;
		if( liveCodeGetBuf_.empty() )
		{
			textReturnBuf_[ 0 ] = 0;
			return textReturnBuf_;
		}
		return const_cast< char* >( liveCodeGetBuf_.c_str() );
	}
	if( dwIndex == PT_FILE_PATH || dwIndex == PT_PATH_TEXT )
	{
		const std::string& src = filePath_.empty() ? pathText_ : filePath_;
		std::strncpy( textReturnBuf_, src.c_str(), sizeof( textReturnBuf_ ) - 1 );
		textReturnBuf_[ sizeof( textReturnBuf_ ) - 1 ] = 0;
	}
	return textReturnBuf_;
}
