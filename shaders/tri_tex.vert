#version 450
layout(location = 0) in vec2 inPos;
layout(location = 1) in vec3 inColor;
layout(push_constant) uniform Push { vec2 translation; } pc;
layout(location = 0) out vec3 fragColor;
layout(location = 1) out vec2 fragUV;
void main() {
  vec2 p = inPos + pc.translation;
  gl_Position = vec4(p, 0.0, 1.0);
  fragColor = inColor;
  fragUV = inPos * 0.5 + 0.5;
}
