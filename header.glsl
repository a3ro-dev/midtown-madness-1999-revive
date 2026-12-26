#version 450 core
layout(binding=0) uniform sampler2D scene;
layout(binding=1) uniform sampler2D depthMap;
layout(location=0) out vec4 outColor;
#define A_GPU 1
#define A_GLSL 1
#define FSR_EASU_F 1
vec4 FsrEasuRF(vec2 uv){return textureGather(scene,uv,0);}
vec4 FsrEasuGF(vec2 uv){return textureGather(scene,uv,1);}
vec4 FsrEasuBF(vec2 uv){return textureGather(scene,uv,2);}
