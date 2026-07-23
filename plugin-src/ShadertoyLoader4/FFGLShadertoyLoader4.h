#pragma once
#include <FFGLSDK.h>
#include <chrono>
#include <string>
#include <unordered_map>
#include <vector>
#include <utility>

class FFGLShadertoyLoader4 : public CFFGLPlugin
{
public:
	FFGLShadertoyLoader4();

	static const int kNumParams = 64;

	FFResult InitGL( const FFGLViewportStruct* vp ) override;
	FFResult ProcessOpenGL( ProcessOpenGLStruct* pGL ) override;
	FFResult DeInitGL() override;

	FFResult SetFloatParameter( unsigned int dwIndex, float value ) override;
	float GetFloatParameter( unsigned int index ) override;
	FFResult SetTextParameter( unsigned int dwIndex, const char* value ) override;
	char* GetTextParameter( unsigned int dwIndex ) override;

private:
	struct ParamHint
	{
		std::string name;
		float base = 1.0f;
		float minVal = 0.0f;
		float maxVal = 1.0f;
		bool hasRange = false;
		bool logScale = false;
		bool integer = false;
		bool promoted = false;
		float smoothScale = 1.0f;
		std::string label;
		int priority = 0;
		int bindSlot = -1;
		int sourceOrder = 9999;
	};

	struct PromotedParam
	{
		std::string name;
		float base = 0.0f;
		bool integer = false;
		std::string label;
		int priority = 0;
		float minVal = 0.0f;
		float maxVal = 1.0f;
		bool hasRange = false;
		bool logScale = false;
		float smoothScale = 1.0f;
		int bindSlot = -1;
		int sourceOrder = 9999;
	};

	struct AutoKnob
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

	bool buildProgram( const std::string& userCode, bool lightCompile = false );
	bool loadShaderFile( const std::string& path );
	void releaseProgram();
	void cacheUniformLocations();

	static std::string normalizeLiveShaderSource( std::string s );
	static std::string adaptForeignShaderSource( std::string s );
	static std::string prepareUserShaderSource( std::string s );

	void ingestShaderHints( const std::string& src );
	void scanDeclaredUniforms( const std::string& src );
	void mergeHintIntoPromoted( PromotedParam& p, const ParamHint& h ) const;
	void mergeHintIntoAutoKnob( AutoKnob& ak, const ParamHint& h ) const;
	ParamHint& hintFor( const std::string& name );

	std::string promoteDefines( const std::string& src,
		std::vector< PromotedParam >& promoted, int maxCount );
	std::string harvestLiterals( const std::string& src, std::vector< PromotedParam >& promoted,
		int maxCount, int minScore );
	void collectAutoKnobs( const std::vector< PromotedParam >& promoted );
	float knobToShaderValue( const AutoKnob& ak, float knob ) const;
	float shaderValueToKnob( const AutoKnob& ak, float value ) const;
	float defaultShaderValue( const AutoKnob& ak ) const;
	void resetKnobsToDefaults();
	void applyParamModeUI();
	bool isSensitiveKnob( const AutoKnob& ak ) const;
	float finalizeUniformValue( const AutoKnob& ak, float v ) const;
	float smoothToward( float cur, float target, float dt, float tauScale = 1.0f ) const;

	void applyDynamicParamUI();
	void pushLiveCodeToHost();
	void enterPresetMode();
	bool applyLiveCodeNow();
	int maxKnobCountValue() const;
	void releaseProgramRef();
	std::string makeProgramCacheKey() const;
	bool tryAcquireSharedProgram( const std::string& key );
	void publishSharedProgram( const std::string& key );
	void queueLoadPath( const std::string& path );
	static std::string normalizeShaderPath( const std::string& raw );
	bool readShaderFile( const std::string& path, std::string& outCode, std::string& err ) const;

	std::string filePath_;
	std::string pathText_;
	std::string liveCode_;
	bool liveSourceActive_ = false;
	bool pendingApplyLive_ = false;
	int paramMode_ = 0; // 0 = Preset, 1 = Custom
	std::string programCacheKey_;
	bool holdsSharedProgram_ = false;
	char textReturnBuf_[ 2048 ] = {};
	// Large buffer so GetTextParameter can hand Resolume a full Live GLSL view when possible.
	std::string liveCodeGetBuf_;
	float speed_ = 1.0f;
	float zoom_ = 1.0f;
	float panX_ = 0.0f;
	float panY_ = 0.0f;
	float rotate_ = 0.0f;
	float brightness_ = 1.0f;
	int alphaMode_ = 0;
	float smoothing_ = 0.0f;
	float paramKnob_[ kNumParams ];
	float paramKnobS_[ kNumParams ];

	ffglex::FFGLScreenQuad quad_;
	GLuint program_ = 0;
	GLuint dummyTex_ = 0;

	GLint locResolution_ = -1;
	GLint locTime_ = -1;
	GLint locTimeDelta_ = -1;
	GLint locFrame_ = -1;
	GLint locFrameRate_ = -1;
	GLint locMouse_ = -1;
	GLint locDate_ = -1;
	GLint locChannel0_ = -1;
	GLint locChannel1_ = -1;
	GLint locChannel2_ = -1;
	GLint locChannel3_ = -1;
	GLint locKnob1_ = -1;
	GLint locKnob2_ = -1;
	GLint locKnob3_ = -1;
	GLint locKnob4_ = -1;
	GLint locZoom_ = -1;
	GLint locPan_ = -1;
	GLint locRot_ = -1;
	GLint locAlphaMode_ = -1;
	GLint locBrightness_ = -1;

	std::unordered_map< std::string, ParamHint > shaderHints_;
	std::vector< AutoKnob > autoKnobs_;

	bool smoothInit_ = false;
	float zoomS_ = 1.0f, panXS_ = 0.0f, panYS_ = 0.0f, rotateS_ = 0.0f, brightS_ = 1.0f;

	std::chrono::steady_clock::time_point clockStart_;
	float lastTimeSec_ = -1.0f;
	float timePhase_ = 0.0f;
	int frameCount_ = 0;
	bool pendingReload_ = false;
	std::string pendingPath_;
	long long lastFileTime_ = 0;
	int reloadCheckCounter_ = 0;
	std::string compileLog_;
	bool hasError_ = false;
};
