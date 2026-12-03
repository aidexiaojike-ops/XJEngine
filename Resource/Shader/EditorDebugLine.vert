#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec4 color;
layout(location=0) out vec4 v_Color;
layout(push_constant) uniform Frame { mat4 relativeVP; } pc;
void main() { gl_Position = pc.relativeVP * vec4(position,1); v_Color=color; }
