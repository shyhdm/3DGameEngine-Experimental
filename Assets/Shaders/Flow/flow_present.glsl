#ifdef VERTEX_SHADER
void main()
{
    const vec2 positions[3] = vec2[3](vec2(-1,-1), vec2(3,-1), vec2(-1,3));
    gl_Position = vec4(positions[gl_VertexID], 0, 1);
}
#endif
#ifdef FRAGMENT_SHADER
uniform samplerBuffer nativeColor;
uniform int imageWidth;
uniform bool volume;
out vec4 fragmentColor;
void main()
{
    fragmentColor = texelFetch(nativeColor, int(gl_FragCoord.y) * imageWidth + int(gl_FragCoord.x));
    if(volume){
        vec3 c=max(fragmentColor.rgb,vec3(0));
        vec3 excess=max(c-.65,vec3(0));
        c=min(c,vec3(.65))+excess/(1.+excess/.351);
        fragmentColor.rgb=mix(12.92*c,1.055*pow(c,vec3(1./2.4))-.055,greaterThan(c,vec3(.0031308)));
    }
}
#endif
