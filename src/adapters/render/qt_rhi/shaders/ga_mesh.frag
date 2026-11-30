#version 440
layout(location = 0) in vec3 worldNormal;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform MeshUniforms {
    mat4 mvp;
    mat4 normalTransform;
    vec4 color;
    vec4 options;
};
void main()
{
    vec3 n = worldNormal / max(length(worldNormal), 0.000001);
    if (options.x > 0.5)
        fragColor = vec4(n * 0.5 + 0.5, color.a);
    else
        fragColor = vec4(color.rgb * (0.2 + 0.8 * max(dot(n, vec3(0, 0, 1)), 0.0)), color.a);
}
