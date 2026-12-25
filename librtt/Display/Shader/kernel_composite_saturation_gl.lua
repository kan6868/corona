local kernel = {}

kernel.language = "glsl"

kernel.category = "composite"

kernel.name = "saturation"

kernel.vertexData =
{
    {
        name = "alpha",
        default = 1,
        min = 0,
        max = 1,
        index = 0, -- v_UserData.x
    },
}

kernel.fragment =
[[
const P_DEFAULT vec3 kWeights = vec3( 0.2125, 0.7154, 0.0721 );

// Gives a color the saturation "s", i.e. the difference between its highest and lowest channel.
P_DEFAULT vec3 SetSaturation( P_DEFAULT vec3 c, P_DEFAULT float s )
{
    P_DEFAULT float low = min( c.r, min( c.g, c.b ) );
    P_DEFAULT float high = max( c.r, max( c.g, c.b ) );

    return ( c - low ) * ( s / max( high - low, 0.0001 ) );
}

P_DEFAULT float GetSaturation( P_DEFAULT vec3 c )
{
    return max( c.r, max( c.g, c.b ) ) - min( c.r, min( c.g, c.b ) );
}

// Gives a color the luminance "l". Channels that end up out of range are pulled in towards it.
P_DEFAULT vec3 SetLuminance( P_DEFAULT vec3 c, P_DEFAULT float l )
{
    c += l - dot( c, kWeights );

    P_DEFAULT float low = min( c.r, min( c.g, c.b ) );
    P_DEFAULT float high = max( c.r, max( c.g, c.b ) );

    if ( low < 0.0 )
    {
        c = l + ( c - l ) * ( l / max( l - low, 0.0001 ) );
    }

    if ( high > 1.0 )
    {
        c = l + ( c - l ) * ( ( 1.0 - l ) / max( high - l, 0.0001 ) );
    }

    return c;
}

P_COLOR vec4 FragmentKernel( P_UV vec2 texCoord )
{
    P_DEFAULT vec4 base = texture2D( u_FillSampler0, texCoord );
    P_DEFAULT vec4 blend = texture2D( u_FillSampler1, texCoord );

    // The colors come multiplied by alpha.
    P_DEFAULT vec3 baseColor = base.rgb / max( base.a, 0.0001 );
    P_DEFAULT vec3 blendColor = blend.rgb / max( blend.a, 0.0001 );

    // Saturation of blend, hue and luminance of base. cf. https://www.w3.org/TR/compositing-1/#blendingnonseparable
    P_DEFAULT vec3 color = SetLuminance( SetSaturation( baseColor, GetSaturation( blendColor ) ), dot( baseColor, kWeights ) );

    // Where blend is transparent, base stays the way it is.
    P_DEFAULT vec4 result = vec4( mix( baseColor, color, blend.a ) * base.a, base.a );

    return mix( base, result, v_UserData.x ) * v_ColorScale;
}
]]

return kernel
