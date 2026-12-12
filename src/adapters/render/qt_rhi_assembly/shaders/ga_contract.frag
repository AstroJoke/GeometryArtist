#version 440
layout(location=0) in vec3 worldNormal;
layout(location=0) out vec4 fragColor;
layout(std140,binding=0) uniform DrawUniforms {
    mat4 mvp;
    mat4 normalTransform;
    vec4 color;
    vec4 options;
    vec4 lightDirectionAmbient;
    vec4 lightParameters;
};
void main() {
    if (options.x > 0.5) {
        float scale=max(max(abs(worldNormal.x),abs(worldNormal.y)),abs(worldNormal.z));
        vec3 n=vec3(0);
        if (scale > 0.0) {
            n=worldNormal/scale;
            n/=length(n);
        }
        if (options.x < 1.5) {
            fragColor=vec4(n*0.5+0.5,color.a);
        } else {
            float intensity=lightDirectionAmbient.w + lightParameters.x * max(dot(n,lightDirectionAmbient.xyz),0.0);
            fragColor=vec4(clamp(color.rgb*intensity,0.0,1.0),color.a);
        }
    } else {
        fragColor=color;
    }
}
