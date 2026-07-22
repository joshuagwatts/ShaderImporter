// ============================================================================
//  ShaderToy v4 template
//
//  Paste a Shadertoy "Image" shader below. Bare shaders with no uniforms still
//  get knobs — v4 auto-promotes #defines / const floats (keeping original names)
//  and turns numeric literals into params. All 64 knobs are always available.
//
//  No global FX (warp/twist/grain/etc). Camera zoom/pan/rotate + brightness/alpha
//  are host params. Optional host trig swap remaps sin() to cos/tan/tanh.
//
//  Optional hints (comment lines or trailing on a define):
//    // @param warp 0.0 2.0 Distortion
//    // @knob detail 1.0 8.0
//    // @range speed 0.1 4.0
//    // @log freq 20.0 20000.0 Frequency
//    // @label scale Amount
//    // @bind 1 warp
//    // @integer loops
//    #define SCALE 2.5  // Scale amount
//    uniform float warp;
//
// ============================================================================

void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
	vec2 uv = ( fragCoord - 0.5 * iResolution.xy ) / iResolution.y;
	float t = iTime;
	float v = sin( uv.x * 10.0 + t ) + sin( uv.y * 10.0 - t * 1.3 );
	vec3 col = 0.5 + 0.5 * cos( vec3( 0.0, 2.0, 4.0 ) + v );
	fragColor = vec4( col, 1.0 );
}
