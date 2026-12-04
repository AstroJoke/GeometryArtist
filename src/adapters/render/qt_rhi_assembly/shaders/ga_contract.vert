#version 440
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=0) out vec3 worldNormal;
layout(std140,binding=0) uniform DrawUniforms {
    mat4 mvp;
    mat4 normalTransform;
    vec4 color;
    vec4 options;
    vec4 lightDirectionAmbient;
    vec4 lightParameters;
};
void main() {
    gl_Position=mvp*vec4(position,1.0);
    worldNormal=mat3(normalTransform)*normal;
}
