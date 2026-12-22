#version 440
// Undoes a wrong colour conversion of a video (see mislabelledColour() in fileinfo.cpp).
// After changing this, rebuild the .qsb that ships next to it (qsb is in qt6-shadertools):
//   qsb --glsl "100 es,120,150" --hlsl 50 --msl 12 -o colorfix.frag.qsb colorfix.frag
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    mat4 fix;
};
layout(binding = 1) uniform sampler2D source;

void main()
{
    vec4 c = texture(source, qt_TexCoord0);
    vec3 rgb = c.a > 0.0 ? c.rgb / c.a : vec3(0.0);
    rgb = clamp((fix * vec4(rgb, 1.0)).rgb, 0.0, 1.0);
    fragColor = vec4(rgb * c.a, c.a) * qt_Opacity;
}
